// Civ-Autoloader-S2 installer.
//
// Writes the Civ VII autoloader save (built by tools/make_save.mjs and embedded
// as data/autoloader-save.bin) into the game's save data. Launch it from
// hbmenu as a title override of Civ VII: the process then holds Civ VII's
// program ID, which is what fs checks before it hands over the save FS.
//
// A writes the normal autoloader save. X writes the manual-payload save: the
// development build that mounts the panel and listens on TCP :9026 for a
// payload from the PC. The manual save is deliberately behind its own key.
#include <switch.h>
#include <stdio.h>
#include <string.h>

#include "autoloader-save_bin.h"
#include "manual-save_bin.h"
#include "ui.h"

// Civilization VII (Nintendo Switch) base title. Updates share its save data.
#define CIV7_TITLE_ID 0x0100C3601518C000ULL
#define SAVE_DIR "/saves/Single"
#define SAVE_PATH "/saves/Single/XSTRIG.Civ7Save"
#define TMP_PATH "/saves/Single/XSTRIG.Civ7Save.tmp"
#define BAK_PATH "/saves/Single/XSTRIG.Civ7Save.bak"
#define SD_BACKUP_ROOT "/Civ-Autoloader-S2"
#define CHUNK 0x10000
#define FS_RESULT_NOT_FOUND 0x202
#define MANUAL_SAVE_LIMIT 1400000
#define MAX_USERS 8

typedef struct {
    Framebuffer fb;
    u32 width;
    u32 height;
} Display;

typedef struct {
    FsFileSystem fs;
    bool fs_ready;
    bool save_ready;
} SaveContext;

typedef struct {
    AccountUid uid;
    char name[64];
} UserAccount;

typedef struct {
    UserAccount entries[MAX_USERS];
    int count;
} UserAccounts;

typedef struct {
    bool exists;
    bool autoloader;
    bool manual;
    bool has_original_backup;
    char backup_path[192];
    u64 size;
    u64 free_space;
    u64 total_space;
    bool free_valid;
    bool total_valid;
} SaveInfo;

typedef enum {
    MODE_AUTOLOADER,
    MODE_MANUAL,
} WriteMode;

typedef void (*progress_fn)(void *ctx, u32 written, u32 total);

static void set_state(UiState *state, UiScreen screen, const char *title,
                      const char *detail, const char *note, u32 progress) {
    state->screen = screen;
    state->progress = progress;
    snprintf(state->title, sizeof(state->title), "%s", title ? title : "");
    snprintf(state->detail, sizeof(state->detail), "%s", detail ? detail : "");
    snprintf(state->note, sizeof(state->note), "%s", note ? note : "");
}

static void format_size(u64 size, char *out, size_t out_size) {
    if (size >= 1024 * 1024) {
        const u64 whole = size / (1024 * 1024);
        const u64 tenth = (size % (1024 * 1024)) * 10 / (1024 * 1024);
        snprintf(out, out_size, "%llu.%llu MiB",
                 (unsigned long long)whole, (unsigned long long)tenth);
    } else if (size >= 1024) {
        snprintf(out, out_size, "%llu KiB", (unsigned long long)(size / 1024));
    } else {
        snprintf(out, out_size, "%llu B", (unsigned long long)size);
    }
}

static void utc_backup_stamp(u64 timestamp, char *out, size_t out_size) {
    s64 z = (s64)(timestamp / 86400) + 719468;
    const s64 era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const s64 year = (s64)yoe + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned day = doy - (153 * mp + 2) / 5 + 1;
    const unsigned month = mp + (mp < 10 ? 3 : -9);
    const s64 y = year + (month <= 2);
    const unsigned seconds = (unsigned)(timestamp % 86400);
    snprintf(out, out_size, "%04d%02u%02u_%02u%02u_%02u",
             (int)y, month, day, seconds / 3600, (seconds / 60) % 60, seconds % 60);
}

static void backup_stamp(char *out, size_t out_size) {
    u64 timestamp = 0;
    if (R_SUCCEEDED(timeGetCurrentTime(TimeType_UserSystemClock, &timestamp)) && timestamp) {
        TimeCalendarTime calendar = {0};
        TimeCalendarAdditionalInfo extra = {0};
        if (R_SUCCEEDED(timeToCalendarTimeWithMyRule(timestamp, &calendar, &extra))) {
            snprintf(out, out_size, "%04u%02u%02u_%02u%02u_%02u",
                     (unsigned)calendar.year, (unsigned)calendar.month,
                     (unsigned)calendar.day, (unsigned)calendar.hour,
                     (unsigned)calendar.minute, (unsigned)calendar.second);
            return;
        }
        utc_backup_stamp(timestamp, out, out_size);
        return;
    }

    if (R_SUCCEEDED(timeGetCurrentTime(TimeType_NetworkSystemClock, &timestamp)) && timestamp) {
        utc_backup_stamp(timestamp, out, out_size);
        return;
    }

    snprintf(out, out_size, "00000000_0000_00");
}

