/* ---- The Hell Greed's coffins (CEm005, EST 20), included by enemy.c. Its fight is the Seven Hells' shared one;
 * what's its own is the summon. Its action handler (vfunc 0x1a4, FUN_00358580) throws a coffin, CEm005Shl01
 * (FUN_004845c0), for each of actions 1000, 1001 and 1002; 1003 calls them back. A coffin (update FUN_00484ec0)
 * flies through four timed turns and a final descent. After it reaches 100 cm below the floor, it
 * makes its selected summon 110 cm above itself while the encounter population is under its limit.
 * A hit in flight breaks it in the original.
 * The release starts above the owner's root [approximation: its companion model's matrix].
 * The ordinary spawn path sets the summon on the sampled floor. The EFM is drawn in its rest pose. */
#define COFFIN_MAX 12
typedef struct {
    int active, summon, phase, first;
    float pos[3], age, pitch, yaw, sound_time;
} GreedCoffin;

static GreedCoffin coffins[COFFIN_MAX];
static int greed_summon_limit = ENEMY_SUMMON_LIMIT_DEFAULT;

void enemy_set_summon_limit(int limit) {
    greed_summon_limit = limit;
}

/* FUN_00358a20: select the summon when the coffin is released. */
static int greed_summon_kind(unsigned int mode) {
    static const int fixed[] = {ENEMY_PRIDE, ENEMY_LUST, ENEMY_SLOTH};
    float roll;
    if (mode < 3) return fixed[mode];
    roll = ai_unit() * 100.0f;
    if (mode < 6) {
        static const int pair[] = {ENEMY_GLUTTONY, ENEMY_LUST, ENEMY_SLOTH};
        return roll < 50.0f ? ENEMY_PRIDE : pair[mode - 3];
    }
    if (roll < (mode == 6 ? 25.0f : 15.0f)) return ENEMY_PRIDE;
    if (roll < (mode == 6 ? 50.0f : 30.0f)) return ENEMY_GLUTTONY;
    return roll < (mode == 6 ? 75.0f : 65.0f) ? ENEMY_LUST : ENEMY_SLOTH;
}

static void coffin_throw(int first) {
    int i;
    for (i = 0; i < COFFIN_MAX; ++i) if (!coffins[i].active) {
        GreedCoffin *c = &coffins[i];
        *c = (GreedCoffin){
            .active = 1,
            .first = first,
            .summon = greed_summon_kind(e->greed_summon_mode),
            .pos = {e->pos[0], e->pos[1] + 150.0f, e->pos[2]},
            .pitch = -14563.0f,
        };
        c->yaw = floorf(ai_unit() * 65536.0f + 0.5f);
        if (first) enemy_sound(0x4e);  /* FUN_00484910, first coffin only */
        return;
    }
}
/* CComEm005 plan 27 (003dd540) runs action 6, then action 5. After
 * script 1:3 finishes, the coffin releases are timed separately (003de480). */
