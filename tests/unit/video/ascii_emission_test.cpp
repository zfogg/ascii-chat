#include "../../../lib/video/ascii/glyph_masks.h"
#include <ascii-chat/common.h>
#include <ascii-chat/video/ascii/ascii.h>
#include <ascii-chat/video/ascii/common.h>
#include <ascii-chat/video/ascii/output_buffer.h>
#include <ascii-chat/video/ascii/render.h>
#include <ascii-chat/video/ascii/render/common.h>
#include <ascii-chat/video/ascii/scalar/background.h>
#include <ascii-chat/video/ascii/scalar/foreground.h>
#include <ascii-chat/video/ascii/scalar/halfblock.h>
#include <ascii-chat/video/ascii/sgr.h>
#include <ascii-chat/video/ascii/simd/cells.h>
#include <ascii-chat/video/terminal/ansi.h>
#include <catch2/catch_test_macros.hpp>
#include <string.h>
#if defined(ASCII_EMISSION_STANDALONE) && defined(__aarch64__)
#include <sys/prctl.h>
#endif

#if SIMD_SUPPORT_SSE2
#include <ascii-chat/video/ascii/sse2.h>
#endif
#if SIMD_SUPPORT_SSSE3
#include <ascii-chat/video/ascii/ssse3.h>
#endif
#if SIMD_SUPPORT_AVX2
#include <ascii-chat/video/ascii/avx2.h>
#endif
#if SIMD_SUPPORT_NEON
#include <ascii-chat/video/ascii/neon.h>
#endif
#if SIMD_SUPPORT_SVE
#include <ascii-chat/video/ascii/sve.h>
#endif

typedef char *(*mono_fn)(const image_t *, const char *);
typedef char *(*color_fn)(const image_t *, bool, bool, const char *);
static const struct {
  const char *name;
  uint32_t feature;
  const simd_cells_t *luma;
  mono_fn mono;
  color_fn color;
} backends[] = {
    {"scalar", 0, &simd_cells_scalar, NULL, NULL},
#if SIMD_SUPPORT_SSE2
    {"sse2", CPU_FEATURE_SSE2, &simd_cells_sse2, render_ascii_mono_sse2,
     render_ascii_color_sse2},
#endif
#if SIMD_SUPPORT_SSSE3
    {"ssse3", CPU_FEATURE_SSSE3, &simd_cells_ssse3, render_ascii_mono_ssse3,
     render_ascii_color_ssse3},
#endif
#if SIMD_SUPPORT_AVX2
    {"avx2", CPU_FEATURE_AVX2, &simd_cells_avx2, render_ascii_mono_avx2,
     render_ascii_color_avx2},
#endif
#if SIMD_SUPPORT_NEON
    {"neon", CPU_FEATURE_NEON, &simd_cells_neon, render_ascii_mono_neon,
     render_ascii_color_neon},
#endif
#if SIMD_SUPPORT_SVE
    {"sve", CPU_FEATURE_SVE, &simd_cells_sve, render_ascii_mono_sve,
     render_ascii_color_sve},
#endif
};

typedef struct {
  char glyph[4];
  unsigned bytes;
  int fg, bg;
} terminal_cell_t;

// Independent interpreter for the emitted subset of CSI SGR and REP.
// It checks row geometry and state as well as complete UTF-8 glyphs.
static void decode(const char *text, terminal_cell_t *cells, int width,
                   int height, bool colored) {
  int x = 0, y = 0, fg = -1, bg = -1;
  terminal_cell_t last = {0};
  const unsigned char *p = (const unsigned char *)text;
  while (*p) {
    if (*p == '\n') {
      REQUIRE((x) == (width));
      REQUIRE((fg) == (-1));
      REQUIRE((bg) == (-1));
      x = 0;
      ++y;
      ++p;
      continue;
    }
    if (*p == 27) {
      REQUIRE((colored || p[1] == '['));
      REQUIRE((*++p) == ('['));
      ++p;
      int args[16] = {0};
      unsigned n = 0;
      while ((*p >= '0' && *p <= '9') || *p == ';') {
        if (*p == ';') {
          REQUIRE((++n) < (16));
        } else {
          args[n] = args[n] * 10 + *p - '0';
        }
        ++p;
      }
      ++n;
      if (*p == 'b') {
        REQUIRE(last.bytes);
        for (int i = 0; i < args[0]; ++i) {
          REQUIRE((x) < (width));
          REQUIRE((y) < (height));
          last.fg = fg;
          last.bg = bg;
          cells[y * width + x++] = last;
        }
      } else {
        REQUIRE((*p) == ('m'));
        REQUIRE(colored);
        for (unsigned i = 0; i < n; ++i) {
          int code = args[i];
          if (code == 0) {
            fg = bg = -1;
          } else if (code == 38 || code == 48) {
            bool background = code == 48;
            REQUIRE((i + 2) < (n));
            int value;
            if (args[++i] == 5) {
              value = args[++i];
            } else {
              REQUIRE((args[i]) == (2));
              REQUIRE((i + 3) < (n));
              value = (args[i + 1] << 16) | (args[i + 2] << 8) | args[i + 3];
              i += 3;
            }
            if (background)
              bg = value;
            else
              fg = value;
          } else if (code >= 30 && code <= 37)
            fg = code - 30;
          else if (code >= 90 && code <= 97)
            fg = code - 90 + 8;
          else if (code >= 40 && code <= 47)
            bg = code - 40;
          else if (code >= 100 && code <= 107)
            bg = code - 100 + 8;
          else
            FAIL("unexpected SGR code");
        }
      }
      ++p;
      continue;
    }
    unsigned bytes =
        *p < 128 ? 1
                 : ((*p & 0xe0) == 0xc0 ? 2 : ((*p & 0xf0) == 0xe0 ? 3 : 4));
    last = (terminal_cell_t){.bytes = bytes, .fg = fg, .bg = bg};
    for (unsigned i = 0; i < bytes; ++i) {
      REQUIRE(p[i]);
      if (i)
        REQUIRE((p[i] & 0xc0) == (0x80));
      last.glyph[i] = (char)p[i];
    }
    REQUIRE((x) < (width));
    REQUIRE((y) < (height));
    cells[y * width + x++] = last;
    p += bytes;
  }
  REQUIRE((x) == (width));
  REQUIRE((y) == (height - 1));
  REQUIRE((fg) == (-1));
  REQUIRE((bg) == (-1));
}

