/* Saves through the PSP's own save utility (savegame.h), as a retail PSP game does: the system's Save / Load
 * screens (they cover the whole screen with their own background), with the EBOOT's ICON0 and PIC1 on each save,
 * so the slots and the XMB's Saved Data Utility show the game's art. */
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspiofilemgr.h>
#include <psputility.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "savegame.h"

SaveGame savegame;
_Static_assert(sizeof(SaveGame) == 512, "The save is 512 bytes (version 3); version 1's 80 and 2's 128 still load");
_Static_assert(__builtin_offsetof(SaveGame, cleared_hi) == 128, "Version 3 only adds after version 2's bytes");
_Static_assert(__builtin_offsetof(SaveGame, skills) == 254, "Version 3's own fields fill 128-253");
_Static_assert(__builtin_offsetof(SaveGame, reserved3) == 287, "The skills and Devil Trigger take 254-286 (old saves: 0)");
_Static_assert(__builtin_offsetof(SaveGame, rank) == SAVEGAME_V1_SIZE, "Version 2 only adds after version 1's bytes");
int savegame_auto;   /* tests: the utility's AUTOSAVE / AUTOLOAD on slot 0000, no dialog to answer */
int savegame_last_start, savegame_last_result;   /* the utility's last InitStart and result, for the test report */
void *savegame_draw_buffer;   /* the draw buffer after the dialog's last flip, for callers that track it */

#define GAME_NAME "DMC3PORTABLE"   /* the utility's gameName: 12 characters, the folder prefix in PSP/SAVEDATA */
#define DATA_FILE "DATA.BIN"
static const char *const TITLE = "Devil May Cry 3 Portable";
static char save_names[][20] = {"0000", "0001", "0002", "0003", "0004", "0005", "0006", "0007", ""};

static char pbp_path[320];
static unsigned int pic1_offset, pic1_size;   /* the EBOOT's PIC1, read when a dialog opens (not kept in RAM) */
static void *icon0;
static int icon0_size;
static unsigned int __attribute__((aligned(16))) list[1024];
static SaveGame io_buffer;
static char new_data_title[] = "New Saved Data";
static PspUtilitySavedataListSaveNewData new_data;

/* The EBOOT's PIC1 (480 x 272), for the save's own background; NULL if there's none or no memory. */
static void *pic1_read(void) {
    void *data;
    SceUID fd;
    if (!pic1_size || pic1_size > 512 * 1024) return NULL;
    data = malloc(pic1_size);
    if (!data) return NULL;
    fd = sceIoOpen(pbp_path, PSP_O_RDONLY, 0);
    if (fd < 0 || sceIoLseek32(fd, (int)pic1_offset, PSP_SEEK_SET) != (int)pic1_offset || sceIoRead(fd, data, (SceSize)pic1_size) != (int)pic1_size) {
        if (fd >= 0) sceIoClose(fd);
        free(data);
        return NULL;
    }
    sceIoClose(fd);
    return data;
}

void savegame_clear(void) {
    memset(&savegame, 0, sizeof savegame);
    memcpy(savegame.magic, "D3PS", 4);
    savegame.version = SAVEGAME_VERSION;
    savegame.last_mission = 1;
    savegame.last_difficulty = 1;
    savegame.turbo = 1;
}

/* The save's art: the EBOOT's own ICON0, read once, and where its PIC1 is (PBP header: "\0PBP", version, then the
 * offsets of PARAM.SFO, ICON0, ICON1, PIC0, PIC1, SND0, DATA.PSP, DATA.PSAR). */
void savegame_init(const char *game_dir) {
    unsigned int header[10];
    SceUID fd;
    savegame_clear();
    snprintf(pbp_path, sizeof pbp_path, "%sEBOOT.PBP", game_dir);
    fd = sceIoOpen(pbp_path, PSP_O_RDONLY, 0);
    if (fd < 0) return;
    if (sceIoRead(fd, header, sizeof header) == (int)sizeof header && header[0] == 0x50425000u) {
        if (header[4] > header[3]) {
            icon0_size = (int)(header[4] - header[3]);
            icon0 = icon0_size < 256 * 1024 ? malloc((size_t)icon0_size) : NULL;
            if (icon0 && (sceIoLseek32(fd, (int)header[3], PSP_SEEK_SET) != (int)header[3] || sceIoRead(fd, icon0, icon0_size) != icon0_size)) {
                free(icon0); icon0 = NULL;
            }
        }
        if (header[7] > header[6]) { pic1_offset = header[6]; pic1_size = header[7] - header[6]; }
    }
    sceIoClose(fd);
}

