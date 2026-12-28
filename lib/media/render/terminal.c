#include <ascii-chat/util/time.h>
/**
 * @file
 * @ingroup media
 * @brief Pixel renderer for render-file: libvterm + FreeType2 software
 * compositor
 *
 * Cross-platform implementation using:
 * - libvterm: Terminal emulation without any display backend
 * - FreeType2: Glyph rasterization (RGBA framebuffer) with uthash-based glyph
 * cache
 * - Platform font resolution (Windows, Linux, and macOS)
 * - uthash: Hash table for caching pre-rendered glyphs
 *
 * No platform-specific code (#if guards) needed — this code compiles on all
 * platforms.
 */

/**
 * @weakgroup media
 * @{
 */

#include <ascii-chat/font.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/media/render/renderer.h>
#include <ascii-chat/uthash.h>
#include <ascii-chat/util/random.h>
#include <ascii-chat/util/utf8.h>
#include <ascii-chat/video/anim/digital_rain.h>
#include <ascii-chat/video/ascii/common.h>
#include <ascii-chat/video/ascii/zalgo.h>
#include <ft2build.h>
#include <libplatform/memory.h>
#include <libplatform/terminal.h>
#include <options/options.h>
#include <vterm.h>
#include FT_FREETYPE_H
#include FT_GLYPH_H
#include FT_FONT_FORMATS_H
#include FT_TRUETYPE_TABLES_H
#include <limits.h>
#include <stdckdint.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// ============================================================================
// Glyph Cache
// ============================================================================

/**
 * @brief Owns the temporary storage used by glyph cache entry. The data
 * pointers and size or cursor fields describe the live portion of the
 * allocation; callers must use the type's cleanup path when the buffer or queue
 * is no longer needed.
 * @brief The useful part of rendered cell is in `character`, `foreground`,
 * `background`, `pixels`: together they describe what is pending, who owns it,
 * and how much data is valid. Keep the object with its parent operation and use
 * the parent cleanup path.
 * @brief This is the handoff point for terminal renderer. Callers fill `vt`,
 * `vts`, `cols`, `rows` before passing it on; consumers read the values during
 * the operation and return ownership only where the member contract explicitly
 * says they do. Cached glyph bitmap with metadata. Stores pre-rendered FreeType
 * bitmap to avoid rasterization on every frame.
 */
typedef struct {
  uint32_t codepoint;  // Hash key (character code)
  uint8_t *bitmap_buf; // Normalized 8-bit alpha bitmap
  int width;           // Bitmap dimensions (in pixels)
  int rows;            // Bitmap height (in rows)
  int pitch;           // Bytes per row
  int bitmap_left;     // Glyph positioning offsets
  int bitmap_top;
  UT_hash_handle hh; // uthash handle
} glyph_cache_entry_t;

/**
 * Free all entries in glyph cache.
 */
static void glyph_cache_destroy(glyph_cache_entry_t **cache) {
  glyph_cache_entry_t *curr, *tmp;
  HASH_ITER(hh, *cache, curr, tmp) {
    HASH_DEL(*cache, curr);
    SAFE_FREE(curr->bitmap_buf);
    SAFE_FREE(curr);
  }
}

// Cache complete cells so repeated glyph/color combinations need only row
// copies.
#define CELL_CACHE_SIZE 512
typedef struct {
  uint32_t character, foreground, background;
  uint8_t *pixels;
  bool valid;
} rendered_cell_t;

struct terminal_renderer_s {
  rendered_cell_t cells[CELL_CACHE_SIZE];
  VTerm *vt;
  VTermScreen *vts;
  int cols, rows;
  FT_Library ft_lib;
  FT_Face ft_face;
  FT_Face zalgo_face;
  FT_Face fallback_face;
  int zalgo_level;
  uint64_t zalgo_frame_index;
  glyph_cache_entry_t *zalgo_cache;
  glyph_cache_entry_t *fallback_cache;
  int cell_w, cell_h, baseline;
  uint8_t *framebuffer;
  int width_px, height_px, pitch;
  term_renderer_theme_t theme;
  bool is_matrix_font;
  bool plain_text;
  glyph_cache_entry_t *glyph_cache; // Per-renderer glyph cache (per-font)
  glyph_cache_entry_t *ascii_glyphs[128];
  glyph_cache_entry_t *matrix_glyphs[32];
  FT_Bitmap bitmap_view;
};

static glyph_cache_entry_t *glyph_cache_get_entry(terminal_renderer_t *r,
                                                  FT_Face face,
                                                  uint32_t codepoint,
                                                  bool use_fast_table) {
  if (use_fast_table) {
    if (codepoint < 128 && r->ascii_glyphs[codepoint])
      return r->ascii_glyphs[codepoint];
    if (codepoint >= 0xE900 && codepoint < 0xE920 &&
        r->matrix_glyphs[codepoint - 0xE900])
      return r->matrix_glyphs[codepoint - 0xE900];
  }

  glyph_cache_entry_t *entry = NULL;

  // Lookup in renderer's per-font cache
  HASH_FIND_INT(r->glyph_cache, &codepoint, entry);
  if (entry) {
    if (use_fast_table) {
      if (codepoint < 128)
        r->ascii_glyphs[codepoint] = entry;
      else if (codepoint >= 0xE900 && codepoint < 0xE920)
        r->matrix_glyphs[codepoint - 0xE900] = entry;
    }
    return entry;
  }

  // Not in cache — load and render glyph
  FT_UInt gi = FT_Get_Char_Index(face, codepoint);
  if (!gi || FT_Load_Glyph(face, gi, FT_LOAD_RENDER) != 0) {
    return NULL; // Glyph not found or load failed
  }

  FT_Bitmap *src_bitmap = &face->glyph->bitmap;
  if (!src_bitmap->buffer || src_bitmap->width == 0 || src_bitmap->rows == 0 ||
      src_bitmap->width > INT_MAX || src_bitmap->rows > INT_MAX) {
    return NULL;
  }

  // FreeType bitmaps may use packed mono/gray pixels and either pitch
  // direction. Normalize them once so blit_glyph can safely read one alpha
  // byte per pixel for every cached glyph.
  int64_t signed_pitch = src_bitmap->pitch;
  size_t source_pitch =
      (size_t)(signed_pitch < 0 ? -signed_pitch : signed_pitch);
  size_t minimum_source_pitch = 0;
  switch (src_bitmap->pixel_mode) {
  case FT_PIXEL_MODE_MONO:
    minimum_source_pitch = ((size_t)src_bitmap->width + 7) / 8;
    break;
  case FT_PIXEL_MODE_GRAY2:
    minimum_source_pitch = ((size_t)src_bitmap->width + 3) / 4;
    break;
  case FT_PIXEL_MODE_GRAY4:
    minimum_source_pitch = ((size_t)src_bitmap->width + 1) / 2;
    break;
  case FT_PIXEL_MODE_GRAY:
    minimum_source_pitch = src_bitmap->width;
    break;
  case FT_PIXEL_MODE_BGRA:
    if (ckd_mul(&minimum_source_pitch, src_bitmap->width, 4))
      return NULL;
    break;
  default:
    return NULL;
  }
  size_t source_size, bitmap_size;
  if (source_pitch == 0 || source_pitch < minimum_source_pitch ||
      ckd_mul(&source_size, source_pitch, src_bitmap->rows) ||
      ckd_mul(&bitmap_size, src_bitmap->width, src_bitmap->rows)) {
    return NULL;
  }

  // Create and populate cache entry
  entry = SAFE_MALLOC(sizeof(glyph_cache_entry_t), glyph_cache_entry_t *);
  if (!entry) {
    return NULL;
  }

  entry->codepoint = codepoint;
  entry->bitmap_buf = SAFE_MALLOC(bitmap_size, uint8_t *);
  if (!entry->bitmap_buf) {
    SAFE_FREE(entry);
    return NULL;
  }

  for (unsigned row = 0; row < src_bitmap->rows; row++) {
    unsigned source_row = signed_pitch < 0 ? src_bitmap->rows - row - 1 : row;
    const uint8_t *source =
        src_bitmap->buffer + (size_t)source_row * source_pitch;
    uint8_t *destination = entry->bitmap_buf + (size_t)row * src_bitmap->width;
    for (unsigned col = 0; col < src_bitmap->width; col++) {
      switch (src_bitmap->pixel_mode) {
      case FT_PIXEL_MODE_MONO:
        destination[col] = (source[col / 8] & (0x80U >> (col % 8))) ? 255 : 0;
        break;
      case FT_PIXEL_MODE_GRAY2:
        destination[col] = (uint8_t)((((unsigned int)source[col / 4] >>
                                       (6U - (col % 4U) * 2U)) &
                                      0x03U) *
                                     85U);
        break;
      case FT_PIXEL_MODE_GRAY4:
        destination[col] = (uint8_t)((((unsigned int)source[col / 2] >>
                                       (col % 2 == 0 ? 4U : 0U)) &
                                      0x0fU) *
                                     17U);
        break;
      case FT_PIXEL_MODE_GRAY:
        destination[col] =
            src_bitmap->num_grays > 1 && src_bitmap->num_grays != 256
                ? (uint8_t)((source[col] * 255U) / (src_bitmap->num_grays - 1))
                : source[col];
        break;
      case FT_PIXEL_MODE_BGRA:
        destination[col] = source[col * 4 + 3];
        break;
      default:
        break;
      }
    }
  }
  entry->width = src_bitmap->width;
  entry->rows = src_bitmap->rows;
  entry->pitch = (int)src_bitmap->width;
  entry->bitmap_left = face->glyph->bitmap_left;
  entry->bitmap_top = face->glyph->bitmap_top;

  // Add to renderer's per-font hash table
  HASH_ADD_INT(r->glyph_cache, codepoint, entry);
  if (use_fast_table) {
    if (codepoint < 128)
      r->ascii_glyphs[codepoint] = entry;
    else if (codepoint >= 0xE900 && codepoint < 0xE920)
      r->matrix_glyphs[codepoint - 0xE900] = entry;
  }

  return entry;
}

