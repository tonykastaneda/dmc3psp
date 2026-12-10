#ifndef DMC3PSP_TESTROOM_OPTIONS_H
#define DMC3PSP_TESTROOM_OPTIONS_H

enum { OPTIONS_VOLUME_MAX = 8, OPTIONS_BINDINGS = 11 };

extern int options_lock_on_display, options_subtitles;
extern volatile int options_volume;
static inline int options_mix_volume(int level) { return level * options_volume / OPTIONS_VOLUME_MAX; }
extern const char *const options_action_names[OPTIONS_BINDINGS];

void options_reset(void);
int options_load(const char *path, int turbo);
int options_save(const char *path, int turbo);
const char *options_button_name(int action);
void options_cycle_button(int action, int direction);
void options_reset_buttons(void);
unsigned int options_gameplay_buttons(unsigned int buttons);

#endif