static unsigned int *cleared_of(int mode) {
    if (mode < 0 || mode >= SAVEGAME_MODES) mode = 1;
    return mode < 2 ? &savegame.cleared[mode] : &savegame.cleared_hi[mode - 2];
}
static unsigned char *ranks_of(int mode) {
    if (mode < 0 || mode >= SAVEGAME_MODES) mode = 1;
    return mode < 2 ? savegame.rank[mode] : savegame.rank_hi[mode - 2];
}
unsigned int savegame_cleared(int mode) { return *cleared_of(mode); }

int savegame_missions_cleared(void) {
    unsigned int m = 0;
    int k;
    for (k = 0; k < SAVEGAME_MODES; ++k) m |= *cleared_of(k);
    int n = 0;
    for (; m; m &= m - 1) ++n;
    return n;
}

unsigned int savegame_available_missions(int difficulty) {
    unsigned int cleared = *cleared_of(difficulty);
    unsigned int story_mask = (1u << SAVEGAME_STORY_MISSIONS) - 1u;
    /* Keep old clears replayable, including saves made when Mission Select was unrestricted. */
    return (1u | cleared | (cleared << 1)) & story_mask;
}

void savegame_record_clear(int mission, int difficulty, unsigned int equipment) {
    if (mission < 1 || mission > SAVEGAME_STORY_MISSIONS) return;
    *cleared_of(difficulty) |= 1u << (mission - 1);
    savegame.got |= equipment;
    savegame.last_mission = (unsigned char)(mission < SAVEGAME_STORY_MISSIONS ? mission + 1 : mission);
    savegame.last_difficulty = (unsigned char)(difficulty & 1);
    savegame.last_mode = (unsigned char)difficulty;
}

int savegame_best_rank(int mission, int difficulty) {
    if (mission < 1 || mission > SAVEGAME_STORY_MISSIONS) return -1;
    return (int)ranks_of(difficulty)[mission - 1] - 1;
}

void savegame_record_rank(int mission, int difficulty, int rank) {
    if (mission < 1 || mission > SAVEGAME_STORY_MISSIONS || rank < 0 || rank > 5) return;
    if (rank + 1 > ranks_of(difficulty)[mission - 1]) ranks_of(difficulty)[mission - 1] = (unsigned char)(rank + 1);
}

void savegame_play_tick(float seconds) {
    static float carry;
    carry += seconds;
    if (carry >= 1.0f) {
        unsigned int whole = (unsigned int)carry;
        carry -= (float)whole;
        if (savegame.play_seconds < 0xffffffffu - whole) savegame.play_seconds += whole;
    }
}

static void dialog_common(SceUtilitySavedataParam *p, PspUtilitySavedataMode mode) {
    int language = PSP_SYSTEMPARAM_LANGUAGE_ENGLISH, swap = PSP_UTILITY_ACCEPT_CROSS;
    memset(p, 0, sizeof *p);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &language);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_UNKNOWN, &swap);   /* the X / O swap */
    p->base.size = sizeof *p;
    p->base.language = language;
    p->base.buttonSwap = swap;
    p->base.graphicsThread = 0x11;
    p->base.accessThread = 0x13;
    p->base.fontThread = 0x12;
    p->base.soundThread = 0x10;
    p->mode = mode;
    p->overwrite = 1;
    p->focus = mode == PSP_UTILITY_SAVEDATA_LISTSAVE ? PSP_UTILITY_SAVEDATA_FOCUS_LATEST : PSP_UTILITY_SAVEDATA_FOCUS_LATEST;
    strcpy(p->gameName, GAME_NAME);
    strcpy(p->saveName, "0000");
    p->saveNameList = save_names;
    strcpy(p->fileName, DATA_FILE);
    p->dataBuf = &io_buffer;
    p->dataBufSize = sizeof io_buffer;
    p->dataSize = sizeof io_buffer;
    strcpy(p->key, "");
    /* No key, so say so: this struct is the 1536-byte kind, where secure version 0 (the memset's) asks for an
     * encrypted save and a real PSP refuses a keyless one with SAVE_PARAM (0x80110388). PPSSPP 2.0 does too;
     * 1.17 let it through. 1 is the plain save. */
    p->secureVersion = 1;
}

