// civ-autoloader NX2 installer.
//
// Writes the Civ VII autoloader save (built by tools/make_save.mjs and embedded
// as data/autoloader-save.bin) into the game's save data. Launch it from
// hbmenu as a title override of Civ VII: the process then holds Civ VII's
// program ID, which is what fs checks before it hands over the save FS.
//
// The UI is deliberately the same shape as ns2-lang-tool: a 1280x720 logical
// canvas, pl:u shared fonts, and a linear RGBA framebuffer. The gear logo and
// the civ-autoloader wordmark sit above the status card.
#include <switch.h>
#include <stdio.h>
#include <string.h>

#include "autoloader-save_bin.h"
#include "ui.h"

// Civilization VII (Nintendo Switch) base title. Updates share its save data.
#define CIV7_TITLE_ID 0x0100C3601518C000ULL
#define SAVE_DIR "/saves/Single"
#define SAVE_PATH "/saves/Single/XSTRIG.Civ7Save"
#define TMP_PATH "/saves/Single/XSTRIG.Civ7Save.tmp"
#define BAK_PATH "/saves/Single/XSTRIG.Civ7Save.bak"
#define CHUNK 0x10000

typedef struct {
    Framebuffer fb;
    u32 width;
    u32 height;
} Display;

typedef void (*progress_fn)(void *ctx, u32 written, u32 total);

static void set_state(UiState *state, UiScreen screen, const char *title,
                      const char *detail, u32 progress) {
    state->screen = screen;
    state->progress = progress;
    snprintf(state->title, sizeof(state->title), "%s", title);
    snprintf(state->detail, sizeof(state->detail), "%s", detail);
}

static bool display_size(u32 *width, u32 *height) {
    s32 display_w = 0, display_h = 0;
    if (R_SUCCEEDED(appletGetDefaultDisplayResolution(&display_w, &display_h)) &&
        display_w > 0 && display_h > 0) {
        *width = (u32)display_w;
        *height = (u32)display_h;
    } else {
        u32 window_w = 0, window_h = 0;
        if (R_SUCCEEDED(nwindowGetDimensions(nwindowGetDefault(), &window_w, &window_h)) &&
            window_w && window_h) {
            *width = window_w;
            *height = window_h;
        } else {
            *width = 1920;
            *height = 1080;
        }
    }

    // Render at the display's native size up to 1440p. A 4K output falls
    // back to 1080p so the compositor scales by an integer 2x.
    if (*width > 2560 || *height > 1440) {
        *width = 1920;
        *height = 1080;
    }
    return true;
}

static bool try_display(Display *display, u32 width, u32 height) {
    NWindow *window = nwindowGetDefault();
    if (R_FAILED(nwindowSetDimensions(window, width, height)))
        return false;

    memset(&display->fb, 0, sizeof(display->fb));
    if (R_FAILED(framebufferCreate(&display->fb, window, width, height,
                                   PIXEL_FORMAT_RGBA_8888, 2)))
        return false;
    if (R_FAILED(framebufferMakeLinear(&display->fb))) {
        framebufferClose(&display->fb);
        return false;
    }

    display->width = width;
    display->height = height;
    return true;
}

static bool start_display(Display *display) {
    u32 width = 1920, height = 1080;
    display_size(&width, &height);

    // Two images are required: with one image the display keeps the only
    // presented image, so the next framebufferBegin waits for a release that
    // never comes.
    if (try_display(display, width, height))
        return true;
    if (width != 1920 || height != 1080) {
        if (try_display(display, 1920, 1080))
            return true;
    }
    if (width != 1280 || height != 720)
        return try_display(display, 1280, 720);
    return false;
}

static void present(Display *display, Ui *ui, const UiState *state) {
    u32 stride = 0;
    u32 *pixels = (u32 *)framebufferBegin(&display->fb, &stride);
    if (!pixels)
        return;

    Canvas canvas = {
        .pixels = pixels,
        .width = (int)display->width,
        .height = (int)display->height,
        .stride = (int)(stride / sizeof(u32)),
    };
    ui_render(ui, &canvas, state);
    framebufferEnd(&display->fb);
}