static glyph_cache_entry_t *lookup_matrix_fallback_glyph(terminal_renderer_t *r,
                                                         uint32_t codepoint) {
  if (!r->is_matrix_font || !g_font_default_size)
    return NULL;
  if (!r->fallback_face) {
    if (FT_New_Memory_Face(r->ft_lib, g_font_default,
                           (FT_Long)g_font_default_size, 0,
                           &r->fallback_face) != 0) {
      r->fallback_face = NULL;
      return NULL;
    }
    FT_UInt px_size = (FT_UInt)(r->cell_h > 4 ? r->cell_h - 2 : r->cell_h);
    if (FT_Set_Pixel_Sizes(r->fallback_face, 0, px_size) != 0) {
      FT_Done_Face(r->fallback_face);
      r->fallback_face = NULL;
      return NULL;
    }
  }
  glyph_cache_entry_t *base_cache = r->glyph_cache;
  r->glyph_cache = r->fallback_cache;
  glyph_cache_entry_t *entry =
      glyph_cache_get_entry(r, r->fallback_face, codepoint, false);
  r->fallback_cache = r->glyph_cache;
  r->glyph_cache = base_cache;
  return entry;
}

/**
 * Lookup or create glyph cache entry.
 * If glyph is already cached in the renderer's font-specific cache, returns
 * cached bitmap. Otherwise, loads and renders glyph, caches it, returns
 * rendered bitmap.
 */
static FT_Bitmap *glyph_cache_get(terminal_renderer_t *r, FT_Face face,
                                  uint32_t codepoint) {
  glyph_cache_entry_t *entry = glyph_cache_get_entry(r, face, codepoint, false);
  if (!entry)
    return NULL;
  r->bitmap_view = (FT_Bitmap){.width = entry->width,
                               .rows = entry->rows,
                               .pitch = entry->pitch,
                               .buffer = entry->bitmap_buf};
  return &r->bitmap_view;
}

static int screen_damage(VTermRect r, void *u) {
  (void)r;
  (void)u;
  return 1;
}

static VTermScreenCallbacks g_vterm_cbs = {.damage = screen_damage};

/**
 * Map ASCII characters to Matrix font's Private Use Area glyphs
 * (U+E900-U+E91A). The Matrix-Resurrected font has 27 decorative glyphs in the
 * PUA. Map printable ASCII characters to cycle through these glyphs.
 */
static uint32_t matrix_char_map(uint32_t ascii_char) {
  // Matrix font glyphs: U+E900 to U+E91A (27 glyphs total)
  const uint32_t matrix_start = 0xE900;
  const uint32_t matrix_count = 27;

  // If it's already in the PUA range, return as-is
  if (ascii_char >= 0xE900 && ascii_char <= 0xE91A) {
    return ascii_char;
  }

  // Map printable ASCII (32-126) to matrix glyphs
  if (ascii_char >= 32 && ascii_char <= 126) {
    // Coverage order measured from the bundled Matrix-Resurrected font at 10px,
    // spanning all 27 PUA glyphs with 6 overlapping choices per density band so
    // uniform regions show varied Matrix symbols instead of repeating 4 glyphs.
    static const uint8_t glyphs[6][6] = {
        {15, 18, 19, 20, 1, 26}, {20, 1, 26, 25, 23, 0}, {23, 0, 3, 13, 6, 7},
        {12, 16, 24, 17, 8, 10}, {9, 4, 22, 21, 12, 16}, {2, 11, 14, 5, 9, 4},
    };
    int group = digital_rain_glyph_group(ascii_char);
    if (group >= 0) {
      uint32_t slot = (ascii_char * 5u + (ascii_char >> 2)) % 6u;
      return matrix_start + glyphs[group][slot];
    }
    return matrix_start + (ascii_char - 32) % matrix_count;
  }

  // Return unmapped characters as-is (will have no glyph)
  return ascii_char;
}

/**
 * Alpha-composite a FreeType bitmap glyph at pixel (px,py) with fg/bg colors.
 */
static void blit_glyph(terminal_renderer_t *r, const glyph_cache_entry_t *entry,
                       int px, int py, uint8_t fr, uint8_t fg, uint8_t fb,
                       uint8_t br, uint8_t bg, uint8_t bb) {
  // Clip once, outside the pixel loop, so WASM can vectorize alpha blending.
  int first_col = px < 0 ? -px : 0;
  int last_col = entry->width;
  if (px + last_col > r->width_px)
    last_col = r->width_px - px;
  int first_row = py < 0 ? -py : 0;
  int last_row = entry->rows;
  if (py + last_row > r->height_px)
    last_row = r->height_px - py;
  if (first_col >= last_col || first_row >= last_row)
    return;

  const int width = last_col - first_col;
  const bool bloom = r->is_matrix_font && fr > 64 && fg > 64 && fb > 64 &&
                     (fr > 200 || fg > 200 || fb > 200);
  const bool black_bg = (br | bg | bb) == 0;

  if (!bloom && black_bg) {
    for (int row = first_row; row < last_row; row++) {
      const uint8_t *alpha = entry->bitmap_buf + row * entry->pitch + first_col;
      uint8_t *line =
          r->framebuffer + (py + row) * r->pitch + (px + first_col) * 4;
      for (int col = 0; col < width; col++) {
        unsigned a = alpha[col];
        if (!a)
          continue;
        uint8_t *dst = line + col * 4;
        dst[0] = (uint8_t)((fr * a) / 255);
        dst[1] = (uint8_t)((fg * a) / 255);
        dst[2] = (uint8_t)((fb * a) / 255);
        dst[3] = 255;
      }
    }
    return;
  }

  if (!bloom) {
    for (int row = first_row; row < last_row; row++) {
      const uint8_t *alpha = entry->bitmap_buf + row * entry->pitch + first_col;
      uint8_t *line =
          r->framebuffer + (py + row) * r->pitch + (px + first_col) * 4;
      for (int col = 0; col < width; col++) {
        unsigned a = alpha[col];
        if (!a)
          continue;
        unsigned inv = 255u - a;
        uint8_t *dst = line + col * 4;
        dst[0] = (uint8_t)((fr * a + br * inv) / 255);
        dst[1] = (uint8_t)((fg * a + bg * inv) / 255);
        dst[2] = (uint8_t)((fb * a + bb * inv) / 255);
        dst[3] = 255;
      }
    }
    return;
  }

  for (int row = first_row; row < last_row; row++) {
    const uint8_t *alpha = entry->bitmap_buf + row * entry->pitch + first_col;
    uint8_t *line =
        r->framebuffer + (py + row) * r->pitch + (px + first_col) * 4;
    for (int col = 0; col < width; col++) {
      unsigned a = alpha[col];
      // A small local bloom softens pale rain heads without blurring the body.
      int x = first_col + col;
      unsigned glow = 0;
      if (x > 0)
        glow += entry->bitmap_buf[row * entry->pitch + x - 1];
      if (x + 1 < entry->width)
        glow += entry->bitmap_buf[row * entry->pitch + x + 1];
      if (row > 0)
        glow += entry->bitmap_buf[(row - 1) * entry->pitch + x];
      if (row + 1 < entry->rows)
        glow += entry->bitmap_buf[(row + 1) * entry->pitch + x];
      a += (255u - a) * glow / (255u * 24u);
      if (!a)
        continue;
      unsigned inv = 255u - a;
      uint8_t *dst = line + col * 4;
      dst[0] = (uint8_t)((fr * a + br * inv) / 255);
      dst[1] = (uint8_t)((fg * a + bg * inv) / 255);
      dst[2] = (uint8_t)((fb * a + bb * inv) / 255);
      dst[3] = 255;
    }
  }
}

