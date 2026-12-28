// Civ-Autoloader-S2 installer.
//
// Writes the Civ VII autoloader save (built by tools/make_save.mjs and embedded
// as data/autoloader-save.bin) into the game's save data. Launch it from
// hbmenu as a title override of any game: the save is opened with Civ VII's
// application ID, so the overridden title does not have to be Civ VII.
//
// A writes the normal autoloader save. X writes the manual-payload save: the
// development build that mounts the panel and listens on TCP :9026 for a
// payload from the PC. The manual save is deliberately behind its own key.
#include <switch.h>
#include <stdio.h>
#include <string.h>

#include "autoloader-save_bin.h"
#include "AppOptions_txt.h"
#include "manual-save_bin.h"
#include "ui.h"

// Civilization VII (Nintendo Switch) base title. Updates share its save data.
#define CIV7_TITLE_ID 0x0100C3601518C000ULL
#define SAVE_DIR "/saves/Single"
#define SAVE_PATH "/saves/Single/XSTRIG.Civ7Save"
#define TMP_PATH "/saves/Single/XSTRIG.Civ7Save.tmp"
#define BAK_PATH "/saves/Single/XSTRIG.Civ7Save.bak"
#define APP_OPTIONS_PATH "/saves/AppOptions.txt"
#define APP_OPTIONS_LIMIT 0x10000
#define SD_BACKUP_ROOT "/Civ-Autoloader-S2"
#define CHUNK 0x10000
#define FS_RESULT_NOT_FOUND 0x202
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
    char name[32];
    char path[192];
    char file[224];
    char when[32];
    char size[16];
    char version[64];
    char mode[16];
    bool version_known;
} BackupEntry;