TEST_CASE("ascii_emission/all_backends_terminal_cells",
          "[ascii_emission] [unit]") {
  const int widths[] = {1,  2,  7,  8,  9,  15,  16,  17, 31,
                        32, 33, 63, 64, 65, 127, 129, 257};
  const char *palettes[] = {" .:+#@", " \xc2\xb7\xe2\x96\x91\xe2\x96\x88", "@"};
  uint32_t features = platform_cpu_features();
  for (size_t wi = 0; wi < sizeof(widths) / sizeof(widths[0]); ++wi) {
    int width = widths[wi];
    image_t fixture = {.w = width, .h = 3};
    fixture.pixels =
        SAFE_CALLOC((size_t)width * 3, sizeof(rgb_pixel_t), rgb_pixel_t *);
    image_t *image = &fixture;
    for (int pattern = 0; pattern < 3; ++pattern) {
      for (int i = 0; i < width * 3; ++i) {
        // Noise, long identical runs, and alternating colors across row ends.
        int value = pattern == 0 ? i : pattern == 1 ? i / 40 : i % 2;
        image->pixels[i] =
            (rgb_pixel_t){(uint8_t)(value * 37), (uint8_t)(value * 71),
                          (uint8_t)(value * 13)};
      }
      for (size_t pi = 0; pi < sizeof(palettes) / sizeof(palettes[0]); ++pi) {
        for (int mode_value = ASCII_COLOR_NONE; mode_value <= ASCII_COLOR_TRUE;
             ++mode_value) {
          ascii_color_t mode = static_cast<ascii_color_t>(mode_value);
          for (int bg = 0; bg <= (mode != ASCII_COLOR_NONE); ++bg) {
            for (int dither = 0; dither <= (mode == ASCII_COLOR_16); ++dither) {
              char *reference = ascii_render(image, palettes[pi], mode, bg,
                                             dither, &simd_cells_scalar);
              REQUIRE((reference) != nullptr);
              terminal_cell_t *expected = SAFE_CALLOC(
                  (size_t)width * 3, sizeof(*expected), terminal_cell_t *);
              terminal_cell_t *actual = SAFE_CALLOC(
                  (size_t)width * 3, sizeof(*actual), terminal_cell_t *);
              decode(reference, expected, width, 3, mode != ASCII_COLOR_NONE);
              // Assert geometry, glyph selection, and color against source
              // cells.
              utf8_palette_cache_t *palette_cache =
                  get_utf8_palette_cache(palettes[pi]);
              for (int i = 0; i < width * 3; ++i) {
                rgb_pixel_t p = image->pixels[i];
                uint8_t luma =
                    (uint8_t)((77u * p.r + 150u * p.g + 29u * p.b + 128u) >> 8);
                const utf8_char_t *glyph = &palette_cache->cache64[luma >> 2];
                REQUIRE((expected[i].bytes) == (glyph->byte_len));
                REQUIRE((memcmp(expected[i].glyph, glyph->utf8_bytes,
                                glyph->byte_len)) == (0));
                if (mode == ASCII_COLOR_TRUE) {
                  int color = (p.r << 16) | (p.g << 8) | p.b;
                  REQUIRE((bg ? expected[i].bg : expected[i].fg) == (color));
                  if (bg)
                    REQUIRE((expected[i].fg) == (luma < 128 ? 0xffffff : 0));
                } else if (mode == ASCII_COLOR_256) {
                  REQUIRE((bg ? expected[i].bg : expected[i].fg) ==
                          (rgb_to_256color(p.r, p.g, p.b)));
                  if (bg)
                    REQUIRE((expected[i].fg) == (luma < 128 ? 15 : 0));
                } else if (mode == ASCII_COLOR_16 && !dither) {
                  REQUIRE((bg ? expected[i].bg : expected[i].fg) ==
                          (rgb_to_16color(p.r, p.g, p.b)));
                }
              }
              for (size_t b = 0; b < sizeof(backends) / sizeof(backends[0]);
                   ++b) {
                if ((features & backends[b].feature) != backends[b].feature)
                  continue;
                char *result;
                if (mode == ASCII_COLOR_NONE && backends[b].mono)
                  result = backends[b].mono(image, palettes[pi]);
                else if ((mode == ASCII_COLOR_TRUE ||
                          mode == ASCII_COLOR_256) &&
                         backends[b].color)
                  result = backends[b].color(image, bg, mode == ASCII_COLOR_256,
                                             palettes[pi]);
                else
                  result = ascii_render(image, palettes[pi], mode, bg, dither,
                                        backends[b].luma);
                REQUIRE((result) != nullptr);
                decode(result, actual, width, 3, mode != ASCII_COLOR_NONE);
                REQUIRE((memcmp(expected, actual,
                                (size_t)width * 3 * sizeof(*actual))) == (0));
                SAFE_FREE(result);
              }
              SAFE_FREE(actual);
              SAFE_FREE(expected);
              SAFE_FREE(reference);
            }
          }
        }
      }
    }
    SAFE_FREE(fixture.pixels);
  }
}

TEST_CASE("ascii_emission/simd_pixel_stages_and_tails",
          "[ascii_emission] [unit]") {
  uint8_t rgb[3 * 258 + 1], luma[258];
  uint32_t packed[258], expected[258], actual[260], table[64], fg[258], bg[258];
  for (size_t i = 0; i < sizeof(rgb); ++i)
    rgb[i] = (uint8_t)(i * 37 + i / 5);
  for (size_t i = 0; i < 258; ++i)
    luma[i] = (uint8_t)(i * 43);
  for (size_t i = 0; i < 64; ++i)
    table[i] = 0xf0800000u + (uint32_t)i * 0x10203u;
  for (size_t b = 0; b < sizeof(backends) / sizeof(backends[0]); ++b) {
    if ((platform_cpu_features() & backends[b].feature) != backends[b].feature)
      continue;
    const simd_cells_t *ops = backends[b].luma;
    if (b)
      REQUIRE(ops != &simd_cells_scalar);
    for (size_t n = 0; n <= 257; ++n) {
      actual[0] = actual[n + 1] = 0xdeadbeef;
      simd_pack_scalar(rgb + 1, expected, n);
      ops->pack(rgb + 1, actual + 1, n);
      REQUIRE((memcmp(expected, actual + 1, n * sizeof(*expected))) == (0));
      REQUIRE((actual[0]) == (0xdeadbeef));
      REQUIRE((actual[n + 1]) == (0xdeadbeef));
      memcpy(packed, expected, n * sizeof(*packed));
      simd_lookup_scalar(luma, table, expected, n);
      ops->lookup(luma, table, actual + 1, n);
      REQUIRE((memcmp(expected, actual + 1, n * sizeof(*expected))) == (0));
      for (unsigned colors = 16; colors <= 256; colors *= 16) {
        simd_quantize_scalar(packed, expected, n, colors);
        ops->quantize(packed, actual + 1, n, colors);
        REQUIRE((memcmp(expected, actual + 1, n * sizeof(*expected))) == (0));
      }
      REQUIRE((actual[0]) == (0xdeadbeef));
      REQUIRE((actual[n + 1]) == (0xdeadbeef));
      for (size_t cut = 1; cut <= n; ++cut) {
        for (size_t j = 0; j < n; ++j) {
          packed[j] = 0x80706050;
          fg[j] = 0x112233;
          bg[j] = UINT32_MAX;
        }
        if (cut < n) {
          if (cut % 3 == 0)
            packed[cut] ^= 1;
          else if (cut % 3 == 1)
            fg[cut] ^= 1;
          else
            bg[cut] ^= 1;
        }
        REQUIRE((ops->run(packed, fg, bg, n)) == (cut));
      }
    }
    // Cartesian color boundaries exercise exact nearest-palette ties.
    const uint8_t edges[] = {0,   1,   47,  48,  63,  64,  95,  115,
                             116, 127, 128, 135, 155, 156, 175, 192,
                             195, 196, 215, 235, 236, 254, 255};
    size_t used = 0;
    for (size_t r = 0; r < sizeof(edges); ++r)
      for (size_t g = 0; g < sizeof(edges); ++g)
        for (size_t blue = 0; blue < sizeof(edges); ++blue) {
          packed[used++] = ((uint32_t)edges[r] << 16) |
                           ((uint32_t)edges[g] << 8) | edges[blue];
          if (used == 258 ||
              (r + 1 == sizeof(edges) && g + 1 == sizeof(edges) &&
               blue + 1 == sizeof(edges))) {
            for (unsigned colors = 16; colors <= 256; colors *= 16) {
              simd_quantize_scalar(packed, expected, used, colors);
              ops->quantize(packed, actual, used, colors);
              REQUIRE((memcmp(expected, actual, used * sizeof(*expected))) ==
                      (0));
            }
            used = 0;
          }
        }
  }
}

