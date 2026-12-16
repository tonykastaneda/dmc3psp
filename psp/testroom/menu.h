#ifndef DMC3PSP_TESTROOM_MENU_H
#define DMC3PSP_TESTROOM_MENU_H

/* The game's menus, from MENU.BIN (tools/prepare_menu.py). The flow follows its scenes:
 * CSceneStartMenu (title), CSceneMisSelect (mission select), CSceneMisStart (briefing).
 * See docs/GAME_FLOW.md. */

/* Mission Select's Debug Room: the empty Mission 2 street with the training dummies. */
#define MENU_DEBUG_ROOM 99
#define MENU_BLOODY_PALACE 21
#define MENU_DEMO_DIGEST 98   /* Mission Select's Demo Digest chose: menu_digest_list has what to play */
int menu_digest_list(short *out);   /* up to 66 demo ids (318 on: a movie), in order; the count */
typedef struct {
    int mission;      /* 1 to 20, Bloody Palace, or MENU_DEBUG_ROOM */
    int difficulty;   /* the mode: 0 Easy, 1 Normal, 2 Hard, 3 Very Hard, 4 Dante Must Die, 5 Heaven or Hell (unlocks.h) */
    int turbo;
    int gold_orb;     /* New Game's choice (CSceneStartMenu, 0x1d0d740): 0 Yellow Orb mode, 1 Gold Orb mode */
    int costume;      /* the costume (0x1d0d7c6), chosen on Mission Select with L / R (FUN_004a2800) */
    int character;    /* 0 Dante, 3 Vergil (0x1d0d741) */
    int full_power;   /* Start Mission pressed with L held: everything for this run (player.h player_full_power) */
} MenuChoice;

typedef enum { PAUSE_NONE, PAUSE_RESUME, PAUSE_RESTART, PAUSE_QUIT, PAUSE_OPTIONS, PAUSE_SAVE_DATA, PAUSE_USE_ITEM } PauseAction;

int menu_load(const char *path);      /* 1 on success */
unsigned int menu_load_need(void);   /* the bytes the last menu_load asked the heap for (the boot's message and log) */
int menu_loaded(void);
/* Total Ranking's data (main.c, from the save): each mode's best rank per mission (-1 none, 0 D .. 5), the Secret Missions
 * cleared, the unlock bits (0x1d0de20 word 0), Vergil's background. */
void menu_set_ranking(const signed char ranks[6][20], unsigned int secret_missions, unsigned int unlock_bits, int vergil);
extern void (*menu_movie_hook)(const char *path);   /* main.c: plays a .MOV (the Gallery's videos) */
extern int menu_result_pack, menu_result_vergil;                       /* the costume's pack: the results' picture */
extern unsigned int menu_unlock_more[3];            /* the unlock bits 32-127 (the Gallery's pictures) */
void menu_set_mission_masks(const unsigned int masks[6], int open_modes);   /* by mode; open_modes bit k: row k open */

/* Runs the flow from the title to Mission Start, with its own frames. pad returns the buttons held,
 * and after_frame, if set, runs after each frame is shown; tests use both. */
typedef unsigned int (*MenuPad)(int frame);
typedef void (*MenuAfterFrame)(int frame);
/* Main's save hooks (savegame.c): Mission Select's Save / Load and the title's Load Game / New Game. Each runs on its own
 * frames and returns 1 if it did something (a load fills in the choice's mission, difficulty and turbo). NULL: locked. */
typedef int (*MenuSaveHook)(MenuChoice *choice);
extern MenuSaveHook menu_save_hook, menu_load_hook, menu_new_hook;
typedef int (*MenuOptions)(MenuChoice *choice, MenuPad pad, MenuAfterFrame after_frame, int frame);
extern MenuOptions menu_options;
void menu_run(MenuChoice *choice, MenuPad pad, MenuAfterFrame after_frame);
/* From Quit the Mission: back to Mission Select, skipping the title. */
void menu_run_from_mission_select(MenuChoice *choice, MenuPad pad, MenuAfterFrame after_frame);
void menu_show_loading(void);
void menu_notice(const char *const *lines, int count, MenuPad pad, MenuAfterFrame after_frame);   /* unlocks' notices */         /* one frame of Now Loading */
/* Mission Select's next screen: the briefing (Mission Start) of choice->mission, as the results' Next goes. */
void menu_run_from_briefing(MenuChoice *choice, MenuPad pad, MenuAfterFrame after_frame);
/* The Mission Clear results (CUIDResult), on their own frames: 1 Save, 2 Mission Select, 3 Next. Flags: ONLY_NEXT, Next
 * alone (Mission 20's first clear, CUIDResult +0x5b62); RESUME, back from Save: everything up, at the choices. */
#define MENU_RESULT_ONLY_NEXT 1
#define MENU_RESULT_RESUME 2
struct ResultSheet;
int menu_result(const struct ResultSheet *sheet, int flags, MenuPad pad, MenuAfterFrame after_frame);
extern void *menu_draw_buffer;        /* the buffer being drawn: main's, kept in step across menu frames */
extern void *menu_draw_buffer;        /* the buffer being drawn: main's, kept in step across menu frames */