typedef struct {
    BackupEntry entries[UI_MAX_BACKUPS];
    int count;
    int total;
} BackupList;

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
    bool version_known;
    char version[64];
    u32 version_number;
    bool mode_known;
    bool mode_manual;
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
    if (size >= 1024ULL * 1024 * 1024) {
        const u64 whole = size / (1024ULL * 1024 * 1024);
        const u64 tenth = (size % (1024ULL * 1024 * 1024)) * 10 /
                          (1024ULL * 1024 * 1024);
        snprintf(out, out_size, "%llu.%llu GiB",
                 (unsigned long long)whole, (unsigned long long)tenth);
    } else if (size >= 1024 * 1024) {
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

// The stage carries a plain-text marker on its first line. Current saves store the
// stage as HTML-escaped text after "XSSP:0:" (older builds stored it as hex); both
// forms let the version and the mode be read without inflating the stage.
#define SAVE_MARKER_PREFIX "civ-autoloader-save v="
#define SAVE_MARKER_DECODE_LIMIT 1024

typedef struct {
    bool known;
    char version[64];
    u32 number;
    bool mode_known;
    bool manual;
} SaveMarker;

static int hex_digit(u8 value) {
    if (value >= '0' && value <= '9')
        return value - '0';
    if (value >= 'a' && value <= 'f')
        return value - 'a' + 10;
    if (value >= 'A' && value <= 'F')
        return value - 'A' + 10;
    return -1;
}

static int parse_marker_text(const u8 *text, size_t text_size, SaveMarker *marker) {
    const size_t prefix_size = strlen(SAVE_MARKER_PREFIX);
    size_t pos = 0;
    bool have = false;
    for (size_t index = 0; index + prefix_size <= text_size; ++index) {
        if (memcmp(text + index, SAVE_MARKER_PREFIX, prefix_size) == 0) {
            pos = index + prefix_size;
            have = true;
            break;
        }
    }
    if (!have)
        return 0;

    size_t end = pos;
    while (end + 5 <= text_size && memcmp(text + end, " ver=", 5) != 0)
        ++end;
    size_t version_size = end - pos;
    if (version_size >= sizeof(marker->version))
        version_size = sizeof(marker->version) - 1;
    memcpy(marker->version, text + pos, version_size);
    marker->version[version_size] = 0;

    if (end + 5 <= text_size && memcmp(text + end, " ver=", 5) == 0) {
        size_t cursor = end + 5;
        u32 number = 0;
        bool digits = false;
        while (cursor < text_size && text[cursor] >= '0' && text[cursor] <= '9') {
            number = number * 10 + (u32)(text[cursor] - '0');
            ++cursor;
            digits = true;
        }
        if (digits)
            marker->number = number;
        end = cursor;
    }

    if (end + 6 <= text_size && memcmp(text + end, " mode=", 6) == 0) {
        const size_t cursor = end + 6;
        if (cursor + 6 <= text_size && memcmp(text + cursor, "manual", 6) == 0) {
            marker->mode_known = true;
            marker->manual = true;
        } else if (cursor + 6 <= text_size && memcmp(text + cursor, "normal", 6) == 0) {
            marker->mode_known = true;
            marker->manual = false;
        }
    }

    marker->known = true;
    return 1;
}

// 0 = no trigger, 1 = trigger without a marker (older build), 2 = marker.
static int parse_save_marker(const u8 *data, size_t size, SaveMarker *marker) {
    memset(marker, 0, sizeof(*marker));

    const char *trigger = "XSSP:0:";
    const size_t trigger_size = strlen(trigger);
    bool found = false;
    for (size_t index = 0; index + trigger_size <= size; ++index) {
        if (memcmp(data + index, trigger, trigger_size) != 0)
            continue;

        found = true;
        const size_t at = index + trigger_size;

        // Current format: the marker is plain text inside the escaped stage.
        // The first "XSSP:0:" may be the literal inside the onerror script, so
        // keep scanning occurrences rather than accepting the first match.
        size_t raw_size = size - at;
        if (raw_size > SAVE_MARKER_DECODE_LIMIT)
            raw_size = SAVE_MARKER_DECODE_LIMIT;
        if (parse_marker_text(data + at, raw_size, marker))
            return 2;

        // Older format: the stage (and its marker) is hex-encoded.
        u8 text[SAVE_MARKER_DECODE_LIMIT];
        size_t text_size = 0;
        for (size_t pos = at; pos + 1 < size && text_size < sizeof(text); pos += 2) {
            const int high = hex_digit(data[pos]);
            const int low = hex_digit(data[pos + 1]);
            if (high < 0 || low < 0)
                break;
            text[text_size++] = (u8)((high << 4) | low);
        }
        if (text_size && parse_marker_text(text, text_size, marker))
            return 2;
    }
    return found ? 1 : 0;
}

static int read_save_marker(FsFileSystem *fs, const char *path, SaveMarker *marker) {
    memset(marker, 0, sizeof(*marker));

    FsFile file = {0};
    if (R_FAILED(fsFsOpenFile(fs, path, FsOpenMode_Read, &file)))
        return 0;

    s64 size = 0;
    if (R_FAILED(fsFileGetSize(&file, &size)) || size <= 0) {
        fsFileClose(&file);
        return 0;
    }

    // The trigger always sits in the first few KiB of a Civ VII save.
    const u32 want = (u32)((size > CHUNK) ? CHUNK : size);
    u8 buffer[CHUNK];
    u64 got = 0;
    const Result rc = fsFileRead(&file, 0, buffer, want, 0, &got);
    fsFileClose(&file);
    if (R_FAILED(rc) || got == 0)
        return 0;
    return parse_save_marker(buffer, (size_t)got, marker);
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

// The NACP is the only source for the container geometry. Do not invent a
// journal or data size: the save-data size changes the FS heap layout the
// exploit later runs against, so a guessed container is worse than refusing
// to create one.
static bool civ7_save_limits(u64 *save_size, u64 *journal_size, u64 *owner_id) {
    *save_size = 0;
    *journal_size = 0;
    *owner_id = CIV7_TITLE_ID;

    if (R_FAILED(nsInitialize()))
        return false;

    static NsApplicationControlData control;
    u64 actual_size = 0;
    Result rc = nsGetApplicationControlData(NsApplicationControlSource_Storage,
                                            CIV7_TITLE_ID, &control,
                                            sizeof(control), &actual_size);
    bool valid = R_SUCCEEDED(rc);
    if (valid) {
        if (control.nacp.user_account_save_data_size)
            *save_size = control.nacp.user_account_save_data_size;
        else if (control.nacp.user_account_save_data_size_max)
            *save_size = control.nacp.user_account_save_data_size_max;
        else
            valid = false;

        if (control.nacp.user_account_save_data_journal_size)
            *journal_size = control.nacp.user_account_save_data_journal_size;
        else if (control.nacp.user_account_save_data_journal_size_max)
            *journal_size = control.nacp.user_account_save_data_journal_size_max;

        if (control.nacp.save_data_owner_id)
            *owner_id = control.nacp.save_data_owner_id;
    }
    nsExit();
    return valid && *save_size > 0;
}

static Result create_civ7_save_data(const AccountUid *uid, char *error, size_t error_size) {
    FsSaveDataAttribute attr = {0};
    attr.application_id = CIV7_TITLE_ID;
    attr.uid = *uid;
    attr.save_data_type = FsSaveDataType_Account;
    attr.save_data_rank = FsSaveDataRank_Primary;
    attr.save_data_index = 0;

    u64 save_size = 0, journal_size = 0, owner_id = 0;
    if (!civ7_save_limits(&save_size, &journal_size, &owner_id)) {
        snprintf(error, error_size,
                 "save data is missing and its NACP geometry is unavailable.\n"
                 "Launch Civ VII once, exit, then run this installer again.");
        return 1;
    }

    FsSaveDataCreationInfo creation = {0};
    creation.save_data_size = (s64)save_size;
    creation.journal_size = (s64)journal_size;
    creation.available_size = 0x4000;
    creation.owner_id = owner_id;
    creation.flags = 0;
    creation.save_data_space_id = FsSaveDataSpaceId_User;

    FsSaveDataMetaInfo meta = {0};
    meta.size = 0x40060;
    meta.type = FsSaveDataMetaType_Thumbnail;

    Result rc = fsCreateSaveDataFileSystem(&attr, &creation, &meta);
    if (R_FAILED(rc))
        snprintf(error, error_size, "create save data failed: 0x%08x", (unsigned)rc);
    return rc;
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
        const Result open_error = rc;
        char create_error[128] = {0};
        Result create_rc = create_civ7_save_data(uid, create_error, sizeof(create_error));

        // A user that has never launched Civ VII has no save data yet. The
        // title override can create the empty container with the same 64 MiB
        // quota; every action then works from an empty save.
        rc = fsOpenSaveDataFileSystem(&context->fs, FsSaveDataSpaceId_User, &attr);
        if (R_FAILED(rc)) {
            if (denied)
                *denied = R_FAILED(create_rc) && create_rc != 1;
            snprintf(error, error_size,
                     "open save failed: 0x%08x\n%s",
                     (unsigned)open_error,
                     create_error[0] ? create_error : "create save data failed");
            save_context_close(context);
            return rc;
        }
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

    if (autoloader) {
        SaveMarker marker;
        const int marker_state = read_save_marker(&context->fs, SAVE_PATH, &marker);
        if (marker_state == 2) {
            info->version_known = true;
            snprintf(info->version, sizeof(info->version), "%s", marker.version);
            info->version_number = marker.number;
            // The manual flag comes only from the marker line; file size is
            // not a mode signal because it changes with every build.
            if (marker.mode_known) {
                info->mode_known = true;
                info->mode_manual = marker.manual;
                info->manual = marker.manual;
            }
        }
    }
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
    if (!info->exists)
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

static Result replace_temp_save(SaveContext *context, char *error, size_t error_size) {
    fsFsDeleteFile(&context->fs, BAK_PATH);
    const bool had_old = R_SUCCEEDED(fsFsRenameFile(&context->fs, SAVE_PATH, BAK_PATH));

    Result rc = fsFsRenameFile(&context->fs, TMP_PATH, SAVE_PATH);
    if (R_FAILED(rc)) {
        if (had_old)
            fsFsRenameFile(&context->fs, BAK_PATH, SAVE_PATH);
        snprintf(error, error_size, "replace save failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    rc = fsFsCommit(&context->fs);
    if (R_FAILED(rc)) {
        fsFsDeleteFile(&context->fs, SAVE_PATH);
        if (had_old)
            fsFsRenameFile(&context->fs, BAK_PATH, SAVE_PATH);
        snprintf(error, error_size, "commit save failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    // The save itself is committed. Remove the transient backup and commit
    // again so its deletion survives a reboot; the save is already valid if
    // this second commit fails, so do not turn it into a write failure.
    if (R_SUCCEEDED(fsFsDeleteFile(&context->fs, BAK_PATH)))
        fsFsCommit(&context->fs);
    return 0;
}

// Writes one embedded image. The old save is moved to a transient .bak for
// the rename window; the temp file is renamed over the save only after every
// chunk is on disk, and the .bak is removed on success.
static void ensure_save_directories(SaveContext *context) {
    // A fresh save container has no /saves at all. fsFsCreateDirectory does
    // not recurse, so create each level; exists is expected and ignored.
    fsFsCreateDirectory(&context->fs, "/saves");
    fsFsCreateDirectory(&context->fs, SAVE_DIR);
}

static bool ascii_equal_ignore_case(u8 value, char expected) {
    if (value >= 'A' && value <= 'Z')
        value = (u8)(value + ('a' - 'A'));
    if (expected >= 'A' && expected <= 'Z')
        expected = (char)(expected + ('a' - 'A'));
    return value == (u8)expected;
}

static bool text_equal_ignore_case(const u8 *text, u32 length, const char *expected) {
    const u32 expected_length = (u32)strlen(expected);
    if (length != expected_length)
        return false;
    for (u32 index = 0; index < length; ++index) {
        if (!ascii_equal_ignore_case(text[index], expected[index]))
            return false;
    }
    return true;
}

static Result write_app_options_template(SaveContext *context,
                                         char *error, size_t error_size) {
    const u32 size = (u32)AppOptions_txt_size;
    if (size == 0 || size > APP_OPTIONS_LIMIT) {
        snprintf(error, error_size, "invalid embedded AppOptions.txt size");
        return 1;
    }

    fsFsDeleteFile(&context->fs, APP_OPTIONS_PATH);
    Result rc = fsFsCreateFile(&context->fs, APP_OPTIONS_PATH, size, 0);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "create AppOptions.txt failed: 0x%08x",
                 (unsigned)rc);
        return rc;
    }

    FsFile file = {0};
    rc = fsFsOpenFile(&context->fs, APP_OPTIONS_PATH, FsOpenMode_Write, &file);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open AppOptions.txt failed: 0x%08x",
                 (unsigned)rc);
        return rc;
    }

    u32 offset = 0;
    while (offset < size) {
        u32 part = size - offset;
        if (part > CHUNK)
            part = CHUNK;
        rc = fsFileWrite(&file, offset, AppOptions_txt + offset, part,
                         FsWriteOption_None);
        if (R_FAILED(rc)) {
            snprintf(error, error_size, "write AppOptions.txt at %u failed: 0x%08x",
                     (unsigned)offset, (unsigned)rc);
            break;
        }
        offset += part;
    }

    Result flush_rc = fsFileFlush(&file);
    fsFileClose(&file);
    if (R_SUCCEEDED(rc) && R_FAILED(flush_rc))
        rc = flush_rc;
    if (R_SUCCEEDED(rc))
        rc = fsFsCommit(&context->fs);
    if (R_FAILED(rc) && !error[0])
        snprintf(error, error_size, "commit AppOptions.txt failed: 0x%08x",
                 (unsigned)rc);
    return rc;
}

// Existing saves keep their language, volumes and video settings. Only the
// intro switch is forced off, matching what the ESP32 installer does.
static Result patch_app_options_intro(SaveContext *context,
                                      char *error, size_t error_size) {
    FsFile file = {0};
    Result rc = fsFsOpenFile(&context->fs, APP_OPTIONS_PATH, FsOpenMode_Read, &file);
    if (rc == (Result)FS_RESULT_NOT_FOUND)
        return 0; // The game has no options yet; it will create defaults.
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open AppOptions.txt failed: 0x%08x",
                 (unsigned)rc);
        return rc;
    }

    s64 file_size = 0;
    rc = fsFileGetSize(&file, &file_size);
    if (R_FAILED(rc) || file_size <= 0 || file_size > APP_OPTIONS_LIMIT) {
        fsFileClose(&file);
        snprintf(error, error_size, "read AppOptions.txt size failed: 0x%08x",
                 (unsigned)rc);
        return R_FAILED(rc) ? rc : 1;
    }

    static u8 buffer[APP_OPTIONS_LIMIT];
    u64 got = 0;
    rc = fsFileRead(&file, 0, buffer, (u32)file_size, 0, &got);
    fsFileClose(&file);
    if (R_FAILED(rc) || got != (u64)file_size) {
        snprintf(error, error_size, "read AppOptions.txt failed: 0x%08x",
                 (unsigned)rc);
        return R_FAILED(rc) ? rc : 1;
    }

    bool in_shell = false;
    s64 patch_offset = -1;
    u32 patch_length = 0;
    u32 line_start = 0;
    while (line_start < (u32)file_size && patch_offset < 0) {
        u32 line_end = line_start;
        while (line_end < (u32)file_size &&
               buffer[line_end] != '\n' && buffer[line_end] != '\r')
            ++line_end;

        u32 first = line_start;
        while (first < line_end && (buffer[first] == ' ' || buffer[first] == '\t'))
            ++first;

        if (first < line_end && buffer[first] == '[') {
            u32 name_end = first + 1;
            while (name_end < line_end && buffer[name_end] != ']')
                ++name_end;
            in_shell = name_end < line_end &&
                text_equal_ignore_case(buffer + first + 1,
                                       name_end - first - 1, "Shell");
        } else if (in_shell && first < line_end && buffer[first] != ';') {
            static const char key[] = "ShowIntroSequences";
            const u32 key_length = (u32)strlen(key);
            if (line_end - first >= key_length &&
                text_equal_ignore_case(buffer + first, key_length, key) &&
                (first + key_length == line_end ||
                 buffer[first + key_length] == ' ' ||
                 buffer[first + key_length] == '\t')) {
                u32 value = first + key_length;
                while (value < line_end &&
                       (buffer[value] == ' ' || buffer[value] == '\t'))
                    ++value;
                u32 value_end = value;
                while (value_end < line_end &&
                       buffer[value_end] != ' ' && buffer[value_end] != '\t' &&
                       buffer[value_end] != ';')
                    ++value_end;
                if (value_end > value &&
                    !(value_end - value == 1 && buffer[value] == '0')) {
                    buffer[value] = '0';
                    for (u32 index = value + 1; index < value_end; ++index)
                        buffer[index] = ' ';
                    patch_offset = (s64)value;
                    patch_length = value_end - value;
                }
            }
        }

        line_start = line_end;
        if (line_start < (u32)file_size && buffer[line_start] == '\r')
            ++line_start;
        if (line_start < (u32)file_size && buffer[line_start] == '\n')
            ++line_start;
    }

    if (patch_offset < 0)
        return 0;

    rc = fsFsOpenFile(&context->fs, APP_OPTIONS_PATH, FsOpenMode_Write, &file);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open AppOptions.txt for writing failed: 0x%08x",
                 (unsigned)rc);
        return rc;
    }

    rc = fsFileWrite(&file, patch_offset, buffer + patch_offset, patch_length,
                     FsWriteOption_None);
    Result flush_rc = fsFileFlush(&file);
    fsFileClose(&file);
    if (R_SUCCEEDED(rc) && R_FAILED(flush_rc))
        rc = flush_rc;
    if (R_SUCCEEDED(rc))
        rc = fsFsCommit(&context->fs);
    if (R_FAILED(rc))
        snprintf(error, error_size, "patch AppOptions.txt failed: 0x%08x",
                 (unsigned)rc);
    return rc;
}