static bool contains_bytes(const u8 *haystack, size_t haystack_size, const char *needle) {
    const size_t needle_size = strlen(needle);
    if (!needle_size || haystack_size < needle_size)
        return false;
    for (size_t index = 0; index + needle_size <= haystack_size; ++index) {
        if (memcmp(haystack + index, needle, needle_size) == 0)
            return true;
    }
    return false;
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

static void save_context_close(SaveContext *context) {
    if (context->save_ready)
        fsFsClose(&context->fs);
    if (context->fs_ready)
        fsExit();
    memset(context, 0, sizeof(*context));
}

static Result save_context_open(SaveContext *context, const AccountUid *uid,
                                char *error, size_t error_size, bool *denied) {
    memset(context, 0, sizeof(*context));
    if (denied)
        *denied = false;

    Result rc = fsInitialize();
    context->fs_ready = R_SUCCEEDED(rc);
    if (!context->fs_ready) {
        snprintf(error, error_size, "fsInitialize failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    FsSaveDataAttribute attr = {0};
    attr.application_id = CIV7_TITLE_ID;
    attr.uid = *uid;
    attr.save_data_type = FsSaveDataType_Account;
    attr.save_data_rank = FsSaveDataRank_Primary;
    attr.save_data_index = 0;

    rc = fsOpenSaveDataFileSystem(&context->fs, FsSaveDataSpaceId_User, &attr);
    if (R_FAILED(rc)) {
        if (denied)
            *denied = true;
        snprintf(error, error_size, "open Civ VII save failed: 0x%08x", (unsigned)rc);
        save_context_close(context);
        return rc;
    }

    context->save_ready = true;
    return 0;
}

static Result account_users_load(UserAccounts *users, char *error, size_t error_size) {
    memset(users, 0, sizeof(*users));

    AccountUid uids[MAX_USERS] = {0};
    s32 total = 0;

    // A title override usually has acc:u0. Fall back to acc:su for a normal
    // homebrew launch; the selected UID, not the service type, owns the save.
    Result rc = accountInitialize(AccountServiceType_Application);
    if (R_SUCCEEDED(rc)) {
        rc = accountListAllUsers(uids, MAX_USERS, &total);
        if (R_FAILED(rc) || total <= 0) {
            AccountUid last = {0};
            if (R_SUCCEEDED(accountGetLastOpenedUser(&last)) && accountUidIsValid(&last)) {
                uids[0] = last;
                total = 1;
                rc = 0;
            } else {
                accountExit();
                rc = accountInitialize(AccountServiceType_Administrator);
                if (R_FAILED(rc)) {
                    snprintf(error, error_size, "accountInitialize failed: 0x%08x", (unsigned)rc);
                    return rc;
                }
                memset(uids, 0, sizeof(uids));
                total = 0;
                rc = accountListAllUsers(uids, MAX_USERS, &total);
            }
        }
    } else {
        rc = accountInitialize(AccountServiceType_Administrator);
        if (R_FAILED(rc)) {
            snprintf(error, error_size, "accountInitialize failed: 0x%08x", (unsigned)rc);
            return rc;
        }
        rc = accountListAllUsers(uids, MAX_USERS, &total);
    }

    if (R_FAILED(rc) || total <= 0) {
        // acc:u0 can list no users on a title override. The last-opened user
        // is still available and is the only sensible single-user fallback.
        AccountUid last = {0};
        if (R_SUCCEEDED(accountGetLastOpenedUser(&last)) && accountUidIsValid(&last)) {
            uids[0] = last;
            total = 1;
            rc = 0;
        }
    }

    if (R_FAILED(rc) || total <= 0) {
        snprintf(error, error_size, "accountListAllUsers failed: 0x%08x", (unsigned)rc);
        accountExit();
        return R_FAILED(rc) ? rc : 1;
    }

    const int count = total > MAX_USERS ? MAX_USERS : (int)total;
    for (int index = 0; index < count; ++index) {
        users->entries[index].uid = uids[index];

        char nickname[0x21] = {0};
        AccountProfile profile = {0};
        AccountProfileBase base = {0};
        if (R_SUCCEEDED(accountGetProfile(&profile, uids[index]))) {
            if (R_SUCCEEDED(accountProfileGet(&profile, NULL, &base))) {
                memcpy(nickname, base.nickname, sizeof(base.nickname));
                nickname[0x20] = 0;
            }
            accountProfileClose(&profile);
        }
        if (!nickname[0])
            snprintf(nickname, sizeof(nickname), "User %d", index + 1);
        snprintf(users->entries[index].name, sizeof(users->entries[index].name),
                 "%s", nickname);
    }

    users->count = count;
    return 0;
}

static void fill_user_state(UiState *state, const UserAccounts *users, int selected) {
    set_state(state, UI_SELECT_USER, "Choose a user",
              "Each user has a separate Civ VII save.", "", 0);
    state->user_count = users->count;
    if (state->user_count > MAX_USERS)
        state->user_count = MAX_USERS;
    if (selected < 0)
        selected = 0;
    if (selected >= state->user_count)
        selected = state->user_count ? state->user_count - 1 : 0;
    state->user_selected = selected;
    for (int index = 0; index < state->user_count; ++index) {
        snprintf(state->users[index].name, sizeof(state->users[index].name),
                 "%s", users->entries[index].name);
    }
    state->user_name[0] = 0;
}

static void read_save_space(SaveContext *context, SaveInfo *info) {
    s64 free_space = 0;
    Result rc = fsFsGetFreeSpace(&context->fs, "/", &free_space);
    if (R_FAILED(rc))
        rc = fsFsGetFreeSpace(&context->fs, SAVE_DIR, &free_space);
    if (R_SUCCEEDED(rc) && free_space >= 0) {
        info->free_space = (u64)free_space;
        info->free_valid = true;
    }

    s64 total_space = 0;
    rc = fsFsGetTotalSpace(&context->fs, "/", &total_space);
    if (R_FAILED(rc))
        rc = fsFsGetTotalSpace(&context->fs, SAVE_DIR, &total_space);
    if (R_SUCCEEDED(rc) && total_space >= 0) {
        info->total_space = (u64)total_space;
        info->total_valid = true;
    }
}

static Result inspect_save(SaveContext *context, SaveInfo *info,
                           char *error, size_t error_size) {
    memset(info, 0, sizeof(*info));
    read_save_space(context, info);

    FsDirEntryType type = 0;
    Result rc = fsFsGetEntryType(&context->fs, SAVE_PATH, &type);
    if (rc == (Result)FS_RESULT_NOT_FOUND) {
        return 0;
    }
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "read save entry failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    info->exists = true;

    FsFile file = {0};
    rc = fsFsOpenFile(&context->fs, SAVE_PATH, FsOpenMode_Read, &file);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open save for reading failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    s64 file_size = 0;
    rc = fsFileGetSize(&file, &file_size);
    if (R_FAILED(rc) || file_size < 0) {
        snprintf(error, error_size, "read save size failed: 0x%08x", (unsigned)rc);
        fsFileClose(&file);
        return R_FAILED(rc) ? rc : 1;
    }

    info->size = (u64)file_size;

    // The trigger lives in the save's currentTurnDate record, but the record
    // can sit anywhere in the file. Read it in 64 KiB chunks with a small
    // overlap and look for the XSSP marker. A normal Civ save has no marker.
    u8 buffer[CHUNK + 64];
    size_t carry = 0;
    s64 offset = 0;
    bool autoloader = false;
    while (offset < file_size) {
        u32 want = (u32)((file_size - offset) > CHUNK ? CHUNK : (file_size - offset));
        u64 got = 0;
        rc = fsFileRead(&file, offset, buffer + carry, want, 0, &got);
        if (R_FAILED(rc)) {
            snprintf(error, error_size, "read save at %lld failed: 0x%08x",
                     (long long)offset, (unsigned)rc);
            fsFileClose(&file);
            return rc;
        }
        if (got == 0)
            break;

        const size_t total = carry + (size_t)got;
        if (contains_bytes(buffer, total, "XSSP:"))
            autoloader = true;

        carry = total < 32 ? total : 32;
        memmove(buffer, buffer + total - carry, carry);
        offset += (s64)got;
    }

    fsFileClose(&file);

    info->autoloader = autoloader;
    info->manual = autoloader && info->size < MANUAL_SAVE_LIMIT;
    return 0;
}

static Result copy_between_fs(FsFileSystem *source_fs, const char *from,
                              FsFileSystem *dest_fs, const char *to,
                              progress_fn progress, void *progress_ctx,
                              char *error, size_t error_size) {
    FsFile source = {0}, target = {0};
    Result rc = fsFsOpenFile(source_fs, from, FsOpenMode_Read, &source);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open backup source failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    s64 size = 0;
    rc = fsFileGetSize(&source, &size);
    if (R_FAILED(rc) || size < 0) {
        snprintf(error, error_size, "backup source size failed: 0x%08x", (unsigned)rc);
        fsFileClose(&source);
        return R_FAILED(rc) ? rc : 1;
    }

    fsFsDeleteFile(dest_fs, to);
    rc = fsFsCreateFile(dest_fs, to, size, 0);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "create backup on SD failed: 0x%08x", (unsigned)rc);
        fsFileClose(&source);
        return rc;
    }

    rc = fsFsOpenFile(dest_fs, to, FsOpenMode_Write, &target);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open SD backup output failed: 0x%08x", (unsigned)rc);
        fsFileClose(&source);
        return rc;
    }

    u8 buffer[CHUNK];
    s64 offset = 0;
    if (progress)
        progress(progress_ctx, 0, (u32)size);

    while (offset < size) {
        u32 want = (u32)((size - offset) > CHUNK ? CHUNK : (size - offset));
        u64 got = 0;
        rc = fsFileRead(&source, offset, buffer, want, 0, &got);
        if (R_FAILED(rc) || got == 0) {
            snprintf(error, error_size, "read backup at %lld failed: 0x%08x",
                     (long long)offset, (unsigned)rc);
            if (R_SUCCEEDED(rc))
                rc = 1;
            break;
        }
        rc = fsFileWrite(&target, offset, buffer, got, FsWriteOption_None);
        if (R_FAILED(rc)) {
            snprintf(error, error_size, "write SD backup at %lld failed: 0x%08x",
                     (long long)offset, (unsigned)rc);
            break;
        }
        offset += (s64)got;
        if (progress)
            progress(progress_ctx, (u32)offset, (u32)size);
    }

    Result flush_rc = fsFileFlush(&target);
    fsFileClose(&target);
    fsFileClose(&source);
    if (R_SUCCEEDED(rc) && R_FAILED(flush_rc))
        rc = flush_rc;
    if (R_SUCCEEDED(rc)) {
        rc = fsFsCommit(dest_fs);
        if (R_FAILED(rc))
            snprintf(error, error_size, "commit SD backup failed: 0x%08x", (unsigned)rc);
    }
    return rc;
}

