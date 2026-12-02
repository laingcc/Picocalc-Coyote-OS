/* pwm_sound.h on a board without a speaker: the beeps are silent. */

#include "pwm_sound/pwm_sound.h"

static bool enabled = true;

void sound_init(void) {}
void sound_play(sound_type_t snd) { (void) snd; }
void sound_set_enabled(bool on) { enabled = on; }
bool sound_is_enabled(void) { return enabled; }