// A missing save container means a user who never launched Civ VII. Write the
// full known-good options template so the first launch skips setup and uses
// English. An existing save only has its intro flag forced off.
static Result prepare_app_options(SaveContext *context,
                                  char *error, size_t error_size) {
    FsDirEntryType type = 0;
    Result rc = fsFsGetEntryType(&context->fs, SAVE_PATH, &type);
    if (rc == (Result)FS_RESULT_NOT_FOUND) {
        ensure_save_directories(context);
        return write_app_options_template(context, error, error_size);
    }
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "check save before AppOptions failed: 0x%08x",
                 (unsigned)rc);
        return rc;
    }
    return patch_app_options_intro(context, error, error_size);
}

static Result write_image(SaveContext *context, const u8 *image, u32 image_size,
                          progress_fn progress, void *progress_ctx,
                          char *error, size_t error_size) {
    Result options_rc = prepare_app_options(context, error, error_size);
    if (R_FAILED(options_rc))
        return options_rc;

    ensure_save_directories(context);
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

    return replace_temp_save(context, error, error_size);
}

static bool backup_name_valid(const char *name) {
    const size_t length = strlen(name);
    if (length < 16 || length > 24)
        return false;
    for (int index = 0; index < 16; ++index) {
        if (index == 8 || index == 13) {
            if (name[index] != '_')
                return false;
        } else if (name[index] < '0' || name[index] > '9') {
            return false;
        }
    }
    if (length == 16)
        return true;
    if (name[16] != '_')
        return false;
    for (size_t index = 17; index < length; ++index) {
        if (name[index] < '0' || name[index] > '9')
            return false;
    }
    return true;
}