TEST_CASE("ascii_emission/all_simd_halfblock_modes",
          "[ascii_emission] [unit]") {
  const int widths[] = {1,  2,  7,  8,  9,  15,  16,  17, 31,
                        32, 33, 63, 64, 65, 127, 129, 257};
  for (size_t wi = 0; wi < sizeof(widths) / sizeof(widths[0]); ++wi) {
    int width = widths[wi], stride = width * 3 + 7;
    for (int height = 1; height <= 5; ++height) {
      uint8_t *rgb = SAFE_MALLOC((size_t)stride * height, uint8_t *);
      memset(rgb, 0xa5, (size_t)stride * height);
      for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
          uint8_t *pixel = rgb + (size_t)y * stride + 3 * x;
          unsigned value = (unsigned)(x / 23 + y * 7);
          pixel[0] = x % 7 == 0 ? 0 : (uint8_t)(value * 37);
          pixel[1] = x % 7 == 0 ? 0 : (uint8_t)(value * 71);
          pixel[2] = x % 7 == 0 ? 0 : (uint8_t)(value * 13);
        }
      size_t cells_count = (size_t)width * ((height + 1) / 2);
      terminal_cell_t *expected =
          SAFE_CALLOC(cells_count, sizeof(*expected), terminal_cell_t *);
      terminal_cell_t *actual =
          SAFE_CALLOC(cells_count, sizeof(*actual), terminal_cell_t *);
      for (int mode_value = ASCII_COLOR_NONE; mode_value <= ASCII_COLOR_TRUE;
           ++mode_value) {
        ascii_color_t mode = static_cast<ascii_color_t>(mode_value);
        char *reference = ascii_render_halfblocks(rgb, width, height, stride,
                                                  mode, &simd_cells_scalar);
        REQUIRE((reference) != nullptr);
        decode(reference, expected, width, (height + 1) / 2,
               mode != ASCII_COLOR_NONE);
        for (int y = 0; y < height; y += 2)
          for (int x = 0; x < width; ++x) {
            const uint8_t *top = rgb + (size_t)y * stride + 3 * x;
            const uint8_t *bottom = y + 1 < height ? top + stride : top;
            terminal_cell_t cell = expected[(y / 2) * width + x];
            unsigned yt = (76u * top[0] + 150u * top[1] + 29u * top[2]) >> 8;
            unsigned yb =
                (76u * bottom[0] + 150u * bottom[1] + 29u * bottom[2]) >> 8;
            bool padding = mode == ASCII_COLOR_NONE
                               ? yt < 16 && yb < 16
                               : !(top[0] | top[1] | top[2] | bottom[0] |
                                   bottom[1] | bottom[2]);
            if (padding) {
              REQUIRE((cell.glyph[0]) == (' '));
              REQUIRE((cell.fg) == (-1));
              REQUIRE((cell.bg) == (-1));
            } else if (mode == ASCII_COLOR_TRUE) {
              REQUIRE((cell.fg) == ((top[0] << 16) | (top[1] << 8) | top[2]));
              REQUIRE((cell.bg) ==
                      ((bottom[0] << 16) | (bottom[1] << 8) | bottom[2]));
            } else if (mode != ASCII_COLOR_NONE) {
              int fg = mode == ASCII_COLOR_16
                           ? rgb_to_16color(top[0], top[1], top[2])
                           : rgb_to_256color(top[0], top[1], top[2]);
              int bg = mode == ASCII_COLOR_16
                           ? rgb_to_16color(bottom[0], bottom[1], bottom[2])
                           : rgb_to_256color(bottom[0], bottom[1], bottom[2]);
              REQUIRE((cell.fg) == (fg));
              REQUIRE((cell.bg) == (bg));
            }
          }
        for (size_t b = 0; b < sizeof(backends) / sizeof(backends[0]); ++b) {
          if ((platform_cpu_features() & backends[b].feature) !=
              backends[b].feature)
            continue;
          char *result = ascii_render_halfblocks(rgb, width, height, stride,
                                                 mode, backends[b].luma);
          REQUIRE((result) != nullptr);
          decode(result, actual, width, (height + 1) / 2,
                 mode != ASCII_COLOR_NONE);
          REQUIRE((memcmp(expected, actual, cells_count * sizeof(*expected))) ==
                  (0));
          SAFE_FREE(result);
        }
        SAFE_FREE(reference);
      }
      SAFE_FREE(actual);
      SAFE_FREE(expected);
      SAFE_FREE(rgb);
    }
  }
}

TEST_CASE("ascii_emission/unicode_run_and_row_contract",
          "[ascii_emission] [unit]") {
  outbuf_t out = {.cap = 1, .buf = SAFE_MALLOC(1, char *)};
  emit_glyph_run(&out, "\xe2\x96\x88", 3, 4);
  emit_row_end(&out, true, true);
  emit_glyph_run(&out, "@", 1, 2);
  emit_row_end(&out, false, false);
  ob_term(&out);
  REQUIRE(std::strcmp((out.buf), ("\xe2\x96\x88\033[3b\033[0m\n@@")) == 0);
  SAFE_FREE(out.buf);
}

TEST_CASE("ascii_emission/halfblock_odd_height_padding_and_colors",
          "[ascii_emission] [unit]") {
  uint8_t rgb[] = {255, 0, 0, 0, 0, 0, 0, 0, 255, 0, 0, 0, 0, 255, 0, 0, 0, 0};
  char *result = rgb_to_truecolor_halfblocks_scalar(rgb, 2, 3, 6);
  terminal_cell_t cells[4] = {0};
  decode(result, cells, 2, 2, true);
  REQUIRE((cells[0].fg) == (0xff0000));
  REQUIRE((cells[0].bg) == (0x0000ff));
  REQUIRE((cells[2].fg) == (0x00ff00));
  REQUIRE((cells[2].bg) == (0x00ff00));
  REQUIRE((cells[1].glyph[0]) == (' '));
  REQUIRE((cells[1].fg) == (-1));
  REQUIRE((cells[1].bg) == (-1));
#if SIMD_SUPPORT_NEON
  if (platform_cpu_features() & CPU_FEATURE_NEON) {
    char *neon = rgb_to_truecolor_halfblocks_neon(rgb, 2, 3, 6);
    REQUIRE(std::strcmp((result), (neon)) == 0);
    SAFE_FREE(neon);
  }
#endif
  SAFE_FREE(result);
}

TEST_CASE("ascii_emission/sgr_encoders_and_compatibility",
          "[ascii_emission] [unit]") {
  const uint8_t values[] = {0, 1, 9, 10, 99, 100, 255};
  for (size_t r = 0; r < sizeof(values); ++r) {
    for (size_t g = 0; g < sizeof(values); ++g) {
      for (size_t b = 0; b < sizeof(values); ++b) {
        char actual[40], expected[40];
        memset(actual, '#', sizeof(actual));
        char *end = append_sgr_truecolor_fg_bg(actual, values[r], values[g],
                                               values[b], 255, 100, 0);
        int length = snprintf(expected, sizeof(expected),
                              "\033[38;2;%u;%u;%u;48;2;255;100;0m", values[r],
                              values[g], values[b]);
        REQUIRE((end - actual) == (length));
        REQUIRE((memcmp(actual, expected, (size_t)length)) == (0));
        REQUIRE((*end) == ('#'));
        char compatible[40];
        REQUIRE((append_truecolor_fg_bg(compatible, values[r], values[g],
                                        values[b], 255, 100, 0) -
                 compatible) == (length));
        REQUIRE((memcmp(compatible, actual, (size_t)length)) == (0));
      }
    }
  }
  for (int index = 0; index < 256; ++index) {
    char sequence[16], expected[16];
    char *end = append_256color_bg(sequence, (uint8_t)index);
    int length = snprintf(expected, sizeof(expected), "\033[48;5;%dm", index);
    REQUIRE((end - sequence) == (length));
    REQUIRE((memcmp(sequence, expected, (size_t)length)) == (0));
  }
}

TEST_CASE("ascii_emission/capability_dispatch_preserves_background",
          "[ascii_emission] [unit]") {
  rgb_pixel_t pixels[2] = {{240, 50, 20}, {20, 50, 240}};
  image_t image = {.pixels = pixels, .w = 2, .h = 1};
  const terminal_color_mode_t modes[] = {TERM_COLOR_16, TERM_COLOR_256,
                                         TERM_COLOR_TRUECOLOR};
  for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
    terminal_capabilities_t caps = {.color_level = modes[i],
                                    .render_mode = RENDER_MODE_BACKGROUND};
    char *text = image_print_with_capabilities(&image, &caps, "@");
    REQUIRE(text != NULL);
    terminal_cell_t cells[2] = {0};
    decode(text, cells, 2, 1, true);
    for (size_t x = 0; x < 2; ++x) {
      REQUIRE(cells[x].bg != -1);
      REQUIRE(cells[x].fg != -1);
    }
    SAFE_FREE(text);
  }
}

