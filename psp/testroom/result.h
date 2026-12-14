#ifndef DMC3PSP_TESTROOM_RESULT_H
#define DMC3PSP_TESTROOM_RESULT_H
/* The Mission Clear results (CSceneResult / CUIDResult, docs/GAME_FLOW.md "Mission Clear"): what the game counts in
 * the session through a mission, and how it grades it. */

/* The session's counters (the game's struct at *0x1d0d710), zeroed as a mission starts. */
typedef struct {
    unsigned int frames;   /* +0x8c: the mission's play frames, 60 a second; not while paused or in a cutscene */
    int damage;            /* +0x90: HP lost, each hit's before less after (FUN_002e7f10) */
    int orbs;              /* +0x94: Red Orbs taken (FUN_002f3750 / 0020be20), with the bonus added after the screen */
    int items;             /* +0x98: items used: Vital Star S 200, L 400, Devil Star 200, Holy Water 400 (FUN_00427660),
                            * a Yellow / Gold Orb's rebirth 500 (FUN_00513c10) */
    float style_sum, style_weight;   /* the style meter's +0x100 / +0x104 (FUN_00340fd0), the session's +0x14c / +0x150 */
    float room_sum, room_weight;     /* as the room was entered (FUN_0025b740 / 0025b420): a Continue goes back to them */
} ResultStats;
extern ResultStats result_stats;

void result_mission_start(void);
void result_room_enter(void);      /* a room entered: the style sums noted, as the session copy is written */
void result_room_continue(void);   /* Continue: the room again, the style sums as they were when it was entered */
void result_play_time(float seconds);   /* play time passing (not paused, not in a cutscene) */
void result_damage(float hp_before, float hp_after);
void result_orbs(int count);
void result_item(int cost);
/* A scored blow's statistics (FUN_00340fd0): every blow adds its attack record's damage to the weight; one that
 * scores adds damage x (10 + 10 x the style rank after it) to the sum. */
void result_style_blow(float damage, int scored, int rank_after);

/* The graded mission (FUN_003620d0): its five rows (time, orbs, style, damage, items), each one's rank (0 D .. 4 S),
 * the overall rank, the rank stored (5 when every row and the whole are S: FUN_003654f0) and the bonuses. */
enum { RESULT_TIME, RESULT_ORBS, RESULT_STYLE, RESULT_DAMAGE, RESULT_ITEMS, RESULT_ROWS };
typedef struct ResultSheet {
    int value[RESULT_ROWS];   /* time as h*10000 + m*100 + s (FUN_003656d0), style as sum / weight x 100 */
    unsigned char rank[RESULT_ROWS];
    int overall, stored, bonus, boss_bonus, has_boss_bonus;
} ResultSheet;
void result_grade(int mission, int difficulty, ResultSheet *out);

extern int result_vergil;   /* Vergil mode: his grading table */

#endif
