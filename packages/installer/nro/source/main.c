// civ-autoloader installer for kaiHEN.
//
// Writes the Civ VII autoloader save (built by tools/make_save.mjs and embedded
// as data/autoloader-save.bin) into the game's save data. Launch it from
// hbmenu as a title override of Civ VII: the process then holds Civ VII's
// program ID, which is what fs checks before it hands over the save FS.
#include <switch.h>
#include <stdio.h>
#include <string.h>

#include "autoloader-save_bin.h"

// Civilization VII (Nintendo Switch) base title. Updates share its save data.
#define CIV7_TITLE_ID 0x0100C3601518C000ULL
#define SAVE_PATH "/saves/Single/XSTRIG.Civ7Save"
#define SAVE_DIR "/saves/Single"
#define CHUNK 0x10000

static PadState g_pad;

static void wait_for_exit(void) {
    consoleUpdate(NULL);

    while (appletMainLoop()) {
        padUpdate(&g_pad);
        u64 keys = padGetButtonsDown(&g_pad);

        if (keys & (HidNpadButton_A | HidNpadButton_Plus)) {
            break;
        }

        consoleUpdate(NULL);
    }

    consoleExit(NULL);
}

int main(int argc, char **argv) {
    consoleInit(NULL);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&g_pad);
    printf("civ-autoloader installer\n");
    printf("save image: %zu bytes\n\n", autoloader_save_bin_size);

    Result rc = fsInitialize();

    if (R_FAILED(rc)) {
        printf("fsInitialize failed: 0x%x\n", rc);
        wait_for_exit();
        return 1;
    }

    AccountUid uid = {0};
    rc = accountInitialize(AccountServiceType_Application);

    if (R_SUCCEEDED(rc)) {
        rc = accountGetPreselectedUser(&uid);
    }

    if (R_FAILED(rc)) {
        printf("no user for the save data: 0x%x\n", rc);
        wait_for_exit();
        return 1;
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
        printf("open Civ VII save failed: 0x%x\n", rc);
        printf("Launch this NRO as a title override of Civ VII:\n");
        printf("hold R on Civ VII in hbmenu, then pick this file.\n");
        wait_for_exit();
        return 1;
    }

    // The game creates the directory; a fresh profile may not have it yet.
    fsFsCreateDirectory(&saveFs, SAVE_DIR);
    fsFsDeleteFile(&saveFs, SAVE_PATH);

    rc = fsFsCreateFile(&saveFs, SAVE_PATH, autoloader_save_bin_size, 0);

    if (R_FAILED(rc)) {
        printf("create save failed: 0x%x\n", rc);
        fsFsClose(&saveFs);
        wait_for_exit();
        return 1;
    }

    FsFile file = {0};
    rc = fsFsOpenFile(&saveFs, SAVE_PATH, FsOpenMode_Write, &file);

    if (R_FAILED(rc)) {
        printf("open save for writing failed: 0x%x\n", rc);
        fsFsClose(&saveFs);
        wait_for_exit();
        return 1;
    }

    u32 offset = 0;

    while (offset < autoloader_save_bin_size) {
        u32 part = autoloader_save_bin_size - offset;

        if (part > CHUNK) {
            part = CHUNK;
        }

        rc = fsFileWrite(&file, offset,
                         autoloader_save_bin + offset, part,
                         FsWriteOption_Flush);

        if (R_FAILED(rc)) {
            printf("\nwrite at %u failed: 0x%x\n", offset, rc);
            fsFileClose(&file);
            fsFsClose(&saveFs);
            wait_for_exit();
            return 1;
        }

        offset += part;
        printf("\rwriting %u/%zu", offset, autoloader_save_bin_size);
        consoleUpdate(NULL);
    }

    fsFileFlush(&file);
    fsFileClose(&file);

    rc = fsFsCommit(&saveFs);

    if (R_FAILED(rc)) {
        printf("\ncommit failed: 0x%x\n", rc);
        fsFsClose(&saveFs);
        wait_for_exit();
        return 1;
    }

    fsFsClose(&saveFs);
    printf("\n\nSave written. Launch Civ VII and choose Load Game.\n");

    wait_for_exit();
    return 0;
}