TEST_CASE("ascii_emission/temporal_history_tracks_motion_and_configuration",
          "[ascii_emission] [unit]") {
  ascii_stabilizer_t state = {0}, other = {0};
  uint8_t samples[16];
  memset(samples, 100, sizeof(samples));
  REQUIRE((ascii_stabilizer_prepare(&state, 2, 1, 1)) == (ASCIICHAT_OK));
  REQUIRE((ascii_stabilizer_prepare(&other, 2, 1, 1)) == (ASCIICHAT_OK));
  uint32_t color;
  REQUIRE((ascii_stabilizer_choose(&state.cells[0], samples, 'A', 100,
                                   UINT64_MAX, 0x646464, 16000000, &color)) ==
          ('A'));
  REQUIRE((color) == (0x646464));
  memset(samples, 101, sizeof(samples));
  REQUIRE((ascii_stabilizer_choose(&state.cells[0], samples, 'B', 100, 120,
                                   0x686868, 16000000, &color)) == ('A'));
  REQUIRE((color > 0x646464 && color < 0x686868));
  REQUIRE((ascii_stabilizer_choose(&other.cells[0], samples, 'B', 100,
                                   UINT64_MAX, 0x686868, 16000000, &color)) ==
          ('B'));
  REQUIRE((ascii_stabilizer_choose(&state.cells[0], samples, 'B', 100, 10000,
                                   0x686868, 16000000, &color)) == ('B'));
  memset(samples, 200, sizeof(samples));
  REQUIRE((ascii_stabilizer_choose(&state.cells[0], samples, 'C', 100, 101,
                                   0xc8c8c8, 16000000, &color)) == ('C'));
  REQUIRE((color) == (0xc8c8c8));
  // A long interruption must not hold the previous glyph or color.
  REQUIRE((ascii_stabilizer_choose(&state.cells[0], samples, 'D', 100, 101,
                                   0xc9c9c9, 300000000, &color)) == ('D'));
  REQUIRE((color) == (0xc9c9c9));
  REQUIRE((ascii_stabilizer_prepare(&state, 2, 1, 2)) == (ASCIICHAT_OK));
  REQUIRE(!state.cells[0].valid);
  memset(samples, 0, sizeof(samples));
  ascii_stabilizer_choose(&state.cells[0], samples, 'A', 100, UINT64_MAX, 0,
                          16000000, &color);
  samples[0] = 143;
  REQUIRE((ascii_stabilizer_choose(&state.cells[0], samples, 'B', 100, 101, 0,
                                   16000000, &color)) == ('A'));
  memset(&state.cells[0], 0, sizeof(state.cells[0]));
  samples[0] = 0;
  ascii_stabilizer_choose(&state.cells[0], samples, 'A', 100, UINT64_MAX, 0,
                          16000000, &color);
  samples[0] = 144;
  REQUIRE((ascii_stabilizer_choose(&state.cells[0], samples, 'B', 100, 101, 0,
                                   16000000, &color)) == ('B'));
  ascii_stabilizer_reset(&state);
  ascii_stabilizer_reset(&other);
}

TEST_CASE("ascii_emission/temporal_stabilization_reduces_threshold_flicker",
          "[ascii_emission] [unit]") {
  for (int glyph = 0; glyph < 2; ++glyph) {
    rgb_pixel_t pixels[64];
    image_t image = {.w = glyph ? 8 : 1, .h = glyph ? 8 : 1, .pixels = pixels};
    const char *palette = " .#@";
    int boundary = -1;
    char previous = 0;
    for (int value = 0; value < 256; ++value) {
      for (int i = 0; i < image.w * image.h; ++i)
        pixels[i] = (rgb_pixel_t){value, value, value};
      char *output = glyph
                         ? ascii_render_glyph_match(&image, ASCII_COLOR_NONE,
                                                    &simd_cells_scalar, palette)
                         : ascii_render(&image, palette, ASCII_COLOR_NONE,
                                        false, false, &simd_cells_scalar);
      REQUIRE((output) != nullptr);
      if (value && output[0] != previous) {
        boundary = value;
        SAFE_FREE(output);
        break;
      }
      previous = output[0];
      SAFE_FREE(output);
    }
    REQUIRE((boundary > 0 && boundary < 255));
    ascii_stabilizer_t state = {0};
    REQUIRE((ascii_stabilizer_prepare(&state, 1, 1, 1)) == (ASCIICHAT_OK));
    state.elapsed_ns = 16666667;
    ascii_stabilizer_t *prior = ascii_stabilizer_set_target(&state);
    for (int i = 0; i < image.w * image.h; ++i)
      pixels[i] = (rgb_pixel_t){boundary - 1, boundary - 1, boundary - 1};
    char *initial = glyph
                        ? ascii_render_glyph_match(&image, ASCII_COLOR_NONE,
                                                   &simd_cells_scalar, palette)
                        : ascii_render(&image, palette, ASCII_COLOR_NONE, false,
                                       false, &simd_cells_scalar);
    REQUIRE((initial) != nullptr);
    for (int frame = 0; frame < 6; ++frame) {
      int value = boundary - (frame % 2);
      for (int i = 0; i < image.w * image.h; ++i)
        pixels[i] = (rgb_pixel_t){value, value, value};
      char *output = glyph
                         ? ascii_render_glyph_match(&image, ASCII_COLOR_NONE,
                                                    &simd_cells_scalar, palette)
                         : ascii_render(&image, palette, ASCII_COLOR_NONE,
                                        false, false, &simd_cells_scalar);
      REQUIRE((output) != nullptr);
      REQUIRE((output[0]) == (initial[0]));
      SAFE_FREE(output);
    }
    ascii_stabilizer_set_target(prior);
    SAFE_FREE(initial);
    ascii_stabilizer_reset(&state);
  }
}