asciichat_error_t term_renderer_create(const term_renderer_config_t *cfg,
                                       terminal_renderer_t **out) {
  if (!cfg || !out || cfg->cols <= 0 || cfg->rows <= 0)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Missing font renderer configuration or output");
  *out = NULL;
  if (cfg->font_data_size > LONG_MAX ||
      (cfg->font_data_size && !cfg->font_data))
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid font data or size");
  terminal_renderer_t *r = SAFE_CALLOC(1, sizeof(*r), terminal_renderer_t *);
  r->cols = cfg->cols;
  r->rows = cfg->rows;
  r->theme = cfg->theme;

  if (FT_Init_FreeType(&r->ft_lib)) {
    SAFE_FREE(r);
    return SET_ERRNO(ERROR_INIT, "FreeType init failed");
  }

  FT_Error face_error;
  if (cfg->font_data && cfg->font_data_size > 0) {
    face_error =
        FT_New_Memory_Face(r->ft_lib, cfg->font_data,
                           (FT_Long)cfg->font_data_size, 0, &r->ft_face);
  } else {
    face_error = FT_New_Face(r->ft_lib, cfg->font_spec, 0, &r->ft_face);
  }
  if (face_error) {
    FT_Done_FreeType(r->ft_lib);
    SAFE_FREE(r);
    if (face_error == FT_Err_Cannot_Open_Resource)
      return SET_ERRNO(ERROR_NOT_FOUND,
                       "Cannot open font '%s' (FreeType error %d)",
                       cfg->font_spec, face_error);
    // Older FreeType versions recognize an HVF SFNT wrapper, then reject its
    // missing TrueType outline tables instead of reporting an unknown format.
    if (face_error == FT_Err_Unknown_File_Format ||
        face_error == FT_Err_Unimplemented_Feature ||
        face_error == FT_Err_Locations_Missing)
      return SET_ERRNO(ERROR_NOT_SUPPORTED,
                       "Unsupported font format: '%s' (FreeType error %d). HVF "
                       "fonts require HVF-enabled FreeType "
                       "2.15+ on macOS 15.4+ or iOS 18.4+",
                       cfg->font_spec, face_error);
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid font '%s' (FreeType error %d)", cfg->font_spec,
                     face_error);
  }

  // Some older FreeType drivers can open an SFNT container without supporting
  // its outlines. Check the parsed table directory before accepting that face.
  FT_ULong hvf_size = 0;
  bool is_hvf = FT_IS_SFNT(r->ft_face) &&
                FT_Load_Sfnt_Table(r->ft_face, FT_MAKE_TAG('h', 'v', 'g', 'l'),
                                   0, NULL, &hvf_size) == 0;
  const char *font_format = FT_Get_Font_Format(r->ft_face);
  if (is_hvf) {
    bool supported = false;
#ifdef __APPLE__
    if (__builtin_available(macOS 15.4, iOS 18.4, *))
      supported = font_format && strcmp(font_format, "HVF") == 0;
#endif
    if (!supported) {
      FT_Done_Face(r->ft_face);
      FT_Done_FreeType(r->ft_lib);
      SAFE_FREE(r);
      return SET_ERRNO(ERROR_NOT_SUPPORTED,
                       "Unsupported HVF font '%s': requires HVF-enabled "
                       "FreeType 2.15+ on macOS 15.4+ or iOS 18.4+",
                       cfg->font_spec);
    }
  }
  log_debug("Loaded font '%s' using FreeType format %s", cfg->font_spec,
            font_format ? font_format : "unknown");

  // Detect if this is the matrix font (needs character mapping to Private Use
  // Area)
  r->is_matrix_font = (strstr(cfg->font_spec, "matrix") != NULL ||
                       strstr(cfg->font_spec, "Matrix") != NULL) ||
                      (cfg->font_data != NULL && GET_OPTION(matrix_rain));
  if (r->is_matrix_font) {
    log_debug(
        "Detected matrix font - will use Private Use Area character mapping");
  }

  // Handle scalable vs bitmap fonts differently
  // Bitmap fonts (like matrix) don't respond to FT_Set_Char_Size
  // Instead, use FT_Set_Pixel_Sizes to request a specific pixel size
  if (r->ft_face->num_fixed_sizes > 0) {
    // Bitmap font: use FT_Set_Pixel_Sizes to select appropriate size (12px is
    // reasonable for ASCII)
    int err = FT_Set_Pixel_Sizes(r->ft_face, 12, 12);
    log_debug("[BITMAP] FT_Set_Pixel_Sizes(12, 12) returned %d", err);

    // If that fails, try FT_Select_Size as fallback
    if (err != 0) {
      err = FT_Select_Size(r->ft_face, 0); // Use first available strike
      log_debug("[BITMAP FALLBACK] FT_Select_Size(0) returned %d", err);
    }
    if (err != 0) {
      FT_Done_Face(r->ft_face);
      FT_Done_FreeType(r->ft_lib);
      SAFE_FREE(r);
      return SET_ERRNO(
          ERROR_NOT_SUPPORTED,
          "Font '%s' has no usable bitmap size (FreeType error %d)",
          cfg->font_spec, err);
    }
  } else {
    // Scalable font: use FT_Set_Char_Size
    // FT_Set_Char_Size takes 1/64pt units and DPI — supports fractional point
    // sizes. 96 DPI is the standard screen DPI used here; the 64 factor is
    // the 26.6 fixed-point scale.
    int err = FT_Set_Char_Size(r->ft_face, 0,
                               (FT_F26Dot6)(cfg->font_size_pt * 64.0), 96, 96);
    log_debug(
        "[SCALABLE] FT_Set_Char_Size(size_pt=%.1f → %ld 1/64pt) returned %d",
        cfg->font_size_pt, (long)(cfg->font_size_pt * 64.0), err);
    if (err != 0) {
      FT_Done_Face(r->ft_face);
      FT_Done_FreeType(r->ft_lib);
      SAFE_FREE(r);
      return SET_ERRNO(ERROR_NOT_SUPPORTED,
                       "Font '%s' cannot be sized (FreeType error %d)",
                       cfg->font_spec, err);
    }
  }

  // For matrix fonts, try PUA glyph first (U+E900) since ASCII chars might not
  // have bitmap data For other fonts, start with 'M'
  int load_err;
  if (r->is_matrix_font) {
    log_debug("Matrix font detected: trying PUA glyph U+E900 first");
    load_err = FT_Load_Char(r->ft_face, 0xE900, FT_LOAD_RENDER);
    log_debug("FT_Load_Char(U+E900) returned %d", load_err);

    // If PUA glyph fails, try ASCII fallback
    if (load_err != 0) {
      log_debug("U+E900 failed, trying fallback character 'M'");
      load_err = FT_Load_Char(r->ft_face, 'M', FT_LOAD_RENDER);
      log_debug("FT_Load_Char('M') returned %d", load_err);
    }
  } else {
    // For non-matrix fonts, standard approach
    load_err = FT_Load_Char(r->ft_face, 'M', FT_LOAD_RENDER);
    log_debug("FT_Load_Char('M', FT_LOAD_RENDER) returned %d", load_err);

    // For bitmap fonts (like matrix), FT_Load_Char may fail if the character
    // doesn't exist. Try a fallback character if 'M' fails.
    if (load_err != 0 && r->ft_face->num_fixed_sizes > 0) {
      log_debug("FT_Load_Char('M') failed for bitmap font, trying fallback "
                "character 'A'");
      load_err = FT_Load_Char(r->ft_face, 'A', FT_LOAD_RENDER);
      log_debug("FT_Load_Char('A') returned %d", load_err);

      if (load_err != 0) {
        // Last resort: try a PUA glyph for unknown bitmap fonts
        log_debug("FT_Load_Char('A') also failed, trying PUA glyph U+E900");
        load_err = FT_Load_Char(r->ft_face, 0xE900, FT_LOAD_RENDER);
        log_debug("FT_Load_Char(U+E900) returned %d", load_err);
      }
    }
  }

  if (load_err != 0) {
    FT_Done_Face(r->ft_face);
    FT_Done_FreeType(r->ft_lib);
    SAFE_FREE(r);
    return SET_ERRNO(ERROR_NOT_SUPPORTED,
                     "Font '%s' cannot render glyphs (FreeType error %d)",
                     cfg->font_spec, load_err);
  }

  // For monospace ASCII grid: use advance.x (proper character spacing) and
  // rendered height
  FT_Pos advance_x_26_6 = r->ft_face->glyph->advance.x;
  log_debug("advance.x (26.6pt)=%ld", advance_x_26_6);

  // Stretch adds one pixel of spacing. Keep the cell width small enough
  // that its RGBA pitch and the height correction can be represented.
  bool stretch_mode = GET_OPTION(stretch);
  FT_Pos advance_px =
      advance_x_26_6 >= 0
          ? (FT_Pos)((uint64_t)advance_x_26_6 >> 6U)
          : -1 - (FT_Pos)((uint64_t)(-(advance_x_26_6 + 1)) >> 6U);
  if (advance_px > INT_MAX / 4 - (int)stretch_mode ||
      r->ft_face->glyph->bitmap.rows > INT_MAX) {
    FT_Done_Face(r->ft_face);
    FT_Done_FreeType(r->ft_lib);
    SAFE_FREE(r);
    return SET_ERRNO(ERROR_INVALID_PARAM, "Terminal glyph is too large");
  }
  if (advance_px <= 0) {
    log_warn("cell_w is %ld (invalid), using default 10px", advance_px);
    advance_px = 10;
  }
  r->cell_w = (int)advance_px + (int)stretch_mode;

  // For both bitmap and scalable fonts, use the actual glyph bitmap height
  // This ensures text doesn't overflow cells. Using size->metrics.height (line
  // spacing) instead of bitmap.rows causes cells to be too large and text to
  // overflow.
  r->cell_h = r->ft_face->glyph->bitmap.rows;
  int raw_bitmap_top = r->ft_face->glyph->bitmap_top;
  log_debug("cell_h=%d (from bitmap.rows), raw_bitmap_top=%d", r->cell_h,
            raw_bitmap_top);

  // Fallback: if cell_h is 0 (bitmap failed to load), use aspect ratio
  // calculation
  if (r->cell_h <= 0) {
    log_warn("cell_h is 0 (FT_Load_Char failed or no bitmap), using aspect "
             "ratio fallback");
    r->cell_h = r->cell_w * 2;
    log_debug("FALLBACK: cell_h set to %d (2x width=%d)", r->cell_h, r->cell_w);
  }

  // Apply aspect ratio correction unless --stretch is specified
  // Terminal characters are typically 2:1 (height:width) to appear normal
  // BUT: only correct if the loaded glyph height is reasonably close (±30%)
  // This prevents huge jumps from small glyphs (e.g., 8px → 32px)
  if (!stretch_mode && r->cell_h > 0) {
    int corrected_h = r->cell_w * 2;
    int min_acceptable = (int)((int64_t)corrected_h * 70 / 100);
    int max_acceptable = (int)((int64_t)corrected_h * 130 / 100);

    if (r->cell_h < min_acceptable || r->cell_h > max_acceptable) {
      // Loaded height is far from expected, apply correction
      log_debug("ASPECT_RATIO: Correcting cell_h from %d to %d (out of range "
                "[%d,%d], 2x width=%d)",
                r->cell_h, corrected_h, min_acceptable, max_acceptable,
                r->cell_w);
      r->cell_h = corrected_h;
    } else if (corrected_h != r->cell_h) {
      // Loaded height is close to expected, fine-tune by small amount only
      int delta = corrected_h - r->cell_h;
      if (delta > 4 || delta < -4) {
        // Only apply if difference is more than 4px
        log_debug("ASPECT_RATIO: Fine-tuning cell_h from %d to %d (within "
                  "acceptable range, 2x width=%d)",
                  r->cell_h, corrected_h, r->cell_w);
        r->cell_h = corrected_h;
      } else {
        log_debug(
            "ASPECT_RATIO: Keeping cell_h=%d (close to target %d, delta=%d)",
            r->cell_h, corrected_h, delta);
      }
    }
  }

  // Raster row offsets and pitches are represented as signed integers.
  int framebuffer_size;
  if (ckd_mul(&r->width_px, r->cols, r->cell_w) ||
      ckd_mul(&r->height_px, r->rows, r->cell_h) ||
      ckd_mul(&r->pitch, r->width_px, 4) ||
      ckd_mul(&framebuffer_size, r->pitch, r->height_px)) {
    FT_Done_Face(r->ft_face);
    FT_Done_FreeType(r->ft_lib);
    SAFE_FREE(r);
    return SET_ERRNO(ERROR_INVALID_PARAM, "Terminal raster is too large");
  }

  // Position baseline vertically within the cell.
  // Baseline should be positioned at approximately 75% of cell height to allow
  // proper glyph rendering with space both above and below. This prevents
  // glyphs from being clipped at the cell boundaries.
  //
  // Baseline position: y_glyph = py + r->baseline - g->bitmap_top
  // We want: 0 <= baseline - bitmap_top < cell_h (glyph fits within cell)
  // Choose: baseline = (3 * cell_h) / 4 (positions at 75% height)
  r->baseline = (3 * r->cell_h) / 4;
  log_debug("baseline set to %d (75%% of cell_h=%d)", r->baseline, r->cell_h);

  log_debug("calculated dimensions: width_px=%d (cols=%d * cell_w=%d), "
            "height_px=%d (rows=%d * cell_h=%d)",
            r->width_px, r->cols, r->cell_w, r->height_px, r->rows, r->cell_h);
  log_debug("Allocating framebuffer: %d bytes total (%d pitch * %d height)",
            framebuffer_size, r->pitch, r->height_px);
  r->framebuffer = SAFE_MALLOC((size_t)framebuffer_size, uint8_t *);

  r->vt = vterm_new(r->rows, r->cols);
  r->vts = vterm_obtain_screen(r->vt);

  // Enable UTF-8 encoding so vterm correctly parses multi-byte characters
  vterm_set_utf8(r->vt, 1);

  // Set size BEFORE reset to ensure screen is allocated with correct dimensions
  vterm_set_size(r->vt, r->rows, r->cols);
  log_debug("vterm_set_size called with rows=%d cols=%d", r->rows, r->cols);

  vterm_screen_set_callbacks(r->vts, &g_vterm_cbs, r);
  // Reset MUST come before any input writing to initialize state correctly
  vterm_screen_reset(r->vts, 1);

  uint8_t red, green, blue;
  VTermColor foreground, background;
  terminal_get_default_foreground_color(r->theme, &red, &green, &blue);
  vterm_color_rgb(&foreground, red, green, blue);
  terminal_get_default_background_color(r->theme, &red, &green, &blue);
  vterm_color_rgb(&background, red, green, blue);
  vterm_screen_set_default_colors(r->vts, &foreground, &background);

  // Verify the size was set correctly after reset
  int vt_rows, vt_cols;
  vterm_get_size(r->vt, &vt_rows, &vt_cols);
  log_debug("vterm_get_size returned rows=%d cols=%d (expected %d,%d)", vt_rows,
            vt_cols, r->rows, r->cols);

  // CRITICAL: Set size AGAIN after reset, as reset may have affected it
  vterm_set_size(r->vt, r->rows, r->cols);
  log_debug("vterm_set_size called AGAIN after reset");

  // Initialize per-renderer glyph cache (empty, will populate on demand)
  r->glyph_cache = NULL;

  *out = r;
  return ASCIICHAT_OK;
}

