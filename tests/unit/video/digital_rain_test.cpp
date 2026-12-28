#include <ascii-chat/common.h>
#include <ascii-chat/font.h>
#include <ascii-chat/media/render/renderer.h>
#include <ascii-chat/tui/session.h>
#include <ascii-chat/util/random.h>
#include <ascii-chat/util/utf8.h>
#include <ascii-chat/video/anim/digital_rain.h>
#include <ascii-chat/video/ascii/ascii.h>
#include <ascii-chat/video/ascii/palette.h>
#include <ascii-chat/video/rgba/image.h>
#include <ascii-chat/video/terminal/ansi.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

struct parsed_cell_t {
  uint32_t codepoint = ' ';
  uint8_t fg_r = 255, fg_g = 255, fg_b = 255;
  bool has_bg = false;
  uint8_t bg_r = 0, bg_g = 0, bg_b = 0;

  bool operator==(const parsed_cell_t &other) const {
    return codepoint == other.codepoint && fg_r == other.fg_r &&
           fg_g == other.fg_g && fg_b == other.fg_b && has_bg == other.has_bg &&
           bg_r == other.bg_r && bg_g == other.bg_g && bg_b == other.bg_b;
  }
};

struct parsed_grid_t {
  std::vector<std::vector<parsed_cell_t>> rows;
  int rep_sequences = 0;
};

static parsed_grid_t parse_ansi_grid(const char *ansi) {
  parsed_grid_t grid;
  grid.rows.emplace_back();

  uint8_t fg_r = 255, fg_g = 255, fg_b = 255;
  bool has_bg = false;
  uint8_t bg_r = 0, bg_g = 0, bg_b = 0;
  bool has_last = false;
  parsed_cell_t last_cell;

  const char *p = ansi;
  while (*p) {
    if (*p == '\033' && p[1] == '[') {
      p += 2;
      int params[16] = {0};
      int count = 0;
      bool in_num = false;
      int current = 0;
      while (*p && !(*p >= '@' && *p <= '~')) {
        if (*p >= '0' && *p <= '9') {
          current = current * 10 + (*p - '0');
          in_num = true;
        } else if (*p == ';') {
          if (count < 16)
            params[count++] = in_num ? current : 0;
          current = 0;
          in_num = false;
        }
        p++;
      }
      if (in_num && count < 16)
        params[count++] = current;
      char cmd = *p ? *p++ : '\0';
      if (cmd == 'm') {
        if (count == 0 || (count == 1 && params[0] == 0)) {
          fg_r = fg_g = fg_b = 255;
          has_bg = false;
          bg_r = bg_g = bg_b = 0;
        } else if (count >= 5 && params[0] == 38 && params[1] == 2) {
          fg_r = static_cast<uint8_t>(params[2]);
          fg_g = static_cast<uint8_t>(params[3]);
          fg_b = static_cast<uint8_t>(params[4]);
        } else if (count >= 5 && params[0] == 48 && params[1] == 2) {
          has_bg = true;
          bg_r = static_cast<uint8_t>(params[2]);
          bg_g = static_cast<uint8_t>(params[3]);
          bg_b = static_cast<uint8_t>(params[4]);
        }
      } else if (cmd == 'b') {
        grid.rep_sequences++;
        int repeats = (count > 0 && params[0] > 0) ? params[0] : 1;
        if (has_last) {
          parsed_cell_t repeated = last_cell;
          repeated.fg_r = fg_r;
          repeated.fg_g = fg_g;
          repeated.fg_b = fg_b;
          repeated.has_bg = has_bg;
          repeated.bg_r = bg_r;
          repeated.bg_g = bg_g;
          repeated.bg_b = bg_b;
          for (int i = 0; i < repeats; i++)
            grid.rows.back().push_back(repeated);
        }
      }
      continue;
    }
    if (*p == '\r') {
      p++;
      continue;
    }
    if (*p == '\n') {
      grid.rows.emplace_back();
      has_last = false;
      p++;
      continue;
    }
    uint32_t cp = 0;
    int bytes = utf8_decode(reinterpret_cast<const uint8_t *>(p), &cp);
    if (bytes <= 0) {
      bytes = 1;
      cp = static_cast<uint8_t>(*p);
    }
    parsed_cell_t cell;
    cell.codepoint = cp;
    cell.fg_r = fg_r;
    cell.fg_g = fg_g;
    cell.fg_b = fg_b;
    cell.has_bg = has_bg;
    cell.bg_r = bg_r;
    cell.bg_g = bg_g;
    cell.bg_b = bg_b;
    grid.rows.back().push_back(cell);
    last_cell = cell;
    has_last = true;
    p += bytes;
  }
  if (!grid.rows.empty() && grid.rows.back().empty())
    grid.rows.pop_back();
  return grid;
}

static void glyphs(const char *input, char *out) {
  while (*input) {
    if (*input == '\033' && input[1] == '[') {
      input += 2;
      while (*input && !(*input >= '@' && *input <= '~'))
        input++;
      if (*input)
        input++;
    } else
      *out++ = *input++;
  }
  *out = 0;
}

TEST_CASE("digital_rain/ansi_encoding_does_not_change_smoothing",
          "[digital_rain] [unit]") {
  digital_rain_t *a = digital_rain_init(2, 1), *b = digital_rain_init(2, 1);
  for (int frame = 0; frame < 15; frame++) {
    char *x = digital_rain_apply(a, "\033[38;2;255;255;255mxx", 1.0f / 60);
    char *y = digital_rain_apply(
        b, "\033[38;2;255;255;255mx\033[38;2;255;255;255mx", 1.0f / 60);
    REQUIRE((x) != nullptr);
    REQUIRE((y) != nullptr);
    REQUIRE(std::strcmp((x), (y)) == 0);
    REQUIRE((a->previous_brightness[1]) ==
            Catch::Approx(b->previous_brightness[1]));
    SAFE_FREE(x);
    SAFE_FREE(y);
  }
  digital_rain_destroy(a);
  digital_rain_destroy(b);
}

TEST_CASE("digital_rain/smoothing_tracks_elapsed_time",
          "[digital_rain] [unit]") {
  digital_rain_t *a = digital_rain_init(16, 1), *b = digital_rain_init(16, 1);
  a->fall_speed = b->fall_speed = 0;
  a->first_frame = b->first_frame = false;
  const char *frame = "xxxxxxxxxxxxxxxx";
  char *output = digital_rain_apply(a, frame, .1f);
  SAFE_FREE(output);
  for (int step = 0; step < 6; step++) {
    output = digital_rain_apply(b, frame, 1.0f / 60);
    SAFE_FREE(output);
  }
  for (int i = 0; i < 16; i++)
    REQUIRE((a->previous_brightness[i]) ==
            Catch::Approx(b->previous_brightness[i]).margin(0.005f));
  digital_rain_destroy(a);
  digital_rain_destroy(b);
}