static Result backup_original(SaveContext *context, SaveInfo *info,
                              progress_fn progress, void *progress_ctx,
                              char *error, size_t error_size) {
    if (!info->exists || info->autoloader || info->has_original_backup)
        return 0;

    FsFileSystem sd = {0};
    Result rc = fsOpenSdCardFileSystem(&sd);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open SD card failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    fsFsCreateDirectory(&sd, SD_BACKUP_ROOT); // exists is fine

    char stamp[32] = {0};
    backup_stamp(stamp, sizeof(stamp));
    char directory[128] = {0};
    bool created = false;
    for (int attempt = 0; attempt < 20; ++attempt) {
        if (attempt == 0)
            snprintf(directory, sizeof(directory), "%s/%s", SD_BACKUP_ROOT, stamp);
        else
            snprintf(directory, sizeof(directory), "%s/%s_%d", SD_BACKUP_ROOT, stamp, attempt);

        rc = fsFsCreateDirectory(&sd, directory);
        if (R_SUCCEEDED(rc)) {
            created = true;
            break;
        }

        FsDirEntryType type = 0;
        if (R_FAILED(fsFsGetEntryType(&sd, directory, &type)))
            break;
    }

    if (!created) {
        snprintf(error, error_size, "create SD backup directory failed: 0x%08x", (unsigned)rc);
        fsFsClose(&sd);
        return R_FAILED(rc) ? rc : 1;
    }

    char destination[192] = {0};
    snprintf(destination, sizeof(destination), "%s/XSTRIG.Civ7Save", directory);
    rc = copy_between_fs(&context->fs, SAVE_PATH, &sd, destination,
                         progress, progress_ctx, error, error_size);
    if (R_SUCCEEDED(rc)) {
        snprintf(info->backup_path, sizeof(info->backup_path), "%s", destination);
        info->has_original_backup = true;
    }

    fsFsClose(&sd);
    return rc;
}