asciichat_error_t term_renderer_set_zalgo(terminal_renderer_t *r, int level) {
  if (!r || level < 0 || level > 10)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Zalgo raster level must be 0-10");
  if (level && !r->zalgo_face) {
    if (FT_New_Memory_Face(r->ft_lib, g_font_default,
                           (FT_Long)g_font_default_size, 0, &r->zalgo_face))
      return SET_ERRNO(ERROR_INIT, "Cannot load Zalgo combining font");
    if (FT_Set_Pixel_Sizes(r->zalgo_face, 0, (FT_UInt)(r->cell_w * 2))) {
      FT_Done_Face(r->zalgo_face);
      r->zalgo_face = NULL;
      return SET_ERRNO(ERROR_INIT, "Cannot size Zalgo combining font");
    }
  }
  r->zalgo_level = level;
  return ASCIICHAT_OK;
}

void term_renderer_set_plain_text(terminal_renderer_t *r, bool plain_text) {
  if (!r || r->plain_text == plain_text)
    return;
  r->plain_text = plain_text;
  for (size_t i = 0; i < CELL_CACHE_SIZE; i++)
    r->cells[i].valid = false;
}

/** Paint marks after all cell backgrounds, so neighboring rows cannot erase
 * them. */
static void render_zalgo(terminal_renderer_t *r, int offset_x, int offset_y,
                         uint64_t time_ns) {
  if (!r->zalgo_level)
    return;
  time_ns = ascii_random_animation_time(&r->zalgo_frame_index,
                                        (unsigned)GET_OPTION(fps), time_ns);
  zalgo_field_t field;
  zalgo_field_init(&field, (uint32_t)r->cols, (uint32_t)r->rows,
                   (float)r->cell_h / (float)r->cell_w, time_ns);
  // Reuse the glyph cache machinery with a separate cache for the combining
  // font.
  glyph_cache_entry_t *base_cache = r->glyph_cache;
  r->glyph_cache = r->zalgo_cache;
  for (int row = 0; row < r->rows; row++) {
    for (int col = 0; col < r->cols; col++) {
      VTermScreenCell cell;
      vterm_screen_get_cell(r->vts, (VTermPos){row, col}, &cell);
      if (cell.chars[0] <= ' ' || cell.chars[0] >= 0x7f)
        continue;
      uint16_t marks[ZALGO_MAX_MARKS];
      unsigned count = zalgo_field_marks(&field, (uint32_t)row, (uint32_t)col,
                                         r->zalgo_level, marks);
      if (!count)
        continue;
      VTermColor color = cell.fg;
      vterm_screen_convert_color_to_rgb(r->vts, &color);
      int above = 0, below = 0;
      for (unsigned i = 0; i < count; i++) {
        uint32_t cp = marks[i];
        FT_Bitmap *bitmap = glyph_cache_get(r, r->zalgo_face, cp);
        glyph_cache_entry_t *entry = NULL;
        HASH_FIND_INT(r->glyph_cache, &cp, entry);
        if (!bitmap || !entry)
          continue;
        int x =
            offset_x + col * r->cell_w + (r->cell_w - (int)bitmap->width) / 2;
        int y = offset_y + row * r->cell_h + r->baseline - entry->bitmap_top;
        if (i && cp < 0x0320) {
          y -= above;
          above += (int)bitmap->rows + 1;
        } else if (i) {
          y += below;
          below += (int)bitmap->rows + 1;
        }
        for (unsigned by = 0; by < bitmap->rows; by++) {
          int dy = y + (int)by;
          if (dy < 0 || dy >= r->height_px)
            continue;
          for (unsigned bx = 0; bx < bitmap->width; bx++) {
            int dx = x + (int)bx;
            if (dx < 0 || dx >= r->width_px)
              continue;
            // Keep the base letter legible where the combining glyphs overlap.
            unsigned alpha =
                (unsigned)bitmap->buffer[by * bitmap->pitch + bx] * 3 / 4;
            uint8_t *dst = r->framebuffer + dy * r->pitch + dx * 4;
            dst[0] =
                (uint8_t)((color.rgb.red * alpha + dst[0] * (255 - alpha)) /
                          255);
            dst[1] =
                (uint8_t)((color.rgb.green * alpha + dst[1] * (255 - alpha)) /
                          255);
            dst[2] =
                (uint8_t)((color.rgb.blue * alpha + dst[2] * (255 - alpha)) /
                          255);
          }
        }
      }
    }
  }
  r->zalgo_cache = r->glyph_cache;
  r->glyph_cache = base_cache;
}