TEST_CASE("digital_rain/mutation_preserves_shading_spaces_and_unicode",
          "[digital_rain] [unit]") {
  const char *input = ".:-/xoa# \n\xe2\x96\x88";
  digital_rain_t *rain = digital_rain_init(10, 2);
  char previous[128], current[128];
  char *output = digital_rain_apply(rain, input, 0);
  glyphs(output, previous);
  SAFE_FREE(output);
  bool changed = false;
  for (int frame = 0; frame < 120; frame++) {
    output = digital_rain_apply(rain, input, 1.0f / 60);
    glyphs(output, current);
    SAFE_FREE(output);
    for (int col = 0; col < 8; col++)
      REQUIRE(digital_rain_glyph_group(input[col]) ==
              digital_rain_glyph_group(current[col]));
    REQUIRE(std::strcmp((current + 8), (input + 8)) == 0);
    changed |= strcmp(previous, current) != 0;
  }
  REQUIRE(changed);
  output = digital_rain_apply(rain, input, 0);
  glyphs(output, previous);
  SAFE_FREE(output);
  REQUIRE(std::strcmp((previous), (current)) == 0);
  digital_rain_destroy(rain);
}

TEST_CASE("digital_rain/source_luminance_and_colored_heads",
          "[digital_rain] [unit]") {
  digital_rain_t *rain = digital_rain_init(1, 1);
  rain->columns[0].time_offset = 0;
  rain->columns[0].phase_offset = 0;
  char *light = digital_rain_apply(rain, "\033[38;2;255;255;255mX", 0);
  char *dark = digital_rain_apply(rain, "\033[38;2;8;8;8mX", 0);
  int lr, lg, lb, dr, dg, db;
  REQUIRE(sscanf(light, "\033[38;2;%d;%d;%dm", &lr, &lg, &lb) == 3);
  REQUIRE(sscanf(dark, "\033[38;2;%d;%d;%dm", &dr, &dg, &db) == 3);
  // Heads remain bright while retaining visibly green saturation.
  REQUIRE((lg > 240 && lr > 60 && lr < lg * 0.45f && lb < lg * 0.65f));
  REQUIRE(lg > dg * 1.1f);
  rain->cursor_brightness = 8.0f;
  char *boosted = digital_rain_apply(rain, "\033[38;2;255;255;255mX", 0);
  REQUIRE(sscanf(boosted, "\033[38;2;%d;%d;%dm", &lr, &lg, &lb) == 3);
  REQUIRE((lr < lg * 0.45f && lb < lg * 0.65f));
  SAFE_FREE(boosted);
  SAFE_FREE(light);
  SAFE_FREE(dark);
  digital_rain_destroy(rain);
}

TEST_CASE("digital_rain/rep_encoded_rows_match_expanded_cells_and_never_shift_"
          "columns",
          "[digital_rain] [unit]") {
  constexpr int cols = 80;
  constexpr int rows = 8;

  // Build two visually identical 80x8 frames: one fully expanded, one using
  // CSI REP (\033[Nb) runs at the start, middle, and end of rows (including
  // spaces, background colors, and multi-byte UTF-8 half-block glyphs).
  std::string expanded;
  std::string rep_encoded;
  for (int r = 0; r < rows; r++) {
    if (r % 2 == 0) {
      // 12 '#' + 10 ' ' + 15 '@' + 43 'X' = 80 cols
      expanded += "\033[38;2;200;200;200m";
      expanded.append(12, '#');
      expanded += "\033[38;2;40;40;40m";
      expanded.append(10, ' ');
      expanded += "\033[38;2;180;220;180m\033[48;2;30;60;30m";
      expanded.append(15, '@');
      expanded += "\033[0m\033[38;2;240;240;240m";
      expanded.append(43, 'X');
      expanded += "\033[0m";

      rep_encoded += "\033[38;2;200;200;200m#\033[11b";
      rep_encoded += "\033[38;2;40;40;40m \033[9b";
      rep_encoded += "\033[38;2;180;220;180m\033[48;2;30;60;30m@\033[14b";
      rep_encoded += "\033[0m\033[38;2;240;240;240mX\033[42b";
      rep_encoded += "\033[0m";
    } else {
      // Multi-byte UTF-8 full block run + ASCII run = 80 cols
      expanded += "\033[38;2;160;160;160m";
      for (int c = 0; c < 10; c++)
        expanded += "\xe2\x96\x88";
      expanded += "\033[38;2;255;255;255m";
      expanded.append(70, '#');
      expanded += "\033[0m";

      rep_encoded += "\033[38;2;160;160;160m\xe2\x96\x88\033[9b";
      rep_encoded += "\033[38;2;255;255;255m#\033[69b";
      rep_encoded += "\033[0m";
    }
    if (r + 1 < rows) {
      expanded += '\n';
      rep_encoded += '\n';
    }
  }

  digital_rain_t *a = digital_rain_init(cols, rows);
  digital_rain_t *b = digital_rain_init(cols, rows);
  REQUIRE(a != nullptr);
  REQUIRE(b != nullptr);

  // Run 25 frames at 10 FPS (delta_time = 0.1s).
  for (int frame = 0; frame < 25; frame++) {
    char *out_a = digital_rain_apply(a, expanded.c_str(), 0.1f);
    char *out_b = digital_rain_apply(b, rep_encoded.c_str(), 0.1f);
    REQUIRE(out_a != nullptr);
    REQUIRE(out_b != nullptr);

    parsed_grid_t ga = parse_ansi_grid(out_a);
    parsed_grid_t gb = parse_ansi_grid(out_b);
    REQUIRE(ga.rows.size() == static_cast<size_t>(rows));
    REQUIRE(gb.rows.size() == static_cast<size_t>(rows));
    REQUIRE(gb.rep_sequences == 0);

    for (int r = 0; r < rows; r++) {
      REQUIRE(ga.rows[r].size() == static_cast<size_t>(cols));
      REQUIRE(gb.rows[r].size() == static_cast<size_t>(cols));
      for (int c = 0; c < cols; c++) {
        INFO("frame=" << frame << " row=" << r << " col=" << c);
        REQUIRE(gb.rows[r][c] == ga.rows[r][c]);
        size_t idx = static_cast<size_t>(r) * cols + static_cast<size_t>(c);
        REQUIRE(b->previous_brightness[idx] ==
                Catch::Approx(a->previous_brightness[idx]).margin(1e-5f));
      }
    }

    SAFE_FREE(out_a);
    SAFE_FREE(out_b);
  }

  digital_rain_destroy(a);
  digital_rain_destroy(b);
}