static void backup_name_when(const char *name, char *out, size_t out_size) {
    if (!backup_name_valid(name)) {
        snprintf(out, out_size, "%.31s", name);
        return;
    }
    snprintf(out, out_size, "%.4s-%.2s-%.2s %.2s:%.2s:%.2s",
             name, name + 4, name + 6, name + 9, name + 11, name + 14);
}

static Result backup_list_load(BackupList *list, char *error, size_t error_size) {
    memset(list, 0, sizeof(*list));

    FsFileSystem sd = {0};
    Result rc = fsOpenSdCardFileSystem(&sd);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open SD card failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    FsDir directory = {0};
    rc = fsFsOpenDirectory(&sd, SD_BACKUP_ROOT, FsDirOpenMode_ReadDirs, &directory);
    if (rc == (Result)FS_RESULT_NOT_FOUND) {
        fsFsClose(&sd);
        return 0;
    }
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open backup directory failed: 0x%08x", (unsigned)rc);
        fsFsClose(&sd);
        return rc;
    }

    BackupEntry all[64];
    int all_count = 0;
    s64 entry_count = 0;
    fsDirGetEntryCount(&directory, &entry_count);

    for (s64 index = 0; index < entry_count && all_count < 64; ++index) {
        FsDirectoryEntry dir_entry = {0};
        s64 total = 0;
        rc = fsDirRead(&directory, &total, 1, &dir_entry);
        if (R_FAILED(rc) || total == 0)
            break;
        if (dir_entry.type != FsDirEntryType_Dir ||
            !backup_name_valid(dir_entry.name))
            continue;

        char name[32] = {0};
        char path[192] = {0};
        char file_path[224] = {0};
        char when[32] = {0};
        snprintf(name, sizeof(name), "%.31s", dir_entry.name);
        snprintf(path, sizeof(path), "%s/%s", SD_BACKUP_ROOT, name);
        snprintf(file_path, sizeof(file_path), "%s/XSTRIG.Civ7Save", path);
        backup_name_when(name, when, sizeof(when));

        FsDirEntryType type = 0;
        if (R_FAILED(fsFsGetEntryType(&sd, file_path, &type)) ||
            type != FsDirEntryType_File)
            continue;

        FsFile file = {0};
        if (R_FAILED(fsFsOpenFile(&sd, file_path, FsOpenMode_Read, &file)))
            continue;
        s64 size = 0;
        rc = fsFileGetSize(&file, &size);
        fsFileClose(&file);
        if (R_FAILED(rc) || size <= 0)
            continue;

        BackupEntry *entry = &all[all_count];
        snprintf(entry->name, sizeof(entry->name), "%s", name);
        snprintf(entry->path, sizeof(entry->path), "%s", path);
        snprintf(entry->file, sizeof(entry->file), "%s", file_path);
        snprintf(entry->when, sizeof(entry->when), "%s", when);
        format_size((u64)size, entry->size, sizeof(entry->size));

        SaveMarker marker;
        const int marker_state = read_save_marker(&sd, file_path, &marker);
        if (marker_state == 2) {
            entry->version_known = true;
            snprintf(entry->version, sizeof(entry->version), "%s", marker.version);
            // Only the manual payload is worth naming; the normal save is the
            // default and needs no word.
            if (marker.mode_known && marker.manual)
                snprintf(entry->mode, sizeof(entry->mode), "manual mode");
            else
                entry->mode[0] = 0;
        } else if (marker_state == 1) {
            entry->version_known = false;
            snprintf(entry->version, sizeof(entry->version), "unknown");
            snprintf(entry->mode, sizeof(entry->mode), "autoloader");
        } else {
            entry->version_known = false;
            entry->version[0] = 0;
            snprintf(entry->mode, sizeof(entry->mode), "regular");
        }
        ++all_count;
    }

    fsDirClose(&directory);
    fsFsClose(&sd);

    for (int left = 0; left < all_count; ++left) {
        for (int right = left + 1; right < all_count; ++right) {
            if (strcmp(all[left].name, all[right].name) < 0) {
                BackupEntry temp = all[left];
                all[left] = all[right];
                all[right] = temp;
            }
        }
    }

    const int count = all_count > UI_MAX_BACKUPS ? UI_MAX_BACKUPS : all_count;
    for (int index = 0; index < count; ++index)
        list->entries[index] = all[index];
    list->count = count;
    list->total = all_count;
    return 0;
}

