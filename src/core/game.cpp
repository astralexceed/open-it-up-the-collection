// The SE's game (state 2), its judgment and the results (states 4 and 5): one or two
// players, DOUBLE, the mode 0x40, the modifiers and the demo. The lamps are left out.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <type_traits>

#include "core/json.h"
#include "core/machine.h"

namespace piu {
namespace {

constexpr int kStateChoice = 0;
constexpr int kStateSelectEnter = 10;
constexpr int kRows = 2048;

// Columns of a pad in the cells: 0 down-left, 1 up-left, 2 center, 3 up-right, 4 down-right;
// the game's bits for them.
constexpr std::uint32_t kColumnBits[5] = {input::kDownLeft, input::kUpLeft, input::kCenter, input::kUpRight,
                                          input::kDownRight};
// The x of each column and the .SP2 that draws it (0 arrow541 ... 4 arrow545).
constexpr int kColumnX[5] = {0, 48, 96, 144, 192};
constexpr int kColumnSprite[5] = {1, 0, 4, 2, 3};  // arrow542, 541, 545, 543, 544
// Receptors drawn in the order down-left, center, down-right, up-right, up-left.
constexpr int kReceptorOrder[5] = {0, 2, 4, 3, 1};
constexpr float kReceptorScale[8] = {1.0f, 0.97f, 0.94f, 0.91f, 0.88f, 0.85f, 0.72f, 0.69f};
constexpr float kJudgeScale[15] = {1.52f, 1.43f, 1.35f, 1.28f, 1.21f, 1.15f, 1.1f, 1.06f,
                                   1.03f, 1.01f, 0.99f, 0.98f, 0.97f, 0.98f, 0.99f};
constexpr int kJudgeX[3] = {160, 480, 320};
// arrow542.sp2 pieces.
constexpr int kPieceJudge[5] = {24, 25, 26, 27, 28};  // '5' to '9'
constexpr int kPieceLifeFrame = 36, kPieceLifeWarning = 41, kPieceLifeBar = 37;
constexpr int kPieceGrade[6] = {30, 31, 32, 33, 34, 35};

const Sp2& column_sprite(const Ui& ui, int column) {
  switch (kColumnSprite[column % 5]) {
    case 0: return ui.arrow541;
    case 1: return ui.arrow542;
    case 2: return ui.arrow543;
    case 3: return ui.arrow544;
    default: return ui.arrow545;
  }
}

void draw_sp2(Gl2D& gl, const Sp2& sp2, int index) {
  if (index >= 0 && index < static_cast<int>(sp2.pieces.size())) draw_piece(gl, sp2.pieces[static_cast<std::size_t>(index)]);
}

// A digit of 8 or 10 cells a row in a texture, bottom left at (x, y).
void draw_digit(Gl2D& gl, const Texture& texture, float x, float y, int digit, int per_row, float cell_u, float cell_v,
                float v_base, float w, float h) {
  const float u0 = static_cast<float>(digit % per_row) * cell_u;
  const float v0 = static_cast<float>(digit / per_row) * cell_v + v_base;
  const float u1 = u0 + cell_u, v1 = v0 + cell_v;
  gl.tile(texture.id, texture.width, texture.height, {x, y + h, u0, v0}, {x, y, u0, v1}, {x + w, y, u1, v1},
          {x + w, y + h, u1, v0});
}

}  // namespace

std::optional<Chart3> parse_chart3(const std::string& json) {
  const std::optional<Json> root = Json::parse(json);
  if (!root) return std::nullopt;
  Chart3 c;
  const auto list = [&](const char* key, auto* out, int n) {
    if (const Json* a = root->find(key)) {
      for (int i = 0; i < n && i < static_cast<int>(a->items().size()); ++i) {
        out[i] = static_cast<std::remove_reference_t<decltype(out[0])>>(a->items()[static_cast<std::size_t>(i)].number());
      }
    }
  };
  list("bpm", c.bpm, 3);
  list("start", c.start, 3);
  list("change", c.change, 2);
  if (const Json* v = root->find("rows_per_beat")) c.rows_per_beat = static_cast<int>(v->number(2));
  if (const Json* v = root->find("cd_track")) c.cd_track = static_cast<int>(v->number());
  if (c.rows_per_beat <= 0) return std::nullopt;
  c.cells.assign(kRows, std::string(14, '0'));
  if (const Json* steps = root->find("steps")) {
    for (const Json& step : steps->items()) {
      const Json* row = step.find("row");
      const Json* cells = step.find("cells");
      if (row == nullptr || cells == nullptr) continue;
      const int r = static_cast<int>(row->number());
      if (r < 0 || r >= kRows) continue;
      const std::string& line = cells->string();
      for (std::size_t k = 0; k < line.size() && k < 13; ++k) {
        if (line[k] == '1') {
          // The arrows (0 to 9) wait as '9'; the lamps stay '1'.
          c.cells[static_cast<std::size_t>(r)][k] = k < 10 ? '9' : '1';
          c.end_row = r + 4;
        }
      }
    }
  }
  return c;
}

bool Machine::game_start() {
  // The song start, after the "run" arguments.
  const std::optional<std::string> json = host_.read_text("charts/" + chart_);
  std::optional<Chart3> chart = json ? parse_chart3(*json) : std::nullopt;
  if (!chart) return false;
  chart3_ = std::move(*chart);
  // The Collection: the remixes of the 1st (116 to 119) and of the 2nd (219 to 224) fly
  // through the 3D tunnel instead of a BGA (225, Mix 2-7, has its own BGA); the rest play
  // BGA\<song>.DAT. Its textures (3D\TEX1.DAT) come with each song.
  tunnel_on_ = (song_id_ >= 116 && song_id_ <= 119) || (song_id_ >= 219 && song_id_ <= 224);
  if (tunnel_on_) {
    screen_ = LoadedBga{};
    if (tunnel_) {
      Assets assets;
      request_scene_assets(*tunnel_, assets);
      while (const std::optional<std::string> request = assets.next_request()) {
        const std::string key = request->substr(4);
        const Texture texture = tunnel_texture(key);
        if (texture.valid()) {
          assets.set_texture(key, texture);
        } else {
          assets.mark_texture_missing(key);
        }
      }
      resolve_scene(*tunnel_, assets);
    }
  } else {
    char bga[16];
    std::snprintf(bga, sizeof bga, "%03d", song_id_);
    load_bga(screen_, bga);
  }
  bga_color(1, 1);
  game_phase_ = 0;
  game_frame_ = 0;
  game_begun_ = false;
  song_time_ = song_time_max_ = 0;
  segment_ = 0;
  row_ = last_row_ = 0;
  scored_ = 0;
  last_scored_[0] = last_scored_[1] = 0;
  // The song start sets both counters to 0: every receptor and flash plays once as the
  // song starts.
  for (int& c : press_count_) c = 0;
  for (int& c : hit_count_) c = 0;
  item_[0] = item_[1] = 0;
  item_shown_[0] = item_shown_[1] = true;
  apply_modifiers();
  // Both players cleared (in the mode 0x40, only at its first stage); 500 of
  // life to each one.
  if ((players_ & 0x40) == 0 || stage_ == 0) p_[0] = p_[1] = Player3{};
  if ((players_ & 0x820) == 0) {
    if ((players_ & 1) != 0) p_[0].life = 500;
    if ((players_ & 2) != 0) p_[1].life = 500;
  } else {
    p_[0].life = 500;
  }
  // LEVEL: the gain of life, its bounds and the loss of a MISS.
  if (config_.level == 0) {
    gain_max_ = 1000, gain_min_ = 200, p_[0].gain = p_[1].gain = 500;
  } else if (config_.level == 2) {
    gain_max_ = 800, gain_min_ = 0, p_[0].gain = p_[1].gain = 100;
  } else {
    gain_max_ = 900, gain_min_ = 100, p_[0].gain = p_[1].gain = 300;
  }
  gain_loss_ = -700;
  // The windows, in 1/60 of a beat, from the first bpm (truncated). SE: b/30,
  // b/15 + 2 and b/10 + 3; the 3rd added 4 to all three.
  const float b = chart3_.bpm[0];
  window_perfect_ = static_cast<int>((b * 8.0f * 0.008333333767950535f) * 0.5f);
  window_great_ = static_cast<int>((b * 16.0f * 0.008333333767950535f + 4.0f) * 0.5f);
  window_good_ = static_cast<int>((b * 24.0f * 0.008333333767950535f + 6.0f) * 0.5f);
  // SE: the rows with arrows ('9') of P1 (0-4), P2 (5-9) and all ten, after the
  // modifiers: EVENT's ratio counts on them.
  arrow_rows_[0] = arrow_rows_[1] = arrow_rows_[2] = 0;
  for (const std::string& line : chart3_.cells) {
    const auto any = [&](std::size_t from, std::size_t count) { return line.find('9', from) < from + count && line.size() >= from + count; };
    if (any(0, 5)) ++arrow_rows_[0];
    if (any(5, 5)) ++arrow_rows_[1];
    if (any(0, 10)) ++arrow_rows_[2];
  }
  clock_ = 0;
  state_ = 2;
  return true;
}

char Machine::row_state(int row, int first, int count) const {
  char worst = '0';
  if (row < 0 || row >= kRows) return worst;
  const std::string& line = chart3_.cells[static_cast<std::size_t>(row)];
  for (int k = first; k < first + count; ++k) {
    if (line[static_cast<std::size_t>(k)] > worst) worst = line[static_cast<std::size_t>(k)];
  }
  return worst;
}

void Machine::judge(std::uint32_t pressed) {
  const Chart3& c = chart3_;
  const bool demo = (players_ & 0x100000) != 0;
  const bool both_halves = (players_ & 0x20) != 0;  // DOUBLE: P1 scores all ten columns.
  if (c.change[0] != 0) {
    const auto t100 = static_cast<int>(static_cast<unsigned>(clock_ * 100) / 240u);
    segment_ = t100 < c.change[0] ? 0 : (t100 < c.change[1] ? 1 : 2);
  }
  // SE: the position comes from the song's time as the last frame set it, the same for
  // both ticks of a frame; only the bpm segment follows the clock.
  // In the x87's extended precision (double here): time x bpm x (float) 1/240 (0x24bb3).
  int p = static_cast<int>(static_cast<double>(song_time_ - c.start[segment_] * 240 / 100) * c.bpm[segment_] *
                           static_cast<double>(0.004166666883975267f));
  if (!demo) p -= 13;
  int row = p * c.rows_per_beat / 60 + 1;
  if (row < 0 || row > 0x7ff) row = 0;
  if (row < last_row_) row = last_row_;
  row_ = row;
  int target[2] = {row, row};
  if (c.rows_per_beat > 2) {
    if (!both_halves) {
      if (row_state(row, 0, 5) < '9') target[0] = row + 1;
      if (row_state(row, 5, 5) < '9') target[1] = row + 1;
      for (int k = 0; k < 2; ++k) {
        if (target[k] < last_scored_[k]) target[k] = last_scored_[k];
      }
    } else if (row_state(row, 0, 10) < '9') {
      target[0] = row + 1;
    }
  }
  char verdict[2];
  for (int k = 0; k < 2; ++k) {
    p_[k].target = target[k];
    const int d = std::abs(target[k] * 60 / c.rows_per_beat - beat60_);
    verdict[k] = d <= window_perfect_ ? '5' : d <= window_great_ ? '6' : d <= window_good_ ? '7' : '8';
  }
  // The arrows a pad steps: P1's on columns 0-4; P2's on 5-9, judged with P1's row and
  // verdict in DOUBLE.
  const auto step = [&](int pad, int row_of, char v) {
    if (row_of >= kRows) return;
    std::string& line = chart3_.cells[static_cast<std::size_t>(row_of)];
    for (int col = 0; col < 5; ++col) {
      if ((pressed & kColumnBits[col] << (pad * input::kPlayer2Shift)) != 0 && line[static_cast<std::size_t>(pad * 5 + col)] == '9') {
        line[static_cast<std::size_t>(pad * 5 + col)] = v;
      }
    }
  };
  // AUTO PLAY (port): the arrows of each joined pad, once the song reaches their row.
  std::uint32_t lit = pressed;
  if (auto_play_ && !demo) {
    pressed = 0;
    for (int pad = 0; pad < 2; ++pad) {
      const int k = both_halves ? 0 : pad;
      const bool plays = both_halves ? (players_ & 3) != 0 : (players_ & (1u << pad)) != 0;
      const int row_of = target[k];
      if (!plays || row_of >= kRows || last_scored_[k] >= row_of) continue;
      if (beat60_ < row_of * 60 / c.rows_per_beat) continue;
      const std::string& line = chart3_.cells[static_cast<std::size_t>(row_of)];
      for (int col = 0; col < 5; ++col) {
        if (line[static_cast<std::size_t>(pad * 5 + col)] == '9') pressed |= kColumnBits[col] << (pad * input::kPlayer2Shift);
      }
    }
    lit |= pressed;
  }
  const auto random_verdict = [&]() {
    const int r = random_.next() % 10;
    return r < 7 ? '5' : r < 9 ? '6' : '7';
  };
  if (!demo) {
    for (int k = 0; k < 2; ++k) {
      for (int col = 0; col < 5; ++col) {
        if ((lit & kColumnBits[col] << (k * input::kPlayer2Shift)) != 0) press_count_[k * 5 + col] = 0;
      }
    }
    // P1's pad steps in DOUBLE or when P1 plays (0x24e7b).
    if (last_scored_[0] < target[0] && (both_halves || (players_ & 1) != 0)) step(0, target[0], verdict[0]);
  }
  if (both_halves) {
    if (!demo && last_scored_[0] < target[0]) step(1, target[0], verdict[0]);
    if (last_scored_[0] < target[0]) {
      const char s = row_state(target[0], 0, 10);
      if (s > '4' && s < '9') {
        score(0, s);
        scored_ |= 1;
        last_scored_[0] = target[0];
      }
    }
    if (row != last_row_ && row >= 1) {
      if ((scored_ & 1) == 0) {
        const char s = row_state(row - 1, 0, 10);
        if (!demo && s != '0') score(0, '9');
        if (demo && s == '9') score(0, random_verdict());
      }
      if (last_scored_[0] < row) scored_ &= ~1;
      last_row_ = row;
      if (p_[0].effect_timer > 0) --p_[0].effect_timer;
      if (p_[1].effect_timer > 0) --p_[1].effect_timer;
    }
  } else {
    // P2's pad steps only when P2 plays (0x251b9).
    if (!demo && last_scored_[1] < target[1] && (players_ & 2) != 0) step(1, target[1], verdict[1]);
    for (int k = 0; k < 2; ++k) {
      if (last_scored_[k] >= target[k]) continue;
      const char s = row_state(target[k], k * 5, 5);
      if (s > '4' && s < '9') {
        score(k, s);
        scored_ |= 1 << k;
        last_scored_[k] = target[k];
      }
    }
    if (row != last_row_ && row >= 1) {
      for (int k = 0; k < 2; ++k) {
        if ((scored_ & (1 << k)) != 0) continue;
        const char s = row_state(row - 1, k * 5, 5);
        if (!demo && s != '0') score(k, '9');
        if (demo && s == '9') score(k, random_verdict());
      }
      for (int k = 0; k < 2; ++k) {
        if (last_scored_[k] < row) scored_ &= ~(1 << k);
      }
      last_row_ = row;
      if (p_[0].effect_timer > 0) --p_[0].effect_timer;
      if (p_[1].effect_timer > 0) --p_[1].effect_timer;
    }
  }
  // The items end with their rows, in the mode 0x40 only (0x2548b): RANDOM speed is never
  // cleared, it keeps its last speed until it draws a new one.
  if ((players_ & 0x40) != 0) {
    if (p_[0].effect_timer == 0) item_[0] = 0;
    if (p_[1].effect_timer == 0) item_[1] = 0;
  }
}

void Machine::score(int player, char judgment) {
  Player3& p = p_[player];
  const bool couple = (players_ & 0x40) != 0;
  const int fpb = chart3_.rows_per_beat;
  if ((mods_[player] & 0x200) != 0 && p.effect_timer == 0) {
    // RANDOM speed: 2 or 4 (or the same) for 4 to 7 beats... times 4 rows a beat.
    // A third draw (r % 3 == 2) keeps the speed it had. In DOUBLE P1's draw is both halves'.
    const bool both = player == 0 && (players_ & 0x20) != 0;
    const int r = random_.next();
    if (r % 3 == 0) {
      item_[player] = 2;
      if (both) item_[1] = 2;
    } else if (r % 3 == 1) {
      item_[player] = 4;
      if (both) item_[1] = 4;
    }
    p.effect_timer = fpb * 4 * (random_.next() % 4 + 4);
    if (both) p_[1].effect_timer = p.effect_timer;
  }
  if (couple && judgment > '6') {
    // The items of the mode 0x40, by the combo the GOOD, BAD or MISS breaks; they act on
    // the other player (its arrows read the other's speed).
    const int combo = p.combo;
    bool item = true;
    if (combo >= 0x3c) {
      p.effect_timer = fpb << 5, item_[player] |= 0x102, item_shown_[player] = false;
    } else if (combo >= 0x2d) {
      p.effect_timer = fpb << 5, item_[player] |= 0x100, item_shown_[player] = false;
    } else if (combo >= 0x23) {
      shuffle_rows(player == 0 ? 5 : 0, row_ + fpb * 10, fpb * 48);
      item_shown_[player] = false;
    } else if (combo >= 0x19) {
      p.effect_timer = fpb << 5, item_[player] |= 0x10, item_shown_[player] = false;
    } else if (combo >= 0xf) {
      p.effect_timer = fpb << 5, item_[player] |= 2, item_shown_[player] = false;
    } else {
      item = false;
    }
    if (item) host_.play_sound(9, 2, false);
  }
  switch (judgment) {
    case '5':
      ++p.combo, ++p.counts[0], p.miss_combo = 0, p.score += 1000;
      p.life += p.gain * 12 / 1000;
      p.gain += 20;
      if (p.combo > 3) p.score += 1000;
      break;
    case '6':
      ++p.counts[1], ++p.combo, p.score += 500, p.miss_combo = 0;
      p.life += p.gain * 10 / 1000;
      p.gain += 16;
      if (p.combo > 3) p.score += 1000;
      break;
    case '7': p.combo = 0, p.miss_combo = 0, ++p.counts[2], ++flawed_; break;
    case '8':
      p.combo = 0, p.miss_combo = 0, ++p.counts[3], ++flawed_;
      p.life -= 50;
      p.gain += gain_loss_ / 2;
      break;
    case '9':
      ++p.counts[4], p.combo = 0, ++p.miss_combo, ++flawed_;
      p.life += p.life * -500 / 2000 - 20;
      p.gain += gain_loss_;
      break;
    default: break;
  }
  if (judgment > '4' && judgment < ':') {
    if (couple && !item_shown_[player]) {
      item_shown_[player] = true;
      p.judge = 'A';
    } else {
      p.judge = judgment;
    }
    p.judge_timer = 0x19;
  }
  if (judgment == '5' || judgment == '6') {
    // The row's arrows are gone; their columns flash. The demo
    // clears the row just passed.
    const bool demo = (players_ & 0x100000) != 0;
    const bool both_halves = (players_ & 0x20) != 0;
    const int row = demo ? last_row_ : (both_halves ? p_[0].target : p.target);
    if (row >= 0 && row < kRows) {
      std::string& line = chart3_.cells[static_cast<std::size_t>(row)];
      const int first = both_halves ? 0 : player * 5;
      for (int col = first; col < first + (both_halves ? 10 : 5); ++col) {
        if (line[static_cast<std::size_t>(col)] != '0') {
          line[static_cast<std::size_t>(col)] = '1';
          hit_count_[col] = 0;
        }
      }
    }
  }
  if (p.gain < gain_min_) {
    p.gain = gain_min_;
  } else if (p.gain > gain_max_) {
    p.gain = gain_max_;
  }
  if (p.life > 1000) {
    p.life = 1000;
  } else if (config_.stage_break == 0 || stage_ < config_.stage_break - 1) {
    // STAGE BREAK: before its stage the life stops at 190.
    if (p.life < 0xbe) p.life = 0xbe;
  } else if (p.life < 0) {
    p.life = 0;
  }
  if (p.max_combo < p.combo) p.max_combo = p.combo;
  const int total = p.counts[0] + p.counts[1] + p.counts[2] + p.counts[3] + p.counts[4];
  if (total == 0) {
    p.ratio = 0;
  } else if (config_.game_mode == 1) {
    // SE EVENT: over the rows with arrows of the whole chart, without the
    // combo; the score becomes trunc(ratio x 500).
    const int rows = (players_ & 0x20) != 0 ? arrow_rows_[2] : arrow_rows_[player & 1];
    if (rows > 0) {
      p.ratio = (static_cast<float>(p.counts[1]) * 0.9f + static_cast<float>(p.counts[0]) + static_cast<float>(p.counts[2]) * 0.6f +
                 static_cast<float>(p.counts[3]) * -0.5f + static_cast<float>(p.counts[4]) * -1.0f) /
                static_cast<float>(rows);
    }
    if (p.ratio < 0) p.ratio = 0;
    p.score = static_cast<int>(p.ratio * 500.0f);
  } else {
    float sum, miss;
    if (!couple) {
      sum = static_cast<float>(p.counts[3]) * -0.5f + static_cast<float>(p.counts[2]) * 0.6f +
            static_cast<float>(p.counts[0]) + static_cast<float>(p.counts[1]) * 0.9f;
      miss = static_cast<float>(p.counts[4]) * -1.0f;
    } else {
      sum = static_cast<float>(p.counts[2]) * 0.6f + static_cast<float>(p.counts[0]) + static_cast<float>(p.counts[1]) * 0.9f;
      miss = static_cast<float>(p.counts[3]) * 0.1f;
    }
    p.ratio = (static_cast<float>(p.max_combo) * 0.03f + miss + sum) / static_cast<float>(total);
    if (p.ratio < 0) p.ratio = 0;
  }
}

void Machine::game_play(Gl2D& gl) {
  // TEST goes to the service menu from any phase; CLEAR (phase 6) leaves the
  // song for state 0. CLEAR is tested after TEST, so with both it wins (0x25b26).
  if ((pressed_ & input::kClear) != 0) {
    game_quit();
    return;
  }
  if ((pressed_ & input::kTest) != 0) game_phase_ = 5;
  const int t = game_frame_;
  bga_color(1, 1);
  switch (game_phase_) {
    case 0: game_step(gl); return;
    case 1:
      ++game_frame_;
      draw_bga(gl, bga83_, t);
      if (game_frame_ > 0xb4) game_phase_ = 3, game_frame_ = 0;
      return;
    case 2:
      ++game_frame_;
      draw_bga(gl, bga83_, t + 0x168);
      if (game_frame_ > 0xf0) state_ = 4, game_frame_ = 0;
      return;
    case 3:
      // The game is over. In NORMAL with no GOOD, BAD or MISS since the last game over
      // (the demo counts too), the SE showed its ending: The Collection keeps the test but
      // only skips the GAME OVER screen, straight back to the attract loop. Original bug,
      // kept on purpose: the pad of a player who did not join misses all its arrows, so
      // only two players can pass the test.
      if (flawed_ == 0 && config_.game_mode == 0) {
        game_frame_ = 0;
        mods_[0] = mods_[1] = 0;
        players_ = 0;
        stage_ = 0;
        game_quit();
        return;
      }
      ++game_frame_;
      draw_bga(gl, bga83_, t + 0x8e8);
      if (game_frame_ > 0x78 || config_.game_mode != 0) {
        flawed_ = 0;
        game_frame_ = 0;
        mods_[0] = mods_[1] = 0;
        players_ = 0;
        stage_ = 0;
        game_quit();
      }
      return;
    case 4:
      ++game_frame_;
      draw_bga(gl, bga83_, t + 0x708);
      if (game_frame_ > 0xf0) game_phase_ = 3, game_frame_ = 0;
      return;
    case 5:
      game_quit();
      state_ = 0x1c;
      return;
    default: return;
  }
}

void Machine::game_step(Gl2D& gl) {
  // The first frame starts the chart's track and the clock.
  const bool demo = (players_ & 0x100000) != 0;
  const bool couple = (players_ & 0x40) != 0;
  if (!game_begun_) {
    host_.stop_track();
    // The demo is silent without DEMO SOUND.
    // The music is AUDIO\<song>.AUD, the number of "run" (the charts' own track numbers
    // are left from the earlier games).
    if (!demo || config_.demo_sound != 0) host_.play_track(song_id_);
    game_begun_ = true;
    clock_ = 0;
    song_clock_running_ = false;
    pending_pressed_ = 0;
  }
  // SE: the music is an MP3 fed to the sound board; the game's clock is the count of
  // MP3 frames (x 6.2688 ticks, every 256 frames). No CD, so no per-track offset.
  if (timed_) {
    // Port: the clock follows the music (has_music) or the wall clock, in 240 Hz steps; the
    // pads are judged on every second step (120 Hz) and this frame's steps on the
    // one where they happened.
    const double offset_ms = 0.0;
    if (!song_clock_running_) {
      song_clock_.start(now_ms_, (has_music_ ? song_ms_ : 0.0) + offset_ms);
      song_clock_running_ = true;
      clock_ = static_cast<int>(song_clock_.ticks());
    } else if (has_music_) {
      song_clock_.resync(now_ms_, song_ms_ + offset_ms);
    }
    const int due = song_clock_.advance(now_ms_, has_music_ ? FixedClock::kNoCatchUpLimit : FixedClock::kMaxCatchUp);
    // A press waits for the first reading of the pads (an even tick) at or after it.
    if (pressed_ != 0) {
      if (pending_pressed_ == 0) pending_tick_ = song_clock_.tick_at(input_ms_);
      pending_pressed_ |= pressed_;
    }
    const std::int64_t first = song_clock_.ticks() - due + 1;
    for (std::int64_t tick = first; tick <= song_clock_.ticks(); ++tick) {
      clock_ = static_cast<int>(tick);
      if (tick % 2 != 0) continue;
      const bool give = pending_pressed_ != 0 && tick >= pending_tick_;
      judge(give ? pending_pressed_ : 0);
      if (give) pending_pressed_ = 0;
    }
    song_time_ = clock_;
  } else {
    // The pads are read at 120 Hz: two steps of the judgment per frame.
    for (int half = 0; half < 2; ++half) {
      clock_ += 2;
      judge(half == 0 ? pressed_ : 0);
    }
    song_time_ = clock_;
  }
  if (demo && config_.demo_sound == 0) {
    // The silent demo's time runs a few ticks behind, by the chart's CD track: the words
    // at 0x12b724 (0x25eba). The first four overlap other data, as in the game.
    static constexpr std::int16_t kSilentLag[64] = {
        -7864, 16250, 28836, 16253, 1, 0, 0, 0, 1, 1, 0, 3, -2, -1, 2, 1, -1, 2, 0, 1, 1, 0,
        0,     1,     0,     2,     1, 0, 1, 1, 3, -1, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0,     0,     0,     0,     0, 0, 0, 0, 0, 0, 0, 16256, 0, 16256, 0, 0, 1, 0, 0, 0};
    const int track = chart3_.cd_track;
    if (track >= 0 && track < 64) song_time_ -= kSilentLag[track];
  }
  if (song_time_max_ <= song_time_) song_time_max_ = song_time_;
  song_time_ = song_time_max_ < 0 ? 0 : song_time_max_;

  // The demo ends with a coin or after 0x20cf ticks (35 s).
  if (demo && (coins_or_free() != 0 || clock_ > 0x20cf)) {
    game_quit();
    return;
  }
  if ((players_ & 0x20) != 0) {
    // DOUBLE: P2's record is P1's, for the checks that look at both.
    p_[1].miss_combo = p_[0].miss_combo;
    p_[1].score = p_[0].score;
    p_[1].life = p_[0].life;
  }
  const bool both_dead = p_[0].life < 1 && p_[1].life < 1;
  const bool too_many_misses = p_[0].miss_combo > 0x32 && p_[1].miss_combo > 0x32;
  if ((both_dead || too_many_misses) && !couple) {
    host_.stop_track();
    host_.play_sound(7, 7, false);
    game_phase_ = 4;
    game_frame_ = 0;
    clock_ = 0;
    return;
  }
  if (chart3_.end_row <= last_row_) {
    game_frame_ = 0;
    if (couple) {
      // Three songs in a row, the results after the last.
      if (stage_ < 2) {
        ++stage_;
        state_ = kStateSelectEnter;
      } else {
        state_ = 4;
      }
    } else if (demo) {
      game_quit();
    } else if (config_.game_mode == 1) {
      // SE: EVENT goes straight to the results, with no failing and no clear.
      state_ = 4;
      game_frame_ = 0;
    } else {
      game_phase_ = p_[0].ratio < 0.6f && p_[1].ratio < 0.6f ? 1 : 2;
    }
    return;
  }
  const Chart3& c = chart3_;
  // The x87 keeps the product in extended precision before truncating: double, not float.
  position_ = static_cast<int>(static_cast<double>(song_time_ - c.start[segment_] * 240 / 100) * c.bpm[segment_]);
  beat60_ = position_ / 0xf0;
  flash_ = ((beat60_ + 6000) % 0x3c) / 0x2d;
  if (flash_ < 0) flash_ = 0;
  ++game_frame_;
  const bool flash = couple && ((p_[0].judge == 'A' && p_[0].judge_timer > 10) || (p_[1].judge == 'A' && p_[1].judge_timer > 10));
  if (!flash) {
    if (tunnel_on_) {
      draw_tunnel(gl);
    } else {
      draw_bga(gl, screen_, song_time_ / 4);
    }
  } else {
    // An item given: the screen flashes instead of the BGA, without texture: red on the odd
    // thirds of the frame count, yellow on the even ones (25ff1).
    if ((game_frame_ / 3) % 2 != 0) {
      gl.color(1, 0, 0, 1);
    } else {
      gl.color(1, 1, 0, 1);
    }
    gl.fill(white_.id, 0, 0, 640, 480);
  }
  if ((players_ & 0x20) == 0) {
    for (int k = 0; k < 2; ++k) {
      if ((players_ & (1u << k)) == 0) continue;
      gl.push();
      gl.translate(k == 0 ? 28.0f : 348.0f, 378);
      draw_player(gl, k);
      gl.pop();
    }
    for (int k = 0; k < 2; ++k) {
      if ((players_ & (1u << k)) != 0) draw_judgment(gl, k);
    }
  } else {
    // Both halves of DOUBLE, at 66 and 311; one judgment at 320.
    for (int k = 0; k < 2; ++k) {
      gl.push();
      gl.translate(k == 0 ? 66.0f : 311.0f, 378);
      draw_player(gl, k);
      gl.pop();
    }
    draw_judgment(gl, 2);
  }
  gl.color(1, 1, 1, 1);
  for (int k = 0; k < 2; ++k) {
    if ((players_ & (1u << k)) == 0 || couple || demo) continue;
    gl.push();
    gl.translate(k == 0 ? 176.0f : 573.0f, 16);
    draw_score(gl, p_[k].score);
    gl.pop();
    // Piece 0x28 of arrow541 at (14, 52) / (560, 52).
    ui_.piece(gl, k == 0 ? 0xe : 0x230, 0x34, 0x28);
  }
  for (int k = 0; k < 2; ++k) {
    if ((players_ & (1u << k)) != 0) draw_life(gl, k);
  }
  draw_modifiers(gl);
  draw_hud(gl);
  gl.color(1, 1, 1, 1);
}

void Machine::draw_player(Gl2D& gl, int player) {
  const int base = player * 5;
  // The receptors.
  gl.color(1, 1, 1, 0.95f);
  for (const int col : kReceptorOrder) {
    gl.push();
    gl.translate(static_cast<float>(35 + kColumnX[col]), 35);
    const int n = press_count_[base + col];
    if (n < 8) gl.scale(kReceptorScale[n], kReceptorScale[n]);
    draw_sp2(gl, column_sprite(ui_, col), flash_);
    gl.pop();
  }
  gl.color(1, 1, 1, 1);
  // The flash of a step and of a hit.
  for (const int col : kReceptorOrder) {
    gl.push();
    gl.translate(static_cast<float>(kColumnX[col]), 0);
    int& pressed = press_count_[base + col];
    if (pressed < 0x10) draw_sp2(gl, column_sprite(ui_, col), pressed++ / 2 + 0x10);
    gl.pop();
  }
  for (const int col : kReceptorOrder) {
    gl.push();
    gl.translate(static_cast<float>(kColumnX[col]), 0);
    int& hit = hit_count_[base + col];
    if (hit < 0x18) draw_sp2(gl, column_sprite(ui_, col), hit++ / 3 + 8);
    gl.pop();
  }
  // The arrows. Not drawn with the code 0x80.
  if ((mods_[player] & 0x80) != 0 && (players_ & 0x20) == 0) return;
  if ((players_ & 0x20) != 0 && (mods_[0] & 0x80) != 0) return;
  std::uint32_t bits = mods_[player];
  if ((bits & 0x200) != 0) bits |= item_[player];
  if ((players_ & 0x40) != 0) bits |= item_[player ^ 1];
  gl.color(1, 1, 1, 1);
  const int speed = (bits & 8) != 0 ? 8 : (bits & 4) != 0 ? 4 : (bits & 2) != 0 ? 2 : 1;
  const int fpb = chart3_.rows_per_beat;
  const int frame = ((beat60_ + 24000) % 0x3c) / 10 + 2;
  int first = beat60_ * fpb / 0x3c - fpb * 2;
  if (first < 0) first = 0;
  const int last = first + fpb * 10;
  for (const int col : {0, 2, 4, 1, 3}) {
    gl.push();
    gl.translate(static_cast<float>(kColumnX[col]), 0);
    for (int row = first; row < last && row < kRows; ++row) {
      if (static_cast<unsigned char>(chart3_.cells[static_cast<std::size_t>(row)][static_cast<std::size_t>(base + col)]) <= '2') {
        continue;
      }
      const int y = position_ * speed / 0xf0 - row * 0x3c / fpb * speed;
      if ((bits & 0x10) != 0) {
        // VANISH: gone within 90 pixels of the receptors, fading in from 330.
        float a = 1.0f;
        if (y > -0x5a) a = 0.0f;
        else if (y > -0x14a) a = (static_cast<float>(y) + 90.0f) * -0.004166666883975267f;
        gl.color(1, 1, 1, a);
      } else if ((bits & 0x100) != 0) {
        // APPEAR: seen far below, fading out by 330, hidden (and shuffled every pass)
        // until 120, back by 30.
        float a = 1.0f;
        if (y > -0x1e) {
          a = 1.0f;
        } else if (y > -0x78) {
          a = (static_cast<float>(y) + 120.0f) * 0.011111111380159855f;
        } else if (y > -0x14a) {
          a = 0.0f;
          shuffle_rows(base, row, 1);
        } else if (y > -0x1a4) {
          a = (static_cast<float>(y) + 330.0f) * -0.011111111380159855f;
        }
        gl.color(1, 1, 1, a);
      }
      gl.translate(0, static_cast<float>(y));
      draw_sp2(gl, column_sprite(ui_, col), frame);
      gl.translate(0, static_cast<float>(-y));
    }
    gl.pop();
  }
}

void Machine::draw_judgment(Gl2D& gl, int slot) {
  // Slot 2 is DOUBLE's, with P1's record.
  Player3& p = p_[slot == 2 ? 0 : slot];
  const int player = slot;
  if (p.judge_timer < 1) return;
  --p.judge_timer;
  gl.push();
  gl.translate(static_cast<float>(kJudgeX[player]), 240);
  if (p.judge_timer > 10) {
    const float s = kJudgeScale[0x19 - p.judge_timer];
    gl.scale(s, s);
  }
  gl.color(1, 1, 1, 1);
  if (p.judge >= '5' && p.judge <= '9') draw_sp2(gl, ui_.arrow542, kPieceJudge[p.judge - '5']);
  if (p.judge == 'A') draw_sp2(gl, ui_.arrow542, 44);
  gl.translate(0, -70);
  const auto number = [&](int value) {
    // Three digits of event.tga.
    gl.translate(10, 0);
    for (int i = 0; i < 3; ++i) {
      draw_digit(gl, ui_.event, 0, 0, value % 10, 8, 0.125f, 0.1875f, 0.375f, 32, 48);
      value /= 10;
      gl.translate(-26, 0);
    }
  };
  // No push: after the combo, the misses (if both) are 68 to the left.
  if (p.combo >= 4) number(p.combo);
  if (p.miss_combo >= 4) {
    gl.color(1, 0.2f, 0.2f, 1);
    number(p.miss_combo);
  }
  gl.pop();
}

void Machine::draw_score(Gl2D& gl, int value) {
  // Seven digits of font.tga.
  for (int i = 0; i < 7; ++i) {
    draw_digit(gl, ui_.font, 0, 0, value % 10, 8, 0.125f, 0.15234375f, 0.53125f, 32, 39);
    value /= 10;
    gl.translate(-24, 0);
  }
}

void Machine::draw_life(Gl2D& gl, int player) {
  const Player3& p = p_[player];
  gl.color(1, 1, 1, 1);
  gl.push();
  float part = static_cast<float>((players_ & 0x20) != 0 ? p_[0].life : p.life) * 0.001f;
  if ((players_ & 0x40) != 0) {
    // The mode 0x40 shows who leads: (own ratio - other's + 0.25) * 2, from 0 to 1.
    part = ((p.ratio - p_[player ^ 1].ratio) + 0.25f) * 2.0f;
    if (part < 0) part = 0;
    if (part > 1) part = 1;
  }
  const float fill = part * 256.0f;
  const int n = static_cast<int>(fill) / 6 * 6;
  const int k = 0xfd - n;
  const float u = static_cast<float>(k) * 0.00390625f;
  gl.translate(player == 0 ? 32.0f : 352.0f, 445);
  draw_sp2(gl, ui_.arrow542, kPieceLifeFrame);
  const bool warning = config_.stage_break != 0 && config_.stage_break - 1 <= stage_ && (players_ & 0x40) == 0 &&
                       p_[0].life < 0xb4 && p_[1].life < 0xb4 && (steady_hud_ || game_frame_ % 2 == 0);
  // Anti screen burn: on every frame at half strength, what the eye sees of the flicker.
  const float lit = steady_hud_ ? 0.5f : 1.0f;
  if (warning) {
    gl.color(1, 1, 0, lit);
    if (player == 1) gl.translate(42, 0);
    draw_sp2(gl, ui_.arrow542, kPieceLifeWarning);
    if (player == 1) gl.translate(-42, 0);
  }
  gl.color(1, 1, 1, lit);
  // The bar is drawn on odd frames only, from the texture of piece 37.
  if ((steady_hud_ || game_frame_ % 2 != 0) && kPieceLifeBar < static_cast<int>(ui_.arrow542.pieces.size())) {
    const Texture& texture = ui_.arrow542.pieces[kPieceLifeBar].texture;
    const TextureId bar = texture.id;
    if (player == 0) {
      const auto x = static_cast<float>(k);
      gl.tile(bar, texture.width, texture.height, {x, 32, u, 0.125f}, {x, 0, u, 0.25f}, {256, 0, 1, 0.25f}, {256, 32, 1, 0.125f});
    } else {
      // P2 grows the other way, from x = n + 2 to -1, with the same u (0x2490e).
      const auto x = static_cast<float>(n + 2);
      gl.tile(bar, texture.width, texture.height, {x, 32, u, 0.125f}, {x, 0, u, 0.25f}, {-1, 0, 1, 0.25f}, {-1, 32, 1, 0.125f});
    }
  }
  gl.color(1, 1, 1, 1);
  gl.pop();
}

void Machine::results_play(Gl2D& gl) {
  if (state_ == 4) {
    // In DOUBLE P2's record is P1's.
    if ((players_ & 0x20) != 0) p_[1] = p_[0];
    game_frame_ = 0;
    state_ = 5;
  }
  if ((pressed_ & input::kTest) != 0) {
    next_stage();
    state_ = 0x1c;
    return;
  }
  // The last 20 frames before 400 fade out: a = (400 - frame) * 0.05.
  const float fade = game_frame_ > 0x17c ? static_cast<float>(0x190 - game_frame_) * 0.05f : 1.0f;
  bga_color(1, fade);
  const int t = game_frame_ % 0x1e0;
  ++game_frame_;
  draw_bga(gl, bga83_, t + 600);
  const int f = game_frame_;
  for (int k = 0; k < 2; ++k) {
    if ((players_ & (1u << k)) == 0) continue;
    const Player3& p = p_[k];
    gl.color(1, 1, 1, fade);
    const auto number = [&](int value, int x, int y, int digits) {
      // event.tga, 10 cells a row, 24x40, every -22.
      for (int i = 0; i < digits; ++i) {
        draw_digit(gl, ui_.event, static_cast<float>(x), static_cast<float>(y), value % 10, 10, 0.09375f, 0.15625f,
                   0.75f, 24, 40);
        value /= 10;
        x -= 0x16;
      }
    };
    // P1's score at x 160 and its counts at 176; P2's at 588 and 488.
    const int score_x = k == 0 ? 0xa0 : 0x24c;
    const int count_x = k == 0 ? 0xb0 : 0x1e8;
    // The Collection: in BATTLE the seven digits are the rating x 100000 (truncated), not
    // the score.
    const int shown = (players_ & 0x40) != 0 ? static_cast<int>(static_cast<double>(p.ratio) * 100000.0) : p.score;
    if (f > 10) number(shown, score_x, 0x10, 7);
    constexpr int kRowY[6] = {0x157, 0x125, 0xf3, 0xc1, 0x8f, 0x4e};
    const int values[6] = {p.counts[0], p.counts[1], p.counts[2], p.counts[3], p.counts[4], p.max_combo};
    for (int i = 0; i < 6; ++i) {
      if (f > 0x1e + 5 * i) number(values[i], count_x, kRowY[i], 3);
    }
    if (f > 0x46) {
      // DANCE GRADE.
      int piece;
      if ((players_ & 0x40) != 0) {
        // The mode 0x40: 43 to the one not ahead, 42 to the other.
        piece = p.ratio <= p_[k ^ 1].ratio ? 43 : 42;
      } else {
        int grade = 5;
        if (p.ratio >= 1.0f && p.counts[4] == 0) grade = 0;
        else if (p.ratio >= 0.9f) grade = 1;
        else if (p.ratio >= 0.8f) grade = 2;
        else if (p.ratio >= 0.7f) grade = 3;
        else if (p.ratio >= 0.6f) grade = 4;
        piece = kPieceGrade[grade];
      }
      // The grade at half the alpha, over the numbers.
      gl.color(1, 1, 1, fade * 0.5f);
      gl.push();
      gl.translate(k == 0 ? 118.0f : 522.0f, 228);
      draw_sp2(gl, ui_.arrow542, piece);
      gl.pop();
    }
  }
  // The count, effect 8 on channel 1.
  if (f >= 0x1e && f <= 0x37 && f % 5 == 0) host_.play_sound(8, 1, false);
  // The DANCE GRADE hits, effect 9 on channel 2 (the lamps on the way are left out).
  if (f == 0x46) host_.play_sound(9, 2, false);
  if (f == 0x50 && (players_ & 0x40) == 0) {
    const float best = p_[0].ratio > p_[1].ratio ? p_[0].ratio : p_[1].ratio;
    const int voice = best >= 0.9f ? 0x17 : best >= 0.8f ? 0x18 : best >= 0.7f ? 0x19 : best >= 0.6f ? 0x1a : 0x1b;
    host_.play_sound(voice, 6, false);
  }
  if (f > 400 || (f > 0xfa && (pressed_ & (input::kCenter | input::kCenter << input::kPlayer2Shift)) != 0)) next_stage();
}

Texture Machine::tunnel_texture(const std::string& key) {
  // The Voodoo keeps textures in 16 bits: the driver turns those with alpha into ARGB4444
  // and the rest into RGB565 (each value cut to its top bits, then spread back to 8 bits).
  // Done once per texture; the tunnel's are kept while the machine is on.
  const auto cached = tunnel_textures_.find(key);
  if (cached != tunnel_textures_.end()) return cached->second;
  Texture texture;
  if (std::optional<Pixels> image = host_.pixels("png/" + key)) {
    const std::size_t step = static_cast<std::size_t>(image->channels);
    for (std::size_t i = 0; i + step <= image->data.size(); i += step) {
      std::uint8_t* p = &image->data[i];
      if (step == 4) {
        for (std::size_t c = 0; c < 4; ++c) p[c] = static_cast<std::uint8_t>((p[c] >> 4) * 17);
      } else if (step >= 3) {
        p[0] = static_cast<std::uint8_t>((p[0] & 0xf8) | p[0] >> 5);
        p[1] = static_cast<std::uint8_t>((p[1] & 0xfc) | p[1] >> 6);
        p[2] = static_cast<std::uint8_t>((p[2] & 0xf8) | p[2] >> 5);
      }
    }
    texture = host_.upload(0, *image);
  }
  tunnel_textures_.emplace(key, texture);
  return texture;
}

void Machine::draw_tunnel(Gl2D& gl) {
  // Each frame drawn moves a counter; the camera takes key counter / 2 (30 keys a second,
  // whatever the song), and the counter goes back to 0 past twice the 499 keys. Key 499,
  // one past the path, draws nothing (the game reads past its table there).
  if (!tunnel_ || tunnel_->camera.empty()) return;
  const int keys = static_cast<int>(tunnel_->camera.size());
  if (++tunnel_frame_ > keys * 2) tunnel_frame_ = 0;
  const int key = tunnel_frame_ / 2;
  if (key >= keys) return;
  gl.list().set_scene(tunnel_.get(), tunnel_matrix(tunnel_->camera[static_cast<std::size_t>(key)]), tunnel_base_model(key));
}

void Machine::game_quit() {
  // State 0, the CD stopped, the times cleared.
  state_ = kStateChoice;
  host_.stop_track();
  song_time_ = song_time_max_ = 0;
  game_begun_ = false;
  if ((players_ & 0x100000) != 0) players_ = 0;
}

void Machine::shuffle_rows(int base, int first, int count) {
  // In each row, the arrows still to step move to columns drawn at random.
  for (int row = first; row < first + count && row < kRows; ++row) {
    if (row < 0) continue;
    std::string& line = chart3_.cells[static_cast<std::size_t>(row)];
    int n = 0;
    for (int col = base; col < base + 5; ++col) {
      if (line[static_cast<std::size_t>(col)] == '9') {
        ++n;
        line[static_cast<std::size_t>(col)] = '0';
      }
    }
    for (int placed = 0; placed < n;) {
      const int col = random_.next() / 3 % 5 + base;
      if (line[static_cast<std::size_t>(col)] == '0') {
        line[static_cast<std::size_t>(col)] = '9';
        ++placed;
      }
    }
  }
}

void Machine::apply_modifiers() {
  // The song start, on the chart just loaded.
  auto& cells = chart3_.cells;
  const auto copy_p1 = [&]() {  // P2's columns are P1's.
    for (std::string& line : cells) {
      for (int c = 0; c < 5; ++c) line[static_cast<std::size_t>(c + 5)] = line[static_cast<std::size_t>(c)];
    }
  };
  const auto mirror_p1 = [&]() {  // P2's columns are P1's backwards.
    for (std::string& line : cells) {
      for (int c = 0; c < 5; ++c) line[static_cast<std::size_t>(9 - c)] = line[static_cast<std::size_t>(c)];
    }
  };
  const auto mirror = [&](int base) {  // 0 <-> 3, 1 <-> 4.
    for (std::string& line : cells) {
      const std::string old = line.substr(static_cast<std::size_t>(base), 5);
      line[static_cast<std::size_t>(base + 0)] = old[3];
      line[static_cast<std::size_t>(base + 1)] = old[4];
      line[static_cast<std::size_t>(base + 3)] = old[0];
      line[static_cast<std::size_t>(base + 4)] = old[1];
    }
  };
  if ((players_ & 0x20) == 0) {
    if ((players_ & 3) != 3) copy_p1();
    if ((players_ & 0x1000) != 0) copy_p1();
    if ((players_ & 0x2000) != 0) mirror_p1();
    if ((mods_[0] & 0x40) != 0) shuffle_rows(0, 0, kRows);
    if ((mods_[1] & 0x40) != 0) shuffle_rows(5, 0, kRows);
    if ((mods_[0] & 0x20) != 0) mirror(0);
    if ((mods_[1] & 0x20) != 0) mirror(5);
  } else {
    // DOUBLE: one set of modifiers, the one of the player who joined.
    if ((players_ & 1) != 0) mods_[1] = mods_[0];
    mods_[0] = mods_[1];
    if ((mods_[0] & 0x40) != 0) {
      shuffle_rows(0, 0, kRows);
      shuffle_rows(5, 0, kRows);
    }
    if ((mods_[0] & 0x20) != 0) {
      // The ten columns turned around.
      constexpr int kFrom[10] = {8, 9, 7, 5, 6, 3, 4, 2, 0, 1};
      for (std::string& line : cells) {
        const std::string old = line.substr(0, 10);
        for (int c = 0; c < 10; ++c) line[static_cast<std::size_t>(c)] = old[static_cast<std::size_t>(kFrom[c])];
      }
    }
    if ((players_ & 0x4000) != 0) {
      // Every arrow also on its mirror column.
      constexpr int kPair[10] = {8, 9, 7, 5, 6, 3, 4, 2, 0, 1};
      for (std::string& line : cells) {
        for (int c = 0; c < 10; ++c) {
          if (line[static_cast<std::size_t>(c)] == '9') line[static_cast<std::size_t>(kPair[c])] = '9';
        }
      }
    }
  }
}

void Machine::next_stage() {
  game_frame_ = 0;
  if (stage_ >= 0 && stage_ < 4) stage_ratio_[stage_] = p_[0].ratio < p_[1].ratio ? p_[1].ratio : p_[0].ratio;
  ++stage_;
  if (config_.game_mode == 0) {
    // SE, by mode: REMIX and REMIXDB two stages; DOUBLE three and a 4th with
    // ratios >= 1.0, 0.9, 0.9; BATTLE three; EASY, HARD and CRAZY three and a 4th with all
    // three >= 0.9 (the floats are compared as integers against 0x3f666665).
    bool more = false;
    const float* r = stage_ratio_;
    if ((players_ & 0xc00) != 0) {
      more = stage_ < 2;
    } else if ((players_ & 0x20) != 0) {
      more = stage_ < 3 || (stage_ == 3 && r[0] >= 1.0f && r[1] >= 0.9f && r[2] >= 0.9f);
    } else if ((players_ & 0x40) != 0) {
      more = stage_ < 3;
    } else if ((players_ & kModeCrazy) != 0 || (players_ & 0x300) != 0) {
      more = stage_ < 3 || (stage_ == 3 && r[0] >= 0.9f && r[1] >= 0.9f && r[2] >= 0.9f);
    }
    if (more) {
      state_ = kStateSelectEnter;
      return;
    }
  }
  game_phase_ = 3;
  state_ = 2;
}

}  // namespace piu