TEST_CASE("digital_rain/varying_horizontal_runs_do_not_cause_rapid_row_segment_"
          "flicker",
          "[digital_rain] [unit]") {
  SECTION("fluctuating REP runs on left never flicker constant cells to the "
          "right at 10 FPS") {
    constexpr int cols = 80;
    constexpr int rows = 8;
    constexpr int num_frames = 40;
    constexpr float dt = 0.1f; // 10 FPS

    digital_rain_t *rain = digital_rain_init(cols, rows);
    REQUIRE(rain != nullptr);

    std::vector<parsed_grid_t> history;
    history.reserve(num_frames);

    for (int f = 0; f < num_frames; f++) {
      std::string frame;
      for (int r = 0; r < rows; r++) {
        // Alternate left 20 columns between REP-compressed runs and broken
        // non-REP runs every frame (simulating slight webcam noise near the
        // REP profitability threshold of 6 identical cells).
        if ((f + r) % 2 == 0) {
          frame += "\033[38;2;120;120;120m#\033[11b"; // 12 cols
          frame += "\033[38;2;140;140;140m@\033[7b";  // 8 cols
        } else {
          frame += "\033[38;2;120;120;120m#####\033[38;2;122;122;122m#####"
                   "\033[38;2;120;120;120m##\033[38;2;140;140;140m@@@@"
                   "\033[38;2;142;142;142m@@@@";
        }
        // Columns 20..79 are completely stationary constant cells.
        frame += "\033[38;2;220;220;220m";
        frame.append(cols - 20, 'X');
        frame += "\033[0m";
        if (r + 1 < rows)
          frame += '\n';
      }

      char *out = digital_rain_apply(rain, frame.c_str(), dt);
      REQUIRE(out != nullptr);
      parsed_grid_t g = parse_ansi_grid(out);
      SAFE_FREE(out);

      REQUIRE(g.rows.size() == static_cast<size_t>(rows));
      for (int r = 0; r < rows; r++)
        REQUIRE(g.rows[r].size() == static_cast<size_t>(cols));
      history.push_back(std::move(g));
    }

    int reversal_flicker_cells = 0;
    int row_flicker_clusters = 0;
    int max_horizontal_identical_run = 0;

    for (int f = 0; f < num_frames; f++) {
      for (int r = 0; r < rows; r++) {
        int run = 1;
        for (int c = 1; c < cols; c++) {
          const auto &cur = history[f].rows[r][c];
          bool visible =
              cur.codepoint != ' ' && (cur.fg_r + cur.fg_g + cur.fg_b > 0);
          if (visible && cur == history[f].rows[r][c - 1]) {
            run++;
          } else {
            if (run > max_horizontal_identical_run)
              max_horizontal_identical_run = run;
            run = 1;
          }
        }
        if (run > max_horizontal_identical_run)
          max_horizontal_identical_run = run;
      }
    }

    // Check 1-frame sharp brightness reversal flicker on stationary columns
    // 20..79. A real falling head rises from dark gap to bright peak and then
    // decays smoothly along its tail (g2 stays elevated well above g0); a
    // column-shift flicker snaps down-then-up or spikes up and collapses back
    // to dark on the very next frame.
    for (int f = 1; f + 1 < num_frames; f++) {
      for (int r = 0; r < rows; r++) {
        int row_reversals = 0;
        for (int c = 20; c < cols; c++) {
          int g0 = history[f - 1].rows[r][c].fg_g;
          int g1 = history[f].rows[r][c].fg_g;
          int g2 = history[f + 1].rows[r][c].fg_g;
          int d1 = g1 - g0;
          int d2 = g2 - g1;
          bool dip_flicker = (d1 < -30 && d2 > 30);
          bool spike_and_collapse = (d1 > 30 && d2 < -30 && g2 < g0 + 40);
          if (dip_flicker || spike_and_collapse) {
            reversal_flicker_cells++;
            row_reversals++;
          }
        }
        if (row_reversals >= 4)
          row_flicker_clusters++;
      }
    }

    // Check per-cell glyph mutation rate on stationary columns 20..79 over 4s.
    // Head-stamped persistent trails stamp a glyph when a head passes and hold
    // it steady with sparse mid-trail glitches, staying well below 10 Hz
    // flicker.
    int max_glyph_changes = 0;
    int total_glyph_changes = 0;
    for (int r = 0; r < rows; r++) {
      for (int c = 20; c < cols; c++) {
        int changes = 0;
        for (int f = 1; f < num_frames; f++) {
          if (history[f].rows[r][c].codepoint !=
              history[f - 1].rows[r][c].codepoint)
            changes++;
        }
        if (changes > max_glyph_changes)
          max_glyph_changes = changes;
        total_glyph_changes += changes;
      }
    }
    double avg_glyph_hz =
        static_cast<double>(total_glyph_changes) /
        (static_cast<double>(rows * (cols - 20)) * ((num_frames - 1) * dt));

    REQUIRE(max_horizontal_identical_run < 6);
    REQUIRE(reversal_flicker_cells == 0);
    REQUIRE(row_flicker_clusters == 0);
    REQUIRE(max_glyph_changes <= 16);
    REQUIRE(avg_glyph_hz >= 0.15);
    REQUIRE(avg_glyph_hz <= 2.5);

    digital_rain_destroy(rain);
  }

  SECTION("end-to-end stabilized glyph and luminance pipeline at 10 FPS has no "
          "horizontal-bar or row-segment flicker") {
    ansi_fast_init();

    constexpr int src_w = 160;
    constexpr int src_h = 120;
    constexpr int dst_w = 80;
    constexpr int dst_h = 24;
    constexpr int num_frames = 30;
    constexpr float dt = 0.1f; // 10 FPS

    image_t *img = image_new(src_w, src_h);
    REQUIRE(img != nullptr);

    for (int renderer_idx = 0; renderer_idx < 2; renderer_idx++) {
      ascii_renderer_t text_renderer =
          renderer_idx == 0 ? ASCII_RENDERER_GLYPH : ASCII_RENDERER_LUMINANCE;

      terminal_capabilities_t caps = {};
      caps.color_level = TERM_COLOR_TRUECOLOR;
      caps.color_count = 16777216;
      caps.utf8_support = true;
      caps.detection_reliable = true;
      caps.render_mode = RENDER_MODE_FOREGROUND;
      caps.text_renderer = text_renderer;
      caps.stabilize = true;
      caps.palette_type = PALETTE_STANDARD;
      caps.desired_fps = 10;

      ascii_stabilizer_t stabilizer = {};
      stabilizer.fixed_step_ns = 100000000ULL; // 100ms (10 FPS)

      digital_rain_t *rain = digital_rain_init(dst_w, dst_h);
      REQUIRE(rain != nullptr);

      std::vector<parsed_grid_t> history;
      history.reserve(num_frames);

      uint64_t noise_stream = ascii_random_stream(UINT64_C(0x57454243414d));
      uint64_t noise_idx = 0;
      for (int f = 0; f < num_frames; f++) {
        // Webcam-like scene: softly lit uniform room wall + slowly moving
        // person oval in the center + subtle per-frame sensor noise (+/- 3).
        float t = static_cast<float>(f) * dt;
        float cx = 80.0f + 4.0f * std::sin(t * 1.5f);
        float cy = 55.0f + 2.0f * std::cos(t * 1.2f);
        for (int y = 0; y < src_h; y++) {
          for (int x = 0; x < src_w; x++) {
            float dx = static_cast<float>(x) - cx;
            float dy = static_cast<float>(y) - cy;
            float head_blob = std::exp(-(dx * dx / 600.0f + dy * dy / 900.0f));
            float body_dy = static_cast<float>(y) - 108.0f;
            float body_blob =
                std::exp(-(dx * dx / 1800.0f + body_dy * body_dy / 700.0f));
            int noise = static_cast<int>(
                            ascii_random_at(noise_stream, noise_idx++) % 7) -
                        3;

            int base_r =
                45 + static_cast<int>(140.0f * head_blob + 75.0f * body_blob) +
                noise;
            int base_g =
                42 + static_cast<int>(115.0f * head_blob + 68.0f * body_blob) +
                noise;
            int base_b =
                48 + static_cast<int>(100.0f * head_blob + 80.0f * body_blob) +
                noise;
            auto clamp = [](int v) -> uint8_t {
              return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
            };
            img->pixels[y * src_w + x] = {clamp(base_r), clamp(base_g),
                                          clamp(base_b)};
          }
        }

        char *ascii = ascii_convert_with_buffers_stabilized(
            img, dst_w, dst_h, &caps, true, false, PALETTE_CHARS_STANDARD, true,
            nullptr, nullptr, &stabilizer);
        REQUIRE(ascii != nullptr);

        char *rained = digital_rain_apply(rain, ascii, dt);
        SAFE_FREE(ascii);
        REQUIRE(rained != nullptr);

        parsed_grid_t g = parse_ansi_grid(rained);
        SAFE_FREE(rained);

        REQUIRE(g.rep_sequences == 0);
        REQUIRE(g.rows.size() == static_cast<size_t>(dst_h));
        for (int r = 0; r < dst_h; r++)
          REQUIRE(g.rows[r].size() == static_cast<size_t>(dst_w));

        history.push_back(std::move(g));
      }

      int max_nonspace_hrun = 0;
      for (int f = 0; f < num_frames; f++) {
        for (int r = 0; r < dst_h; r++) {
          int run = 1;
          for (int c = 1; c < dst_w; c++) {
            const auto &cur = history[f].rows[r][c];
            bool visible =
                cur.codepoint != ' ' && (cur.fg_r + cur.fg_g + cur.fg_b > 0);
            if (visible && cur == history[f].rows[r][c - 1]) {
              run++;
            } else {
              if (run > max_nonspace_hrun)
                max_nonspace_hrun = run;
              run = 1;
            }
          }
          if (run > max_nonspace_hrun)
            max_nonspace_hrun = run;
        }
      }

      int row_flicker_clusters = 0;
      int total_reversal_cells = 0;
      for (int f = 1; f + 1 < num_frames; f++) {
        for (int r = 0; r < dst_h; r++) {
          int row_reversals = 0;
          for (int c = 0; c < dst_w; c++) {
            if (history[f].rows[r][c].codepoint == ' ')
              continue;
            int g0 = history[f - 1].rows[r][c].fg_g;
            int g1 = history[f].rows[r][c].fg_g;
            int g2 = history[f + 1].rows[r][c].fg_g;
            int d1 = g1 - g0;
            int d2 = g2 - g1;
            bool dip_flicker = (d1 < -35 && d2 > 35);
            bool spike_and_collapse = (d1 > 35 && d2 < -35 && g2 < g0 + 40);
            if (dip_flicker || spike_and_collapse) {
              total_reversal_cells++;
              row_reversals++;
            }
          }
          if (row_reversals >= 6)
            row_flicker_clusters++;
        }
      }

      INFO("renderer_idx=" << renderer_idx
                           << " max_nonspace_hrun=" << max_nonspace_hrun
                           << " total_reversal_cells=" << total_reversal_cells
                           << " row_flicker_clusters=" << row_flicker_clusters);
      REQUIRE(max_nonspace_hrun < 6);
      REQUIRE(row_flicker_clusters == 0);
      REQUIRE(total_reversal_cells == 0);

      ascii_stabilizer_reset(&stabilizer);
      digital_rain_destroy(rain);
    }

    image_destroy(img);
  }
}

