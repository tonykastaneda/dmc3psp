#include "options.h"

#include <pspctrl.h>
#include <stdio.h>
#include <string.h>

int options_lock_on_display = 1, options_subtitles = 1;
volatile int options_volume = OPTIONS_VOLUME_MAX;

static const unsigned int button_masks[OPTIONS_BINDINGS] = {
    PSP_CTRL_CROSS, PSP_CTRL_TRIANGLE, PSP_CTRL_SQUARE, PSP_CTRL_CIRCLE,
    PSP_CTRL_LTRIGGER, PSP_CTRL_RTRIGGER, PSP_CTRL_SELECT,
    PSP_CTRL_UP, PSP_CTRL_LEFT, PSP_CTRL_RIGHT, PSP_CTRL_DOWN,
};
static const char *const button_names[OPTIONS_BINDINGS] = {
    "Cross", "Triangle", "Square", "Circle", "L", "R", "Select",
    "D-pad Up", "D-pad Left", "D-pad Right", "D-pad Down",
};
const char *const options_action_names[OPTIONS_BINDINGS] = {
    "Jump", "Melee", "Fire gun", "Style action", "Weapon wheel", "Lock-on", "Taunt",
    "Trickster / Quicksilver", "Swordmaster", "Gunslinger", "Royalguard / Doppelganger",
};
static unsigned char mapping[OPTIONS_BINDINGS] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};

void options_reset_buttons(void) {
    int i;
    for (i = 0; i < OPTIONS_BINDINGS; ++i) mapping[i] = (unsigned char)i;
}

void options_reset(void) {
    options_volume = OPTIONS_VOLUME_MAX;
    options_lock_on_display = options_subtitles = 1;
    options_reset_buttons();
}

const char *options_button_name(int action) { return button_names[mapping[action]]; }

void options_cycle_button(int action, int direction) {
    int other, next = (mapping[action] + direction + OPTIONS_BINDINGS) % OPTIONS_BINDINGS;
    /* Swap assignments so that every action always has one reachable button. */
    for (other = 0; mapping[other] != next; ++other) {}
    mapping[other] = mapping[action];
    mapping[action] = (unsigned char)next;
}

unsigned int options_gameplay_buttons(unsigned int buttons) {
    unsigned int mapped = buttons & PSP_CTRL_START;
    int i;
    for (i = 0; i < OPTIONS_BINDINGS; ++i)
        if (buttons & button_masks[mapping[i]]) mapped |= button_masks[i];
    return mapped;
}

enum { OPTIONS_RECORD_SIZE = 8 + OPTIONS_BINDINGS };

static int options_read(const char *path, unsigned char data[OPTIONS_RECORD_SIZE]) {
    unsigned int seen = 0;
    int i, valid;
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    valid = fread(data, 1, OPTIONS_RECORD_SIZE, file) == OPTIONS_RECORD_SIZE;
    fclose(file);
    if (!valid || memcmp(data, "D3O1", 4) || data[4] > OPTIONS_VOLUME_MAX ||
        data[5] > 1 || data[6] > 1 || data[7] > 1) return 0;
    for (i = 0; i < OPTIONS_BINDINGS; ++i) {
        unsigned int key = data[8 + i];
        if (key >= OPTIONS_BINDINGS || (seen & (1u << key))) return 0;
        seen |= 1u << key;
    }
    return 1;
}

/* Options are shared across save slots. Recover the previous record after an interrupted rename. */
int options_load(const char *path, int turbo) {
    unsigned char data[OPTIONS_RECORD_SIZE];
    if (!options_read(path, data)) {
        char backup[328];
        snprintf(backup, sizeof(backup), "%s.bak", path);
        if (!options_read(backup, data)) return turbo;
    }
    options_volume = data[4];
    options_lock_on_display = data[5];
    options_subtitles = data[6];
    memcpy(mapping, data + 8, sizeof(mapping));
    return data[7];
}

int options_save(const char *path, int turbo) {
    unsigned char data[OPTIONS_RECORD_SIZE] = {'D', '3', 'O', '1'};
    char pending[328], backup[328];
    int ok;
    FILE *file;
    snprintf(pending, sizeof(pending), "%s.tmp", path);
    snprintf(backup, sizeof(backup), "%s.bak", path);
    file = fopen(pending, "wb");
    if (!file) return 0;
    data[4] = (unsigned char)options_volume;
    data[5] = (unsigned char)options_lock_on_display;
    data[6] = (unsigned char)options_subtitles;
    data[7] = (unsigned char)turbo;
    memcpy(data + 8, mapping, sizeof(mapping));
    ok = fwrite(data, 1, sizeof(data), file) == sizeof(data);
    if (fclose(file) != 0 || !ok) { remove(pending); return 0; }
    if (rename(pending, path) == 0) return 1;
    /* FAT may refuse to rename onto an existing file. Keep it until the new one is in place. */
    remove(backup);
    if (rename(path, backup) == 0) {
        if (rename(pending, path) == 0) { remove(backup); return 1; }
        rename(backup, path);
    }
    remove(pending);
    return 0;
}