// Opens the save FS and replaces the autoloader save. The temp file + rename
// keeps the old save readable until the new one is complete.
static Result write_save(progress_fn progress, void *ctx,
                         char *error, size_t error_size, bool *denied) {
    if (denied)
        *denied = false;

    Result rc = fsInitialize();
    bool fs_ready = R_SUCCEEDED(rc);
    if (!fs_ready) {
        snprintf(error, error_size, "fsInitialize failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    rc = accountInitialize(AccountServiceType_Application);
    bool account_ready = R_SUCCEEDED(rc);
    if (!account_ready) {
        snprintf(error, error_size, "accountInitialize failed: 0x%08x", (unsigned)rc);
        fsExit();
        return rc;
    }

    AccountUid uid = {0};
    rc = accountGetPreselectedUser(&uid);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "No user for the save data: 0x%08x", (unsigned)rc);
        accountExit();
        fsExit();
        return rc;
    }

    FsSaveDataAttribute attr = {0};
    attr.application_id = CIV7_TITLE_ID;
    attr.uid = uid;
    attr.save_data_type = FsSaveDataType_Account;
    attr.save_data_rank = FsSaveDataRank_Primary;
    attr.save_data_index = 0;

    FsFileSystem saveFs = {0};
    rc = fsOpenSaveDataFileSystem(&saveFs, FsSaveDataSpaceId_User, &attr);
    if (R_FAILED(rc)) {
        if (denied)
            *denied = true;
        snprintf(error, error_size, "open Civ VII save failed: 0x%08x", (unsigned)rc);
        accountExit();
        fsExit();
        return rc;
    }

    const u32 total = (u32)autoloader_save_bin_size;

    // The game creates the directory; a fresh profile may not have it yet.
    fsFsCreateDirectory(&saveFs, SAVE_DIR);
    fsFsDeleteFile(&saveFs, TMP_PATH);

    rc = fsFsCreateFile(&saveFs, TMP_PATH, total, 0);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "create save failed: 0x%08x", (unsigned)rc);
        fsFsClose(&saveFs);
        accountExit();
        fsExit();
        return rc;
    }

    FsFile file = {0};
    rc = fsFsOpenFile(&saveFs, TMP_PATH, FsOpenMode_Write, &file);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open save for writing failed: 0x%08x", (unsigned)rc);
        fsFsClose(&saveFs);
        accountExit();
        fsExit();
        return rc;
    }

    if (progress)
        progress(ctx, 0, total);

    u32 offset = 0;
    while (offset < total) {
        u32 part = total - offset;
        if (part > CHUNK)
            part = CHUNK;

        rc = fsFileWrite(&file, offset, autoloader_save_bin + offset, part,
                         FsWriteOption_None);
        if (R_FAILED(rc)) {
            snprintf(error, error_size, "write at %u failed: 0x%08x",
                     (unsigned)offset, (unsigned)rc);
            break;
        }

        offset += part;
        if (progress)
            progress(ctx, offset, total);
    }

    Result flush_rc = fsFileFlush(&file);
    fsFileClose(&file);
    if (R_SUCCEEDED(rc) && R_FAILED(flush_rc))
        rc = flush_rc;

    if (R_SUCCEEDED(rc)) {
        // Keep the old save as .bak until the new one is in place. A crash or
        // a failed rename restores it instead of leaving the game with no
        // loadable save.
        fsFsDeleteFile(&saveFs, BAK_PATH);
        const bool had_old = R_SUCCEEDED(fsFsRenameFile(&saveFs, SAVE_PATH, BAK_PATH));
        rc = fsFsRenameFile(&saveFs, TMP_PATH, SAVE_PATH);
        if (R_FAILED(rc)) {
            if (had_old)
                fsFsRenameFile(&saveFs, BAK_PATH, SAVE_PATH);
            snprintf(error, error_size, "replace save failed: 0x%08x", (unsigned)rc);
        } else {
            fsFsDeleteFile(&saveFs, BAK_PATH);
            rc = fsFsCommit(&saveFs);
            if (R_FAILED(rc))
                snprintf(error, error_size, "commit save failed: 0x%08x", (unsigned)rc);
        }
    } else if (error_size) {
        // The loop already wrote the exact error.
        if (!error[0])
            snprintf(error, error_size, "save write failed: 0x%08x", (unsigned)rc);
    }

    fsFsClose(&saveFs);
    accountExit();
    fsExit();
    return rc;
}