TEST_CASE("digital_rain/raindrops_fall_downward_at_configured_speed_and_"
          "columns_are_independent",
          "[digital_rain] [unit]") {
  constexpr int cols = 40;
  constexpr int rows = 30;
  std::string uniform_frame;
  for (int r = 0; r < rows; r++) {
    uniform_frame += "\033[38;2;255;255;255m";
    uniform_frame.append(cols, '#');
    uniform_frame += "\033[0m";
    if (r + 1 < rows)
      uniform_frame += '\n';
  }

  SECTION("rain brightness wave propagates downward at fall_speed * "
          "speed_multiplier") {
    digital_rain_t *rain = digital_rain_init(cols, rows);
    REQUIRE(rain != nullptr);
    rain->brightness_decay = 1.0f; // Direct wave without smoothing lag

    // Advance to t=1.0s and t=1.5s (0.5s delta at 10 FPS)
    parsed_grid_t g_t1, g_t2;
    for (int f = 0; f <= 15; f++) {
      char *out =
          digital_rain_apply(rain, uniform_frame.c_str(), f == 0 ? 0.0f : 0.1f);
      REQUIRE(out != nullptr);
      if (f == 10)
        g_t1 = parse_ansi_grid(out);
      if (f == 15)
        g_t2 = parse_ansi_grid(out);
      SAFE_FREE(out);
    }

    // For each column, verify the vertical cross-correlation peak between
    // g_t1[:, c] and g_t2[:, c] occurs at a positive (downward) row shift
    // matching fall_speed * speed_multiplier * 0.5s.
    int matched_columns = 0;
    for (int c = 0; c < cols; c++) {
      float expected_shift =
          rain->fall_speed * rain->columns[c].speed_multiplier * 0.5f;
      int best_shift = 0;
      double best_score = -1e18;
      for (int shift = -6; shift <= 12; shift++) {
        double score = 0.0;
        int overlap = 0;
        for (int r = 0; r < rows; r++) {
          int r2 = r + shift;
          if (r2 < 0 || r2 >= rows)
            continue;
          double a = g_t1.rows[r][c].fg_g;
          double b = g_t2.rows[r2][c].fg_g;
          score -= (a - b) * (a - b);
          overlap++;
        }
        if (overlap > 10 && score / overlap > best_score) {
          best_score = score / overlap;
          best_shift = shift;
        }
      }
      if (std::fabs(static_cast<float>(best_shift) - expected_shift) <= 1.5f)
        matched_columns++;
    }
    REQUIRE(matched_columns >= cols - 2);

    // Adjacent columns must be independent (not horizontally synchronized).
    int distinct_adjacent_pairs = 0;
    for (int c = 0; c + 1 < cols; c++) {
      int diff_sum = 0;
      for (int r = 0; r < rows; r++)
        diff_sum += std::abs(static_cast<int>(g_t1.rows[r][c].fg_g) -
                             static_cast<int>(g_t1.rows[r][c + 1].fg_g));
      if (diff_sum > rows * 10)
        distinct_adjacent_pairs++;
    }
    REQUIRE(distinct_adjacent_pairs >= (cols - 1) * 3 / 4);

    digital_rain_destroy(rain);
  }

  SECTION("animation_speed scales fall speed and zero freezes animation") {
    digital_rain_t *rain = digital_rain_init(cols, rows);
    REQUIRE(rain != nullptr);
    rain->animation_speed = 0.0f;

    char *first = digital_rain_apply(rain, uniform_frame.c_str(), 0.0f);
    char *second = digital_rain_apply(rain, uniform_frame.c_str(), 0.5f);
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    REQUIRE(std::strcmp(first, second) == 0);
    SAFE_FREE(first);
    SAFE_FREE(second);

    // Compare 1x speed for 0.6s vs 2x speed for 0.3s
    digital_rain_t *slow = digital_rain_init(cols, rows);
    digital_rain_t *fast = digital_rain_init(cols, rows);
    slow->brightness_decay = fast->brightness_decay = 1.0f;
    slow->animation_speed = 1.0f;
    fast->animation_speed = 2.0f;
    char *slow_out = digital_rain_apply(slow, uniform_frame.c_str(), 0.6f);
    char *fast_out = digital_rain_apply(fast, uniform_frame.c_str(), 0.3f);
    REQUIRE(slow_out != nullptr);
    REQUIRE(fast_out != nullptr);
    REQUIRE(std::strcmp(slow_out, fast_out) == 0);
    SAFE_FREE(slow_out);
    SAFE_FREE(fast_out);
    digital_rain_destroy(slow);
    digital_rain_destroy(fast);
    digital_rain_destroy(rain);
  }
}