static void clear_framebuffer_rgba(terminal_renderer_t *r, uint8_t bg_r,
                                   uint8_t bg_g, uint8_t bg_b) {
  const uint8_t px_bytes[4] = {bg_r, bg_g, bg_b, 255};
  uint32_t bg_pixel;
  memcpy(&bg_pixel, px_bytes, sizeof(bg_pixel));
  size_t pixel_count = (size_t)r->width_px * (size_t)r->height_px;
  if (r->pitch == r->width_px * 4) {
    uint32_t *dst = (uint32_t *)r->framebuffer;
    for (size_t i = 0; i < pixel_count; i++)
      dst[i] = bg_pixel;
  } else {
    for (int y = 0; y < r->height_px; y++) {
      uint32_t *line =
          (uint32_t *)(r->framebuffer + (size_t)y * (size_t)r->pitch);
      for (int x = 0; x < r->width_px; x++)
        line[x] = bg_pixel;
    }
  }
}

static asciichat_error_t render_cell_direct(terminal_renderer_t *r, int px,
                                            int py, uint32_t codepoint,
                                            uint8_t fr, uint8_t fg, uint8_t fb,
                                            uint8_t br, uint8_t bg, uint8_t bb,
                                            bool default_bg) {
  bool block =
      codepoint == 0x2580 || codepoint == 0x2584 || codepoint == 0x2588;
  if (block || !default_bg) {
    const uint8_t fg_bytes[4] = {fr, fg, fb, 255};
    const uint8_t bg_bytes[4] = {br, bg, bb, 255};
    uint32_t fg_px, bg_px;
    memcpy(&fg_px, fg_bytes, sizeof(fg_px));
    memcpy(&bg_px, bg_bytes, sizeof(bg_px));
    int x0 = px < 0 ? 0 : px;
    int x1 = px + r->cell_w > r->width_px ? r->width_px : px + r->cell_w;
    if (x0 < x1) {
      for (int dy = 0; dy < r->cell_h; dy++) {
        int y = py + dy;
        if (y < 0 || y >= r->height_px)
          continue;
        bool block_fg =
            block &&
            (codepoint == 0x2588 ||
             (codepoint == 0x2580 ? dy < r->cell_h / 2 : dy >= r->cell_h / 2));
        uint32_t fill = block_fg ? fg_px : bg_px;
        uint32_t *line =
            (uint32_t *)(r->framebuffer + (size_t)y * (size_t)r->pitch) + x0;
        int span = x1 - x0;
        for (int dx = 0; dx < span; dx++)
          line[dx] = fill;
      }
    }
    if (block)
      return ASCIICHAT_OK;
  }

  if (!codepoint || codepoint == ' ')
    return ASCIICHAT_OK;

  // Pure-black (or background-colored) ASCII cells on the default background
  // blend identically to the cleared framebuffer; skip blitting to save work.
  if (default_bg && codepoint < 128 && fr == br && fg == bg && fb == bb)
    return ASCIICHAT_OK;

  glyph_cache_entry_t *cache_entry = NULL;
  if (r->is_matrix_font && r->plain_text) {
    cache_entry = lookup_matrix_fallback_glyph(r, codepoint);
  }
  if (!cache_entry) {
    uint32_t char_to_render =
        r->is_matrix_font ? matrix_char_map(codepoint) : codepoint;
    cache_entry = glyph_cache_get_entry(r, r->ft_face, char_to_render, true);
    if (!cache_entry && r->is_matrix_font) {
      cache_entry = lookup_matrix_fallback_glyph(r, codepoint);
    }
  }
  if (cache_entry && cache_entry->width > 0 && cache_entry->rows > 0) {
    blit_glyph(r, cache_entry, px + cache_entry->bitmap_left,
               py + r->baseline - cache_entry->bitmap_top, fr, fg, fb, br, bg,
               bb);
    return ASCIICHAT_OK;
  }

  if (codepoint >= 0x2800 && codepoint <= 0x28ff) {
    static const unsigned dot_bits[4][2] = {{0, 3}, {1, 4}, {2, 5}, {6, 7}};
    unsigned pattern = codepoint - 0x2800;
    int dot_w = r->cell_w / 4 > 0 ? r->cell_w / 4 : 1;
    int dot_h = r->cell_h / 8 > 0 ? r->cell_h / 8 : 1;
    for (int dot_row = 0; dot_row < 4; dot_row++) {
      for (int dot_col = 0; dot_col < 2; dot_col++) {
        if (!(pattern & (1U << dot_bits[dot_row][dot_col])))
          continue;
        int left = px + (2 * dot_col + 1) * r->cell_w / 4 - dot_w / 2;
        int top = py + (2 * dot_row + 1) * r->cell_h / 8 - dot_h / 2;
        for (int dy = 0; dy < dot_h; dy++) {
          for (int dx = 0; dx < dot_w; dx++) {
            int x = left + dx, y = top + dy;
            if (x < px || x >= px + r->cell_w || y < py ||
                y >= py + r->cell_h || x < 0 || x >= r->width_px || y < 0 ||
                y >= r->height_px)
              continue;
            uint8_t *pixel = r->framebuffer + y * r->pitch + x * 4;
            pixel[0] = fr;
            pixel[1] = fg;
            pixel[2] = fb;
            pixel[3] = 255;
          }
        }
      }
    }
    return ASCIICHAT_OK;
  }

  // Missing Unicode glyph (e.g. emoji like ⏱ U+23F1 in log overlays): skip
  // variation selectors/joiners and fall back to '?' (via fallback/primary
  // font) instead of aborting the entire frame with ERROR_NOT_SUPPORTED.
  if (codepoint == 0xFE0E || codepoint == 0xFE0F || codepoint == 0x200D)
    return ASCIICHAT_OK;
  glyph_cache_entry_t *replacement =
      r->is_matrix_font ? lookup_matrix_fallback_glyph(r, '?')
                        : glyph_cache_get_entry(r, r->ft_face, '?', true);
  if (replacement && replacement->width > 0 && replacement->rows > 0) {
    blit_glyph(r, replacement, px + replacement->bitmap_left,
               py + r->baseline - replacement->bitmap_top, fr, fg, fb, br, bg,
               bb);
  }
  return ASCIICHAT_OK;
}