TEST_CASE("ascii_emission/temporal_background_and_halfblock_modes",
          "[ascii_emission] [unit]") {
  const ascii_color_t modes[] = {ASCII_COLOR_NONE, ASCII_COLOR_16,
                                 ASCII_COLOR_256, ASCII_COLOR_TRUE};
  for (size_t b = 0; b < sizeof(backends) / sizeof(backends[0]); ++b) {
    if ((platform_cpu_features() & backends[b].feature) != backends[b].feature)
      continue;
    const simd_cells_t *ops = backends[b].luma;
    for (size_t m = 0; m < sizeof(modes) / sizeof(modes[0]); ++m) {
      rgb_pixel_t pixel = {100, 100, 100};
      image_t image = {.w = 1, .h = 1, .pixels = &pixel};
      ascii_stabilizer_t state = {0};
      REQUIRE((ascii_stabilizer_prepare(&state, 1, 1, 1)) == (ASCIICHAT_OK));
      state.elapsed_ns = 16666667;
      char *baseline = ascii_render(&image, " .#@", modes[m], true, false, ops);
      REQUIRE((baseline) != nullptr);
      ascii_stabilizer_t *prior = ascii_stabilizer_set_target(&state);
      char *first = ascii_render(&image, " .#@", modes[m], true, false, ops);
      REQUIRE((first) != nullptr);
      REQUIRE(std::strcmp((first), (baseline)) == 0);
      pixel = (rgb_pixel_t){104, 104, 104};
      char *next = ascii_render(&image, " .#@", modes[m], true, false, ops);
      REQUIRE((next) != nullptr);
      REQUIRE(state.cells[0].color > 0x646464);
      REQUIRE((state.cells[0].color) < (0x686868));
      if (modes[m] == ASCII_COLOR_TRUE) {
        terminal_cell_t cell = {0};
        decode(next, &cell, 1, 1, true);
        REQUIRE((cell.bg) == (state.cells[0].color));
      }
      SAFE_FREE(baseline);
      SAFE_FREE(first);
      SAFE_FREE(next);
      ascii_stabilizer_set_target(prior);
      ascii_stabilizer_reset(&state);

      uint8_t pixels[] = {100, 100, 100, 150, 150, 150, 200, 200, 200};
      REQUIRE((ascii_stabilizer_prepare(&state, 1, 3, 2)) == (ASCIICHAT_OK));
      state.elapsed_ns = 16666667;
      baseline = ascii_render_halfblocks(pixels, 1, 3, 3, modes[m], ops);
      REQUIRE((baseline) != nullptr);
      prior = ascii_stabilizer_set_target(&state);
      first = ascii_render_halfblocks(pixels, 1, 3, 3, modes[m], ops);
      REQUIRE((first) != nullptr);
      REQUIRE(std::strcmp((first), (baseline)) == 0);
      for (size_t i = 0; i < sizeof(pixels); ++i)
        pixels[i] += 4;
      next = ascii_render_halfblocks(pixels, 1, 3, 3, modes[m], ops);
      REQUIRE((next) != nullptr);
      REQUIRE(state.cells[0].color > 0x646464);
      REQUIRE((state.cells[0].color) < (0x686868));
      REQUIRE(state.cells[1].color > 0x969696);
      REQUIRE((state.cells[1].color) < (0x9a9a9a));
      REQUIRE(state.cells[2].color > 0xc8c8c8);
      REQUIRE((state.cells[2].color) < (0xcccccc));
      if (modes[m] == ASCII_COLOR_TRUE) {
        terminal_cell_t cells[2] = {0};
        decode(next, cells, 1, 2, true);
        REQUIRE((cells[0].fg) == (state.cells[0].color));
        REQUIRE((cells[0].bg) == (state.cells[1].color));
        REQUIRE((cells[1].fg) == (state.cells[2].color));
        REQUIRE((cells[1].bg) == (state.cells[2].color));
      }
      pixels[0] = pixels[1] = pixels[2] = 240;
      char *motion = ascii_render_halfblocks(pixels, 1, 3, 3, modes[m], ops);
      REQUIRE((motion) != nullptr);
      REQUIRE((state.cells[0].color) == (0xf0f0f0));
      SAFE_FREE(baseline);
      SAFE_FREE(first);
      SAFE_FREE(next);
      SAFE_FREE(motion);
      ascii_stabilizer_set_target(prior);
      ascii_stabilizer_reset(&state);
    }
  }
}

TEST_CASE("ascii_emission/temporal_halfblock_reduces_monochrome_flicker",
          "[ascii_emission] [unit]") {
  for (size_t b = 0; b < sizeof(backends) / sizeof(backends[0]); ++b) {
    if ((platform_cpu_features() & backends[b].feature) != backends[b].feature)
      continue;
    uint8_t pixels[6];
    char previous[8] = {0};
    int boundary = -1;
    for (int value = 0; value < 256; ++value) {
      memset(pixels, value, sizeof(pixels));
      char *output = ascii_render_halfblocks(pixels, 1, 2, 3, ASCII_COLOR_NONE,
                                             backends[b].luma);
      REQUIRE((output) != nullptr);
      if (value && strcmp(output, previous) != 0) {
        boundary = value;
        SAFE_FREE(output);
        break;
      }
      SAFE_STRNCPY(previous, output, sizeof(previous));
      SAFE_FREE(output);
    }
    REQUIRE((boundary > 0 && boundary < 255));
    ascii_stabilizer_t state = {0};
    REQUIRE((ascii_stabilizer_prepare(&state, 1, 2, 1)) == (ASCIICHAT_OK));
    state.elapsed_ns = 16666667;
    ascii_stabilizer_t *prior = ascii_stabilizer_set_target(&state);
    memset(pixels, boundary - 1, sizeof(pixels));
    char *initial = ascii_render_halfblocks(pixels, 1, 2, 3, ASCII_COLOR_NONE,
                                            backends[b].luma);
    REQUIRE((initial) != nullptr);
    for (int frame = 0; frame < 6; ++frame) {
      memset(pixels, boundary - (frame % 2), sizeof(pixels));
      char *next = ascii_render_halfblocks(pixels, 1, 2, 3, ASCII_COLOR_NONE,
                                           backends[b].luma);
      REQUIRE((next) != nullptr);
      REQUIRE(std::strcmp((next), (initial)) == 0);
      SAFE_FREE(next);
    }
    SAFE_FREE(initial);
    ascii_stabilizer_set_target(prior);
    ascii_stabilizer_reset(&state);
  }
}

#ifndef ASCII_EMISSION_STANDALONE
TEST_CASE("ascii_emission/"
          "capability_conversion_rejects_unsupported_explicit_glyph_palette",
          "[ascii_emission] [unit]") {
  rgb_pixel_t pixel = {100, 100, 100};
  image_t image = {.w = 1, .h = 1, .pixels = &pixel};
  terminal_capabilities_t caps = {.text_renderer = ASCII_RENDERER_GLYPH,
                                  .render_mode = RENDER_MODE_FOREGROUND,
                                  .palette_explicit = true};
  char *result = ascii_convert_with_buffers_stabilized(
      &image, 1, 1, &caps, false, true, "\xe2\x98\x83", false, NULL, NULL,
      NULL);
  REQUIRE((result) == nullptr);
  asciichat_error_context_t context;
  REQUIRE(HAS_ERRNO(&context));
  REQUIRE((context.code) == (ERROR_INVALID_PARAM));
  CLEAR_ERRNO();
}

TEST_CASE("ascii_emission/capability_conversion_stabilizes_all_render_modes",
          "[ascii_emission] [unit]") {
  rgb_pixel_t pixels[4];
  image_t image = {.w = 2, .h = 2, .pixels = pixels};
  terminal_capabilities_t caps = {.color_level = TERM_COLOR_TRUECOLOR};
  ascii_stabilizer_t history = {.fixed_step_ns = 16666667};
  const terminal_render_mode_t modes[] = {
      RENDER_MODE_FOREGROUND, RENDER_MODE_BACKGROUND, RENDER_MODE_HALF_BLOCK};
  const ascii_renderer_t renderers[] = {ASCII_RENDERER_LUMINANCE,
                                        ASCII_RENDERER_GLYPH};
  for (size_t r = 0; r < sizeof(renderers) / sizeof(renderers[0]); ++r) {
    caps.text_renderer = renderers[r];
    for (size_t m = 0; m < sizeof(modes) / sizeof(modes[0]); ++m) {
      caps.render_mode = modes[m];
      for (size_t i = 0; i < 4; ++i)
        pixels[i] = (rgb_pixel_t){100, 100, 100};
      char *baseline = ascii_convert_with_buffers_stabilized(
          &image, 2, 2, &caps, false, true, " .#@", false, NULL, NULL, NULL);
      char *first = ascii_convert_with_buffers_stabilized(
          &image, 2, 2, &caps, false, true, " .#@", false, NULL, NULL,
          &history);
      REQUIRE((baseline) != nullptr);
      REQUIRE((first) != nullptr);
      REQUIRE(std::strcmp((first), (baseline)) == 0);
      REQUIRE((history.width) == (2));
      REQUIRE((history.height) == (modes[m] == RENDER_MODE_HALF_BLOCK ? 4 : 2));
      REQUIRE(history.cells[0].valid);
      for (size_t i = 0; i < 4; ++i)
        pixels[i] = (rgb_pixel_t){104, 104, 104};
      char *next = ascii_convert_with_buffers_stabilized(
          &image, 2, 2, &caps, false, true, " .#@", false, NULL, NULL,
          &history);
      REQUIRE((next) != nullptr);
      if (renderers[r] == ASCII_RENDERER_LUMINANCE ||
          modes[m] == RENDER_MODE_HALF_BLOCK) {
        REQUIRE(history.cells[0].color > 0x646464);
        REQUIRE((history.cells[0].color) < (0x686868));
      }
      SAFE_FREE(baseline);
      SAFE_FREE(first);
      SAFE_FREE(next);
    }
  }
  ascii_stabilizer_reset(&history);
}
#endif

