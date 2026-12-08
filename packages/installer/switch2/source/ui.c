#include "ui.h"
#include "logo_rgba.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef APP_VERSION
#define APP_VERSION "dev"
#endif

#define COL_BG_TOP rgba(7, 11, 21, 255)
#define COL_BG_BOTTOM rgba(12, 21, 38, 255)
#define COL_PANEL rgba(16, 27, 47, 255)
#define COL_PANEL2 rgba(22, 36, 58, 255)
#define COL_BORDER rgba(40, 62, 96, 255)
#define COL_TRACK rgba(28, 43, 66, 255)
#define COL_TEXT rgba(234, 242, 255, 255)
#define COL_SOFT rgba(205, 219, 238, 255)
#define COL_MUTED rgba(139, 157, 184, 255)
#define COL_DIM rgba(96, 114, 140, 255)
#define COL_CYAN rgba(76, 193, 255, 255)
#define COL_PURPLE rgba(150, 124, 255, 255)
#define COL_GREEN rgba(74, 214, 158, 255)
#define COL_RED rgba(255, 110, 125, 255)
#define COL_YELLOW rgba(255, 198, 92, 255)

#define CARD_X 280
#define CARD_Y 300
#define CARD_W 720
#define CARD_H 300

static float g_scale = 1.0f;
static int g_off_x = 0;
static int g_off_y = 0;

static int sx(int value) { return g_off_x + (int)lroundf((float)value * g_scale); }
static int sy(int value) { return g_off_y + (int)lroundf((float)value * g_scale); }

static uint32_t lerp_color(uint32_t a, uint32_t b, int t) {
    const int inv = 255 - t;
    const int r = ((int)(a & 255) * inv + (int)(b & 255) * t) / 255;
    const int g = ((int)((a >> 8) & 255) * inv + (int)((b >> 8) & 255) * t) / 255;
    const int bl = ((int)((a >> 16) & 255) * inv + (int)((b >> 16) & 255) * t) / 255;
    return rgba(r, g, bl, 255);
}

static void fill_gradient(Canvas *canvas, uint32_t top, uint32_t bottom) {
    for (int y = 0; y < canvas->height; ++y) {
        const int t = canvas->height > 1 ? y * 255 / (canvas->height - 1) : 0;
        const uint32_t color = lerp_color(top, bottom, t);
        for (int x = 0; x < canvas->width; ++x)
            canvas->pixels[y * canvas->stride + x] = color;
    }
}

static uint32_t blend_color(uint32_t dst, uint32_t color, unsigned alpha) {
    const unsigned inv = 255 - alpha;
    const unsigned r = (((color >> 0) & 255) * alpha + ((dst >> 0) & 255) * inv) / 255;
    const unsigned g = (((color >> 8) & 255) * alpha + ((dst >> 8) & 255) * inv) / 255;
    const unsigned b = (((color >> 16) & 255) * alpha + ((dst >> 16) & 255) * inv) / 255;
    return 0xff000000U | (b << 16) | (g << 8) | r;
}

static void blend_px(Canvas *canvas, int x, int y, uint32_t color, unsigned alpha) {
    if (x < 0 || x >= canvas->width || y < 0 || y >= canvas->height || !alpha) return;
    uint32_t *dst = &canvas->pixels[y * canvas->stride + x];
    *dst = blend_color(*dst, color, alpha);
}

static void rect_px(Canvas *canvas, int x, int y, int w, int h, uint32_t color) {
    const int left = x < 0 ? 0 : x;
    const int right = x + w > canvas->width ? canvas->width : x + w;
    const int top = y < 0 ? 0 : y;
    const int bottom = y + h > canvas->height ? canvas->height : y + h;
    if (right <= left) return;
    for (int row = top; row < bottom; ++row) {
        uint32_t *line = &canvas->pixels[row * canvas->stride];
        for (int col = left; col < right; ++col)
            line[col] = color;
    }
}