/**
 * Single-pass direct renderer for standard truecolor/monochrome ANSI frames
 * (SGR 0/38;2/48;2, CSI H home, CSI b REP, CR/LF, and single-width glyphs).
 * Returns true if the entire frame was rendered directly (with *status set);
 * returns false to fall back to libvterm for complex terminal sequences.
 */
static bool try_render_fast_ansi(terminal_renderer_t *r, const char *frame,
                                 size_t len, uint8_t def_fg_r, uint8_t def_fg_g,
                                 uint8_t def_fg_b, uint8_t def_bg_r,
                                 uint8_t def_bg_g, uint8_t def_bg_b,
                                 asciichat_error_t *status) {
  // Fast pre-scan: verify the frame uses only the simple ANSI subset before
  // painting into the framebuffer so a fallback never leaves partial pixels.
  bool drew_cell = false;
  for (size_t i = 0; i < len;) {
    unsigned char c = (unsigned char)frame[i];
    if (c == '\033') {
      if (i + 2 >= len || frame[i + 1] != '[')
        return false;
      size_t j = i + 2;
      bool private_mode = false;
      if (j < len && frame[j] == '?') {
        private_mode = true;
        j++;
      }
      uint32_t params[16] = {0};
      size_t count = 1;
      bool has_digits = false;
      while (j < len &&
             ((frame[j] >= '0' && frame[j] <= '9') || frame[j] == ';')) {
        if (frame[j] == ';') {
          if (++count > 16)
            return false;
        } else {
          has_digits = true;
          uint32_t digit = (uint32_t)(frame[j] - '0');
          if (params[count - 1] > (16384u - digit) / 10u)
            return false;
          params[count - 1] = params[count - 1] * 10u + digit;
        }
        j++;
      }
      if (j >= len)
        return false;
      char cmd = frame[j++];
      if (private_mode) {
        if ((cmd == 'h' || cmd == 'l') && count == 1 &&
            (params[0] == 7 || params[0] == 25 || params[0] == 2026)) {
          i = j;
          continue;
        }
        return false;
      }
      if (cmd == 'J') {
        if (drew_cell || count != 1 || params[0] != 2)
          return false;
      } else if (cmd == 'r') {
        if (has_digits)
          return false;
      } else if (cmd == 'G') {
        if (count != 1 || (has_digits && params[0] > (uint32_t)r->cols))
          return false;
      } else if (cmd == 'H') {
        if (drew_cell || count > 2 || params[0] > 1 || params[count - 1] > 1)
          return false;
      } else if (cmd == 'b') {
        if (count != 1)
          return false;
      } else if (cmd == 'm') {
        if (!has_digits && count == 1) {
          // \033[m reset
        } else {
          for (size_t k = 0; k < count; k++) {
            uint32_t v = params[k];
            if (v == 0)
              continue;
            if ((v == 38 || v == 48) && k + 4 < count && params[k + 1] == 2 &&
                params[k + 2] <= 255 && params[k + 3] <= 255 &&
                params[k + 4] <= 255) {
              k += 4;
              continue;
            }
            return false;
          }
        }
      } else {
        return false;
      }
      i = j;
      continue;
    }
    if (c == '\r' || c == '\n') {
      i++;
      continue;
    }
    if (c < 0x20 || c == 0x7f)
      return false;
    drew_cell = true;
    if (c >= 0x80) {
      uint32_t cp = 0;
      int bytes = utf8_decode((const uint8_t *)frame + i, &cp);
      if (bytes <= 0 || i + (size_t)bytes > len)
        return false;
      // Only handle known 1-cell Unicode ranges directly (blocks, Braille,
      // Matrix PUA); delegate wide/combining Unicode to libvterm.
      if (!((cp >= 0x2580 && cp <= 0x259f) || (cp >= 0x2800 && cp <= 0x28ff) ||
            (cp >= 0xE900 && cp <= 0xE91A)))
        return false;
      i += (size_t)bytes;
      continue;
    }
    i++;
  }

  int grid_width_px = r->cols * r->cell_w;
  int grid_height_px = r->rows * r->cell_h;
  int offset_x = (r->width_px - grid_width_px) / 2;
  int offset_y = (r->height_px - grid_height_px) / 2;

  uint8_t fr = def_fg_r, fg = def_fg_g, fb = def_fg_b;
  uint8_t br = def_bg_r, bg = def_bg_g, bb = def_bg_b;
  bool default_bg = true;
  int row = 0, col = 0;
  uint32_t last_cp = 0;
  bool has_last = false;

  for (size_t i = 0; i < len;) {
    unsigned char c = (unsigned char)frame[i];
    if (c == '\033') {
      i += 2; // Skip ESC[
      bool private_mode = false;
      if (i < len && frame[i] == '?') {
        private_mode = true;
        i++;
      }
      uint32_t params[16] = {0};
      size_t count = 1;
      bool has_digits = false;
      while (i < len &&
             ((frame[i] >= '0' && frame[i] <= '9') || frame[i] == ';')) {
        if (frame[i] == ';') {
          count++;
        } else {
          has_digits = true;
          params[count - 1] =
              params[count - 1] * 10u + (uint32_t)(frame[i] - '0');
        }
        i++;
      }
      char cmd = frame[i++];
      if (private_mode || cmd == 'J' || cmd == 'r') {
        continue;
      }
      if (cmd == 'G') {
        col = (has_digits && params[0] > 0) ? (int)(params[0] - 1u) : 0;
        if (col >= r->cols)
          col = r->cols - 1;
        has_last = false;
      } else if (cmd == 'H') {
        row = 0;
        col = 0;
        has_last = false;
      } else if (cmd == 'm') {
        if (!has_digits && count == 1) {
          fr = def_fg_r;
          fg = def_fg_g;
          fb = def_fg_b;
          br = def_bg_r;
          bg = def_bg_g;
          bb = def_bg_b;
          default_bg = true;
        } else {
          for (size_t k = 0; k < count; k++) {
            uint32_t v = params[k];
            if (v == 0) {
              fr = def_fg_r;
              fg = def_fg_g;
              fb = def_fg_b;
              br = def_bg_r;
              bg = def_bg_g;
              bb = def_bg_b;
              default_bg = true;
            } else if (v == 38) {
              fr = (uint8_t)params[k + 2];
              fg = (uint8_t)params[k + 3];
              fb = (uint8_t)params[k + 4];
              k += 4;
            } else if (v == 48) {
              br = (uint8_t)params[k + 2];
              bg = (uint8_t)params[k + 3];
              bb = (uint8_t)params[k + 4];
              default_bg = (br == def_bg_r && bg == def_bg_g && bb == def_bg_b);
              k += 4;
            }
          }
        }
      } else if (cmd == 'b' && has_last) {
        uint32_t repeats = params[0] ? params[0] : 1u;
        int py = offset_y + row * r->cell_h;
        for (uint32_t rep = 0; rep < repeats; rep++) {
          if (row < r->rows && col < r->cols) {
            asciichat_error_t err =
                render_cell_direct(r, offset_x + col * r->cell_w, py, last_cp,
                                   fr, fg, fb, br, bg, bb, default_bg);
            if (err != ASCIICHAT_OK) {
              *status = err;
              return true;
            }
          }
          if (col < r->cols - 1)
            col++;
        }
      }
      continue;
    }
    if (c == '\r') {
      col = 0;
      has_last = false;
      i++;
      continue;
    }
    if (c == '\n') {
      if (row < r->rows - 1) {
        row++;
        col = 0;
      }
      has_last = false;
      i++;
      continue;
    }

    uint32_t cp = c;
    int bytes = 1;
    if (c >= 0x80)
      bytes = utf8_decode((const uint8_t *)frame + i, &cp);
    if (row < r->rows && col < r->cols) {
      asciichat_error_t err = render_cell_direct(
          r, offset_x + col * r->cell_w, offset_y + row * r->cell_h, cp, fr, fg,
          fb, br, bg, bb, default_bg);
      if (err != ASCIICHAT_OK) {
        *status = err;
        return true;
      }
    }
    last_cp = cp;
    has_last = true;
    if (col < r->cols - 1)
      col++;
    i += (size_t)bytes;
  }

  *status = ASCIICHAT_OK;
  return true;
}