static Result backup_delete(const BackupEntry *entry, char *error, size_t error_size) {
    FsFileSystem sd = {0};
    Result rc = fsOpenSdCardFileSystem(&sd);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open SD card failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    rc = fsFsDeleteDirectoryRecursively(&sd, entry->path);
    if (R_SUCCEEDED(rc))
        rc = fsFsCommit(&sd);
    if (R_FAILED(rc))
        snprintf(error, error_size, "delete backup failed: 0x%08x", (unsigned)rc);
    fsFsClose(&sd);
    return rc;
}

static Result restore_backup(SaveContext *context, const BackupEntry *entry,
                             progress_fn progress, void *progress_ctx,
                             char *error, size_t error_size) {
    FsFileSystem sd = {0};
    Result rc = fsOpenSdCardFileSystem(&sd);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open SD card failed: 0x%08x", (unsigned)rc);
        return rc;
    }

    FsFile source = {0};
    rc = fsFsOpenFile(&sd, entry->file, FsOpenMode_Read, &source);
    if (R_FAILED(rc)) {
        snprintf(error, error_size, "open backup failed: 0x%08x", (unsigned)rc);
        fsFsClose(&sd);
        return rc;
    }
    u8 header[4] = {0};
    u64 got = 0;
    rc = fsFileRead(&source, 0, header, sizeof(header), 0, &got);
    fsFileClose(&source);
    if (R_FAILED(rc) || got != sizeof(header) || memcmp(header, "CIV7", 4) != 0) {
        snprintf(error, error_size, "backup is not a CIV7 save");
        fsFsClose(&sd);
        return 1;
    }

    rc = prepare_app_options(context, error, error_size);
    if (R_FAILED(rc)) {
        fsFsClose(&sd);
        return rc;
    }

    ensure_save_directories(context);
    fsFsDeleteFile(&context->fs, TMP_PATH);
    rc = copy_between_fs(&sd, entry->file, &context->fs, TMP_PATH,
                         progress, progress_ctx, error, error_size);
    if (R_SUCCEEDED(rc))
        rc = replace_temp_save(context, error, error_size);

    fsFsClose(&sd);
    return rc;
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
                  "A creates the autoloader save; X writes the manual-payload save.", 0);
        return;
    }

    // The version and the mode ride on the first detail line: a third line
    // would run into the separator and the note below it.
    char head[192];
    snprintf(head, sizeof(head), "XSTRIG.Civ7Save · %s", size);
    if (info->autoloader) {
        char version[160];
        if (info->version_known) {
            // The normal save is the default and needs no word; only the
            // manual payload is named.
            snprintf(version, sizeof(version), " · %s%s", info->version,
                     info->mode_known && info->mode_manual ? " · manual mode" : "");
        } else {
            snprintf(version, sizeof(version), " · version unknown");
        }
        const size_t used = strlen(head);
        if (used + 1 < sizeof(head))
            snprintf(head + used, sizeof(head) - used, "%s", version);
    }

    char detail[384];
    if (space[0])
        snprintf(detail, sizeof(detail), "%s\n%s", head, space);
    else
        snprintf(detail, sizeof(detail), "%s", head);

    if (info->autoloader) {
        const char *note;
        if (info->manual) {
            note = "Manual-payload save: Load Game, then send the payload on TCP 9026.";
        } else {
            note = "A overwrites this autoloader save. Y opens backups.";
        }
        set_state(state, UI_READY,
                  info->manual ? "Autoloader save (manual payload)" : "Autoloader save",
                  detail, note, 0);
    } else {
        char note[512];
        if (info->has_original_backup && info->backup_path[0]) {
            snprintf(note, sizeof(note),
                     "Original backup: SD:%s", info->backup_path);
        } else {
            snprintf(note, sizeof(note),
                     "A/X will ask to back up this save to SD before writing.");
        }
        set_state(state, UI_READY, "Regular Civ VII save", detail, note, 0);
    }
}

static void set_done(UiState *state, const SaveInfo *info, WriteMode mode) {
    state->save_exists = info->exists;
    state->save_is_autoloader = info->autoloader;
    state->save_is_manual = info->manual;
    state->has_original_backup = info->has_original_backup;

    char note[256];
    if (info->version_known) {
        snprintf(note, sizeof(note), "Version %s%s\nA returns to the save menu; + exits.",
                 info->version,
                 info->mode_known && info->mode_manual ? " · manual mode" : "");
    } else {
        snprintf(note, sizeof(note), "A returns to the save menu; + exits.");
    }

    if (mode == MODE_MANUAL) {
        char manual_note[320];
        snprintf(manual_note, sizeof(manual_note), "Development/debug only.\n%s", note);
        set_state(state, UI_DONE, "Manual payload save written",
                  "Load Game, then send tcp-payload.js to the console IP:9026.",
                  manual_note, 1000);
    } else {
        set_state(state, UI_DONE, "Autoloader save written",
                  "Launch Civ VII and choose Load Game.",
                  note, 1000);
    }
}

static void set_error(UiState *state, const char *title, const char *detail) {
    set_state(state, UI_ERROR, title, detail,
              "Press A to return to the save menu. + exits.", 0);
}

static void set_no_title(UiState *state, const char *detail) {
    set_state(state, UI_NO_TITLE, "Civ VII save not accessible", detail,
              "If this is not a title override, hold R on a game in hbmenu. "
              "Otherwise the FS error above is the cause.", 0);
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
            char detail[384];
            snprintf(detail, sizeof(detail),
                     "Could not open or create save data for this user.\n"
                     "%s\n\n"
                     "If this is not a title override, hold R on a game\n"
                     "tile in hbmenu, then choose this file.",
                     error);
            set_no_title(state, detail);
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

    SaveInfo updated = {0};
    char inspect_error[256] = {0};
    Result verify_rc = inspect_save(context, &updated, inspect_error,
                                    sizeof(inspect_error));
    const bool mode_matches = updated.mode_known &&
        updated.manual == (mode == MODE_MANUAL);
    if (R_FAILED(verify_rc) || !updated.exists || !updated.autoloader ||
        updated.size != image_size || !mode_matches) {
        char detail[384];
        if (R_FAILED(verify_rc)) {
            snprintf(detail, sizeof(detail),
                     "The save was written but could not be read back.\n%s",
                     inspect_error);
        } else {
            snprintf(detail, sizeof(detail),
                     "The save on the FS does not match the image just written.\n"
                     "size=%llu expected=%u autoloader=%d mode_known=%d manual=%d",
                     (unsigned long long)updated.size, (unsigned)image_size,
                     updated.autoloader ? 1 : 0, updated.mode_known ? 1 : 0,
                     updated.manual ? 1 : 0);
        }
        set_error(state, "Save verification failed", detail);
        present(display, ui, state);
        return;
    }

    *info = updated;
    set_done(state, info, mode);
    present(display, ui, state);
}