static void round_rect_px(Canvas *canvas, int x, int y, int w, int h,
                          int radius, uint32_t color) {
    if (w <= 0 || h <= 0) return;
    if (radius > w / 2) radius = w / 2;
    if (radius > h / 2) radius = h / 2;
    if (radius <= 0) {
        rect_px(canvas, x, y, w, h, color);
        return;
    }

    const int left = x < 0 ? 0 : x;
    const int right = x + w > canvas->width ? canvas->width : x + w;
    const int top = y < 0 ? 0 : y;
    const int bottom = y + h > canvas->height ? canvas->height : y + h;
    const float hw = (float)w * 0.5f;
    const float hh = (float)h * 0.5f;
    const float r = (float)radius;
    const float cx = (float)x + hw;
    const float cy = (float)y + hh;
    const bool has_middle = h > radius * 2;
    if (has_middle)
        rect_px(canvas, x, y + radius, w, h - radius * 2, color);

    for (int py = top; py < bottom; ++py) {
        if (has_middle && py >= y + radius && py < y + h - radius) continue;
        const float qy = fabsf(((float)py + 0.5f) - cy) - (hh - r);
        for (int px = left; px < right; ++px) {
            const float qx = fabsf(((float)px + 0.5f) - cx) - (hw - r);
            float sd;
            if (qx <= 0.0f && qy <= 0.0f) {
                sd = (qx > qy ? qx : qy) - r;
            } else {
                const float ax = qx > 0.0f ? qx : 0.0f;
                const float ay = qy > 0.0f ? qy : 0.0f;
                const float outside = sqrtf(ax * ax + ay * ay);
                const float inside = fminf(qx > qy ? qx : qy, 0.0f);
                sd = outside + inside - r;
            }
            const float coverage = 0.5f - sd;
            if (coverage <= 0.0f) continue;
            if (coverage >= 1.0f)
                canvas->pixels[py * canvas->stride + px] = color;
            else
                blend_px(canvas, px, py, color, (unsigned)(coverage * 255.0f));
        }
    }
}

static void rect(Canvas *canvas, int x, int y, int w, int h, uint32_t color) {
    const int px = sx(x);
    const int py = sy(y);
    rect_px(canvas, px, py, sx(x + w) - px, sy(y + h) - py, color);
}

static void round_rect(Canvas *canvas, int x, int y, int w, int h,
                       int radius, uint32_t color) {
    const int px = sx(x);
    const int py = sy(y);
    const int pr = (int)lroundf((float)radius * g_scale);
    round_rect_px(canvas, px, py, sx(x + w) - px, sy(y + h) - py, pr, color);
}

static void card(Canvas *canvas, int x, int y, int w, int h,
                 int radius, uint32_t fill, uint32_t border) {
    round_rect(canvas, x, y, w, h, radius, border);
    round_rect(canvas, x + 1, y + 1, w - 2, h - 2, radius - 1, fill);
}

static void pill(Canvas *canvas, int x, int y, int w, int h, uint32_t color) {
    round_rect(canvas, x, y, w, h, h / 2, color);
}

static void dot(Canvas *canvas, int x, int y, int size, uint32_t color) {
    round_rect(canvas, x, y, size, size, size / 2, color);
}

static void composite_premul_px(Canvas *canvas, int x, int y,
                                unsigned r, unsigned g, unsigned b, unsigned alpha) {
    if (x < 0 || x >= canvas->width || y < 0 || y >= canvas->height || !alpha) return;
    uint32_t *dst = &canvas->pixels[y * canvas->stride + x];
    const unsigned inv = 255 - alpha;
    unsigned dr = (((*dst >> 0) & 255) * inv + 127) / 255;
    unsigned dg = (((*dst >> 8) & 255) * inv + 127) / 255;
    unsigned db = (((*dst >> 16) & 255) * inv + 127) / 255;
    dr += r;
    dg += g;
    db += b;
    if (dr > 255) dr = 255;
    if (dg > 255) dg = 255;
    if (db > 255) db = 255;
    *dst = rgba((int)dr, (int)dg, (int)db, 255);
}

