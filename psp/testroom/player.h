#ifndef DMC3PSP_TESTROOM_PLAYER_H
#define DMC3PSP_TESTROOM_PLAYER_H

/* Test-room player controller and follow camera. Pure C, no PSP calls.
 *
 * Control scheme (PSP):
 *   analog stick  move (camera-relative)
 *   d-pad         style switch: up Trickster, down Royalguard,
 *                 left Swordmaster, right Gunslinger
 *   R             lock-on: draws the gun, faces the target, strafes
 *   L             hold: weapon wheel, the stick picks a melee weapon
 *                 tap: next melee weapon     L + square: next gun
 *   triangle      melee   square  guns       circle  style action
 *   cross         jump (implemented)
 *   SELECT        snap the camera behind Dante
 *   START         motion viewer (d-pad left/right picks a motion)
 */

#define ROOM_HALF_SIZE 1000.0f   /* room spans -1000..1000 on X and Z */
#define PLAYER_RADIUS 40.0f
/* Dante's row of the movement table (0x5a85c0), authored per 60 fps frame:
 * walk 3.5 and run 8.5 cm/frame, turn 0x800 angle units/frame, 8 frame start
 * turn, 6 frame run acceleration, full tilt held 4 frames before running. */
#define PLAYER_WALK_SPEED 210.0f
#define PLAYER_RUN_SPEED 510.0f
/* The movement table's second row (0x5a85c0 + 0x18, picked by player+0x28a7, which Devil Trigger sets): the same
 * but for the run, 11.0755 cm a frame. Measured on the PS2 (PCSX2): 12.18 cm a frame in Devil Trigger, this times
 * its 1.1. */
#define PLAYER_DT_RUN_SPEED 664.53f
#define PLAYER_TURN_RATE 11.781f /* radians per second */
#define LOCO_START_FRAMES 8.0f
#define LOCO_ACCEL_FRAMES 6.0f
#define LOCO_RUN_HOLD_FRAMES 4.0f
/* Stick tilt thresholds (FUN_002e2f20): below 53 neutral, 113 and up runs. */
#define STICK_TILT_SCALE 127.0f
#define STICK_TILT_NEUTRAL 53.0f
#define STICK_TILT_RUN 113.0f
/* Jumps follow the MOT root curve (2-04 standing / 2-05 running: 265 cm apex
 * at frame 27, airborne frames 7-52, landing 52-69). Free falls use the
 * gravity implied by that descent (265 cm in 25 frames at 60 fps). */
#define PLAYER_JUMP_SPEED 1590.0f   /* only for jumps without the motion */
#define PLAYER_GRAVITY 5400.0f      /* 1.5 cm/frame^2, measured on the real game */
/* Air moves run the real game's states per 60 fps frame (FUN_002224a0 jump, FUN_00222700
 * Air Hike, FUN_00228950 Enemy Step), from Dante's table at 0x5a85c0: see air_rows in
 * player.c. All of it was checked against the HD Collection's frame traces. */
/* Press to the first frame of the rise, counting the press frame: 8 on the PS2 (PCSX2, the standing, running and
 * lock-on jumps all rise 8 frames after state 4 appears). */
#define JUMP_CROUCH_FRAMES 8.0f
#define AIR_HIKE_HOLD_FRAMES 7      /* hangs still while the kick plays, then rises */
#define ENEMY_STEP_COOLDOWN 20.0f   /* frames: config +0x2dc, 20 (read over PINE on the PS2, 2026-11-14) */
#define JUMP_LAND_STOP_FRAMES 6.0f  /* landing with the stick held: stopped, then starts again */
#define JUMP_LAND_FRAME 52.0f
#define JUMP_END_FRAME 69.0f
/* Measured on the real game (Mission 2 street): the eye hangs on a slack leash at this
 * distance and height and never swings behind him by itself; the aim point runs ahead of
 * him by 14 frames of travel (120 cm at a run) and eases back when he stops. */
#define CAMERA_DISTANCE 470.0f
#define CAMERA_LEASH_RATE 3.5f
#define CAMERA_MIN_DISTANCE 240.0f
#define CAMERA_LEAD_FRAMES 14.0f
#define CAMERA_LEAD_RISE 3.5f
#define CAMERA_LEAD_FALL 1.6f
#define CAMERA_HEIGHT 255.0f
#define CAMERA_TARGET_HEIGHT 140.0f
#define CAMERA_SNAP_RATE 10.0f   /* exponential rate of the SELECT snap */

typedef enum { STYLE_TRICKSTER, STYLE_SWORDMASTER, STYLE_GUNSLINGER, STYLE_ROYALGUARD,
               STYLE_QUICKSILVER, STYLE_DOPPELGANGER, STYLE_COUNT } Style;
#define STYLE_PROGRESS_COUNT STYLE_QUICKSILVER
#define STYLE_XP_MAX 129999u

