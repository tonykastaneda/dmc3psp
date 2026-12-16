#ifndef DMC3PSP_TESTROOM_SAVEGAME_H
#define DMC3PSP_TESTROOM_SAVEGAME_H

/* Progress on the memory stick through the PSP's own save utility (sceUtilitySavedata): its list of slots, with the
 * port's icon (the EBOOT's ICON0), a title and a line of detail, as the game's save screen lists its slots. What's
 * kept is what the game's save struct keeps that the port has (docs/SHOP.md "Save / session struct"): missions
 * cleared per difficulty, Red Orbs, the shop's items held and times bought, Blue Orb fragments, the Devil Arms and
 * styles got, the Bloody Palace's best level and each mission's best result rank. */
typedef struct {
    char magic[4];               /* "D3PS" */
    unsigned int version;        /* SAVEGAME_VERSION */
    unsigned int cleared[2];     /* Easy, Normal: bit m-1 for mission m */
    int red_orbs;
    unsigned char owned[8], bought[8];
    unsigned char blue_fragments, last_mission, last_difficulty, turbo;
    unsigned int got;            /* player_owned bits got in play (player.h OWN_*) */
    int bp_best;
    unsigned int play_seconds;   /* time in missions, for the save's detail (was reserved[0]: old saves read 0) */
    unsigned int style_xp[4];
    unsigned char gun_upgrades[5], has_progress;  /* occupies former reserved bytes */
    unsigned char adjudicators[2];  /* the combat adjudicators beaten, bit n for the one holding fragment n (old saves: 0) */
    unsigned char reserved[4];
    /* Version 2: each mission's best result rank + 1 (0 none, 1 D .. 5 S, 6 every row and the whole S: CUIDResult's
     * stored rank, FUN_003654f0), per difficulty. The game keeps the played mission's in its session (+0x75 + mission,
     * only ever raised); the port's Mission Select has a row per difficulty, so a set for each. */
    unsigned char rank[2][20];
    unsigned char reserved2[8];
    /* Version 3: the other modes (Mission Select's rows 2-5: Hard, Very Hard, Dante Must Die, Heaven or Hell), as
     * cleared[] and rank[] above; the game's unlock bits (0x1d0de20[4]: Mission Select's rows, costumes, gallery,
     * FUN_0051ee20), its condition bits (0x1d0de30: what's been cleared how, FUN_0051e770) and its Game Over count
     * (0x1d0de14, the Easy offer's). */
    unsigned int cleared_hi[4];
    unsigned char rank_hi[4][20];
    unsigned int unlock[4];
    unsigned int achieved;
    unsigned int game_overs;
    unsigned char costume, character, gold_orb, last_mode;   /* the costume (0x1d0d7c6), Vergil (0x1d0d741), Gold Orbs (0x1d0d740) */
    unsigned short secret_missions;   /* bit n: Secret Mission n + 1 cleared (the game's 0x1d0d828, 12 of them) */
    /* In former reserved bytes (old saves read 0: no skill bought; Devil Trigger from their clears, main.c): the
     * skills bought (the game's 256-bit field at save+0x118) and Devil Trigger got (save+0xbb). */
    unsigned char skills[32];
    unsigned char devil_trigger;
    unsigned char reserved3[512 - 254 - 33];
} SaveGame;
#define SAVEGAME_VERSION 3u
#define SAVEGAME_MODES 6   /* Easy, Normal, Hard, Very Hard, Dante Must Die, Heaven or Hell */
#define SAVEGAME_V1_SIZE 80   /* a version 1 save: everything before rank[] (it loads, with no ranks) */
#define SAVEGAME_STORY_MISSIONS 20

/* The save in memory, kept up to date by the game (mission clears, purchases, the Palace) and written when the
 * player saves. */
extern SaveGame savegame;
extern int savegame_last_start, savegame_last_result;   /* the utility's last InitStart / result */
extern void *savegame_draw_buffer;                     /* the draw buffer after a dialog's last flip */
extern int savegame_auto;   /* tests: no dialog (AUTOSAVE / AUTOLOAD, slot 0000) */
void savegame_init(const char *game_dir);   /* where the EBOOT is (its ICON0 is the save's icon) */
void savegame_clear(void);                  /* a new game */
/* The utility's dialogs, run on their own frames: 1 if a save was written / read (the latter into savegame). */
int savegame_save_dialog(void);
int savegame_load_dialog(void);
int savegame_missions_cleared(void);        /* missions cleared on any difficulty */
unsigned int savegame_available_missions(int difficulty);   /* difficulty: a mode 0-5, here and below */
unsigned int savegame_cleared(int mode);
void savegame_record_clear(int mission, int difficulty, unsigned int equipment);
void savegame_play_tick(float seconds);     /* play time, counted while a mission runs unpaused */
int savegame_best_rank(int mission, int difficulty);   /* -1 none, else 0 D .. 4 S, 5 all S */
void savegame_record_rank(int mission, int difficulty, int rank);   /* kept if higher (FUN_003620d0) */

#endif