asciichat_error_t term_renderer_feed(terminal_renderer_t *r,
                                     const char *ansi_frame, size_t len) {
  if (!r || (!ansi_frame && len > 0)) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "renderer or frame is invalid");
  }

  uint64_t stage_start_ns = time_get_ns();
  // libvterm natively implements CSI REP.  Expanding those runs here turns a
  // compact network frame into synchronous browser-main-thread work before
  // every paint.
  const char *frame = ansi_frame;
  const size_t frame_len = len;

  // Clear framebuffer to ensure no leftover pixels from previous frames
  uint8_t def_fg_r, def_fg_g, def_fg_b;
  uint8_t def_bg_r, def_bg_g, def_bg_b;
  terminal_get_default_foreground_color(r->theme, &def_fg_r, &def_fg_g,
                                        &def_fg_b);
  terminal_get_default_background_color(r->theme, &def_bg_r, &def_bg_g,
                                        &def_bg_b);
  clear_framebuffer_rgba(r, def_bg_r, def_bg_g, def_bg_b);

  if (r->zalgo_level == 0) {
    asciichat_error_t fast_status = ASCIICHAT_OK;
    if (try_render_fast_ansi(r, frame, frame_len, def_fg_r, def_fg_g, def_fg_b,
                             def_bg_r, def_bg_g, def_bg_b, &fast_status)) {
      return fast_status;
    }
  }

  // Reset scrolling region and cursor position to prevent vertical shifts
  static const char reset_sequence[] = "\033[2J\033[H\033[r\033[?7l";
  vterm_input_write(r->vt, reset_sequence, sizeof(reset_sequence) - 1);

  // Count newlines to determine CRLF conversion size
  int newline_count = 0;
  for (size_t i = 0; i < frame_len; i++) {
    if (frame[i] == '\n')
      newline_count++;
  }

  // Convert LF-only line endings to CRLF (vterm expects CRLF)
  // This fixes cursor positioning on alternate rows
  char *fixed_frame = SAFE_MALLOC(frame_len + (size_t)newline_count, char *);
  if (!fixed_frame) {
    log_error("failed to allocate memory for CRLF conversion");
    return SET_ERRNO(ERROR_MEMORY, "CRLF conversion allocation failed");
  }

  size_t fixed_pos = 0;
  int frame_row = 0;
  for (size_t i = 0; i < frame_len; i++) {
    // A video frame is a fixed grid, not a scrolling terminal transcript.
    // A trailing newline on the bottom row must not scroll the whole image.
    if (frame[i] == '\n' && frame_row >= r->rows - 1) {
      continue;
    }
    fixed_frame[fixed_pos++] = frame[i];
    if (frame[i] == '\n' && (i == 0 || frame[i - 1] != '\r')) {
      // Insert carriage return before LF if not already preceded by CR
      fixed_frame[fixed_pos - 1] = '\r';
      fixed_frame[fixed_pos++] = '\n';
    }
    if (frame[i] == '\n')
      frame_row++;
  }

  vterm_input_write(r->vt, fixed_frame, fixed_pos);
  uint64_t parsed_ns = time_get_ns();
  SAFE_FREE(fixed_frame);

  // Calculate centering offsets to position grid in center of canvas
  int grid_width_px = r->cols * r->cell_w;
  int grid_height_px = r->rows * r->cell_h;
  int offset_x = (r->width_px - grid_width_px) / 2;
  int offset_y = (r->height_px - grid_height_px) / 2;

  int glyph_rendered_count = 0;
  int occupied_cell_count = 0;
  // ANSI 16/256 colors are indexed.  Converting them through libvterm for
  // every cell is especially expensive in the single-threaded WASM renderer.
  // A terminal palette has at most 256 entries and is stable for a frame.
  uint32_t indexed_rgb[ASCII_LUMINANCE_LEVELS] = {0};
  bool indexed_rgb_valid[ASCII_LUMINANCE_LEVELS] = {false};
  for (int row = 0; row < r->rows; row++) {
    for (int col = 0; col < r->cols; col++) {
      VTermScreenCell cell;
      vterm_screen_get_cell(r->vts, (VTermPos){row, col}, &cell);

      uint8_t fr, fg, fb, br, bg, bb;
      if (VTERM_COLOR_IS_RGB(&cell.fg)) {
        fr = cell.fg.rgb.red;
        fg = cell.fg.rgb.green;
        fb = cell.fg.rgb.blue;
      } else if (VTERM_COLOR_IS_INDEXED(&cell.fg)) {
        const uint8_t index = cell.fg.indexed.idx;
        if (!indexed_rgb_valid[index]) {
          VTermColor foreground = cell.fg;
          vterm_screen_convert_color_to_rgb(r->vts, &foreground);
          indexed_rgb[index] = ((uint32_t)foreground.rgb.red << 16U) |
                               ((uint32_t)foreground.rgb.green << 8U) |
                               (uint32_t)foreground.rgb.blue;
          indexed_rgb_valid[index] = true;
        }
        fr = (uint8_t)(indexed_rgb[index] >> 16U);
        fg = (uint8_t)(indexed_rgb[index] >> 8U);
        fb = (uint8_t)indexed_rgb[index];
      } else {
        fr = def_fg_r;
        fg = def_fg_g;
        fb = def_fg_b;
      }

      if (VTERM_COLOR_IS_RGB(&cell.bg)) {
        br = cell.bg.rgb.red;
        bg = cell.bg.rgb.green;
        bb = cell.bg.rgb.blue;
      } else if (VTERM_COLOR_IS_INDEXED(&cell.bg)) {
        const uint8_t index = cell.bg.indexed.idx;
        if (!indexed_rgb_valid[index]) {
          VTermColor background = cell.bg;
          vterm_screen_convert_color_to_rgb(r->vts, &background);
          indexed_rgb[index] = ((uint32_t)background.rgb.red << 16U) |
                               ((uint32_t)background.rgb.green << 8U) |
                               (uint32_t)background.rgb.blue;
          indexed_rgb_valid[index] = true;
        }
        br = (uint8_t)(indexed_rgb[index] >> 16U);
        bg = (uint8_t)(indexed_rgb[index] >> 8U);
        bb = (uint8_t)indexed_rgb[index];
      } else {
        br = def_bg_r;
        bg = def_bg_g;
        bb = def_bg_b;
      }

      int px = offset_x + col * r->cell_w, py = offset_y + row * r->cell_h;
      uint32_t foreground =
          ((uint32_t)fr << 16U) | ((uint32_t)fg << 8U) | (uint32_t)fb;
      uint32_t background =
          ((uint32_t)br << 16U) | ((uint32_t)bg << 8U) | (uint32_t)bb;
      // Retain the low 32 bits without overflowing the intermediate products.
      uint32_t cell_hash =
          (uint32_t)((uint64_t)cell.chars[0] * UINT64_C(2654435761) ^
                     (uint64_t)foreground * UINT64_C(2246822519) ^ background);
      cell_hash ^= cell_hash >> 16U;
      rendered_cell_t *cached_cell = &r->cells[cell_hash % CELL_CACHE_SIZE];
      bool contained = px >= 0 && py >= 0 && px + r->cell_w <= r->width_px &&
                       py + r->cell_h <= r->height_px;
      if (contained && cached_cell->valid &&
          cached_cell->character == cell.chars[0] &&
          cached_cell->foreground == foreground &&
          cached_cell->background == background) {
        for (int dy = 0; dy < r->cell_h; dy++) {
          memcpy(r->framebuffer + (py + dy) * r->pitch + px * 4,
                 cached_cell->pixels + dy * r->cell_w * 4,
                 (size_t)r->cell_w * 4);
        }
        if (cell.chars[0] && cell.chars[0] != ' ') {
          occupied_cell_count++;
          glyph_rendered_count++;
        }
        continue;
      }
      // Block elements represent cell geometry, independent of font bearings
      // and line spacing.
      bool block = cell.chars[0] == 0x2580 || cell.chars[0] == 0x2584 ||
                   cell.chars[0] == 0x2588;
      for (int dy = 0; dy < r->cell_h; dy++) {
        bool block_foreground =
            block && (cell.chars[0] == 0x2588 ||
                      (cell.chars[0] == 0x2580 ? dy < r->cell_h / 2
                                               : dy >= r->cell_h / 2));
        int y = py + dy;
        if (y < 0 || y >= r->height_px)
          continue;
        uint8_t *line = r->framebuffer + y * r->pitch + px * 4;
        for (int dx = 0; dx < r->cell_w; dx++) {
          int x = px + dx;
          if (x < 0 || x >= r->width_px)
            continue;
          line[dx * 4] = block_foreground ? fr : br;
          line[dx * 4 + 1] = block_foreground ? fg : bg;
          line[dx * 4 + 2] = block_foreground ? fb : bb;
          line[dx * 4 + 3] = 255;
        }
      }

      if (block) {
        occupied_cell_count++;
        glyph_rendered_count++;
      } else if (cell.chars[0] && cell.chars[0] != ' ') {
        occupied_cell_count++;
        // For matrix font, map ASCII characters to Private Use Area glyphs
        // (U+E900-U+E91A) unless plain-text overlay mode is active or the
        // Matrix font lacks a Unicode glyph (e.g. box drawing in log/help).
        glyph_cache_entry_t *cache_entry = NULL;
        if (r->is_matrix_font && r->plain_text) {
          cache_entry = lookup_matrix_fallback_glyph(r, cell.chars[0]);
        }
        if (!cache_entry) {
          uint32_t char_to_render = r->is_matrix_font
                                        ? matrix_char_map(cell.chars[0])
                                        : cell.chars[0];
          cache_entry =
              glyph_cache_get_entry(r, r->ft_face, char_to_render, true);
          if (!cache_entry && r->is_matrix_font) {
            cache_entry = lookup_matrix_fallback_glyph(r, cell.chars[0]);
          }
        }
        if (cache_entry && cache_entry->width > 0 && cache_entry->rows > 0) {
          // Overhanging glyphs must retain the normal cross-cell drawing
          // order.
          contained =
              contained && cache_entry->bitmap_left >= 0 &&
              cache_entry->bitmap_left + cache_entry->width <= r->cell_w &&
              r->baseline - cache_entry->bitmap_top >= 0 &&
              r->baseline - cache_entry->bitmap_top + cache_entry->rows <=
                  r->cell_h;
          blit_glyph(r, cache_entry, px + cache_entry->bitmap_left,
                     py + r->baseline - cache_entry->bitmap_top, fr, fg, fb, br,
                     bg, bb);
          glyph_rendered_count++;
        } else if (cell.chars[0] >= 0x2800 && cell.chars[0] <= 0x28ff) {
          // The bundled font lacks Braille. Draw its eight-dot pattern in the
          // cell when the selected font cannot supply the requested glyph.
          static const unsigned dot_bits[4][2] = {
              {0, 3}, {1, 4}, {2, 5}, {6, 7}};
          unsigned pattern = cell.chars[0] - 0x2800;
          int dot_w = r->cell_w / 4 > 0 ? r->cell_w / 4 : 1;
          int dot_h = r->cell_h / 8 > 0 ? r->cell_h / 8 : 1;
          for (int dot_row = 0; dot_row < 4; dot_row++) {
            for (int dot_col = 0; dot_col < 2; dot_col++) {
              if (!(pattern & (1U << dot_bits[dot_row][dot_col])))
                continue;
              int left = px + (2 * dot_col + 1) * r->cell_w / 4 - dot_w / 2;
              int top = py + (2 * dot_row + 1) * r->cell_h / 8 - dot_h / 2;
              for (int dy = 0; dy < dot_h; dy++) {
                for (int dx = 0; dx < dot_w; dx++) {
                  int x = left + dx, y = top + dy;
                  if (x < px || x >= px + r->cell_w || y < py ||
                      y >= py + r->cell_h || x < 0 || x >= r->width_px ||
                      y < 0 || y >= r->height_px)
                    continue;
                  uint8_t *pixel = r->framebuffer + y * r->pitch + x * 4;
                  pixel[0] = fr;
                  pixel[1] = fg;
                  pixel[2] = fb;
                  pixel[3] = 255;
                }
              }
            }
          }
          glyph_rendered_count++;
        } else if (cell.chars[0] != 0xFE0E && cell.chars[0] != 0xFE0F &&
                   cell.chars[0] != 0x200D) {
          glyph_cache_entry_t *replacement =
              r->is_matrix_font
                  ? lookup_matrix_fallback_glyph(r, '?')
                  : glyph_cache_get_entry(r, r->ft_face, '?', true);
          if (replacement && replacement->width > 0 && replacement->rows > 0) {
            blit_glyph(r, replacement, px + replacement->bitmap_left,
                       py + r->baseline - replacement->bitmap_top, fr, fg, fb,
                       br, bg, bb);
            glyph_rendered_count++;
          }
        }
      }
      if (contained) {
        if (!cached_cell->pixels)
          cached_cell->pixels =
              SAFE_MALLOC((size_t)r->cell_w * r->cell_h * 4, uint8_t *);
        if (cached_cell->pixels) {
          for (int dy = 0; dy < r->cell_h; dy++) {
            memcpy(cached_cell->pixels + dy * r->cell_w * 4,
                   r->framebuffer + (py + dy) * r->pitch + px * 4,
                   (size_t)r->cell_w * 4);
          }
          cached_cell->character = cell.chars[0];
          cached_cell->foreground = foreground;
          cached_cell->background = background;
          cached_cell->valid = true;
        }
      }
    }
  }
  render_zalgo(r, offset_x, offset_y, stage_start_ns);
  uint64_t rendered_ns = time_get_ns();
  log_debug_every(
      US_PER_SEC_INT,
      "RECORD_RASTER: input_bytes=%zu parse_ms=%.2f paint_ms=%.2f cells=%dx%d",
      len, (double)(parsed_ns - stage_start_ns) / NS_PER_MS_INT,
      (double)(rendered_ns - parsed_ns) / NS_PER_MS_INT, r->cols, r->rows);
  log_debug_every(5 * US_PER_SEC_INT,
                  "Rendered %d glyphs from %d occupied cells out of %d cells",
                  glyph_rendered_count, occupied_cell_count, r->rows * r->cols);

  return ASCIICHAT_OK;
}