static void draw_image(Canvas *canvas, const Image *image, int x, int y, int w, int h) {
    if (!image || !image->pixels || image->width <= 0 || image->height <= 0 || w <= 0 || h <= 0)
        return;

    const int px = sx(x), py = sy(y);
    const int pw = sx(x + w) - px;
    const int ph = sy(y + h) - py;
    if (pw <= 0 || ph <= 0) return;

    for (int dy = 0; dy < ph; ++dy) {
        const float v = ((float)dy + 0.5f) * (float)image->height / (float)ph - 0.5f;
        int y0 = (int)floorf(v);
        float fy = v - (float)y0;
        if (y0 < 0) { y0 = 0; fy = 0.0f; }
        int y1 = y0 + 1;
        if (y1 >= image->height) { y1 = image->height - 1; fy = 0.0f; }

        for (int dx = 0; dx < pw; ++dx) {
            const float u = ((float)dx + 0.5f) * (float)image->width / (float)pw - 0.5f;
            int x0 = (int)floorf(u);
            float fx = u - (float)x0;
            if (x0 < 0) { x0 = 0; fx = 0.0f; }
            int x1 = x0 + 1;
            if (x1 >= image->width) { x1 = image->width - 1; fx = 0.0f; }

            const uint32_t p00 = image->pixels[y0 * image->width + x0];
            const uint32_t p10 = image->pixels[y0 * image->width + x1];
            const uint32_t p01 = image->pixels[y1 * image->width + x0];
            const uint32_t p11 = image->pixels[y1 * image->width + x1];
            const float w00 = (1.0f - fx) * (1.0f - fy);
            const float w10 = fx * (1.0f - fy);
            const float w01 = (1.0f - fx) * fy;
            const float w11 = fx * fy;

            const float alpha = ((p00 >> 24) & 255) * w00 + ((p10 >> 24) & 255) * w10 +
                                ((p01 >> 24) & 255) * w01 + ((p11 >> 24) & 255) * w11;
            if (alpha <= 0.5f) continue;
            const float r = ((p00 >> 0) & 255) * w00 + ((p10 >> 0) & 255) * w10 +
                            ((p01 >> 0) & 255) * w01 + ((p11 >> 0) & 255) * w11;
            const float g = ((p00 >> 8) & 255) * w00 + ((p10 >> 8) & 255) * w10 +
                            ((p01 >> 8) & 255) * w01 + ((p11 >> 8) & 255) * w11;
            const float b = ((p00 >> 16) & 255) * w00 + ((p10 >> 16) & 255) * w10 +
                            ((p01 >> 16) & 255) * w01 + ((p11 >> 16) & 255) * w11;
            composite_premul_px(canvas, px + dx, py + dy,
                                (unsigned)(r + 0.5f), (unsigned)(g + 0.5f),
                                (unsigned)(b + 0.5f), (unsigned)(alpha + 0.5f));
        }
    }
}

static void text_center(Canvas *canvas, Font *font, int center_x, int y,
                        const char *text, int size, uint32_t color, bool bold) {
    font_draw(font, canvas, center_x - font_width(font, text, size) / 2,
              y, text, size, color, 0, bold);
}

static uint32_t accent_for(UiScreen screen) {
    switch (screen) {
    case UI_DONE: return COL_GREEN;
    case UI_ERROR:
    case UI_NO_TITLE:
    case UI_CONFIRM_DELETE: return COL_RED;
    case UI_CONFIRM_RESTORE: return COL_YELLOW;
    case UI_SELECT_USER:
    case UI_CHECKING:
    case UI_READY:
    case UI_BUSY:
    case UI_BACKUPS:
    case UI_CONFIRM_BACKUP:
    default: return COL_CYAN;
    }
}

static void draw_top(Ui *ui, Canvas *canvas, const UiState *state) {
    (void)state;
    rect(canvas, 0, 0, 640, 3, COL_CYAN);
    rect(canvas, 640, 0, 640, 3, COL_PURPLE);

    dot(canvas, 40, 20, 7, COL_GREEN);
    font_draw(&ui->font, canvas, 54, 17, "CIV-AUTOLOADER-S2", 11, COL_MUTED, 0, false);

    const int pill_w = 132, pill_h = 28;
    const int pill_x = 1280 - 40 - pill_w;
    pill(canvas, pill_x, 14, pill_w, pill_h, rgba(24, 40, 64, 255));
    const int text_w = font_width(&ui->font, APP_VERSION, 12);
    font_draw(&ui->font, canvas, pill_x + (pill_w - text_w) / 2,
              14 + (pill_h - 12) / 2 - 2, APP_VERSION, 12, COL_CYAN, 0, false);
}

static const char *status_label(UiScreen screen) {
    switch (screen) {
    case UI_SELECT_USER: return "USER";
    case UI_CHECKING: return "SAVE DATA";
    case UI_READY: return "CURRENT SAVE";
    case UI_BUSY: return "WRITING";
    case UI_DONE: return "RESULT";
    case UI_ERROR: return "ERROR";
    case UI_NO_TITLE: return "TITLE OVERRIDE";
    case UI_BACKUPS: return "BACKUPS";
    case UI_CONFIRM_BACKUP: return "BACKUP";
    case UI_CONFIRM_RESTORE: return "RESTORE";
    case UI_CONFIRM_DELETE: return "DELETE";
    default: return "SAVE DATA";
    }
}

