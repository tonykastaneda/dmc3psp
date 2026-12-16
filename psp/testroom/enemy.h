#ifndef DMC3PSP_TESTROOM_ENEMY_H
#define DMC3PSP_TESTROOM_ENEMY_H

/* Training dummies: Seven Hells enemies (GDATA slot 117, em000) in the test street with
 * infinite health, running the game's own decision logic and motion scripts. The debug menu sets
 * how many there are and whether they attack Dante.
 *
 * Calls that take no index act on the selected dummy: see enemy_select. */
#define ENEMY_MAX 100

/* The kinds there are models for, in tools/prepare_skinned_model.py's ENEMY_KINDS order. */
typedef enum {
    ENEMY_PRIDE, ENEMY_GLUTTONY, ENEMY_LUST, ENEMY_SLOTH, ENEMY_WRATH, ENEMY_GREED, ENEMY_ENIGMA, ENEMY_GOYLE, ENEMY_JESTER, ENEMY_AGNI, ENEMY_RUDRA, ENEMY_ENVY, ENEMY_ARACHNE, ENEMY_NEVAN, ENEMY_PAWN, ENEMY_DULLAHAN, ENEMY_BEOWULF, ENEMY_FALLEN, ENEMY_LADY, ENEMY_BISHOP, ENEMY_ABYSS, ENEMY_SOUL, ENEMY_KNIGHT, ENEMY_QUEEN, ENEMY_KING, ENEMY_ROOK, ENEMY_KIND_TOTAL
} EnemyKind;
/* Not a model kind: the Gigapede's head and segments, which take one enemy slot each. */
#define ENEMY_GIGAPEDE 100
#define ENEMY_VANGUARD 101
#define ENEMY_CERBERUS 102
#define ENEMY_LEVIATHAN 103
int enemy_lazy_group(int kind);              /* the pack a boss needs (lazy.c), -1 if none */
int enemy_class_lazy_group(int spawn_class);
#define ENEMY_VERGIL 104
#define ENEMY_GERYON 105
#define ENEMY_DOPPELGANGER 106
#define ENEMY_ARKHAM 107

typedef enum {
    HIT_LIGHT,    /* combo hits: flinch in place */
    HIT_HEAVY,    /* finishers, Stinger: knock back */
    HIT_LAUNCH,   /* High Time: launched into the air */
    HIT_AIR,      /* any hit while airborne: juggle pop */
    HIT_SLAM,     /* Helm Breaker: smashed to the floor */
    HIT_PISTOL    /* Ordinary E&I shot: distinct native damage/reaction record */
} HitKind;

extern float enemy_melee_damage, enemy_melee_critical;
extern int enemy_melee_element, enemy_melee_projectile;


