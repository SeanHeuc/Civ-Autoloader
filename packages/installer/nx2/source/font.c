#define STB_TRUETYPE_IMPLEMENTATION
#include "font.h"
#include "ui.h"

#include <switch.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float g_scale = 1.0f;
static int g_off_x = 0;
static int g_off_y = 0;

void font_set_transform(float scale, int off_x, int off_y) {
    g_scale = scale > 0.0f ? scale : 1.0f;
    g_off_x = off_x;
    g_off_y = off_y;
}

static uint64_t glyph_key(int face, uint32_t codepoint, int size) {
    return ((uint64_t)face << 40) | ((uint64_t)codepoint << 8) | (uint64_t)size;
}

static uint32_t blend(uint32_t dst, uint32_t color, unsigned alpha) {
    const unsigned inv = 255 - alpha;
    const unsigned r = (((color >> 0) & 255) * alpha + ((dst >> 0) & 255) * inv) / 255;
    const unsigned g = (((color >> 8) & 255) * alpha + ((dst >> 8) & 255) * inv) / 255;
    const unsigned b = (((color >> 16) & 255) * alpha + ((dst >> 16) & 255) * inv) / 255;
    return 0xff000000U | (b << 16) | (g << 8) | r;
}

static uint32_t next_codepoint(const char *text, size_t length, size_t *at) {
    const unsigned char first = (unsigned char)text[*at];
    int count = 1;
    if (first >= 0xf0) count = 4;
    else if (first >= 0xe0) count = 3;
    else if (first >= 0xc0) count = 2;

    if (*at + (size_t)count > length) {
        *at = length;
        return '?';
    }

    uint32_t cp = first;
    if (count > 1) {
        cp = first & (0x7fU >> count);
        for (int i = 1; i < count; ++i) {
            const unsigned char next = (unsigned char)text[*at + (size_t)i];
            if ((next & 0xc0) != 0x80) {
                ++*at;
                return '?';
            }
            cp = (cp << 6) | (next & 0x3fU);
        }
    }
    *at += (size_t)count;
    return cp;
}

static const FontFace *face_for(const Font *font, uint32_t codepoint) {
    for (int i = 0; i < font->face_count; ++i) {
        if (font->faces[i].ready &&
            stbtt_FindGlyphIndex(&font->faces[i].info, (int)codepoint) != 0)
            return &font->faces[i];
    }
    return font->face_count ? &font->faces[0] : NULL;
}

static FontGlyph *glyph(Font *font, const FontFace *face, uint32_t codepoint, int size) {
    if (!face) return NULL;
    const int face_index = (int)(face - font->faces);
    const uint64_t key = glyph_key(face_index, codepoint, size);
    for (int i = 0; i < font->glyph_count; ++i) {
        if (font->glyphs[i].key == key) return &font->glyphs[i];
    }

    if (font->glyph_count == font->glyph_capacity) {
        const int next = font->glyph_capacity ? font->glyph_capacity * 2 : 256;
        FontGlyph *items = realloc(font->glyphs, (size_t)next * sizeof(*items));
        if (!items) return NULL;
        font->glyphs = items;
        font->glyph_capacity = next;
    }

    FontGlyph *item = &font->glyphs[font->glyph_count];
    memset(item, 0, sizeof(*item));
    item->key = key;

    const float scale = stbtt_ScaleForPixelHeight(&face->info, (float)size);
    int advance = 0, bearing = 0;
    stbtt_GetCodepointHMetrics(&face->info, (int)codepoint, &advance, &bearing);
    item->advance = (int)lroundf((float)advance * scale);

    int width = 0, height = 0, xoff = 0, yoff = 0;
    unsigned char *bitmap = stbtt_GetCodepointBitmap(
        &face->info, scale, scale, (int)codepoint, &width, &height, &xoff, &yoff);
    if (bitmap && width > 0 && height > 0) {
        const size_t bytes = (size_t)width * (size_t)height;
        item->alpha = malloc(bytes);
        if (item->alpha) {
            memcpy(item->alpha, bitmap, bytes);
            item->width = width;
            item->height = height;
            item->xoff = xoff;
            item->yoff = yoff;
        }
    }
    if (bitmap) stbtt_FreeBitmap(bitmap, NULL);

    ++font->glyph_count;
    return item;
}

static void metrics_for(const Font *font, int size, int *baseline, int *height) {
    int ascent = size, descent = 0, gap = 0;
    if (font->face_count)
        stbtt_GetFontVMetrics(&font->faces[0].info, &ascent, &descent, &gap);
    const float scale = font->face_count
        ? stbtt_ScaleForPixelHeight(&font->faces[0].info, (float)size)
        : 1.0f;
    *baseline = (int)lroundf((float)ascent * scale);
    int line = (int)lroundf((float)(ascent - descent + gap) * scale);
    if (line < size) line = size;
    *height = line;
}