typedef enum {
    ACTION_NONE, ACTION_MELEE, ACTION_GUN, ACTION_STYLE, ACTION_JUMP, ACTION_ROLL,
    ACTION_STYLE_SWITCH, ACTION_CAMERA_SNAP
} Action;

/* Ground movement states: FUN_002217a0 idle, FUN_00221ba0 start, FUN_00221d20 move. */
typedef enum { LOCO_IDLE, LOCO_START, LOCO_MOVE } LocoState;

enum { AIR_NONE, AIR_JUMP, AIR_HIKE, AIR_STEP, AIR_RAID };

/* Dante's health: the PS2's param block (docs/SHOP.md), 6000 at the start and 1000 more for each Blue Orb (bought, or
 * four fragments), to 20000. (It was 10000, the maxed save's, so a New Game began with more than DMC3 gives.) */
#define PLAYER_HEALTH_MAX 20000.0f
#define PLAYER_HEALTH_BASE 6000.0f
#define PLAYER_BLUE_ORBS_MAX 14

typedef struct {
    float health;
    float health_max;  /* capacity after Blue Orbs */
    float dt_energy, dt_max; /* rune units, 3 initially and up to 10 */
    float x, y, z;     /* y is height above the floor */
    float vy;
    int on_ground;
    float yaw;         /* facing; 0 faces +Z, positive turns toward +X */
    float speed;       /* current ground speed */
    float run_phase;   /* radians, advanced by distance covered */
    Style style;
    int locked_on;
    int weapon_wheel;
    int melee_weapon;   /* 0 Rebellion, 1 Cerberus, 2 Agni & Rudra, 3 Nevan, 4 Beowulf */
    int gun_weapon;     /* 5 Ebony & Ivory, 6 Shotgun, 7 Artemis, 8 Spiral, 9 Kalina Ann */
    int attacking;      /* set by combat: movement and turning are suspended */
    int gun_stance;     /* set by combat: R1 drew the gun, combat walks Dante (player+0x28a6) */
    int free_fall;      /* combat move that keeps gravity (Air Hike, Wall Hike) */
    int air_kind;       /* AIR_JUMP, AIR_HIKE, AIR_STEP: which state runs the arc */
    int air_row, air_col, air_stage;  /* table row and column, state step */
    float air_hold;     /* frames still */
    float air_timer, air_vy, air_g, air_speed, air_drift, air_accum;  /* per 60 fps frame */
    int air_hikes, air_stars;   /* left this airtime: Air Hike, Sky Star */
    float step_cooldown;        /* frames until Enemy Step works again */
    int enemy_close;            /* an enemy is close enough to step off */
    int hike_fx;                /* a burst to show this frame: 1 Air Hike, 2 Enemy Step */
    int wall_contact;   /* collision pushed Dante out of a wall this frame */
    int has_target;     /* lock-on has something to face (the training dummy) */
    float target_x, target_y, target_z;
    int jump_motion;    /* motion driving the current jump/landing, -1 = none */
    float jump_frame;   /* frame in that motion */
    float jump_time;    /* frames since the press */
    float land_stop;    /* frames left stopped after a landing */
    float air_yaw;      /* direction a jump carries him */
    int flip_request;   /* combat asks for a lock-on flip: 1 forward, -1 back */
    int devil;          /* in Devil Trigger */
    int quicksilver;    /* the world runs slow */
    int doppelganger;   /* his shadow follows him */
    float jump_base_y;  /* floor height at takeoff */
    float camera_yaw;   /* input reference yaw: the camera's, every frame (combat aims with it) */
    LocoState loco;
    int running;        /* run motion and speed, else walk */
    float loco_timer;   /* frames left: start turn, or full tilt hold before running */
    float start_yaw;    /* direction latched when a start begins */
    float start_turn;   /* turn per frame during a start */
    float accel;        /* speed change per frame while ramping up to a run */
    float lean;         /* body roll into a turn while moving, radians (player+0x28ec -> model rotation Z) */
    Action last_action;
    float action_timer; /* seconds the HUD keeps showing last_action */
} Player;

typedef struct {
    float yaw;         /* camera sits behind -forward(yaw) */
    float target_yaw;
    int snapping;
    float x, y, z;     /* smoothed eye position */
    float tx, ty, tz;  /* smoothed look-at target */
    float lead_x, lead_z, last_x, last_z;  /* aim point's run ahead of him */
    /* Where it would be with nothing in the way, and how much of that it may use now (0-1): walls pull it in
     * quickly and it eases back out, so an edge the line to him keeps grazing doesn't make it jump. */
    float free_x, free_z, clip;
    float lift;   /* raised over him when a wall is too close behind to stay in front of it */
    float fov, roll;   /* vertical FOV and roll, radians (camera.c; 0 = not set: 60 degrees) */
    float stick_yaw, stick_angle;  /* camera.c: the stick's reference held across a camera cut */
    int stick_hold;
} FollowCamera;