TEST_CASE("digital_rain/all_printable_ascii_glyphs_mutate_and_wide_rep_never_"
          "truncates",
          "[digital_rain] [unit]") {
  // Every printable non-space ASCII character (33..126) must belong to a valid
  // ink-coverage group so glyph-renderer output animates uniformly instead of
  // leaving frozen bands of unmapped characters like 'E', '=', '5', '>'.
  for (uint32_t cp = 33; cp <= 126; cp++) {
    INFO("codepoint=" << cp << " char='" << static_cast<char>(cp) << "'");
    int group = digital_rain_glyph_group(cp);
    REQUIRE(group >= 0);
    REQUIRE(group < 6);
  }
  REQUIRE(digital_rain_glyph_group(' ') == -1);
  REQUIRE(digital_rain_glyph_group(0x2588) == -1);

  // Verify previously-unmapped glyph-renderer characters actually mutate over
  // 2 seconds at 10 FPS while preserving their ink-coverage group.
  const std::string sample = ">E=52~^Fg3PuT7S<ADHKNRV469egjsuy\"";
  digital_rain_t *rain = digital_rain_init(static_cast<int>(sample.size()), 1);
  REQUIRE(rain != nullptr);
  char *initial_out = digital_rain_apply(rain, sample.c_str(), 0.0f);
  REQUIRE(initial_out != nullptr);
  parsed_grid_t initial_grid = parse_ansi_grid(initial_out);
  SAFE_FREE(initial_out);
  REQUIRE(initial_grid.rows.size() == 1);
  REQUIRE(initial_grid.rows[0].size() == sample.size());

  std::vector<bool> mutated(sample.size(), false);
  for (int f = 1; f <= 50; f++) {
    char *out = digital_rain_apply(rain, sample.c_str(), 0.1f);
    REQUIRE(out != nullptr);
    parsed_grid_t g = parse_ansi_grid(out);
    SAFE_FREE(out);
    REQUIRE(g.rows.size() == 1);
    REQUIRE(g.rows[0].size() == sample.size());
    for (size_t c = 0; c < sample.size(); c++) {
      REQUIRE(digital_rain_glyph_group(g.rows[0][c].codepoint) ==
              digital_rain_glyph_group(static_cast<uint8_t>(sample[c])));
      if (g.rows[0][c].codepoint != initial_grid.rows[0][c].codepoint)
        mutated[c] = true;
    }
  }
  size_t mutated_count = 0;
  for (bool m : mutated)
    if (m)
      mutated_count++;
  REQUIRE(mutated_count >= sample.size() * 3 / 4);
  digital_rain_destroy(rain);

  // A wide 200x40 frame heavily compressed with CSI REP (\033[199b) must
  // expand cleanly without buffer truncation (output is much larger than
  // input_len * 48).
  constexpr int wide_cols = 200;
  constexpr int wide_rows = 40;
  std::string wide_rep;
  for (int r = 0; r < wide_rows; r++) {
    wide_rep += "\033[38;2;200;200;200m\033[48;2;20;20;20m#\033[199b\033[0m";
    if (r + 1 < wide_rows)
      wide_rep += '\n';
  }
  digital_rain_t *wide_rain = digital_rain_init(wide_cols, wide_rows);
  REQUIRE(wide_rain != nullptr);
  char *wide_out = digital_rain_apply(wide_rain, wide_rep.c_str(), 0.1f);
  REQUIRE(wide_out != nullptr);
  parsed_grid_t wide_grid = parse_ansi_grid(wide_out);
  SAFE_FREE(wide_out);
  REQUIRE(wide_grid.rep_sequences == 0);
  REQUIRE(wide_grid.rows.size() == static_cast<size_t>(wide_rows));
  for (int r = 0; r < wide_rows; r++)
    REQUIRE(wide_grid.rows[r].size() == static_cast<size_t>(wide_cols));
  digital_rain_destroy(wide_rain);
}

