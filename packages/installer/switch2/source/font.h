#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stb_truetype.h>

typedef struct Canvas Canvas;

typedef struct {
    const unsigned char *data;
    size_t size;
    stbtt_fontinfo info;
    bool ready;
} FontFace;

typedef struct {
    uint64_t key;
    int width;
    int height;
    int xoff;
    int yoff;
    int advance;
    unsigned char *alpha;
} FontGlyph;

typedef struct {
    FontFace faces[6];
    int face_count;
    FontGlyph *glyphs;
    int glyph_count;
    int glyph_capacity;
    bool opened;
} Font;

bool font_open(Font *font, char *error, size_t error_size);
void font_set_transform(float scale, int off_x, int off_y);
void font_close(Font *font);
int font_width(Font *font, const char *text, int size);
void font_text_bounds(Font *font, const char *text, int size, int *top, int *height);
bool font_has_glyphs(Font *font, const char *text);
int font_line_height(Font *font, int size);
int font_draw(Font *font, Canvas *canvas, int x, int y, const char *text,
              int size, uint32_t color, int max_width, bool bold);