TEST_CASE("ascii_emission/optimized_glyph_scoring_matches_reference",
          "[ascii_emission] [unit]") {
  rgb_pixel_t pixels[64];
  image_t image = {.w = 8, .h = 8, .pixels = pixels};
  uint32_t rng = 1234567;
  for (int sample = 0; sample < 500; ++sample) {
    int sums[16] = {0};
    for (int y = 0; y < 8; ++y) {
      for (int x = 0; x < 8; ++x) {
        rng = (uint32_t)((uint64_t)rng * UINT64_C(1664525) +
                         UINT64_C(1013904223));
        uint8_t v = (uint8_t)(rng >> 24);
        pixels[y * 8 + x] = (rgb_pixel_t){v, v, v};
        sums[(y / 2) * 4 + x / 2] += v;
      }
    }
    int luminance[16];
    for (int i = 0; i < 16; ++i) {
      // The renderer averages each channel before computing luminance.
      int v = sums[i] / 4;
      luminance[i] = (77 * v + 150 * v + 29 * v) >> 8;
      luminance[i] += (luminance[i] * (255 - luminance[i]) + 256) / 512;
    }
    int mean = 0;
    for (int i = 0; i < 16; ++i)
      mean += luminance[i];
    mean /= 16;
    int best = -1;
    int64_t best_error = INT64_MAX;
    for (int g = 0; g < 95; ++g) {
      int mask_sum = 0;
      for (int i = 0; i < 16; ++i)
        mask_sum += glyph_masks[g][i];
      int tone = mean - mask_sum * 255 / GLYPH_MASK_MAX_SUM;
      int64_t error = 16 * tone * tone;
      for (int i = 0; i < 16; ++i) {
        int delta =
            (luminance[i] - mean) - ((int)glyph_masks[g][i] - mask_sum / 16);
        error += (int64_t)delta * delta;
      }
      if (error < best_error) {
        best = g;
        best_error = error;
      }
    }
    char *output = ascii_render_glyph_match(&image, ASCII_COLOR_NONE,
                                            &simd_cells_scalar, NULL);
    REQUIRE((output) != nullptr);
    REQUIRE(((unsigned char)output[0]) == ((unsigned)(best + 32)));
    SAFE_FREE(output);
  }
}

TEST_CASE("ascii_emission/optimized_luminance_matches_generic_hysteresis",
          "[ascii_emission] [unit]") {
  rgb_pixel_t pixel = {0};
  image_t image = {.w = 1, .h = 1, .pixels = &pixel};
  ascii_frame_t frame;
  REQUIRE((ascii_frame_init(&frame, &image, " .#@")) == (ASCIICHAT_OK));
  ascii_stabilizer_t state = {0};
  REQUIRE((ascii_stabilizer_prepare(&state, 1, 1, 1)) == (ASCIICHAT_OK));
  state.elapsed_ns = 16666667;
  ascii_stabilizer_t *prior = ascii_stabilizer_set_target(&state);
  for (unsigned old = 0; old < 256; old += 3) {
    for (unsigned current = 0; current < 256; current += 5) {
      unsigned old_bin = old >> 2, bin = current >> 2;
      ascii_temporal_cell_t reference = {.glyph = frame.table[old_bin],
                                         .color = 0x646464,
                                         .source_color = old * 0x010101u,
                                         .valid = true};
      memset(reference.samples, old, sizeof(reference.samples));
      state.cells[0] = reference;
      uint64_t best = UINT64_MAX, previous = UINT64_MAX;
      for (unsigned i = 0; i < 64; ++i) {
        int delta = (int)current - ((int)i * 4 + 2);
        uint64_t error = (uint64_t)(delta * delta);
        if (frame.table[i] == frame.table[bin] && error < best)
          best = error;
        if (frame.table[i] == reference.glyph && error < previous)
          previous = error;
      }
      uint8_t samples[16];
      memset(samples, current, sizeof(samples));
      uint32_t expected_color;
      uint32_t expected = ascii_stabilizer_choose(
          &reference, samples, frame.table[bin], best, previous,
          current * 0x010101u, state.elapsed_ns, &expected_color);
      pixel = (rgb_pixel_t){current, current, current};
      char *output = ascii_render(&image, " .#@", ASCII_COLOR_TRUE, false,
                                  false, &simd_cells_scalar);
      REQUIRE((output) != nullptr);
      REQUIRE((state.cells[0].glyph) == (expected));
      REQUIRE((state.cells[0].color) == (expected_color));
      SAFE_FREE(output);
    }
  }
  ascii_stabilizer_set_target(prior);
  char *frame_output = ascii_frame_finish(&frame);
  SAFE_FREE(frame_output);
  ascii_stabilizer_reset(&state);
}

TEST_CASE("ascii_emission/temporal_first_frame_preserves_dithered_colors",
          "[ascii_emission] [unit]") {
  rgb_pixel_t pixels[16];
  for (int i = 0; i < 16; ++i)
    pixels[i] = (rgb_pixel_t){(uint8_t)(50 + i * 10), (uint8_t)(80 + i * 5),
                              (uint8_t)(110 + i * 3)};
  image_t image = {.w = 4, .h = 4, .pixels = pixels};
  char *baseline = ascii_render(&image, " .#@", ASCII_COLOR_16, false, true,
                                &simd_cells_scalar);
  REQUIRE((baseline) != nullptr);
  ascii_stabilizer_t state = {0};
  REQUIRE((ascii_stabilizer_prepare(&state, 4, 4, 1)) == (ASCIICHAT_OK));
  state.elapsed_ns = 16666667;
  ascii_stabilizer_t *prior = ascii_stabilizer_set_target(&state);
  char *stabilized = ascii_render(&image, " .#@", ASCII_COLOR_16, false, true,
                                  &simd_cells_scalar);
  ascii_stabilizer_set_target(prior);
  REQUIRE((stabilized) != nullptr);
  REQUIRE(std::strcmp((baseline), (stabilized)) == 0);
  SAFE_FREE(baseline);
  SAFE_FREE(stabilized);
  ascii_stabilizer_reset(&state);
}

TEST_CASE("ascii_emission/rejects_invalid_input", "[ascii_emission] [unit]") {
  rgb_pixel_t pixel = {0};
  image_t image = {.pixels = &pixel, .w = -1, .h = 1};
  REQUIRE((ascii_render(&image, "@", ASCII_COLOR_TRUE, false, false,
                        &simd_cells_scalar)) == nullptr);
  uint8_t half_pixel[3] = {0};
  REQUIRE((ascii_render_halfblocks(half_pixel, 1, 1, 0, ASCII_COLOR_TRUE,
                                   NULL)) == nullptr);
  REQUIRE((ascii_render_halfblocks(half_pixel, 1, 1, 2, ASCII_COLOR_TRUE,
                                   &simd_cells_scalar)) == nullptr);
  image.w = 1;
  REQUIRE((ascii_render(&image, "", ASCII_COLOR_TRUE, false, false,
                        &simd_cells_scalar)) == nullptr);
  REQUIRE((ascii_render(&image, "@", ASCII_COLOR_TRUE, false, false, NULL)) ==
          nullptr);
}

