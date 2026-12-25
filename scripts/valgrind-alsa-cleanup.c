/* Release ALSA's process-global configuration after PortAudio has stopped. */
#include <alsa/asoundlib.h>

__attribute__((destructor)) static void valgrind_release_alsa_config(void) {
  snd_config_update_free_global();
}