typedef struct {
    float stick_x;     /* -1..1, right is positive */
    float stick_y;     /* -1..1, up (away from the camera) is positive */
    int style;         /* Style pressed this frame, or -1 */
    int style_held;    /* circle held (Royalguard block) */
    int melee_held;    /* triangle held (Round Trip charge) */
    int gun_held;      /* square held */
    int next_melee, next_gun; /* cycle weapons this frame: L tap, L + square */
    int devil;         /* Devil Trigger toggled this frame: L + R together */
    int taunt;         /* SELECT, as on the real game */
    int jump_held;     /* CROSS is down: higher jumps and Air Hikes */
    int lock_on;       /* R held */
    int weapon_wheel;  /* L held */
    int melee, gun, style_action, jump, snap_camera, reset, toggle_viewer; /* pressed this frame */
} PlayerInput;

/* World hooks (set by main when a stage is loaded). */
extern float player_spawn[4];       /* x, y, z, yaw used by player_reset */
extern float player_room_limit;     /* |x|,|z| clamp; huge on a stage */
/* Floor height under (x, z) no higher than y + step; 0 if none. NULL = flat floor at 0. */
extern int (*player_floor_fn)(float x, float y, float z, float step, float *out);
/* Stage camera zone says "follow" (st001's single CAM zone, type 0x400):
 * the camera swings behind Dante's direction of travel while he runs. */
extern int camera_auto_follow;

/* What Dante owns: bit w for weapon w (0-4 melee, 5-9 guns), bit OWN_STYLE_BIT + s for style s. Weapons and styles
 * he doesn't own are skipped when switching and can't be picked. Everything by default (the test street, the Debug
 * Room); a mission sets what he'd have by then in the real game (player_own_mission). */
#define OWN_STYLE_BIT 10
#define OWN_EVERYTHING ((1u << (OWN_STYLE_BIT + STYLE_COUNT)) - 1u)
extern unsigned int player_owned;
int player_owns_weapon(int weapon);
int player_owns_style(int style);
void player_own_mission(int mission, int assume_prior_items);
void player_award_mission_clear(int mission);
/* Dante's skills: the PS2's 256-bit field (save+0x118, checked at player+0x29d8 by FUN_002458f0): bit n lets action
 * n's command fire. The Divinity Statue sells some (menu.c's shop_skills: Stinger, Drive, Air Hike, ...); those are off
 * until bought (player_skill_bits, the shop's). Every other action is his from the start, with the style-level ones
 * still needing their level (combat.c). Full power (Start Mission with L held, the Debug Room, tests) has all of
 * them, Devil Trigger, level 3 styles, the guns at level 3 and the most health and Devil Trigger. */
extern unsigned char *player_skill_bits;   /* 32 bytes: the skills bought (main points it at the shop's) */
extern int player_full_power;              /* this run: everything, without changing the save */
extern int player_devil_unlocked;          /* Devil Trigger, once the story has given it (the save's +0xbb) */
int player_skill(int action);              /* 1 if action's command may fire */
int player_devil_ok(void);                 /* Devil Trigger usable */
/* A game item that is a weapon or a style (23 Cerberus ... 35 Doppelganger): its name, and it's his from now on.
 * 0 for any other item. */
const char *player_own_item(int item);
void player_reset(Player *player, FollowCamera *camera);
void player_set_capacity(Player *player, int blue_orbs, int purple_orbs);
void player_gain_dt(Player *player, float runes);
extern int player_infinite_health;
void player_take_damage(Player *player, float damage, float minimum);
extern unsigned int player_style_xp[STYLE_PROGRESS_COUNT];
int player_style_level(Style style);
void player_set_style_level(Style style, int level);
void player_add_style_xp(Style style, unsigned int amount);
void player_wall_kick(Player *player, float away_yaw);
/* The fall after a move that ends in the air (motion 0:36, then a landing stop): per 60 fps frame. */
void player_fall_from_move(Player *player, float vy, float g, float speed);
/* After the frame's wall and body pushes: floor follow, or a fall off an edge. */
void player_settle(Player *player, int walls);
/* What one game step counts for: 1 at normal speed, 1.2 in Turbo. The real game runs one step
 * every 60th of a second with this as its delta, whatever the frame rate here. */
extern float player_step_scale;
extern float player_stick_yaw_lock;
void player_update(Player *player, FollowCamera *camera, const PlayerInput *input, float dt);
const char *player_style_name(Style style);
const char *player_action_name(Action action);
const char *player_weapon_name(int weapon);

extern int player_costume, player_character;   /* the session's (0x1d0d7c6 / 0x1d0d741) */
int player_dt_free(int kind);                   /* the Super costumes: that Devil Trigger use doesn't drain */

#endif
