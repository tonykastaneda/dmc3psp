#ifndef GIMMICK_MODELS_H
#define GIMMICK_MODELS_H

/* Crest switches and seals drawn from the room's own models (tools/gimmicks.py switches_and_seals). */
#define GIM_SEAL 0
#define GIM_SWITCH 1
#define GIM_SWITCH_PARTS 11

/* A room's list, filled by main.c from rooms_runtime.h's room_gimmicks as the stage loads. */
void gim_clear(void);
void gim_add(int kind, int number, int tag, int attached, int door, int hand, const float o[3], const float r[9]);
int gim_has_switch(int number);
int gim_has_seal(int number);
/* The room's k-th switch set's number, or -1. */
int gim_switch_number(int k);
/* The seal set standing in door n's way, or -1. */
int gim_seal_at_door(int door);
/* Switch set `number`: the hub's turn (+0x850) and the disc's (+0x854) in degrees, the blades' push-out (+0x858[8],
 * NULL none), and for one on another set's joint where it is (x y z yaw degrees; NULL: where it was baked). */
void gim_switch_pose(int number, float spin, float wing, const float push[8], const float *at);
/* A crest switch's effects: its lit flames and its lit glow, the game's own (nfx). at: x, y, z, yaw. Zero a GimSwitchFx
 * when its room starts (seen: it has run once, so a switch already lit then doesn't burst). */
typedef struct { int flame[8], lit, was_lit, seen; } GimSwitchFx;
void gim_switch_effects(GimSwitchFx *fx, const float at[4], const float push[8], int lit, int blue);
void gim_switch_hide(int number, int hidden);
/* Seal set `number`'s board: colour 0 red, 1 blue, 2 purple; alpha 0..1 of its full 0x40. */
void gim_seal_draw(int number, int colour, float alpha);
/* The seals' hands: each frame, Dante's place (one comes out when he's within 250 of a seal that's up), then drawn
 * after the boards (gim_seal_draw gives them their colour and fade). */
void gim_seals_update(const float at[3], float frames);
void gim_seal_hands_draw(void);

/* Key items: the game's own effect (V160) at each one lying, named every frame it's shown (0 if it couldn't start:
 * the caller's glow stands in). gim_items_end_frame stops the rest; gim_items_reset after nfx_reset. */
int gim_key_item(const float at[3]);
int gim_key_item_fx(const float at[3], int v);   /* with another static_effect.pac effect (V, or G | 0x8000) */
void gim_items_end_frame(void);
void gim_items_reset(void);

/* A crest switch's sounds (FUN_00306000 / 00305820): the hit, the hum by its charge, the run-down. */
typedef struct { float hum; int down_armed; } GimSwitchSound;
void gim_switch_hit_sound(GimSwitchSound *s);
void gim_switch_sounds(GimSwitchSound *s, float charge, float window, int lit, float frames);

/* Turning props (205's / 207's bladed pillars): a part's tag, its axis (x, z), radians a frame about y. */
void gim_spins_clear(void);
void gim_spin_add(int tag, float x, float z, float rate);
void gim_spins_update(float frames);

#endif