int enemy_init(void);
void enemy_spawn(float x, float z);          /* one dummy, here, selected */
void enemy_spawn_height(float y);            /* look for the floor from about here, not the roofs */
/* In a mission enemies can die; the dummies of the debug menu have infinite health. */
void enemy_set_mortal(int on);
/* Called once as each enemy dies of its wounds in a mission (not for tests' kill-alls): its kind, its feet. */
extern void (*enemy_died_fn)(int kind, float x, float y, float z);
/* Add one here. Returns 0 if every slot is taken. */
int enemy_add(float x, float z);
int enemy_add_kind(int kind, float x, float z);
/* The kind for a room script's spawn class (the EST chunk's ids). */
int enemy_kind_for_class(int spawn_class);
/* Spawn by EST class: like enemy_add_kind(enemy_kind_for_class(c)), but a stand-in keeps its class's health. */
int enemy_add_class(int spawn_class, float x, float z);
int enemy_kind(void);                  /* the selected one's */
void enemy_set_dummy_kind(int kind);   /* what the debug menu's dummies are */
void enemy_ride(float x0, float x1, float z0, float z1, float dx, float deck_y);   /* Secret Mission 9's wagons */
int enemy_alive_count(void);
int enemy_alive_positions(float out[][3], int max);   /* feet of those not yet dead */
void enemy_drop_below(float y);
void enemy_gun_aimed(float x, float z);
void enemy_dante_attack(int action, int gun);   /* Dante's move changed (0: none; bosses that guard react) */
void enemy_dante_yaw(float yaw);                /* where Dante faces, each frame */
void enemy_set_hit_weapon(int melee);   /* the melee weapon of the hits that follow (0 Rebellion, 1 Cerberus...) */   /* Dante fired from here */      /* those fallen far below a riding lift: gone */          /* those not yet dead */
void enemy_kill_all(void);            /* for tests */
/* Mission 20's ending ally (Lady, variant 1): 1 if she's up; her feet, her ally mode (0x2f-0x33), shots she's landed. */
int enemy_ally_state(float pos[3], int *mode, int *shots);
void enemy_mirror_blow(float from_x, float from_z);   /* 405's lit mirror struck: every enemy thrown */
int enemy_holy_water(float record_damage);   /* Holy Water's blow (FUN_002e09b0): returns how many it killed */
void enemy_mirror_kill(void);         /* 405's mirrors broken: the Abyss bound to them die */
void enemy_trim(int keep);
void enemy_ar_force(int state);       /* tests: Agni or Rudra next takes this game state */
void enemy_test_beowulf_volley(void); /* tests: Beowulf starts his feather volley (action 15) */
void enemy_set_room(int room);        /* the mission's room entered (-1 none): Agni & Rudra's arena places */
void enemy_clear_minions(void);      /* tests: retain the boss and the script's alive-count gates */
void enemy_remove_defeated(void);    /* encounter transition: retire completed wave actors */
/* Keep the ones there are; add new ones in a ring around (x, z) or remove the last ones. */
void enemy_set_count(int count, float x, float z);
int enemy_count(void);
void enemy_select(int index);
int enemy_selected(void);   /* the selected enemy's index (lock-on keeps it while R is held) */
void enemy_select_nearest(float x, float z);
void enemy_set_attacks(int attacks);
/* Bones update less often the more dummies there are; their positions still move every frame. */
void enemy_set_anim_auto(int on);
/* For tests: log every change of plan or action. */
void enemy_trace_start(void);
void enemy_trace_write(const char *path);
/* Scene-only collision audit; sample after Dante's body/wall pass. Never changes actors. */
void enemy_audit_start(const char *path);
void enemy_audit_frame(int mission, int room, int frame, float px, float py, float pz);
void enemy_audit_script(int at, int total); /* sampled room-script coverage */
void enemy_audit_finish(void);
/* Run them without drawing them. */
void enemy_set_ai_only(int on);
/* For the PSP benchmark, to see what costs what. */
void enemy_set_test(int no_texture, int no_lighting, float ring);
int enemy_anim_rate(void);          /* poses a second each right now, 0 = every frame */
int enemy_poses_done(void);         /* running total, to measure the saving */
/* (px, py, pz) is Dante, whom they go for when attacking. */
/* Timed attack capacity: one outside Palace, floor/1000+1 inside it. Resets on room entry. */
void enemy_set_attack_slot_limit(int limit);
void enemy_update(float dt, float px, float py, float pz);
/* Final enemy contact solve after Dante's body/wall pass; never moves Dante. */
void enemy_finish_collisions(float px, float py, float pz);
/* Dante's facing, for those that hide from his gaze (the Soul Eater); set before enemy_update. */
void enemy_set_dante_view(float yaw, float camera_yaw, int gun_move);
/* Devil Trigger drained from Dante since the last call, in the game's units (1000 a rune) [the Soul Eater's hold]. */
float enemy_take_dt_drain(void);
/* An enemy holding Dante (FUN_0021f2e0, his action 0x2e: Nevan's kiss). main asks each frame:
 * enemy_hold_take: 1 if one took hold of him this frame, with the mash he needs to break free;
 * enemy_take_hold_drain: health the hold took from him since the last call;
 * enemy_hold_end: 0 holding on (or none), 1 it let him go, 2 it threw him (from x, z);
 * enemy_hold_broken: he mashed free. */