static int greed_cast(float f) {
    if (e->step == 0 && e->done) {
        script_play(103);
        e->step = 1;
    } else if (e->step == 1 && e->done) {
        enemy_sound(0x4d);  /* FUN_003de480, before the first release */
        e->timer = 0;
        e->step = 2;
    } else if (e->step >= 2 && e->step <= 4) {
        e->timer += f;
        if (e->timer > 60 * (e->step - 1)) {
            /* Only rank buckets 3, 4 and 5 release the middle coffin. */
            if (e->step != 3) coffin_throw(e->step == 2);
            ++e->step;
        }
    } else if (e->step == 5) {
        script_play(104);
        e->step = 6;
    } else if (e->step == 6 && e->done) {
        action_enter(A_NONE);
    }
    return e->step == 0 || (e->step == 1 && e->frame < 140) || e->step == 6;
}
/* CEm005Shl01's turn rates are in angles of 65536 units per turn. */
static void coffins_update(float f) {
    static const int pitch_rate[] = {0, 364, 364, 182, 0};
    static const int yaw_rate[] = {364, 546, 728, 364, 364};
    static const float speed[] = {5.0f, 5.0f, 10.0f, 5.0f, 5.0f};
    const float turn = (2.0f * PI) / 65536.0f;
    int i;
    for (i = 0; i < COFFIN_MAX; ++i) {
        GreedCoffin *c = &coffins[i];
        float ground;
        if (!c->active) continue;
        if (c->first) {
            c->sound_time += f;
            if (c->sound_time >= 70.0f) {
                c->sound_time = 0.0f;
                sfx_enemy(enemy_sound_bank(ENEMY_GREED), 0x4f);  /* FUN_00484ec0 */
            }
        }
        c->pitch += pitch_rate[c->phase] * f;
        c->yaw += yaw_rate[c->phase] * f;
        c->pos[1] -= sinf(c->pitch * turn) * 5.0f * f;
        c->pos[0] += sinf(c->yaw * turn) * speed[c->phase] * f;
        c->pos[2] += cosf(c->yaw * turn) * speed[c->phase] * f;
        c->age += f;
        if (c->phase < 4) {
            if (c->age > 40.0f) {
                if (c->phase == 1 || c->phase == 2) c->pitch = 0.0f;
                ++c->phase;
                c->age = 0.0f;
            }
        } else if (floor_under(c->pos[0], c->pos[1], c->pos[2], &ground) && c->pos[1] < ground - 100.0f) {
            float spawn_y = spawn_search_y;
            int alive = enemy_alive_count();
            c->active = 0;
            giga_note("greed_floor", (int)ground, c->pos[1] - ground);
            fx_explosion((float[]){c->pos[0], ground, c->pos[2]});
            enemy_spawn_height(c->pos[1] + 110.0f);
            if (alive < greed_summon_limit && enemy_add_kind(c->summon, c->pos[0], c->pos[2]))
                giga_note("greed_summon", c->summon, (float)(alive + 1));
            else if (alive >= greed_summon_limit)
                giga_note("greed_limit", alive, (float)greed_summon_limit);
            spawn_search_y = spawn_y;
        } else if (c->age > 600.0f) {
            /* A flight entirely outside the port's floor polygons can never land. */
            c->active = 0;
        }
    }
}
static void coffins_reset(void) {
    memset(coffins, 0, sizeof coffins);
}

static void coffins_draw(void) {
    int i, drawing = 0, blend_before = 0;
    for (i = 0; i < COFFIN_MAX; ++i) {
        const GreedCoffin *c = &coffins[i];
        if (!c->active) continue;
        if (!drawing) {
            const Dmc3Texture *tex = &greed_coffin_texture;
            blend_before = sceGuGetStatus(GU_BLEND);
            sceGumMatrixMode(GU_MODEL);
            model_object_blend(2, blend_before);
            sceGuDisable(GU_LIGHTING);
            sceGuColor(0xffffffffu);
            /* psp_texture packs a 256-entry CLUT followed by linear 8-bit pixels. */
            sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
            sceGuClutLoad(256 / 8, tex->rgba);
            sceGuTexMode(GU_PSM_T8, 0, 0, 0);
            sceGuTexImage(0, tex->width, tex->height, tex->width, tex->rgba + 1024);
            sceGuTexFlush();
            drawing = 1;
        }
        sceGumPushMatrix();
        sceGumLoadIdentity();
        sceGumTranslate(&(ScePspFVector3){c->pos[0], c->pos[1], c->pos[2]});
        sceGumRotateY(ANGLE(c->yaw));
        sceGumRotateX(ANGLE(c->pitch));
        sceGumDrawArray(GU_TRIANGLES, VTYPE, sizeof greed_coffin_indices / sizeof greed_coffin_indices[0],
                        greed_coffin_indices, greed_coffin_vertices);
        sceGumPopMatrix();
    }
    if (drawing) {
        model_object_blend(0, blend_before);
        sceGuEnable(GU_LIGHTING);
    }
}