TEST_CASE("ascii_emission/glyph_matching_uses_shape_and_rejects_invalid_sizes",
          "[ascii_emission] [unit]") {
#if SIMD_SUPPORT_SVE
  if (simd_backend()->required_features == CPU_FEATURE_SVE)
    REQUIRE(simd_cells_backend()->glyph_shape_correlation ==
            glyph_shape_correlation_sve);
#endif
  rgb_pixel_t pixels[16 * 8] = {{0}};
  image_t image = {.w = 16, .h = 8, .pixels = pixels};
  char *black = ascii_render_glyph_match(&image, ASCII_COLOR_NONE,
                                         &simd_cells_scalar, NULL);
  REQUIRE((black) != nullptr);
  REQUIRE(std::strcmp((black), ("  ")) == 0);
  SAFE_FREE(black);

  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 16; ++x) {
      if ((x < 8 && x >= 3 && x <= 4) || (x >= 8 && y >= 3 && y <= 4))
        pixels[y * 16 + x] = (rgb_pixel_t){255, 255, 255};
    }
  }
  char *shapes = ascii_render_glyph_match(&image, ASCII_COLOR_NONE,
                                          &simd_cells_scalar, NULL);
  REQUIRE((shapes) != nullptr);
  REQUIRE((strlen(shapes)) == (2));
  REQUIRE(shapes[0] != shapes[1]);
  SAFE_FREE(shapes);
  // Compare the selected glyphs across all CPU backends on varied patches.
  rgb_pixel_t varied_pixels[128 * 64];
  for (int i = 0; i < 128 * 64; ++i)
    varied_pixels[i] =
        (rgb_pixel_t){(uint8_t)(i * 73), (uint8_t)(i * 37), (uint8_t)(i * 19)};
  image_t varied_image = {.w = 128, .h = 64, .pixels = varied_pixels};
  char *scalar_glyphs = ascii_render_glyph_match(
      &varied_image, ASCII_COLOR_NONE, &simd_cells_scalar, NULL);
  REQUIRE((scalar_glyphs) != nullptr);
  terminal_cell_t expected_glyphs[16 * 8] = {0};
  decode(scalar_glyphs, expected_glyphs, 16, 8, false);
  simd_cells_t fallback = simd_cells_scalar;
  fallback.glyph_shape_correlation = NULL;
  char *fallback_glyphs = ascii_render_glyph_match(
      &varied_image, ASCII_COLOR_NONE, &fallback, NULL);
  REQUIRE((fallback_glyphs) != nullptr);
  REQUIRE(std::strcmp((fallback_glyphs), (scalar_glyphs)) == 0);
  SAFE_FREE(fallback_glyphs);
  for (size_t b = 0; b < sizeof(backends) / sizeof(backends[0]); ++b) {
    if ((platform_cpu_features() & backends[b].feature) != backends[b].feature)
      continue;
    for (int seed = 0; seed < 256; ++seed) {
      int16_t samples[16], mask[16];
      for (int i = 0; i < 16; ++i) {
        samples[i] = (int16_t)(((seed * 73 + i * 127) % 511) - 255);
        mask[i] = (int16_t)(((seed * 137 + i * 61) % 511) - 255);
      }
      REQUIRE((backends[b].luma->glyph_shape_correlation(samples, mask)) ==
              (glyph_shape_correlation_scalar(samples, mask)));
    }
    char *output = ascii_render_glyph_match(&varied_image, ASCII_COLOR_NONE,
                                            backends[b].luma, NULL);
    REQUIRE((output) != nullptr);
    terminal_cell_t actual_glyphs[16 * 8] = {0};
    decode(output, actual_glyphs, 16, 8, false);
    for (size_t i = 0; i < 16 * 8; ++i)
      REQUIRE(std::strcmp((actual_glyphs[i].glyph),
                          (expected_glyphs[i].glyph)) == 0);
    SAFE_FREE(output);
  }
  SAFE_FREE(scalar_glyphs);
  char *restricted = ascii_render_glyph_match(&image, ASCII_COLOR_NONE,
                                              &simd_cells_scalar, "@#");
  REQUIRE((restricted) != nullptr);
  REQUIRE((strlen(restricted)) == (2));
  REQUIRE(strspn(restricted, "@#") == 2);
  SAFE_FREE(restricted);
  const char *invalid_palettes[] = {"", "@\x01", "@\x7f", "\xe2\x98\x83"};
  for (size_t i = 0; i < sizeof(invalid_palettes) / sizeof(invalid_palettes[0]);
       ++i) {
    REQUIRE(!ascii_glyph_palette_supported(invalid_palettes[i]));
    REQUIRE(
        (ascii_render_glyph_match(&image, ASCII_COLOR_NONE, &simd_cells_scalar,
                                  invalid_palettes[i])) == nullptr);
  }

  REQUIRE(ascii_glyph_palette_supported(" \xe2\x96\x88"));
  for (int y = 0; y < 8; ++y)
    for (int x = 0; x < 16; ++x)
      pixels[y * 16 + x] =
          x < 8 ? (rgb_pixel_t){0, 0, 0} : (rgb_pixel_t){255, 255, 255};
  char *blocks = ascii_render_glyph_match(&image, ASCII_COLOR_NONE,
                                          &simd_cells_scalar, " \xe2\x96\x88");
  REQUIRE((blocks) != nullptr);
  terminal_cell_t block_cells[2] = {0};
  decode(blocks, block_cells, 2, 1, false);
  REQUIRE(std::strcmp((block_cells[0].glyph), (" ")) == 0);
  REQUIRE(std::strcmp((block_cells[1].glyph), ("\xe2\x96\x88")) == 0);
  SAFE_FREE(blocks);

  for (int y = 0; y < 8; ++y)
    for (int x = 0; x < 16; ++x) {
      bool bright = x < 8 ? y < 4 : y >= 4;
      uint8_t value = bright ? 255 : 0;
      pixels[y * 16 + x] = (rgb_pixel_t){value, value, value};
    }
  blocks = ascii_render_glyph_match(
      &image, ASCII_COLOR_NONE, &simd_cells_scalar, "\xe2\x96\x80\xe2\x96\x84");
  REQUIRE((blocks) != nullptr);
  decode(blocks, block_cells, 2, 1, false);
  REQUIRE(std::strcmp((block_cells[0].glyph), ("\xe2\x96\x80")) == 0);
  REQUIRE(std::strcmp((block_cells[1].glyph), ("\xe2\x96\x84")) == 0);
  SAFE_FREE(blocks);

  // Equal-luminance colors still have a visible boundary whose orientation
  // should influence the selected glyph.
  for (int y = 0; y < 8; ++y)
    for (int x = 0; x < 16; ++x) {
      bool red = x < 8 ? y < 4 : x < 12;
      pixels[y * 16 + x] =
          red ? (rgb_pixel_t){150, 0, 0} : (rgb_pixel_t){0, 77, 0};
    }
  char *chromatic = ascii_render_glyph_match_mode(
      &image, ASCII_COLOR_TRUE, &simd_cells_scalar, "\xe2\x96\x80\xe2\x96\x8c",
      true);
  REQUIRE((chromatic) != nullptr);
  decode(chromatic, block_cells, 2, 1, true);
  REQUIRE(std::strcmp((block_cells[0].glyph), ("\xe2\x96\x80")) == 0);
  REQUIRE(std::strcmp((block_cells[1].glyph), ("\xe2\x96\x8c")) == 0);
  SAFE_FREE(chromatic);

  memset(pixels, 0, sizeof(pixels));
  for (int y = 0; y < 8; ++y)
    for (int x = 3; x <= 4; ++x)
      pixels[y * 16 + x] = (rgb_pixel_t){255, 255, 255};
  pixels[0] = (rgb_pixel_t){80, 110, 140};
  char *color = ascii_render_glyph_match(&image, ASCII_COLOR_TRUE,
                                         &simd_cells_scalar, "\xe2\x96\x88");
  REQUIRE((color) != nullptr);
  terminal_cell_t cells[2] = {0};
  decode(color, cells, 2, 1, true);
  int red_ink = (cells[0].fg >> 16) & 255;
  int blue_ink = cells[0].fg & 255;
  REQUIRE((red_ink >= 128 && blue_ink - red_ink <= 4));
  SAFE_FREE(color);

  rgb_pixel_t split_pixels[64];
  for (int y = 0; y < 8; ++y)
    for (int x = 0; x < 8; ++x)
      split_pixels[y * 8 + x] =
          x < 4 ? (rgb_pixel_t){255, 0, 0} : (rgb_pixel_t){0, 0, 255};
  image_t split = {.w = 8, .h = 8, .pixels = split_pixels};
  rgb_pixel_t flat_pixels[64];
  for (int i = 0; i < 64; ++i)
    flat_pixels[i] = (rgb_pixel_t){40, 80, 140};
  image_t flat = {.w = 8, .h = 8, .pixels = flat_pixels};
  char *flat_output = ascii_render_glyph_match_mode(
      &flat, ASCII_COLOR_TRUE, &simd_cells_scalar, NULL, true);
  REQUIRE((flat_output) != nullptr);
  terminal_cell_t flat_cell[1] = {0};
  decode(flat_output, flat_cell, 1, 1, true);
  REQUIRE((flat_cell[0].glyph[0]) != ('B'));
  REQUIRE((flat_cell[0].glyph[0]) != (' '));
  REQUIRE((flat_cell[0].bg) == (0x050a11));
  REQUIRE((flat_cell[0].fg & 255) >= 128);
  REQUIRE(((flat_cell[0].fg >> 16) & 255) < ((flat_cell[0].fg >> 8) & 255));
  REQUIRE(((flat_cell[0].fg >> 8) & 255) < (flat_cell[0].fg & 255));
  SAFE_FREE(flat_output);
  char *scalar_fitted = ascii_render_glyph_match_mode(
      &varied_image, ASCII_COLOR_TRUE, &simd_cells_scalar, NULL, true);
  REQUIRE((scalar_fitted) != nullptr);
  for (size_t b = 0; b < sizeof(backends) / sizeof(backends[0]); ++b) {
    if ((platform_cpu_features() & backends[b].feature) != backends[b].feature)
      continue;
    char *other_fitted = ascii_render_glyph_match_mode(
        &varied_image, ASCII_COLOR_TRUE, backends[b].luma, NULL, true);
    REQUIRE((other_fitted) != nullptr);
    REQUIRE(std::strcmp((other_fitted), (scalar_fitted)) == 0);
    SAFE_FREE(other_fitted);
  }
  SAFE_FREE(scalar_fitted);

  ascii_stabilizer_t fitted_history = {0};
  REQUIRE((ascii_stabilizer_prepare(&fitted_history, 1, 1, 7)) ==
          (ASCIICHAT_OK));
  fitted_history.elapsed_ns = 16000000;
  ascii_stabilizer_t *old_target = ascii_stabilizer_set_target(&fitted_history);
  char *first_fitted = ascii_render_glyph_match_mode(
      &split, ASCII_COLOR_TRUE, &simd_cells_scalar, "\xe2\x96\x8c", true);
  REQUIRE((first_fitted) != nullptr);
  SAFE_FREE(first_fitted);
  for (int y = 0; y < 8; ++y)
    for (int x = 4; x < 8; ++x)
      split_pixels[y * 8 + x].b = 195;
  char *next_fitted = ascii_render_glyph_match_mode(
      &split, ASCII_COLOR_TRUE, &simd_cells_scalar, "\xe2\x96\x8c", true);
  REQUIRE((next_fitted) != nullptr);
  terminal_cell_t stable_cell[1] = {0};
  decode(next_fitted, stable_cell, 1, 1, true);
  REQUIRE((stable_cell[0].bg & 255) == (12));
  SAFE_FREE(next_fitted);
  ascii_stabilizer_set_target(old_target);
  ascii_stabilizer_reset(&fitted_history);

  for (int i = 0; i < 64; ++i)
    split_pixels[i] = (rgb_pixel_t){150, 0, 0};
  REQUIRE((ascii_stabilizer_prepare(&fitted_history, 1, 1, 7)) ==
          (ASCIICHAT_OK));
  fitted_history.elapsed_ns = 16000000;
  old_target = ascii_stabilizer_set_target(&fitted_history);
  first_fitted = ascii_render_glyph_match_mode(&split, ASCII_COLOR_TRUE,
                                               &simd_cells_scalar, "@", true);
  REQUIRE((first_fitted) != nullptr);
  SAFE_FREE(first_fitted);
  for (int i = 0; i < 64; ++i)
    split_pixels[i] = (rgb_pixel_t){0, 77, 0};
  next_fitted = ascii_render_glyph_match_mode(&split, ASCII_COLOR_TRUE,
                                              &simd_cells_scalar, "@", true);
  REQUIRE((next_fitted) != nullptr);
  decode(next_fitted, stable_cell, 1, 1, true);
  REQUIRE(((stable_cell[0].fg >> 16) & 255) == (0));
  REQUIRE(((stable_cell[0].bg >> 16) & 255) == (0));
  REQUIRE((stable_cell[0].fg & 0xff00) != 0);
  SAFE_FREE(next_fitted);
  ascii_stabilizer_set_target(old_target);
  ascii_stabilizer_reset(&fitted_history);

  rgb_pixel_t colored_pixels[16 * 16];
  const rgb_pixel_t colors[4] = {
      {255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255}};
  for (int y = 0; y < 16; ++y)
    for (int x = 0; x < 16; ++x)
      colored_pixels[y * 16 + x] = colors[(y / 8) * 2 + x / 8];
  image_t colored_image = {.w = 16, .h = 16, .pixels = colored_pixels};
  const ascii_color_t color_modes[] = {ASCII_COLOR_TRUE, ASCII_COLOR_256,
                                       ASCII_COLOR_16};
  for (size_t m = 0; m < sizeof(color_modes) / sizeof(color_modes[0]); ++m) {
    char *output = ascii_render_glyph_match(&colored_image, color_modes[m],
                                            &simd_cells_scalar, "@");
    REQUIRE((output) != nullptr);
    terminal_cell_t result[4] = {0};
    decode(output, result, 2, 2, true);
    for (int i = 0; i < 4; ++i) {
      rgb_pixel_t p = colors[i];
      int expected =
          color_modes[m] == ASCII_COLOR_TRUE  ? (p.r << 16) | (p.g << 8) | p.b
          : color_modes[m] == ASCII_COLOR_256 ? rgb_to_256color(p.r, p.g, p.b)
                                              : rgb_to_16color(p.r, p.g, p.b);
      REQUIRE((result[i].glyph[0]) == ('@'));
      REQUIRE((result[i].fg) == (expected));
    }
    SAFE_FREE(output);
  }
  image.w = 15;
  REQUIRE((ascii_render_glyph_match(&image, ASCII_COLOR_NONE,
                                    &simd_cells_scalar, NULL)) == nullptr);
}