/* Pump the dialog to the end; returns its result (0: done). */
static int run_dialog(SceUtilitySavedataParam *p) {
    int done = 0;
    int start = sceUtilitySavedataInitStart(p);
    savegame_last_start = start;
    savegame_last_result = 0x7fffffff;
    if (start < 0) return -1;
    while (!done) {
        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xff000000u);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        sceGuFinish();
        sceGuSync(0, 0);
        switch (sceUtilitySavedataGetStatus()) {
        case PSP_UTILITY_DIALOG_VISIBLE: sceUtilitySavedataUpdate(1); break;
        case PSP_UTILITY_DIALOG_QUIT: sceUtilitySavedataShutdownStart(); break;
        case PSP_UTILITY_DIALOG_NONE: done = 1; break;
        default: break;
        }
        sceDisplayWaitVblankStart();
        savegame_draw_buffer = sceGuSwapBuffers();
    }
    savegame_last_result = p->base.result;
    return p->base.result;
}

/* What the slot list and the XMB's Saved Data Utility show for a save: the game's title, a heading and up to four
 * lines of detail, as retail games fill them (where the player is, play time, progress). */
int savegame_save_dialog(void) {
    SceUtilitySavedataParam p;
    void *pic1;
    int ok;
    unsigned int t = savegame.play_seconds;
    dialog_common(&p, savegame_auto ? PSP_UTILITY_SAVEDATA_AUTOSAVE : PSP_UTILITY_SAVEDATA_LISTSAVE);
    io_buffer = savegame;
    strncpy(p.sfoParam.title, TITLE, sizeof p.sfoParam.title - 1);
    snprintf(p.sfoParam.savedataTitle, sizeof p.sfoParam.savedataTitle, "Mission %d  %s", savegame.last_mission,
             savegame.last_difficulty ? "Normal" : "Easy");
    snprintf(p.sfoParam.detail, sizeof p.sfoParam.detail,
             "Missions cleared: %d / %d\nPlay time: %u:%02u:%02u\nRed Orbs: %d\nBloody Palace: Level %d",
             savegame_missions_cleared(), SAVEGAME_STORY_MISSIONS, t / 3600u, t / 60u % 60u, t % 60u,
             savegame.red_orbs, savegame.bp_best);
    p.sfoParam.parentalLevel = 1;
    if (icon0) { p.icon0FileData.buf = icon0; p.icon0FileData.bufSize = (SceSize)icon0_size; p.icon0FileData.size = (SceSize)icon0_size; }
    pic1 = pic1_read();   /* the save's background, in the slot list and the XMB */
    if (pic1) { p.pic1FileData.buf = pic1; p.pic1FileData.bufSize = (SceSize)pic1_size; p.pic1FileData.size = (SceSize)pic1_size; }
    /* The list's "New Saved Data" entry, with the game's icon, as retail games show it. */
    memset(&new_data, 0, sizeof new_data);
    new_data.title = new_data_title;
    if (icon0) { new_data.icon0.buf = icon0; new_data.icon0.bufSize = (SceSize)icon0_size; new_data.icon0.size = (SceSize)icon0_size; }
    p.newData = &new_data;
    ok = run_dialog(&p) == 0;
    free(pic1);
    return ok;
}

int savegame_load_dialog(void) {
    SceUtilitySavedataParam p;
    dialog_common(&p, savegame_auto ? PSP_UTILITY_SAVEDATA_AUTOLOAD : PSP_UTILITY_SAVEDATA_LISTLOAD);
    memset(&io_buffer, 0, sizeof io_buffer);
    if (run_dialog(&p) != 0) return 0;
    if (memcmp(io_buffer.magic, "D3PS", 4) || io_buffer.version < 1u || io_buffer.version > SAVEGAME_VERSION) return 0;
    if (io_buffer.version == 1u)   /* its 80 bytes read; what version 2 adds starts empty */
        memset((unsigned char *)&io_buffer + SAVEGAME_V1_SIZE, 0, sizeof io_buffer - SAVEGAME_V1_SIZE);
    if (io_buffer.version <= 2u) {   /* 128 bytes: version 3's start empty, its unlocks rebuilt from what was cleared */
        memset((unsigned char *)&io_buffer + 128, 0, sizeof io_buffer - 128);
        io_buffer.last_mode = (unsigned char)(io_buffer.last_difficulty & 1);
    }
    io_buffer.version = SAVEGAME_VERSION;
    savegame = io_buffer;
    return 1;
}