static void draw_user_select(Ui *ui, Canvas *canvas, const UiState *state) {
    const int x = CARD_X, y = CARD_Y, w = CARD_W, h = CARD_H;
    card(canvas, x, y, w, h, 20, COL_PANEL, COL_BORDER);

    dot(canvas, x + 26, y + 24, 9, COL_CYAN);
    font_draw(&ui->font, canvas, x + 46, y + 20, "SELECT USER", 11, COL_MUTED, 0, false);
    char count[32];
    snprintf(count, sizeof(count), "%d / %d", state->user_selected + 1,
             state->user_count);
    font_draw(&ui->font, canvas, x + w - 26 - font_width(&ui->font, count, 12),
              y + 20, count, 12, COL_CYAN, 0, false);

    font_draw(&ui->font, canvas, x + 28, y + 54, "Choose a user", 26, COL_TEXT, w - 56, true);
    font_draw(&ui->font, canvas, x + 28, y + 94,
              "Each user has a separate save · sticks or D-pad to choose.",
              13, COL_MUTED, w - 56, false);

    const int visible = 4;
    int first = state->user_selected - 1;
    if (first < 0) first = 0;
    if (first > state->user_count - visible) first = state->user_count - visible;
    if (first < 0) first = 0;

    for (int row = 0; row < visible; ++row) {
        const int index = first + row;
        if (index >= state->user_count)
            break;
        const int ry = y + 130 + row * 30;
        const bool selected = index == state->user_selected;
        if (selected)
            pill(canvas, x + 24, ry - 4, w - 48, 26, rgba(30, 52, 80, 255));
        dot(canvas, x + 36, ry + 6, 8, selected ? COL_CYAN : COL_DIM);
        font_draw(&ui->font, canvas, x + 54, ry,
                  state->users[index].name, 16,
                  selected ? COL_TEXT : COL_SOFT, w - 100, selected);
    }

}

static void draw_backups(Ui *ui, Canvas *canvas, const UiState *state) {
    const int x = CARD_X, y = CARD_Y, w = CARD_W, h = CARD_H;
    card(canvas, x, y, w, h, 20, COL_PANEL, COL_BORDER);

    dot(canvas, x + 26, y + 24, 9, COL_CYAN);
    font_draw(&ui->font, canvas, x + 46, y + 20, "BACKUPS", 11, COL_MUTED, 0, false);

    char count[32];
    snprintf(count, sizeof(count), "%d / %d", state->backup_selected + 1,
             state->backup_count + 1);
    font_draw(&ui->font, canvas, x + w - 26 - font_width(&ui->font, count, 12),
              y + 20, count, 12, COL_CYAN, 0, false);

    font_draw(&ui->font, canvas, x + 28, y + 54, "Backups", 26, COL_TEXT, w - 56, true);
    font_draw(&ui->font, canvas, x + 28, y + 94,
              "Restore or delete a snapshot · sticks or D-pad to choose.",
              13, COL_MUTED, w - 56, false);

    const int visible = 4;
    int first = state->backup_selected - 1;
    if (first < 0) first = 0;
    if (first > state->backup_count + 1 - visible) first = state->backup_count + 1 - visible;
    if (first < 0) first = 0;

    for (int row = 0; row < visible; ++row) {
        const int index = first + row;
        const int total = state->backup_count + 1;
        if (index >= total)
            break;
        const int ry = y + 130 + row * 30;
        const bool selected = index == state->backup_selected;
        if (selected)
            pill(canvas, x + 24, ry - 4, w - 48, 26, rgba(30, 52, 80, 255));
        dot(canvas, x + 36, ry + 6, 8, selected ? COL_CYAN : (index == 0 ? COL_GREEN : COL_DIM));

        if (index == 0) {
            font_draw(&ui->font, canvas, x + 54, ry,
                      "Create backup now", 16, selected ? COL_TEXT : COL_SOFT,
                      w - 100, selected);
        } else {
            const UiBackup *backup = &state->backups[index - 1];
            font_draw(&ui->font, canvas, x + 54, ry, backup->when, 16,
                      selected ? COL_TEXT : COL_SOFT, w - 260, selected);
            char meta[192];
            if (backup->version_known) {
                if (backup->mode[0])
                    snprintf(meta, sizeof(meta), "%s · %s · %s", backup->version,
                             backup->mode, backup->size);
                else
                    snprintf(meta, sizeof(meta), "%s · %s", backup->version,
                             backup->size);
            } else {
                snprintf(meta, sizeof(meta), "%s · %s", backup->mode, backup->size);
            }
            font_draw(&ui->font, canvas,
                      x + w - 28 - font_width(&ui->font, meta, 11),
                      ry + 3, meta, 11, COL_MUTED, 0, false);
        }
    }

    if (state->backup_count == 0) {
        font_draw(&ui->font, canvas, x + 54, y + 162,
                  "No backups yet.", 13, COL_DIM, w - 100, false);
    }
}