const uint8_t *term_renderer_pixels(terminal_renderer_t *r) {
  return r->framebuffer;
}
int term_renderer_width_px(terminal_renderer_t *r) { return r->width_px; }
int term_renderer_height_px(terminal_renderer_t *r) { return r->height_px; }
int term_renderer_pitch(terminal_renderer_t *r) { return r->pitch; }

int term_renderer_get_cols(terminal_renderer_t *r) {
  if (!r)
    return 0;
  return r->cols;
}

int term_renderer_get_rows(terminal_renderer_t *r) {
  if (!r)
    return 0;
  return r->rows;
}

void term_renderer_destroy(terminal_renderer_t *r) {
  if (!r)
    return;
  vterm_free(r->vt);
  if (r->zalgo_face)
    FT_Done_Face(r->zalgo_face);
  glyph_cache_destroy(&r->zalgo_cache);
  if (r->fallback_face)
    FT_Done_Face(r->fallback_face);
  glyph_cache_destroy(&r->fallback_cache);
  FT_Done_Face(r->ft_face);
  FT_Done_FreeType(r->ft_lib);
  SAFE_FREE(r->framebuffer);
  glyph_cache_destroy(&r->glyph_cache);
  for (size_t i = 0; i < CELL_CACHE_SIZE; i++)
    SAFE_FREE(r->cells[i].pixels);
  SAFE_FREE(r);
}

/** @} */