int enemy_hold_take(int *need);
const char *enemy_hold_motion(void);   /* Dante's motion while held (the holder's), or 0 */
int enemy_hold_yaw(float *yaw);        /* the holder's facing, 0 if none */
int enemy_hold_reset_take(void);       /* the holder started its struggle count afresh this frame */
float enemy_take_hold_drain(void);
int enemy_hold_end(float *from_x, float *from_z);
void enemy_hold_broken(void);
/* A room script's value for the enemy it just spawned (the spawn record's op 8: the Jester's encounter). */
void enemy_set_spawn_param(int index, int value);
void enemy_set_summon_limit(int limit);  /* EST opcode 13 */
void enemy_test_note(const char *what, int a, float b);   /* tests: a line in the focus log */
/* An attack reached Dante this frame: returns 1 once per hit, from where, and if it's a heavy one. */
int enemy_attack_landed(float *from_x, float *from_z, int *heavy);
/* Original attack-record damage, or -1 for the generic 700/800 fallback. */
float enemy_attack_damage(void);
/* Dante guarded the last landed blow; code as the game's (0 / 1 block, 2 / 3 just block or clean counter, 4 type 5). */
void enemy_guarded(int code);
/* The landed attack's record kind (+0x18) where the enemy knows it, else 1 if heavy, 0 if not. */
int enemy_attack_kind(int heavy);
/* Boss arena constraints, if one is active. */
void enemy_clamp_player(float *z);
/* Draw with the view/projection set, inside an open display list. */
void enemy_draw(void);
/* Their soft floor shadows, after the stage and before the characters. */
void enemy_draw_shadows(void);
int enemy_hull_shadows(void);          /* tests: SHW shadows drawn so far */
void enemy_blob_shadows(int on);       /* tests: round shadows for every enemy */
int enemy_active(void);
void enemy_position(float out[3]);   /* feet */
float enemy_height(void);            /* feet height above its floor (air time) */
int enemy_hits_taken(void);
/* Current boss pool for the HUD; zero when there is no active boss. */
int enemy_boss_health(float *health, float *maximum);
/* The Gigapede's segments as floor (the mission's floor asks), and carrying him while he stands on one;
 * call after enemy_update. */
int enemy_giga_floor(float x, float y, float z, float step, float *out);
void enemy_giga_ride(float *x, float *y, float *z, int on_ground);
int enemy_giga_focus(float out[3]);
int enemy_giga_top_point(int part, float out[3]);
const char *enemy_giga_log(void);
/* Tests: the next chess command for every Queen and King (20 the response), as the chess master would give it. */
void enemy_royal_command(int command);
/* A sword swing: the Gigapede's spheres within reach in front of him are batted back. */
void enemy_deflect(float px, float py, float pz, float yaw, float reach);
void enemy_test_orb(float x, float y, float z, float yaw);   /* tests: a Gigapede sphere 7 m in front of him */   /* its states, shells and throws so far, for tests */   /* for tests: the middle of a segment's back */   /* the middle of its parts in the room, for the camera; 0 if none */
const char *enemy_boss_name(void);
/* Apply a hit from a point (Dante's position) -- knock-back direction. */
void enemy_hit(HitKind kind, float from_x, float from_z);
void enemy_hit_gun(HitKind kind, float from_x, float from_z, float pistol_damage, int upgrade);
float enemy_scale_gun_hit(float damage);
float enemy_blow_damage(int kind);
/* The selected enemy's hurt caps against a sphere: 1 touching, 0 not, -1 the kind has none of its own. */
int enemy_hurt_touch(const float p[3], float r);   /* a sword blow's damage: its record's, else 42 / 84 */
/* Keep Dante (cylinder radius r at x,z) out of the dummy. */
void enemy_push_out(float *x, float *z, float y, float r);

void enemy_spawn_timing(char *out, int size);   /* tests: each boss's first and later spawn time (us) */
void enemy_preload_class(int spawn_class);   /* a room load: a boss its script spawns gets his model's buffers now */
void enemy_big_moves(char *out, int size);   /* tests: moves over 3 m a frame by kind */
#endif