bool font_open(Font *font, char *error, size_t error_size) {
    memset(font, 0, sizeof(*font));
    const Result rc = plInitialize(PlServiceType_User);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "pl:u failed to start (0x%08x)", (unsigned)rc);
        return false;
    }
    font->opened = true;

    static const PlSharedFontType types[] = {
        PlSharedFontType_Standard,
        PlSharedFontType_ChineseSimplified,
        PlSharedFontType_ExtChineseSimplified,
        PlSharedFontType_ChineseTraditional,
        PlSharedFontType_KO,
        PlSharedFontType_NintendoExt,
    };
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); ++i) {
        if (font->face_count >= (int)(sizeof(font->faces) / sizeof(font->faces[0]))) break;
        PlFontData data;
        memset(&data, 0, sizeof(data));
        if (R_FAILED(plGetSharedFontByType(&data, types[i])) || !data.address || !data.size)
            continue;

        FontFace face;
        memset(&face, 0, sizeof(face));
        face.data = (const unsigned char *)data.address;
        face.size = data.size;
        const int offset = stbtt_GetFontOffsetForIndex(face.data, 0);
        if (offset < 0) continue;
        if (!stbtt_InitFont(&face.info, face.data, offset)) continue;
        face.ready = true;
        font->faces[font->face_count++] = face;
    }

    if (!font->face_count) {
        snprintf(error, error_size, "no usable pl:u shared font");
        font_close(font);
        return false;
    }
    return true;
}

void font_close(Font *font) {
    for (int i = 0; i < font->glyph_count; ++i)
        free(font->glyphs[i].alpha);
    free(font->glyphs);
    if (font->opened) plExit();
    memset(font, 0, sizeof(*font));
}

int font_line_height(Font *font, int size) {
    const int pixel_size = (int)lroundf((float)size * g_scale);
    int baseline = 0, height = pixel_size;
    metrics_for(font, pixel_size, &baseline, &height);
    return (int)lroundf((float)height / g_scale);
}

bool font_has_glyphs(Font *font, const char *text) {
    const size_t length = strlen(text);
    for (size_t at = 0; at < length;) {
        const uint32_t cp = next_codepoint(text, length, &at);
        if (cp == '\n') continue;
        bool found = false;
        for (int i = 0; i < font->face_count; ++i) {
            if (font->faces[i].ready &&
                stbtt_FindGlyphIndex(&font->faces[i].info, (int)cp) != 0) {
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return true;
}

int font_width(Font *font, const char *text, int size) {
    const int pixel_size = (int)lroundf((float)size * g_scale);
    const size_t length = strlen(text);
    int widest = 0, line = 0;
    for (size_t at = 0; at < length;) {
        const uint32_t cp = next_codepoint(text, length, &at);
        if (cp == '\n') {
            if (line > widest) widest = line;
            line = 0;
            continue;
        }
        const FontGlyph *g = glyph(font, face_for(font, cp), cp, pixel_size);
        if (g) line += g->advance;
    }
    if (line > widest) widest = line;
    return (int)lroundf((float)widest / g_scale);
}

void font_text_bounds(Font *font, const char *text, int size, int *out_top, int *out_height) {
    const int pixel_size = (int)lroundf((float)size * g_scale);
    int baseline = 0, line = pixel_size;
    metrics_for(font, pixel_size, &baseline, &line);
    int top = baseline, bottom = baseline;
    bool any = false;
    const size_t length = strlen(text);
    for (size_t at = 0; at < length;) {
        const uint32_t cp = next_codepoint(text, length, &at);
        if (cp == '\n') break;
        const FontGlyph *g = glyph(font, face_for(font, cp), cp, pixel_size);
        if (!g || g->height <= 0) continue;
        const int gt = baseline + g->yoff;
        const int gb = gt + g->height;
        if (!any) {
            top = gt;
            bottom = gb;
            any = true;
        } else {
            if (gt < top) top = gt;
            if (gb > bottom) bottom = gb;
        }
    }
    if (!any) {
        top = 0;
        bottom = pixel_size;
    }
    *out_top = (int)lroundf((float)top / g_scale);
    *out_height = (int)lroundf((float)(bottom - top) / g_scale);
}

int font_draw(Font *font, Canvas *canvas, int x, int y, const char *text,
              int size, uint32_t color, int max_width, bool bold) {
    const int pixel_size = (int)lroundf((float)size * g_scale);
    const int pixel_max = max_width > 0 ? (int)lroundf((float)max_width * g_scale) : 0;
    int baseline = 0, height = pixel_size;
    metrics_for(font, pixel_size, &baseline, &height);

    const size_t length = strlen(text);
    int draw_x = g_off_x + (int)lroundf((float)x * g_scale);
    int draw_y = g_off_y + (int)lroundf((float)y * g_scale);
    const int start = draw_x;
    for (size_t at = 0; at < length;) {
        const uint32_t cp = next_codepoint(text, length, &at);
        if (cp == '\n') {
            draw_x = start;
            draw_y += height;
            continue;
        }

        const FontGlyph *g = glyph(font, face_for(font, cp), cp, pixel_size);
        if (!g) continue;
        if (pixel_max > 0 && draw_x + g->advance > start + pixel_max) {
            draw_x = start;
            draw_y += height;
        }

        for (int pass = 0; pass < (bold ? 2 : 1); ++pass) {
            for (int row = 0; row < g->height; ++row) {
                const int py = draw_y + baseline + g->yoff + row;
                if (py < 0 || py >= canvas->height) continue;
                for (int col = 0; col < g->width; ++col) {
                    const int px = draw_x + g->xoff + col + pass;
                    if (px < 0 || px >= canvas->width) continue;
                    const unsigned alpha = g->alpha[(size_t)row * g->width + col];
                    if (!alpha) continue;
                    uint32_t *dst = &canvas->pixels[py * canvas->stride + px];
                    *dst = blend(*dst, color, alpha);
                }
            }
        }
        draw_x += g->advance;
    }
    return (int)lroundf((float)(draw_y + height - g_off_y) / g_scale);
}