TEST_CASE("digital_rain/fast_terminal_rasterizer_matches_vterm_bit_for_bit",
          "[digital_rain] [unit]") {
  constexpr int cols = 40;
  constexpr int rows = 12;

  // Generate a realistic Matrix Rain frame (foreground, background, spaces,
  // half-blocks, and CSI REP input) and verify that term_renderer_feed's
  // direct ANSI fast path produces bit-for-bit identical RGBA pixels to the
  // libvterm path.
  std::string input;
  for (int r = 0; r < rows; r++) {
    if (r % 3 == 0) {
      input += "\033[38;2;220;220;220m#\033[11b";
      input += "\033[38;2;40;40;40m \033[7b";
      input += "\033[38;2;180;200;180m\033[48;2;20;50;20m@\033[19b\033[0m";
    } else if (r % 3 == 1) {
      input += "\033[38;2;255;255;255m\xe2\x96\x84\033[9b";
      input += "\033[38;2;150;150;150mE=52>~^g3P";
      input += "\033[38;2;200;200;200mX\033[19b\033[0m";
    } else {
      input += "\033[38;2;240;240;240m";
      for (int c = 0; c < cols; c++)
        input += static_cast<char>(33 + ((r * cols + c) % 94));
      input += "\033[0m";
    }
    if (r + 1 < rows)
      input += '\n';
  }

  digital_rain_t *rain = digital_rain_init(cols, rows);
  REQUIRE(rain != nullptr);
  char *rained = digital_rain_apply(rain, input.c_str(), 0.25f);
  REQUIRE(rained != nullptr);

  // Prefix with SessionUi framing (\033[0m\033[2J\033[H\033[?25l) for fast
  // path, and add \033[39m (standard SGR default foreground, a visual no-op) to
  // force the libvterm fallback path for exact pixel-by-pixel comparison.
  std::string fast_frame =
      std::string("\033[0m\033[2J\033[H\033[?25l") + rained;
  std::string vterm_frame =
      std::string("\033[0m\033[2J\033[H\033[?25l\033[39m") + rained;

  for (int matrix_font = 0; matrix_font < 2; matrix_font++) {
    term_renderer_config_t cfg = {};
    cfg.cols = cols;
    cfg.rows = rows;
    cfg.font_size_pt = matrix_font ? 7.5 : 12.0;
    cfg.theme = TERM_RENDERER_THEME_DARK;
    cfg.font_data = matrix_font ? g_font_matrix_resurrected : g_font_default;
    cfg.font_data_size =
        matrix_font ? g_font_matrix_resurrected_size : g_font_default_size;
    if (matrix_font)
      SAFE_STRNCPY(cfg.font_spec, "Matrix", sizeof(cfg.font_spec));

    terminal_renderer_t *fast_r = nullptr;
    terminal_renderer_t *vterm_r = nullptr;
    REQUIRE(term_renderer_create(&cfg, &fast_r) == ASCIICHAT_OK);
    REQUIRE(term_renderer_create(&cfg, &vterm_r) == ASCIICHAT_OK);

    REQUIRE(term_renderer_feed(fast_r, fast_frame.data(), fast_frame.size()) ==
            ASCIICHAT_OK);
    REQUIRE(term_renderer_feed(vterm_r, vterm_frame.data(),
                               vterm_frame.size()) == ASCIICHAT_OK);

    size_t bytes = static_cast<size_t>(term_renderer_pitch(fast_r)) *
                   static_cast<size_t>(term_renderer_height_px(fast_r));
    REQUIRE(bytes > 0);
    REQUIRE(std::memcmp(term_renderer_pixels(fast_r),
                        term_renderer_pixels(vterm_r), bytes) == 0);

    term_renderer_destroy(fast_r);
    term_renderer_destroy(vterm_r);
  }

  SAFE_FREE(rained);
  digital_rain_destroy(rain);
}

