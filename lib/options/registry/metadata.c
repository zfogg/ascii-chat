/**
 * @file
 * @ingroup options
 * @brief Static metadata arrays for option completions and validation
 *
 * Centralizes all enum values, descriptions, numeric ranges, and example arrays
 * used by option completions and help text generation.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

/**
 * @weakgroup options
 * @{
 */

#include <ascii-chat/log/log.h>
#include <ascii-chat/options/enums.h>
#include <ascii-chat/options/options.h>
#include <ascii-chat/video/ascii/palette.h>
#include <libplatform/terminal.h>

#include <ascii-chat/options/enum.inc>
#include <ascii-chat/options/text.inc>

const char *g_compression_examples[] = {"1", "3", "9", NULL};
const char *g_fps_examples[] = {"0", "30", "60", "144", NULL};
const char *g_width_examples[] = {"80", "120", "160", NULL};
const char *g_height_examples[] = {"24", "40", "60", NULL};
const char *g_maxclients_examples[] = {"2", "4", "8", NULL};
const char *g_reconnect_examples[] = {"0", "5", "10", NULL};
const char *g_webcam_examples[] = {"0", "1", "2", NULL};
const char *g_mic_examples[] = {"-1", "0", "1", NULL};
const char *g_speakers_examples[] = {"-1", "0", "1", NULL};
const char *g_seek_examples[] = {"0", "60", "3:45", NULL};

/** @} */