static void draw_status(Ui *ui, Canvas *canvas, const UiState *state) {
    if (state->screen == UI_SELECT_USER) {
        draw_user_select(ui, canvas, state);
        return;
    }
    if (state->screen == UI_BACKUPS) {
        draw_backups(ui, canvas, state);
        return;
    }

    const int x = CARD_X, y = CARD_Y, w = CARD_W, h = CARD_H;
    const uint32_t accent = accent_for(state->screen);
    card(canvas, x, y, w, h, 22, COL_PANEL, COL_BORDER);

    char label[96];
    snprintf(label, sizeof(label), "%s%s%.20s", status_label(state->screen),
             state->user_name[0] ? " · " : "", state->user_name);

    dot(canvas, x + 28, y + 26, 9, accent);
    font_draw(&ui->font, canvas, x + 48, y + 22, label,
              11, COL_MUTED, 0, false);

    if (state->screen == UI_BUSY || state->screen == UI_DONE) {
        char pct[16];
        snprintf(pct, sizeof(pct), "%u%%", (unsigned)(state->progress / 10));
        font_draw(&ui->font, canvas, x + w - 28 - font_width(&ui->font, pct, 12),
                  y + 22, pct, 12, accent, 0, false);
    } else if (state->screen == UI_READY) {
        const char *badge = "EMPTY";
        uint32_t badge_color = COL_DIM;
        if (state->save_exists && state->save_is_manual) {
            badge = "MANUAL";
            badge_color = COL_YELLOW;
        } else if (state->save_exists && state->save_is_autoloader) {
            badge = "AUTOLOADER";
            badge_color = COL_GREEN;
        } else if (state->save_exists) {
            badge = "REGULAR";
            badge_color = COL_CYAN;
        }
        font_draw(&ui->font, canvas, x + w - 28 - font_width(&ui->font, badge, 11),
                  y + 22, badge, 11, badge_color, 0, false);
    }

    font_draw(&ui->font, canvas, x + 28, y + 56, state->title, 28, COL_TEXT, w - 56, true);
    font_draw(&ui->font, canvas, x + 28, y + 102, state->detail, 14, COL_SOFT, w - 56, false);

    rect(canvas, x + 28, y + 154, w - 56, 1, COL_BORDER);

    if (state->note[0]) {
        const uint32_t note_color = state->screen == UI_READY && state->save_exists &&
            !state->save_is_autoloader ? COL_YELLOW : COL_MUTED;
        font_draw(&ui->font, canvas, x + 28, y + 172, state->note, 13, note_color,
                  w - 56, false);
    }

    if (state->screen == UI_BUSY || state->screen == UI_DONE) {
        const int bar_x = x + 28, bar_y = y + h - 30, bar_w = w - 56, bar_h = 8;
        pill(canvas, bar_x, bar_y, bar_w, bar_h, COL_TRACK);
        int fill = (int)((uint64_t)bar_w * state->progress / 1000);
        if (fill > 0)
            pill(canvas, bar_x, bar_y, fill < bar_h ? bar_h : fill, bar_h, accent);
    }
}

static int hint(Canvas *canvas, Font *font, int right, int y,
                const char *key, const char *label, uint32_t color) {
    const int key_w = 24, key_h = 24, gap = 8;
    const int label_w = font_width(font, label, 12);
    const int total = key_w + gap + label_w;
    const int x = right - total;

    pill(canvas, x, y, key_w, key_h, rgba(26, 42, 66, 255));
    const int kw = font_width(font, key, 12);
    font_draw(font, canvas, x + (key_w - kw) / 2, y + 4, key, 12, color, 0, true);
    font_draw(font, canvas, x + key_w + gap, y + 5, label, 12, COL_MUTED, 0, false);
    return x - 16;
}