TEST_CASE("digital_rain/classic_optics_whitespace_depth_layers_and_bloom_heads",
          "[digital_rain] [unit]") {
  constexpr int cols = 80;
  constexpr int rows = 40;
  std::string uniform_frame;
  for (int r = 0; r < rows; r++) {
    uniform_frame += "\033[38;2;255;255;255m";
    uniform_frame.append(cols, '#');
    uniform_frame += "\033[0m";
    if (r + 1 < rows)
      uniform_frame += '\n';
  }

  digital_rain_t *rain = digital_rain_init(cols, rows);
  REQUIRE(rain != nullptr);

  // Verify two distinct depth layers exist (distant dim vs near bright).
  float min_depth = 1.0f, max_depth = 0.0f;
  int near_cols = 0, far_cols = 0;
  for (int c = 0; c < cols; c++) {
    float d = rain->columns[c].depth;
    if (d < min_depth)
      min_depth = d;
    if (d > max_depth)
      max_depth = d;
    if (d >= 0.80f)
      near_cols++;
    else if (d <= 0.68f)
      far_cols++;
  }
  REQUIRE(min_depth < 0.65f);
  REQUIRE(max_depth > 0.85f);
  REQUIRE(near_cols >= 15);
  REQUIRE(far_cols >= 15);

  char *out = digital_rain_apply(rain, uniform_frame.c_str(), 0.25f);
  REQUIRE(out != nullptr);
  parsed_grid_t g = parse_ansi_grid(out);
  SAFE_FREE(out);
  REQUIRE(static_cast<int>(g.rows.size()) == rows);

  // Classic digital rain must leave generous pure-black whitespace between
  // vertical streaks AND emit phosphor-bloom leading heads matching
  // terminal.c's bloom condition (r > 64 && g > 200 && b > 64).
  int black_cells = 0;
  int bloom_heads = 0;
  int visible_trail_cells = 0;
  for (int r = 0; r < rows; r++) {
    for (int c = 0; c < cols; c++) {
      const auto &cell = g.rows[r][c];
      if (cell.fg_r == 0 && cell.fg_g == 0 && cell.fg_b == 0) {
        black_cells++;
      } else {
        visible_trail_cells++;
        if (cell.fg_r > 64 && cell.fg_g > 200 && cell.fg_b > 64)
          bloom_heads++;
      }
    }
  }
  double black_ratio =
      static_cast<double>(black_cells) / static_cast<double>(cols * rows);
  INFO("black_ratio=" << black_ratio << " bloom_heads=" << bloom_heads
                      << " visible_trail_cells=" << visible_trail_cells);
  REQUIRE(black_ratio >= 0.45);
  REQUIRE(black_ratio <= 0.82);
  REQUIRE(bloom_heads >= 20);
  REQUIRE(visible_trail_cells >= 300);

  // Verify head-stamped trail persistence: over 10 frames (0.2s at 50 FPS),
  // cells inside the fading tail hold their stamped glyph steady (>90% stay
  // unchanged per frame, rather than boiling randomly every frame).
  parsed_grid_t prev = g;
  int trail_pairs = 0;
  int trail_unchanged = 0;
  for (int f = 0; f < 10; f++) {
    char *next_out = digital_rain_apply(rain, uniform_frame.c_str(), 0.02f);
    REQUIRE(next_out != nullptr);
    parsed_grid_t cur = parse_ansi_grid(next_out);
    SAFE_FREE(next_out);
    for (int r = 0; r < rows; r++) {
      for (int c = 0; c < cols; c++) {
        // Mid-tail cell: visible green, not a bright white-mint head.
        if (prev.rows[r][c].fg_g > 25 && prev.rows[r][c].fg_g < 190 &&
            cur.rows[r][c].fg_g > 25 && cur.rows[r][c].fg_g < 190) {
          trail_pairs++;
          if (cur.rows[r][c].codepoint == prev.rows[r][c].codepoint)
            trail_unchanged++;
        }
      }
    }
    prev = std::move(cur);
  }
  REQUIRE(trail_pairs > 500);
  double persistence =
      static_cast<double>(trail_unchanged) / static_cast<double>(trail_pairs);
  INFO("trail_persistence=" << persistence);
  REQUIRE(persistence >= 0.90);

  digital_rain_destroy(rain);
}

TEST_CASE("digital_rain/resize_preserves_time_and_column_continuity",
          "[digital_rain] [unit]") {
  digital_rain_t *rain = digital_rain_init(60, 24);
  REQUIRE(rain != nullptr);

  std::string frame_60;
  for (int r = 0; r < 24; r++) {
    frame_60 += "\033[38;2;200;200;200m";
    frame_60.append(60, 'X');
    frame_60 += "\033[0m";
    if (r + 1 < 24)
      frame_60 += '\n';
  }
  for (int i = 0; i < 35; i++) {
    char *out = digital_rain_apply(rain, frame_60.c_str(), 0.1f);
    REQUIRE(out != nullptr);
    SAFE_FREE(out);
  }
  float saved_time = rain->time;
  uint64_t saved_ts = rain->animation_timestamp_ns;
  digital_rain_column_t saved_col10 = rain->columns[10];
  digital_rain_column_t saved_col59 = rain->columns[59];
  REQUIRE(saved_time == Catch::Approx(3.5f).margin(0.05f));

  // Grow grid: simulation clock and columns 0..59 must remain intact.
  REQUIRE(digital_rain_resize(rain, 100, 36));
  REQUIRE(rain->num_columns == 100);
  REQUIRE(rain->num_rows == 36);
  REQUIRE(rain->time == Catch::Approx(saved_time));
  REQUIRE(rain->animation_timestamp_ns == saved_ts);
  REQUIRE(rain->columns[10].time_offset == saved_col10.time_offset);
  REQUIRE(rain->columns[10].speed_multiplier == saved_col10.speed_multiplier);
  REQUIRE(rain->columns[10].depth == saved_col10.depth);
  REQUIRE(rain->columns[59].time_offset == saved_col59.time_offset);
  REQUIRE(rain->columns[99].depth >= 0.35f);

  // Shrink grid: still preserves time and columns 0..39.
  REQUIRE(digital_rain_resize(rain, 40, 20));
  REQUIRE(rain->time == Catch::Approx(saved_time));
  REQUIRE(rain->columns[10].time_offset == saved_col10.time_offset);

  digital_rain_destroy(rain);
}