/* The Divinity Statue's shop: the game's Customize screens. What's bought is kept here; for now it
 * updates HP/DT capacity; every move of the weapons and styles he owns stays unlocked for testing (which weapons
 * and styles he owns: player.h's player_owned, docs/GAME_FLOW.md "What Dante owns"). */
#define SHOP_ITEMS 8   /* Vital Star S, Vital Star L, Devil Star, Holy Water, Blue Orb, Purple Orb, Gold Orb, Yellow Orb */
typedef struct {
    int red_orbs;
    unsigned char owned[SHOP_ITEMS], bought[SHOP_ITEMS];
    unsigned char blue_fragments;
    int infinite_orbs;
    unsigned char skills[32];    /* the skills bought: bit n for action n (player.h player_skill) */
    unsigned char devil_trigger; /* Devil Trigger got (the save's +0xbb) */
} ShopState;
/* Text for the screens' messages: the game's font isn't on the disc, so main draws it with its own. */
typedef void (*MenuText)(int x, int y, const char *text, unsigned int color);
extern MenuText menu_text;
/* START and SELECT together, anywhere: main's debug menu, run on its own frames. */
typedef void (*MenuDebug)(void);
extern MenuDebug menu_debug;
/* The menus' font, from MENU.BIN (tools/prepare_menu.py), for text written at run time: x, y the top left
 * in PSP pixels, height the line's. Usable inside any open display list; returns the width. */
float menu_font_draw(float x, float y, float height, const char *text, unsigned int color);
float menu_font_width(float height, const char *text);
extern int menu_gold_orb;   /* Gold Orb mode (0x1d0d740): the shop's orb row (main.c sets it) */
void menu_gameover_gold(int gold);   /* gameover.c: Gold Orb mode's art (slot 1709) */
void menu_draw_yellow_orb(float cx, float cy, float h, unsigned int color);   /* gameover.c: the Yellow Orb's face */
void menu_draw_wash(unsigned int color);   /* a full-screen colour (ABGR) over what's drawn */
/* gameover.c: the Game Over screen's own art (slot 1708): part 0 the orbs held (digit >= 0 on quads 1-2), 1 the orb,
 * 2 the words (0 REBIRTH, 1 CONTINUE, 2 RESTART THE MISSION, 3 END, then YES / NO pairs for each in that order). */
void menu_draw_gameover(int part, int index, unsigned int color, int digit);
float menu_font_draw_scaled(float x, float y, float height, float width_scale, const char *text, unsigned int color);
typedef enum {
    MENU_OPTIONS_ROOT, MENU_OPTIONS_GAME, MENU_OPTIONS_CONTROL, MENU_OPTIONS_EDIT
} MenuOptionsLayout;
typedef struct {
    const char *label;
    char value[36];
    int volume;     /* -1 for a text value */
} MenuOptionsRow;
int menu_options_art_loaded(void);
void menu_draw_options(MenuOptionsLayout layout, const char *title, const MenuOptionsRow *rows,
                       int count, int selected, const char *hint, int edit_digit);
void shop_open(ShopState *state);
int shop_update(unsigned int pressed);   /* 1 when the player leaves */
void shop_draw(void);                    /* inside an open display list */
/* As a menu of its own, with its own frames (the briefing's Customize). */
/* frame: where a test script's frame count is; returns where it ends. */
int shop_run(ShopState *state, MenuPad pad, MenuAfterFrame after_frame, int frame);
extern ShopState *menu_shop;             /* set to make the briefing's Customize open the shop */

/* In game, inside an open display list. */
void pause_open(void);
PauseAction pause_update(unsigned int pressed);
void pause_draw(void);
/* Status > Item (CUIDStatusItem) reads what's held from menu_shop. Before pause_update: whether his HP and his
 * Devil Trigger gauge are full, which the Vital Stars and the Devil Star wait on (FUN_00427450 in SLUS_213.61).
 * PAUSE_USE_ITEM: main uses pause_used_item() (the shop's numbering: 0 Vital Star S... 3 Holy Water) and takes
 * one away; Holy Water also closes the menu, as the game's does. */
void pause_set_gauges(int hp_full, int dt_full);
/* Status > Equip's view: weapons held (bit w), the ones in hand, the style (the game's numbering: 0 Swordmaster, 1
 * Gunslinger, 2 Trickster, 3 Royalguard, 4 Quicksilver, 5 Doppelganger), its level (0-2) and EXP within it of next. */
void pause_set_equip(unsigned int owned, int melee, int gun, int style, int level, unsigned int exp, unsigned int next);
int pause_used_item(void);
/* Status > Map: MAP.BIN's path, the left stick (it moves the map), and each room entered in a mission (its number,
 * as ROOM_122.BIN's 122): the game's visit bits, Dante's room and area. pause_map_reset forgets the visits. */
void pause_set_map_path(const char *path);
void pause_set_stick(float x, float y);
void pause_map_room(int mission, int room_number);
void pause_map_reset(void);
/* Status > File: FILE.BIN's path, an enemy class seen (its spawn class), and what unlocks the files: the item states
 * (by the game's item id), the weapons owned (player_owned) and the styles' levels (the game's order, 1-3). */
void pause_set_file_path(const char *path);
void pause_file_seen(int spawn_class);
void pause_set_file_state(const unsigned char *items, int count, unsigned int owned, const int *style_levels);

#endif