static void draw_footer(Ui *ui, Canvas *canvas, const UiState *state) {
    char left[192];
    if (state->storage[0])
        snprintf(left, sizeof(left), "%s", state->storage);
    else
        snprintf(left, sizeof(left), "Civ-Autoloader-S2  %s", APP_VERSION);
    font_draw(&ui->font, canvas, 40, 682, left, 12, COL_DIM, 0, false);

    int right = 1280 - 40;

    if (state->screen == UI_SELECT_USER) {
        right = hint(canvas, &ui->font, right, 676, "+", "Exit", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "B", "Cancel", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "A", "Select", COL_CYAN);
    } else if (state->screen == UI_BACKUPS) {
        right = hint(canvas, &ui->font, right, 676, "+", "Exit", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "X", "Delete", COL_RED);
        right = hint(canvas, &ui->font, right, 676, "A", "Select", COL_CYAN);
        right = hint(canvas, &ui->font, right, 676, "B", "Back", COL_MUTED);
    } else if (state->screen == UI_CONFIRM_BACKUP) {
        right = hint(canvas, &ui->font, right, 676, "+", "Exit", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "B", "Cancel", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "X", "No backup", COL_YELLOW);
        right = hint(canvas, &ui->font, right, 676, "A", "Back up & write", COL_GREEN);
    } else if (state->screen == UI_CONFIRM_RESTORE) {
        right = hint(canvas, &ui->font, right, 676, "+", "Exit", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "B", "Cancel", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "A", "Restore", COL_GREEN);
    } else if (state->screen == UI_CONFIRM_DELETE) {
        right = hint(canvas, &ui->font, right, 676, "+", "Exit", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "B", "Cancel", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "A", "Delete", COL_RED);
    } else if (state->screen == UI_ERROR) {
        right = hint(canvas, &ui->font, right, 676, "+", "Exit", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "A", "Retry", COL_CYAN);
    } else if (state->screen == UI_READY) {
        right = hint(canvas, &ui->font, right, 676, "+", "Exit", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "B", "User", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "Y", "Backups", COL_PURPLE);
        right = hint(canvas, &ui->font, right, 676, "X", "Manual (dev)", COL_YELLOW);
        right = hint(canvas, &ui->font, right, 676, "A", "Overwrite", COL_CYAN);
    } else if (state->screen == UI_DONE) {
        right = hint(canvas, &ui->font, right, 676, "+", "Exit", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "B", "User", COL_MUTED);
        right = hint(canvas, &ui->font, right, 676, "Y", "Backups", COL_PURPLE);
        right = hint(canvas, &ui->font, right, 676, "A", "Continue", COL_CYAN);
    } else {
        right = hint(canvas, &ui->font, right, 676, "+", "Exit", COL_MUTED);
    }
}

bool ui_open(Ui *ui, char *error, size_t error_size) {
    if (!font_open(&ui->font, error, error_size))
        return false;
    ui->logo.width = kLogoWidth;
    ui->logo.height = kLogoHeight;
    ui->logo.pixels = kLogoRgba;
    return true;
}

void ui_close(Ui *ui) {
    ui->logo.pixels = NULL;
    font_close(&ui->font);
}

void ui_render(Ui *ui, Canvas *canvas, const UiState *state) {
    const float scale_x = (float)canvas->width / 1280.0f;
    const float scale_y = (float)canvas->height / 720.0f;
    g_scale = scale_x < scale_y ? scale_x : scale_y;
    if (g_scale <= 0.0f) g_scale = 1.0f;
    g_off_x = (canvas->width - (int)lroundf(1280.0f * g_scale)) / 2;
    g_off_y = (canvas->height - (int)lroundf(720.0f * g_scale)) / 2;
    font_set_transform(g_scale, g_off_x, g_off_y);

    fill_gradient(canvas, COL_BG_TOP, COL_BG_BOTTOM);

    draw_top(ui, canvas, state);

    card(canvas, 550, 20, 180, 180, 24, COL_PANEL2, COL_BORDER);
    draw_image(canvas, &ui->logo, 566, 36, 148, 148);

    text_center(canvas, &ui->font, 640, 210, "Civ-Autoloader", 36, COL_TEXT, true);
    text_center(canvas, &ui->font, 640, 260, "Nintendo Switch 2 save installer",
                14, COL_MUTED, false);

    draw_status(ui, canvas, state);
    draw_footer(ui, canvas, state);
}