typedef enum {
    NAV_NONE,
    NAV_UP,
    NAV_DOWN,
    NAV_LEFT,
    NAV_RIGHT,
} NavDir;

typedef struct {
    NavDir dir;
    u64 next;
    u64 freq;
} StickNav;

static NavDir stick_direction(const PadState *pad) {
    const HidAnalogStickState left = padGetStickPos(pad, 0);
    const HidAnalogStickState right = padGetStickPos(pad, 1);
    const s32 left_mag = (left.x < 0 ? -left.x : left.x) +
                         (left.y < 0 ? -left.y : left.y);
    const s32 right_mag = (right.x < 0 ? -right.x : right.x) +
                          (right.y < 0 ? -right.y : right.y);
    const HidAnalogStickState stick = left_mag >= right_mag ? left : right;
    const s32 ax = stick.x < 0 ? -stick.x : stick.x;
    const s32 ay = stick.y < 0 ? -stick.y : stick.y;
    const s32 deadzone = 10000;

    if (ax < deadzone && ay < deadzone)
        return NAV_NONE;
    if (ax > ay)
        return stick.x > 0 ? NAV_RIGHT : NAV_LEFT;
    return stick.y > 0 ? NAV_UP : NAV_DOWN;
}

static NavDir nav_direction(const PadState *pad, StickNav *nav, u64 down) {
    if (down & (HidNpadButton_A | HidNpadButton_B | HidNpadButton_X |
                HidNpadButton_Y | HidNpadButton_Plus)) {
        nav->dir = NAV_NONE;
        return NAV_NONE;
    }

    NavDir button = NAV_NONE;
    if (down & HidNpadButton_Up)
        button = NAV_UP;
    else if (down & HidNpadButton_Down)
        button = NAV_DOWN;
    else if (down & HidNpadButton_Left)
        button = NAV_LEFT;
    else if (down & HidNpadButton_Right)
        button = NAV_RIGHT;

    if (button != NAV_NONE) {
        nav->dir = NAV_NONE;
        return button;
    }

    if (!nav->freq)
        nav->freq = armGetSystemTickFreq() ? armGetSystemTickFreq() : 19200000ULL;

    const NavDir direction = stick_direction(pad);
    const u64 now = svcGetSystemTick();
    if (direction != nav->dir) {
        nav->dir = direction;
        if (direction != NAV_NONE) {
            nav->next = now + nav->freq * 350 / 1000;
            return direction;
        }
        return NAV_NONE;
    }

    if (direction != NAV_NONE && now >= nav->next) {
        nav->next = now + nav->freq * 100 / 1000;
        return direction;
    }
    return NAV_NONE;
}

static void start_write_or_prompt(SaveContext *context, bool *have_session,
                                  SaveInfo *info, UiState *state,
                                  Display *display, Ui *ui, WriteMode mode,
                                  const AccountUid *uid, WriteMode *pending_mode) {
    if (info->exists && !info->autoloader && !info->has_original_backup) {
        *pending_mode = mode;
        set_state(state, UI_CONFIRM_BACKUP, "Back up original save?",
                  "This is a regular Civ VII save. Back it up to the SD card before writing?",
                  "A backs up to SD:/Civ-Autoloader-S2/<timestamp>/XSTRIG.Civ7Save.\n"
                  "X writes without a backup.", 0);
        present(display, ui, state);
        return;
    }

    run_action(context, have_session, info, state, display, ui, mode, uid);
}

static void fill_backup_state(UiState *state, const BackupList *list, int selected) {
    set_state(state, UI_BACKUPS, "Backups", "", "", 0);
    state->backup_count = list->count > UI_MAX_BACKUPS ? UI_MAX_BACKUPS : list->count;
    if (selected < 0)
        selected = state->backup_count ? 1 : 0;
    if (selected > state->backup_count)
        selected = state->backup_count;
    if (selected < 0)
        selected = 0;
    state->backup_selected = selected;
    for (int index = 0; index < state->backup_count; ++index) {
        snprintf(state->backups[index].when, sizeof(state->backups[index].when),
                 "%s", list->entries[index].when);
        snprintf(state->backups[index].size, sizeof(state->backups[index].size),
                 "%s", list->entries[index].size);
        snprintf(state->backups[index].version, sizeof(state->backups[index].version),
                 "%s", list->entries[index].version);
        snprintf(state->backups[index].mode, sizeof(state->backups[index].mode),
                 "%s", list->entries[index].mode);
        state->backups[index].version_known = list->entries[index].version_known;
    }
}

static bool show_backups(BackupList *list, UiState *state, Display *display, Ui *ui,
                         int selected, char *error, size_t error_size) {
    Result rc = backup_list_load(list, error, error_size);
    if (R_FAILED(rc)) {
        set_error(state, "Backup list failed", error);
        present(display, ui, state);
        return false;
    }
    fill_backup_state(state, list, selected);
    present(display, ui, state);
    return true;
}

static void refresh_footer_storage(UiState *state, BackupList *list) {
    char error[128] = {0};
    backup_list_load(list, error, sizeof(error));

    s64 free_space = 0;
    s64 total_space = 0;
    bool free_valid = false;
    bool total_valid = false;

    FsFileSystem sd = {0};
    if (R_SUCCEEDED(fsOpenSdCardFileSystem(&sd))) {
        if (R_SUCCEEDED(fsFsGetFreeSpace(&sd, "/", &free_space)) && free_space >= 0)
            free_valid = true;
        if (R_SUCCEEDED(fsFsGetTotalSpace(&sd, "/", &total_space)) && total_space >= 0)
            total_valid = true;
        fsFsClose(&sd);
    }

    char free_text[32] = "?";
    char total_text[32] = "?";
    if (free_valid)
        format_size((u64)free_space, free_text, sizeof(free_text));
    if (total_valid)
        format_size((u64)total_space, total_text, sizeof(total_text));

    char space[80];
    if (free_valid && total_valid)
        snprintf(space, sizeof(space), "SD: %s free / %s total", free_text, total_text);
    else if (free_valid)
        snprintf(space, sizeof(space), "SD: %s free", free_text);
    else if (total_valid)
        snprintf(space, sizeof(space), "SD: %s total", total_text);
    else
        snprintf(space, sizeof(space), "SD: unavailable");

    snprintf(state->storage, sizeof(state->storage), "%s · %d backup%s",
             space, list->total, list->total == 1 ? "" : "s");
}