TEST_CASE(
    "digital_rain/subject_and_face_masks_separate_person_from_bright_wall",
    "[digital_rain] [unit]") {
  constexpr int src_w = 160;
  constexpr int src_h = 120;
  constexpr int cols = 80;
  constexpr int rows = 30;

  // Synthetic webcam frame: bright beige room wall everywhere except a person
  // centered in the frame (face + dark hair + shoulders/torso).
  image_t *img = image_new(src_w, src_h);
  REQUIRE(img != nullptr);
  for (int y = 0; y < src_h; y++) {
    for (int x = 0; x < src_w; x++) {
      rgb_pixel_t px = {225, 220, 210}; // bright room wall
      int dx_face = x - 80;
      int dy_face = y - 46;
      if (dx_face * dx_face * 10 + dy_face * dy_face * 7 < 22 * 22 * 10) {
        // Face with darker eye sockets for shading contrast
        px = {190, 155, 130};
        if (y >= 41 && y <= 45 &&
            ((x >= 71 && x <= 76) || (x >= 84 && x <= 89)))
          px = {30, 25, 22};
      } else if (y >= 68 && std::abs(x - 80) < 38) {
        // Dark shirt / shoulders
        px = {45, 50, 62};
      }
      img->pixels[y * src_w + x] = px;
    }
  }

  std::string uniform_frame;
  for (int r = 0; r < rows; r++) {
    uniform_frame += "\033[38;2;220;220;220m";
    uniform_frame.append(cols, 'Z');
    uniform_frame += "\033[0m";
    if (r + 1 < rows)
      uniform_frame += '\n';
  }

  digital_rain_t *rain = digital_rain_init(cols, rows);
  REQUIRE(rain != nullptr);
  face_follow_rect_t face = {0.36f, 0.22f, 0.28f, 0.34f};

  // Run several frames so masks settle cleanly.
  parsed_grid_t grid;
  for (int f = 0; f < 12; f++) {
    digital_rain_update_subject(rain, img->pixels, src_w, src_h, &face, 1,
                                false, false);
    char *out = digital_rain_apply(rain, uniform_frame.c_str(), 1.0f / 60.0f);
    REQUIRE(out != nullptr);
    if (f == 11)
      grid = parse_ansi_grid(out);
    SAFE_FREE(out);
  }

  // Compare left bright wall (cols 2..18) vs tracked face (cols 34..46, rows
  // 8..14).
  int wall_cells = 0, wall_black = 0;
  double wall_green_sum = 0.0;
  for (int r = 2; r < rows - 2; r++) {
    for (int c = 2; c <= 18; c++) {
      wall_cells++;
      const auto &cell = grid.rows[r][c];
      if (cell.fg_r == 0 && cell.fg_g == 0 && cell.fg_b == 0)
        wall_black++;
      wall_green_sum += cell.fg_g;
    }
  }
  int face_cells = 0, face_black = 0;
  double face_green_sum = 0.0;
  for (int r = 8; r <= 14; r++) {
    for (int c = 34; c <= 46; c++) {
      face_cells++;
      const auto &cell = grid.rows[r][c];
      if (cell.fg_r == 0 && cell.fg_g == 0 && cell.fg_b == 0)
        face_black++;
      face_green_sum += cell.fg_g;
    }
  }
  double wall_black_ratio =
      static_cast<double>(wall_black) / static_cast<double>(wall_cells);
  double face_black_ratio =
      static_cast<double>(face_black) / static_cast<double>(face_cells);
  double wall_mean_g = wall_green_sum / static_cast<double>(wall_cells);
  double face_mean_g = face_green_sum / static_cast<double>(face_cells);

  INFO("wall_black_ratio=" << wall_black_ratio << " face_black_ratio="
                           << face_black_ratio << " wall_mean_g=" << wall_mean_g
                           << " face_mean_g=" << face_mean_g);
  // Bright room wall stays classic sparse rain with substantial black space.
  REQUIRE(wall_black_ratio >= 0.40);
  // Tracked face stays continuously legible (not blacked out by rain gaps).
  REQUIRE(face_black_ratio <= 0.10);
  REQUIRE(face_mean_g > wall_mean_g * 1.4);

  digital_rain_destroy(rain);
  image_destroy(img);
}

TEST_CASE("digital_rain/matrix_renderer_handles_log_viewer_and_unicode_"
          "overlays_without_error_85",
          "[digital_rain] [unit]") {
  // Pressing ']' in Matrix mode opens the Log viewer overlay, which emits
  // Unicode box-drawing ('━' U+2501) and ellipsis ('…' U+2026) characters
  // absent from the Matrix-Resurrected PUA font. Verify neither the fast path
  // nor libvterm fails with ERROR_NOT_SUPPORTED (85) and plain-text overlay
  // mode renders readable text identically across both paths.
  ui_session_t *session = ui_session_create();
  REQUIRE(session != nullptr);
  ui_session_resize(session, 80, 24);
  ui_session_log(session, "Matrix overlay log line");
  REQUIRE(!ui_session_overlay_active(session));
  ui_session_input(session, (keyboard_key_t)']');
  REQUIRE(ui_session_overlay_active(session));
  const char *log_frame = ui_session_tick(session, UINT64_C(1000000000));
  REQUIRE(log_frame != nullptr);

  term_renderer_config_t cfg = {};
  cfg.cols = 80;
  cfg.rows = 24;
  cfg.font_size_pt = 10.0;
  cfg.theme = TERM_RENDERER_THEME_DARK;
  cfg.font_data = g_font_matrix_resurrected;
  cfg.font_data_size = g_font_matrix_resurrected_size;
  std::snprintf(cfg.font_spec, sizeof(cfg.font_spec), "%s", "Matrix");

  terminal_renderer_t *r = nullptr;
  REQUIRE(term_renderer_create(&cfg, &r) == ASCIICHAT_OK);
  REQUIRE(r != nullptr);

  // 1. Default Matrix mode: Unicode overlay chars fall back cleanly instead of
  //    failing with ERROR_NOT_SUPPORTED (85).
  REQUIRE(term_renderer_feed(r, log_frame, std::strlen(log_frame)) ==
          ASCIICHAT_OK);

  // 2. Plain-text overlay mode (used when ui_session_overlay_active is true):
  //    renders the entire Log viewer with readable default monospace glyphs.
  term_renderer_set_plain_text(r, true);
  REQUIRE(term_renderer_feed(r, log_frame, std::strlen(log_frame)) ==
          ASCIICHAT_OK);

  // 3. Bit-for-bit parity between fast-path and libvterm on Unicode + plain
  //    text inside Matrix font.
  std::string unicode_line =
      "\033[38;2;200;255;200m━━━ Log viewer … ━━━\033[0m";
  std::string vterm_forced = "\033[?1049h" + unicode_line;
  terminal_renderer_t *r_fast = nullptr, *r_vterm = nullptr;
  REQUIRE(term_renderer_create(&cfg, &r_fast) == ASCIICHAT_OK);
  REQUIRE(term_renderer_create(&cfg, &r_vterm) == ASCIICHAT_OK);
  term_renderer_set_plain_text(r_fast, true);
  term_renderer_set_plain_text(r_vterm, true);
  REQUIRE(term_renderer_feed(r_fast, unicode_line.data(),
                             unicode_line.size()) == ASCIICHAT_OK);
  REQUIRE(term_renderer_feed(r_vterm, vterm_forced.data(),
                             vterm_forced.size()) == ASCIICHAT_OK);
  size_t total_bytes = static_cast<size_t>(term_renderer_pitch(r_fast)) *
                       static_cast<size_t>(term_renderer_height_px(r_fast));
  REQUIRE(std::memcmp(term_renderer_pixels(r_fast),
                      term_renderer_pixels(r_vterm), total_bytes) == 0);

  term_renderer_destroy(r_fast);
  term_renderer_destroy(r_vterm);
  term_renderer_destroy(r);

  // Pressing ']' again closes the overlay cleanly.
  ui_session_input(session, (keyboard_key_t)']');
  REQUIRE(!ui_session_overlay_active(session));
  ui_session_destroy(session);
}

#ifdef __EMSCRIPTEN__
int main(void) {
  test_ansi_encoding_does_not_change_smoothing();
  test_smoothing_tracks_elapsed_time();
  test_mutation_preserves_shading_spaces_and_unicode();
  test_source_luminance_and_colored_heads();
  return 0;
}
#endif