typedef struct {
    Display *display;
    Ui *ui;
    UiState *state;
} UiProgress;

static void ui_progress(void *opaque, u32 written, u32 total) {
    UiProgress *progress = (UiProgress *)opaque;
    UiState *state = progress->state;

    state->screen = UI_WORKING;
    snprintf(state->title, sizeof(state->title), "Writing save");
    snprintf(state->detail, sizeof(state->detail), "%u / %u KiB",
             (unsigned)(written / 1024), (unsigned)(total / 1024));
    state->progress = total ? (u32)(((u64)written * 1000) / total) : 0;
    present(progress->display, progress->ui, state);
}

static void run_install(Display *display, Ui *ui, UiState *state) {
    set_state(state, UI_WORKING, "Preparing save access",
              "Opening Civ VII's save data...", 0);
    present(display, ui, state);

    char error[256] = {0};
    bool denied = false;
    UiProgress progress = {display, ui, state};
    Result rc = write_save(ui_progress, &progress, error, sizeof(error), &denied);

    if (R_SUCCEEDED(rc)) {
        set_state(state, UI_DONE, "Save written",
                  "Launch Civ VII and choose Load Game.", 1000);
    } else if (denied) {
        set_state(state, UI_NO_TITLE, "Civ VII save not accessible",
                  "Launch this NRO as a title override:\n"
                  "hold R on the Civ VII tile in hbmenu,\n"
                  "then choose this file.", 0);
    } else {
        char detail[384];
        snprintf(detail, sizeof(detail), "%s\nPress A to retry, or + to exit.", error);
        set_state(state, UI_ERROR, "Save update failed", detail, 0);
    }

    present(display, ui, state);
}

static int console_fallback(void) {
    consoleInit(NULL);

    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);

    printf("civ-autoloader NX2\n\n");
    printf("The graphical UI could not start; using the console.\n\n");

    char error[256] = {0};
    bool denied = false;
    Result rc = write_save(NULL, NULL, error, sizeof(error), &denied);

    if (R_SUCCEEDED(rc)) {
        printf("Save written. Launch Civ VII and choose Load Game.\n");
    } else if (denied) {
        printf("%s\n\n", error);
        printf("Launch this NRO as a title override of Civ VII:\n");
        printf("hold R on the Civ VII tile in hbmenu, then pick this file.\n");
    } else {
        printf("%s\n", error);
    }

    printf("\nPress + to exit.\n");
    consoleUpdate(NULL);

    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
            break;
        consoleUpdate(NULL);
    }

    consoleExit(NULL);
    return R_SUCCEEDED(rc) ? 0 : 1;
}

int main(void) {
    Ui ui;
    char error[192] = {0};
    if (!ui_open(&ui, error, sizeof(error)))
        return console_fallback();

    Display display;
    if (!start_display(&display)) {
        ui_close(&ui);
        return console_fallback();
    }

    UiState state = {0};
    set_state(&state, UI_WORKING, "Starting", "Preparing the installer...", 0);
    present(&display, &ui, &state);

    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);

    run_install(&display, &ui, &state);

    while (appletMainLoop()) {
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad);

        if (down & HidNpadButton_Plus)
            break;
        if (state.screen == UI_DONE && (down & HidNpadButton_A))
            break;
        if (state.screen == UI_ERROR && (down & HidNpadButton_A)) {
            run_install(&display, &ui, &state);
            continue;
        }

        svcSleepThread(16 * 1000 * 1000);
    }

    ui_close(&ui);
    framebufferClose(&display.fb);
    return 0;
}
