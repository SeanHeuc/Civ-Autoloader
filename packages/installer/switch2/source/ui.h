#pragma once

#include "font.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Canvas {
    uint32_t *pixels;
    int width;
    int height;
    int stride;
} Canvas;

static inline uint32_t rgba(int r, int g, int b, int a) {
    return ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
}

typedef struct {
    int width;
    int height;
    const uint32_t *pixels;
} Image;

#define UI_MAX_USERS 8
#define UI_MAX_BACKUPS 16

typedef struct {
    char name[64];
} UiUser;

typedef struct {
    char when[32];
    char size[16];
    char version[64];
    char mode[16];
    bool version_known;
} UiBackup;

typedef enum {
    UI_SELECT_USER,
    UI_CHECKING,
    UI_READY,
    UI_BUSY,
    UI_DONE,
    UI_ERROR,
    UI_NO_TITLE,
    UI_BACKUPS,
    UI_CONFIRM_BACKUP,
    UI_CONFIRM_RESTORE,
    UI_CONFIRM_DELETE,
} UiScreen;

typedef struct {
    UiScreen screen;
    char title[96];
    char detail[384];
    char note[512];
    /// 0..1000. The bar is drawn from it; the percentage is progress / 10.
    uint32_t progress;
    bool save_exists;
    bool save_is_autoloader;
    bool save_is_manual;
    bool has_original_backup;
    char user_name[64];
    UiUser users[UI_MAX_USERS];
    int user_count;
    int user_selected;
    UiBackup backups[UI_MAX_BACKUPS];
    int backup_count;
    int backup_selected;
    char storage[128];
} UiState;

typedef struct {
    Font font;
    Image logo;
} Ui;

bool ui_open(Ui *ui, char *error, size_t error_size);
void ui_close(Ui *ui);
void ui_render(Ui *ui, Canvas *canvas, const UiState *state);