// Writes one embedded image. The old save is moved to a transient .bak for
// the rename window; the temp file is renamed over the save only after every
// chunk is on disk, and the .bak is removed on success.
static Result write_image(SaveContext *context, const u8 *image, u32 image_size,
                          progress_fn progress, void *progress_ctx,
                          char *error, size_t error_size) {
    // A fresh profile may not have the directory yet.
    fsFsCreateDirectory(&context->fs, SAVE_DIR);
    fsFsDeleteFile(&context->fs, TMP_PATH);

    Result rc = fsFsCreateFile(&context->fs, TMP_PATH, image_size, 0);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "create save failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    FsFile file = {0};
    rc = fsFsOpenFile(&context->fs, TMP_PATH, FsOpenMode_Write, &file);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open save for writing failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    if (progress)
        progress(progress_ctx, 0, image_size);

    u32 offset = 0;
    while (offset < image_size) {
        u32 part = image_size - offset;
        if (part > CHUNK)
            part = CHUNK;

        rc = fsFileWrite(&file, offset, image + offset, part, FsWriteOption_None);
        if (R_FAILED(rc)) {
            snprintf(error, error_size, "write at %u failed: 0x%08x",
                     (unsigned)offset, (unsigned)rc);
            break;
        }

        offset += part;
        if (progress)
            progress(progress_ctx, offset, image_size);
    }

    Result flush_rc = fsFileFlush(&file);
    fsFileClose(&file);
    if (R_SUCCEEDED(rc) && R_FAILED(flush_rc))
        rc = flush_rc;

    if (R_FAILED(rc)) {
        if (!error[0])
            snprintf(error, error_size, "save write failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    fsFsDeleteFile(&context->fs, BAK_PATH);
    const bool had_old = R_SUCCEEDED(fsFsRenameFile(&context->fs, SAVE_PATH, BAK_PATH));

    rc = fsFsRenameFile(&context->fs, TMP_PATH, SAVE_PATH);
    if (R_FAILED(rc)) {
        if (had_old)
            fsFsRenameFile(&context->fs, BAK_PATH, SAVE_PATH);
        snprintf(error, error_size, "replace save failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    rc = fsFsCommit(&context->fs);
    if (R_FAILED(rc)) {
        // The rename is in the journal; do the best-effort restore and keep the
        // old save reachable under its original name.
        fsFsDeleteFile(&context->fs, SAVE_PATH);
        if (had_old)
            fsFsRenameFile(&context->fs, BAK_PATH, SAVE_PATH);
        snprintf(error, error_size, "commit save failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    // The save area keeps only the new save. The original was copied to the
    // SD card before the ready screen; the transient .bak is removed now.
    fsFsDeleteFile(&context->fs, BAK_PATH);
    return 0;
}

static void set_checking(UiState *state) {
    set_state(state, UI_CHECKING, "Checking save",
              "Opening Civ VII's save data...", "", 0);
    state->save_exists = false;
    state->save_is_autoloader = false;
    state->save_is_manual = false;
    state->has_original_backup = false;
}

static bool format_space_line(const SaveInfo *info, char *out, size_t out_size) {
    char free_text[32] = "?";
    char total_text[32] = "?";
    if (info->free_valid)
        format_size(info->free_space, free_text, sizeof(free_text));
    if (info->total_valid)
        format_size(info->total_space, total_text, sizeof(total_text));

    if (info->free_valid && info->total_valid)
        snprintf(out, out_size, "Save space: %s free / %s total", free_text, total_text);
    else if (info->free_valid)
        snprintf(out, out_size, "Save space: %s free", free_text);
    else if (info->total_valid)
        snprintf(out, out_size, "Save space: %s total", total_text);
    else
        return false;
    return true;
}

static void set_ready(UiState *state, const SaveInfo *info) {
    char size[32];
    format_size(info->size, size, sizeof(size));
    state->save_exists = info->exists;
    state->save_is_autoloader = info->autoloader;
    state->save_is_manual = info->manual;
    state->has_original_backup = info->has_original_backup;
    state->progress = 0;

    char space[96] = {0};
    format_space_line(info, space, sizeof(space));

    if (!info->exists) {
        char detail[384];
        if (space[0])
            snprintf(detail, sizeof(detail),
                     "No save file in /saves/Single.\n%s", space);
        else
            snprintf(detail, sizeof(detail),
                     "No save file in /saves/Single.");
        set_state(state, UI_READY, "No save found", detail,
                  "A creates the autoloader save.\n"
                  "X writes the manual-payload save (development/debug only).", 0);
        return;
    }

    char detail[384];
    if (space[0])
        snprintf(detail, sizeof(detail), "XSTRIG.Civ7Save · %s\n%s", size, space);
    else
        snprintf(detail, sizeof(detail), "XSTRIG.Civ7Save · %s", size);

    if (info->autoloader) {
        const char *note;
        if (info->manual) {
            note = "This save waits for a payload on TCP 9026.\n"
                   "A rewrites the normal autoloader save.";
        } else {
            note = "A rewrites the autoloader save.\n"
                   "X writes the manual-payload save (development/debug only).";
        }
        set_state(state, UI_READY,
                  info->manual ? "Autoloader save (manual payload)" : "Autoloader save",
                  detail, note, 0);
    } else {
        char note[512];
        if (info->has_original_backup && info->backup_path[0]) {
            snprintf(note, sizeof(note),
                     "Original backup: SD:%s\n"
                     "X writes the manual-payload save (development/debug only).",
                     info->backup_path);
        } else {
            snprintf(note, sizeof(note),
                     "The original save will be backed up to the SD card automatically.\n"
                     "X writes the manual-payload save (development/debug only).");
        }
        set_state(state, UI_READY, "Regular Civ VII save", detail, note, 0);
    }
}

static void set_done(UiState *state, const SaveInfo *info, WriteMode mode) {
    state->save_exists = info->exists;
    state->save_is_autoloader = info->autoloader;
    state->save_is_manual = info->manual;
    state->has_original_backup = info->has_original_backup;

    if (mode == MODE_MANUAL) {
        set_state(state, UI_DONE, "Manual payload save written",
                  "Load Game, then send tcp-payload.js to the console IP:9026.",
                  "Development/debug only.\n"
                  "A writes the normal autoloader save; X writes manual again.", 1000);
    } else {
        set_state(state, UI_DONE, "Autoloader save written",
                  "Launch Civ VII and choose Load Game.",
                  "A writes it again; X writes the manual-payload save (dev/debug only).",
                  1000);
    }
}

static void set_error(UiState *state, const char *title, const char *detail) {
    set_state(state, UI_ERROR, title, detail,
              "A retries the last action; X writes the manual-payload save.\n"
              "Development/debug only.", 0);
}

static void set_no_title(UiState *state, const char *detail) {
    set_state(state, UI_NO_TITLE, "Civ VII save not accessible", detail,
              "Launched normally, fs does not hand over the game's save data.", 0);
    state->save_exists = false;
    state->save_is_autoloader = false;
}

typedef struct {
    Display *display;
    Ui *ui;
    UiState *state;
} UiProgress;

static void ui_progress(void *opaque, u32 written, u32 total) {
    UiProgress *progress = (UiProgress *)opaque;
    UiState *state = progress->state;
    state->screen = UI_BUSY;
    state->progress = total ? (u32)(((u64)written * 1000) / total) : 0;
    snprintf(state->detail, sizeof(state->detail), "%u / %u KiB",
             (unsigned)(written / 1024), (unsigned)(total / 1024));
    present(progress->display, progress->ui, state);
}

static bool open_and_inspect(SaveContext *context, bool *have_session, SaveInfo *info,
                             UiState *state, Display *display, Ui *ui,
                             const AccountUid *uid) {
    set_checking(state);
    present(display, ui, state);

    char error[256] = {0};
    bool denied = false;
    Result rc = save_context_open(context, uid, error, sizeof(error), &denied);
    if (R_FAILED(rc)) {
        *have_session = false;
        if (denied) {
            set_no_title(state, "Launch this NRO as a title override:\n"
                                "hold R on the Civ VII tile in hbmenu,\n"
                                "then choose this file.");
        } else {
            set_error(state, "Save access failed", error);
        }
        present(display, ui, state);
        return false;
    }

    *have_session = true;
    rc = inspect_save(context, info, error, sizeof(error));
    if (R_FAILED(rc)) {
        save_context_close(context);
        *have_session = false;
        set_error(state, "Save check failed", error);
        present(display, ui, state);
        return false;
    }

    // A regular save is copied before the user can press A. The original stays
    // untouched on disk; the copy is committed before the ready screen.
    if (info->exists && !info->autoloader && !info->has_original_backup) {
        set_state(state, UI_BUSY, "Backing up original save",
                  "SD:/Civ-Autoloader-S2/<timestamp>/XSTRIG.Civ7Save",
                  "The original save is preserved on the SD card before anything is overwritten.", 0);
        present(display, ui, state);

        UiProgress progress = {display, ui, state};
        rc = backup_original(context, info, ui_progress, &progress,
                             error, sizeof(error));
        if (R_FAILED(rc)) {
            set_error(state, "Original save backup failed", error);
            present(display, ui, state);
            return false;
        }
    }

    set_ready(state, info);
    present(display, ui, state);
    return true;
}

static void run_action(SaveContext *context, bool *have_session, SaveInfo *info,
                       UiState *state, Display *display, Ui *ui, WriteMode mode,
                       const AccountUid *uid) {
    if (!*have_session) {
        if (!open_and_inspect(context, have_session, info, state, display, ui, uid))
            return;
    }

    char error[256] = {0};
    UiProgress progress = {display, ui, state};

    if (info->exists && !info->autoloader && !info->has_original_backup) {
        set_state(state, UI_BUSY, "Backing up original save",
                  "SD:/Civ-Autoloader-S2/<timestamp>/XSTRIG.Civ7Save",
                  "The original save is kept on the SD card before anything is overwritten.", 0);
        present(display, ui, state);

        Result rc = backup_original(context, info, ui_progress, &progress,
                                    error, sizeof(error));
        if (R_FAILED(rc)) {
            set_error(state, "Original save backup failed", error);
            present(display, ui, state);
            return;
        }
    }

    const u8 *image = mode == MODE_MANUAL ? manual_save_bin : autoloader_save_bin;
    const u32 image_size = mode == MODE_MANUAL
        ? (u32)manual_save_bin_size : (u32)autoloader_save_bin_size;

    if (mode == MODE_MANUAL) {
        set_state(state, UI_BUSY, "Writing manual payload save",
                  "0 / 0 KiB",
                  "Development/debug only. Load Game, then send tcp-payload.js\n"
                  "to the console IP:9026.", 0);
    } else {
        set_state(state, UI_BUSY, "Writing autoloader save",
                  "0 / 0 KiB",
                  "Do not close Civ VII while the save is being replaced.", 0);
    }
    present(display, ui, state);

    Result rc = write_image(context, image, image_size,
                            ui_progress, &progress, error, sizeof(error));
    if (R_FAILED(rc)) {
        set_error(state, "Save write failed", error);
        present(display, ui, state);
        return;
    }

    SaveInfo updated = *info;
    char inspect_error[256] = {0};
    if (R_FAILED(inspect_save(context, &updated, inspect_error, sizeof(inspect_error)))) {
        updated = *info;
        updated.exists = true;
        updated.autoloader = true;
        updated.manual = mode == MODE_MANUAL;
        updated.size = image_size;
    }
    *info = updated;
    set_done(state, info, mode);
    present(display, ui, state);
}

static bool ui_select_user(UiState *state, const UserAccounts *users,
                           Display *display, Ui *ui, PadState *pad) {
    fill_user_state(state, users, 0);
    present(display, ui, state);

    while (appletMainLoop()) {
        padUpdate(pad);
        const u64 down = padGetButtonsDown(pad);

        if (down & (HidNpadButton_Plus | HidNpadButton_B))
            return false;

        if (state->user_count > 0 && (down & (HidNpadButton_Up | HidNpadButton_Down))) {
            int selected = state->user_selected;
            if (down & HidNpadButton_Up)
                selected = (selected + state->user_count - 1) % state->user_count;
            else
                selected = (selected + 1) % state->user_count;
            fill_user_state(state, users, selected);
            present(display, ui, state);
        }

        if (down & HidNpadButton_A)
            return true;

        svcSleepThread(16 * 1000 * 1000);
    }
    return false;
}

static void console_draw_users(const UserAccounts *users, int selected) {
    consoleClear();
    printf("Civ-Autoloader-S2\n\nSelect a user:\n\n");
    for (int index = 0; index < users->count; ++index)
        printf("%c %d. %s\n", index == selected ? '>' : ' ', index + 1,
               users->entries[index].name);
    printf("\nUp/Down: choose   A: select   +: exit\n");
    consoleUpdate(NULL);
}

static int console_select_user(const UserAccounts *users, PadState *pad) {
    int selected = 0;
    console_draw_users(users, selected);

    while (appletMainLoop()) {
        padUpdate(pad);
        const u64 down = padGetButtonsDown(pad);
        if (down & HidNpadButton_Plus)
            return -1;
        if (users->count > 0 && (down & (HidNpadButton_Up | HidNpadButton_Down))) {
            if (down & HidNpadButton_Up)
                selected = (selected + users->count - 1) % users->count;
            else
                selected = (selected + 1) % users->count;
            console_draw_users(users, selected);
        }
        if (down & HidNpadButton_A)
            return selected;
        svcSleepThread(16 * 1000 * 1000);
    }
    return -1;
}

static int console_fallback(void) {
    consoleInit(NULL);
    const bool time_ready = R_SUCCEEDED(timeInitialize());

    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);

    printf("Civ-Autoloader-S2\n\n");
    printf("The graphical UI could not start.\n");

    UserAccounts users = {0};
    char error[256] = {0};
    Result rc = account_users_load(&users, error, sizeof(error));
    if (R_FAILED(rc)) {
        printf("\n%s\nPress + to exit.\n", error);
        consoleUpdate(NULL);
        while (appletMainLoop()) {
            padUpdate(&pad);
            if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
                break;
            consoleUpdate(NULL);
        }
        if (time_ready)
            timeExit();
        consoleExit(NULL);
        return 1;
    }

    const int selected = console_select_user(&users, &pad);
    if (selected < 0) {
        accountExit();
        if (time_ready)
            timeExit();
        consoleExit(NULL);
        return 0;
    }
    const AccountUid uid = users.entries[selected].uid;
    printf("\nA: write autoloader save   X: manual-payload save (dev)   +: exit\n\n");
    consoleUpdate(NULL);

    while (appletMainLoop()) {
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad);
        if (down & HidNpadButton_Plus)
            break;
        if (!(down & (HidNpadButton_A | HidNpadButton_X)))
            continue;

        const WriteMode mode = (down & HidNpadButton_X) ? MODE_MANUAL : MODE_AUTOLOADER;
        SaveContext context = {0};
        SaveInfo info = {0};
        char write_error[256] = {0};
        bool denied = false;

        rc = save_context_open(&context, &uid, write_error, sizeof(write_error), &denied);
        if (R_FAILED(rc)) {
            printf("\n%s\n", write_error);
            if (denied)
                printf("Launch this NRO as a title override of Civ VII.\n");
            consoleUpdate(NULL);
            continue;
        }

        rc = inspect_save(&context, &info, write_error, sizeof(write_error));
        if (R_SUCCEEDED(rc) && info.exists && !info.autoloader) {
            printf("\nBacking up the original save...\n");
            consoleUpdate(NULL);
            rc = backup_original(&context, &info, NULL, NULL, write_error, sizeof(write_error));
        }
        if (R_SUCCEEDED(rc)) {
            const u8 *image = mode == MODE_MANUAL ? manual_save_bin : autoloader_save_bin;
            const u32 image_size = mode == MODE_MANUAL
                ? (u32)manual_save_bin_size : (u32)autoloader_save_bin_size;
            printf("\nWriting %s...\n", mode == MODE_MANUAL ? "manual payload save" : "autoloader save");
            consoleUpdate(NULL);
            rc = write_image(&context, image, image_size, NULL, NULL, write_error, sizeof(write_error));
        }

        if (R_SUCCEEDED(rc)) {
            printf("\nSave written.\n");
            printf(mode == MODE_MANUAL
                ? "Load Game, then send tcp-payload.js to the console IP:9026.\n"
                : "Launch Civ VII and choose Load Game.\n");
        } else {
            printf("\nFailed: %s\n", write_error);
        }
        save_context_close(&context);
        printf("\nA/X: another write   +: exit\n");
        consoleUpdate(NULL);
    }

    accountExit();
    if (time_ready)
        timeExit();
    consoleExit(NULL);
    return 0;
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

    const bool time_ready = R_SUCCEEDED(timeInitialize());

    UiState state = {0};
    SaveContext context = {0};
    SaveInfo info = {0};
    bool have_session = false;

    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);

    set_state(&state, UI_CHECKING, "Loading users",
              "Reading the console accounts...", "", 0);
    present(&display, &ui, &state);

    UserAccounts users = {0};
    char user_error[256] = {0};
    Result account_rc = account_users_load(&users, user_error, sizeof(user_error));
    if (R_FAILED(account_rc)) {
        set_error(&state, "User list failed", user_error);
        present(&display, &ui, &state);
        while (appletMainLoop()) {
            padUpdate(&pad);
            const u64 down = padGetButtonsDown(&pad);
            if (down & (HidNpadButton_Plus | HidNpadButton_B))
                break;
            svcSleepThread(16 * 1000 * 1000);
        }
        if (time_ready)
            timeExit();
        ui_close(&ui);
        framebufferClose(&display.fb);
        return 1;
    }

    if (!ui_select_user(&state, &users, &display, &ui, &pad)) {
        accountExit();
        if (time_ready)
            timeExit();
        ui_close(&ui);
        framebufferClose(&display.fb);
        return 0;
    }

    const AccountUid selected_uid = users.entries[state.user_selected].uid;
    snprintf(state.user_name, sizeof(state.user_name), "%s",
             users.entries[state.user_selected].name);

    open_and_inspect(&context, &have_session, &info, &state, &display, &ui, &selected_uid);

    WriteMode last_mode = MODE_AUTOLOADER;
    while (appletMainLoop()) {
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad);

        if (down & HidNpadButton_Plus)
            break;

        if (state.screen == UI_NO_TITLE) {
            svcSleepThread(16 * 1000 * 1000);
            continue;
        }

        if (down & HidNpadButton_A) {
            if (!have_session) {
                open_and_inspect(&context, &have_session, &info, &state, &display, &ui, &selected_uid);
            } else {
                const WriteMode mode = state.screen == UI_ERROR ? last_mode : MODE_AUTOLOADER;
                last_mode = mode;
                run_action(&context, &have_session, &info, &state, &display, &ui, mode, &selected_uid);
            }
        } else if (down & HidNpadButton_X) {
            last_mode = MODE_MANUAL;
            if (!have_session)
                open_and_inspect(&context, &have_session, &info, &state, &display, &ui, &selected_uid);
            if (have_session)
                run_action(&context, &have_session, &info, &state, &display, &ui, MODE_MANUAL, &selected_uid);
        }

        svcSleepThread(16 * 1000 * 1000);
    }

    if (have_session)
        save_context_close(&context);
    accountExit();
    if (time_ready)
        timeExit();

    ui_close(&ui);
    framebufferClose(&display.fb);
    return 0;
}