static int user_index_for_uid(const UserAccounts *users, const AccountUid *uid) {
    for (int index = 0; index < users->count; ++index) {
        if (memcmp(&users->entries[index].uid, uid, sizeof(*uid)) == 0)
            return index;
    }
    return 0;
}

static bool ui_select_user(UiState *state, const UserAccounts *users,
                           Display *display, Ui *ui, PadState *pad, int initial) {
    fill_user_state(state, users, initial);
    present(display, ui, state);

    StickNav nav_state = {0};
    while (appletMainLoop()) {
        padUpdate(pad);
        const u64 down = padGetButtonsDown(pad);
        const NavDir nav = nav_direction(pad, &nav_state, down);

        if (down & (HidNpadButton_Plus | HidNpadButton_B))
            return false;

        if (state->user_count > 0 && nav != NAV_NONE) {
            int selected = state->user_selected;
            if (nav == NAV_UP || nav == NAV_LEFT)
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
                printf("Launch this NRO as a title override of a game.\n");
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

    BackupList backups = {0};
    const bool storage_fs = R_SUCCEEDED(fsInitialize());
    refresh_footer_storage(&state, &backups);
    if (storage_fs)
        fsExit();

    if (!ui_select_user(&state, &users, &display, &ui, &pad, 0)) {
        accountExit();
        if (time_ready)
            timeExit();
        ui_close(&ui);
        framebufferClose(&display.fb);
        return 0;
    }

    AccountUid selected_uid = users.entries[state.user_selected].uid;
    snprintf(state.user_name, sizeof(state.user_name), "%s",
             users.entries[state.user_selected].name);

    open_and_inspect(&context, &have_session, &info, &state, &display, &ui, &selected_uid);

    WriteMode pending_mode = MODE_AUTOLOADER;
    int pending_backup = -1;
    char action_error[256] = {0};
    StickNav nav_state = {0};

    while (appletMainLoop()) {
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad);
        const NavDir nav = nav_direction(&pad, &nav_state, down);

        if (down & HidNpadButton_Plus)
            break;

        if (state.screen == UI_NO_TITLE) {
            svcSleepThread(16 * 1000 * 1000);
            continue;
        }

        switch (state.screen) {
        case UI_READY:
            if (down & (HidNpadButton_A | HidNpadButton_X | HidNpadButton_Y)) {
                if (!have_session) {
                    if (!open_and_inspect(&context, &have_session, &info, &state,
                                          &display, &ui, &selected_uid))
                        break;
                }
            }
            if (down & HidNpadButton_A) {
                start_write_or_prompt(&context, &have_session, &info, &state,
                                      &display, &ui, MODE_AUTOLOADER,
                                      &selected_uid, &pending_mode);
            } else if (down & HidNpadButton_X) {
                start_write_or_prompt(&context, &have_session, &info, &state,
                                      &display, &ui, MODE_MANUAL,
                                      &selected_uid, &pending_mode);
            } else if (down & HidNpadButton_Y) {
                if (show_backups(&backups, &state, &display, &ui, -1,
                                 action_error, sizeof(action_error))) {
                    refresh_footer_storage(&state, &backups);
                    present(&display, &ui, &state);
                }
            } else if (down & HidNpadButton_B) {
                refresh_footer_storage(&state, &backups);
                const int current = user_index_for_uid(&users, &selected_uid);
                if (ui_select_user(&state, &users, &display, &ui, &pad, current)) {
                    if (have_session) {
                        save_context_close(&context);
                        have_session = false;
                    }
                    selected_uid = users.entries[state.user_selected].uid;
                    snprintf(state.user_name, sizeof(state.user_name), "%s",
                             users.entries[state.user_selected].name);
                    open_and_inspect(&context, &have_session, &info, &state,
                                     &display, &ui, &selected_uid);
                } else {
                    set_ready(&state, &info);
                    present(&display, &ui, &state);
                }
            }
            break;

        case UI_DONE:
            // The result screen is not a write screen. In particular, A must
            // not silently overwrite a manual payload save with the normal
            // autoloader image: the old shared handler did exactly that when
            // the user pressed A to acknowledge the result.
            if (down & HidNpadButton_A) {
                if (!have_session) {
                    if (!open_and_inspect(&context, &have_session, &info, &state,
                                          &display, &ui, &selected_uid))
                        break;
                }
                set_ready(&state, &info);
                present(&display, &ui, &state);
            } else if (down & HidNpadButton_Y) {
                if (show_backups(&backups, &state, &display, &ui, -1,
                                 action_error, sizeof(action_error))) {
                    refresh_footer_storage(&state, &backups);
                    present(&display, &ui, &state);
                }
            } else if (down & HidNpadButton_B) {
                refresh_footer_storage(&state, &backups);
                const int current = user_index_for_uid(&users, &selected_uid);
                if (ui_select_user(&state, &users, &display, &ui, &pad, current)) {
                    if (have_session) {
                        save_context_close(&context);
                        have_session = false;
                    }
                    selected_uid = users.entries[state.user_selected].uid;
                    snprintf(state.user_name, sizeof(state.user_name), "%s",
                             users.entries[state.user_selected].name);
                    open_and_inspect(&context, &have_session, &info, &state,
                                     &display, &ui, &selected_uid);
                } else {
                    set_ready(&state, &info);
                    present(&display, &ui, &state);
                }
            }
            break;

        case UI_ERROR:
            if (down & HidNpadButton_A) {
                if (have_session) {
                    save_context_close(&context);
                    have_session = false;
                }
                open_and_inspect(&context, &have_session, &info, &state,
                                 &display, &ui, &selected_uid);
            }
            break;

        case UI_CONFIRM_BACKUP: {
            if (down & HidNpadButton_A) {
                set_state(&state, UI_BUSY, "Backing up original save",
                          "SD:/Civ-Autoloader-S2/<timestamp>/XSTRIG.Civ7Save",
                          "The original is preserved before the save is written.", 0);
                present(&display, &ui, &state);

                UiProgress progress = {&display, &ui, &state};
                Result rc = backup_original(&context, &info, ui_progress, &progress,
                                            action_error, sizeof(action_error));
                if (R_FAILED(rc)) {
                    set_error(&state, "Original save backup failed", action_error);
                    present(&display, &ui, &state);
                    break;
                }
                run_action(&context, &have_session, &info, &state, &display, &ui,
                           pending_mode, &selected_uid);
            } else if (down & HidNpadButton_X) {
                run_action(&context, &have_session, &info, &state, &display, &ui,
                           pending_mode, &selected_uid);
            } else if (down & HidNpadButton_B) {
                set_ready(&state, &info);
                present(&display, &ui, &state);
            }
            break;
        }

        case UI_BACKUPS:
            if (nav != NAV_NONE) {
                int selected = state.backup_selected;
                const int total = state.backup_count + 1;
                if (nav == NAV_UP || nav == NAV_LEFT)
                    selected = (selected + total - 1) % total;
                else
                    selected = (selected + 1) % total;
                fill_backup_state(&state, &backups, selected);
                present(&display, &ui, &state);
            } else if (down & HidNpadButton_A) {
                if (state.backup_selected == 0) {
                    if (!info.exists) {
                        set_error(&state, "No save to back up",
                                  "There is no XSTRIG.Civ7Save for this user.");
                        present(&display, &ui, &state);
                        break;
                    }
                    set_state(&state, UI_BUSY, "Creating backup",
                              "SD:/Civ-Autoloader-S2/<timestamp>/XSTRIG.Civ7Save",
                              "The current save is copied to the SD card.", 0);
                    present(&display, &ui, &state);

                    UiProgress progress = {&display, &ui, &state};
                    Result rc = backup_original(&context, &info, ui_progress, &progress,
                                                action_error, sizeof(action_error));
                    if (R_FAILED(rc)) {
                        set_error(&state, "Backup failed", action_error);
                        present(&display, &ui, &state);
                    } else {
                        show_backups(&backups, &state, &display, &ui, 1,
                                     action_error, sizeof(action_error));
                        refresh_footer_storage(&state, &backups);
                        present(&display, &ui, &state);
                    }
                } else {
                    pending_backup = state.backup_selected - 1;
                    const BackupEntry *backup = &backups.entries[pending_backup];
                    char detail[256];
                    if (backup->version_known) {
                        if (backup->mode[0])
                            snprintf(detail, sizeof(detail), "%s · %s · %s · %s",
                                     backup->when, backup->version, backup->mode,
                                     backup->size);
                        else
                            snprintf(detail, sizeof(detail), "%s · %s · %s",
                                     backup->when, backup->version, backup->size);
                    } else {
                        snprintf(detail, sizeof(detail), "%s · %s · %s",
                                 backup->when, backup->mode, backup->size);
                    }
                    set_state(&state, UI_CONFIRM_RESTORE, "Restore this backup?",
                              detail, "This replaces the current Civ VII save.",
                              0);
                    present(&display, &ui, &state);
                }
            } else if (down & HidNpadButton_X) {
                if (state.backup_selected > 0) {
                    pending_backup = state.backup_selected - 1;
                    const BackupEntry *backup = &backups.entries[pending_backup];
                    set_state(&state, UI_CONFIRM_DELETE, "Delete this backup?",
                              backup->when, "The SD backup is removed permanently.",
                              0);
                    present(&display, &ui, &state);
                }
            } else if (down & HidNpadButton_B) {
                set_ready(&state, &info);
                present(&display, &ui, &state);
            }
            break;

        case UI_CONFIRM_RESTORE:
            if (down & HidNpadButton_A) {
                if (pending_backup < 0 || pending_backup >= backups.count) {
                    set_error(&state, "Restore failed", "Backup is no longer available.");
                    present(&display, &ui, &state);
                    break;
                }
                const BackupEntry *backup = &backups.entries[pending_backup];
                set_state(&state, UI_BUSY, "Restoring backup",
                          backup->when, "The selected backup replaces the current save.", 0);
                present(&display, &ui, &state);

                UiProgress progress = {&display, &ui, &state};
                Result rc = restore_backup(&context, backup, ui_progress, &progress,
                                           action_error, sizeof(action_error));
                if (R_FAILED(rc)) {
                    set_error(&state, "Restore failed", action_error);
                    present(&display, &ui, &state);
                    break;
                }

                SaveInfo updated = {0};
                char inspect_error[256] = {0};
                if (R_FAILED(inspect_save(&context, &updated, inspect_error,
                                          sizeof(inspect_error)))) {
                    updated = info;
                    updated.exists = true;
                }
                info = updated;
                info.has_original_backup = false;
                info.backup_path[0] = 0;

                state.save_exists = info.exists;
                state.save_is_autoloader = info.autoloader;
                state.save_is_manual = info.manual;
                state.has_original_backup = false;
                set_state(&state, UI_DONE, "Backup restored",
                          "Launch Civ VII and choose Load Game.",
                          "The current save was replaced by the selected backup.", 1000);
                present(&display, &ui, &state);
            } else if (down & HidNpadButton_B) {
                fill_backup_state(&state, &backups, state.backup_selected);
                present(&display, &ui, &state);
            }
            break;

        case UI_CONFIRM_DELETE:
            if (down & HidNpadButton_A) {
                if (pending_backup < 0 || pending_backup >= backups.count) {
                    set_error(&state, "Delete failed", "Backup is no longer available.");
                    present(&display, &ui, &state);
                    break;
                }
                set_state(&state, UI_BUSY, "Deleting backup",
                          backups.entries[pending_backup].when,
                          "The SD backup is being removed.", 0);
                present(&display, &ui, &state);

                const BackupEntry deleted = backups.entries[pending_backup];
                Result rc = backup_delete(&deleted,
                                          action_error, sizeof(action_error));
                if (R_FAILED(rc)) {
                    set_error(&state, "Delete failed", action_error);
                    present(&display, &ui, &state);
                    break;
                }
                if (info.backup_path[0] &&
                    strcmp(info.backup_path, deleted.file) == 0) {
                    info.backup_path[0] = 0;
                    info.has_original_backup = false;
                    state.has_original_backup = false;
                }
                show_backups(&backups, &state, &display, &ui,
                             state.backup_selected, action_error,
                             sizeof(action_error));
                refresh_footer_storage(&state, &backups);
                present(&display, &ui, &state);
            } else if (down & HidNpadButton_B) {
                fill_backup_state(&state, &backups, state.backup_selected);
                present(&display, &ui, &state);
            }
            break;

        default:
            break;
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