#ifdef ASCII_EMISSION_STANDALONE
int main(int argc, char **argv) {
#if defined(__aarch64__)
  if (argc == 2) {
    int length = atoi(argv[1]);
    REQUIRE((prctl(PR_SVE_SET_VL, length, 0, 0, 0)) == (length));
    printf("SVE vector length: %d bytes\n",
           prctl(PR_SVE_GET_VL, 0, 0, 0, 0) & PR_SVE_VL_LEN_MASK);
  }
#else
  (void)argc;
  (void)argv;
#endif
  for (size_t b = 0; b < sizeof(backends) / sizeof(backends[0]); ++b) {
    if ((platform_cpu_features() & backends[b].feature) == backends[b].feature)
      printf("Testing %s terminal emission\n", backends[b].name);
  }
  ascii_emission_all_backends_terminal_cells();
  ascii_emission_simd_pixel_stages_and_tails();
  ascii_emission_all_simd_halfblock_modes();
  ascii_emission_unicode_run_and_row_contract();
  ascii_emission_halfblock_odd_height_padding_and_colors();
  ascii_emission_sgr_encoders_and_compatibility();
  ascii_emission_rejects_invalid_input();
  ascii_emission_temporal_history_tracks_motion_and_configuration();
  ascii_emission_temporal_stabilization_reduces_threshold_flicker();
  ascii_emission_temporal_background_and_halfblock_modes();
  ascii_emission_temporal_halfblock_reduces_monochrome_flicker();
  ascii_emission_optimized_glyph_scoring_matches_reference();
  ascii_emission_optimized_luminance_matches_generic_hysteresis();
  ascii_emission_temporal_first_frame_preserves_dithered_colors();
  ascii_emission_capability_dispatch_preserves_background();
  ascii_emission_glyph_matching_uses_shape_and_rejects_invalid_sizes();
  simd_caches_destroy_all();
  return 0;
}
#endif
