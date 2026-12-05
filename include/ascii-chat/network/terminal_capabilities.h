#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/** Capability bits owned by ascii-chat's terminal-rendering protocol. */
enum {
  TERM_CAP_GLYPH_RENDERER = 0x0040,
  TERM_CAP_EXPLICIT_PALETTE = 0x0080,
  TERM_CAP_STABILIZE = 0x0100,
  TERM_CAP_LIGHT_BACKGROUND = 0x0200,
};

#ifdef __cplusplus
}
#endif
