// The Collection's selection: the mode, then the mode's list of jackets, two at a time.
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/machine.h"

namespace piu {
namespace {

constexpr int kStateSongLoad = 1;

constexpr int kSelectTrack = 2;  // The selection's music, AUDIO\002.AUD.

// Sound calls of the selection: effect 4 on channel 3.
constexpr int kSoundConfirm = 4, kChannelConfirm = 3;
constexpr int kSoundStart = 3, kChannelStart = 2;

// BGA frames of 99.dat, the mode screen (the same as the SE's).
constexpr int kModeButton = 480, kModeButtonUpRight = 600;
constexpr int kModeButtonDownRight = 720, kModeButtonCrazy = 1080;
constexpr int kModeButtonDownLeft1 = 840, kModeButtonDownLeft2 = 960;
// The players' state is one layer at a time and 30 frames each: layer and frame of
// 99.dat (mode screen) and of 099.dat (list). P1, then P2: in, in once a choice is
// marked, DOUBLE or REMIXDB (the other side), with credits, without.
struct PlayerLayer {
  int layer, t;
};
constexpr PlayerLayer kModePlayers[2][5] = {{{38, 2400}, {39, 2460}, {10, 2280}, {37, 2340}, {36, 2280}},
                                            {{42, 2400}, {43, 2460}, {11, 2280}, {41, 2340}, {40, 2280}}};
constexpr PlayerLayer kListPlayers[2][5] = {{{13, 360}, {14, 420}, {19, 510}, {12, 300}, {11, 240}},
                                            {{17, 360}, {18, 420}, {20, 510}, {16, 300}, {15, 240}}};
// Port: the loading of phase 8 is instant here, so the picture is held instead. The mode's
// picture as long as the SE's port (measured on a cabinet); LOAD1-4 from the 2nd stage on
// 4 s, the author's choice: the original shows them while it reads 099.DAT and 90.DAT
// (3.5 MB) from the CD and decodes them, estimated at 3 to 4 s.
constexpr int kHoldModeLogo = 90;
constexpr int kHoldStagePicture = 240;

// Pieces of arrow541.sp2.
constexpr int kPieceMirror = 0x18, kPieceRandom = 0x1e;

// The panels of the selection, in order: up-left, up-right, down-left, down-right.
constexpr std::uint32_t kChoicePanels[4] = {input::kUpLeft, input::kUpRight, input::kDownLeft, input::kDownRight};

// The flags of each mode, in the engine's bits (see kModeCrazy). Mode 1 EASY, 2 HARD,
// 3 REMIX, 4 DOUBLE, 5 BATTLE, 6 CRAZY; REMIXDB is 0x820 and REMIXCZ 0x410 | kModeCrazy.
constexpr std::uint32_t kModeBits[7] = {0, 0x110, 0x210, 0x410, 0x20, 0x40, kModeCrazy | 0x10};
// TITLE pictures of each mode: dummy, EZ, HD, NR, DB, BT, CZ.
constexpr const char* kModeTitle[7] = {"", "mez", "mhd", "mnr", "mdb", "mbt", "mcz"};
// 099.dat: the layer that turns behind the list, by list (EASY, HARD, DOUBLE, REMIX,
// REMIXDB, CRAZY, REMIXCZ); BATTLE has its own (6).
constexpr int kListTurningLayer[kLists] = {3, 1, 4, 2, 2, 5, 2};
// 099.dat: the star of the levels by mode (dummy, EZ, HD, NR, DB, BT, CZ), at frame 180.
constexpr int kStarLayer[7] = {40, 37, 36, 38, 39, 35, 34};

// The jackets: 90.dat's CD01 to CD21, four songs each, two by two in the texture.
constexpr int kJacketSheets = 21;
constexpr int kJacketSongs[kJacketSheets][4] = {
    {101, 102, 103, 104}, {105, 106, 107, 108}, {109, 110, 111, 112}, {113, 114, 115, 116}, {117, 118, 119, 201},
    {202, 203, 204, 205}, {206, 207, 208, 210}, {211, 212, 213, 214}, {215, 216, 217, 218}, {219, 220, 221, 223},
    {224, 225, 301, 302}, {303, 304, 305, 306}, {307, 308, 309, 310}, {311, 312, 313, 314}, {315, 316, 317, 318},
    {319, 320, 321, 322}, {323, 324, 325, 326}, {327, 401, 402, 403}, {404, 405, 406, 407}, {408, 409, 410, 411},
    {412, 413, 414, 415}};

std::string three_digits(int n) {
  char text[16];
  std::snprintf(text, sizeof text, "%03d", n);
  return text;
}

}  // namespace

StageCfg parse_stage_cfg(const std::string& text) {
  // strtok on " \n\r\t" for the first word of each line; a T line goes on with ":\n\r",
  // an S line with " \n\r\t". MODE keeps where each list starts (up to nine) and END closes them.
  StageCfg cfg;
  int modes = 0;
  int first[9] = {};
  std::size_t at = 0;
  const auto token = [](const std::string& line, std::size_t& i, const char* separators) {
    while (i < line.size() && std::strchr(separators, line[i]) != nullptr) ++i;
    std::size_t j = i;
    while (j < line.size() && std::strchr(separators, line[j]) == nullptr) ++j;
    std::string word = line.substr(i, j - i);
    i = j < line.size() ? j + 1 : j;
    return word;
  };
  while (at < text.size()) {
    std::size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    const std::string line = text.substr(at, end - at);
    at = end + 1;
    std::size_t i = 0;
    const std::string head = token(line, i, " \n\r\t");
    if (head == "S") {
      StageSong song;
      song.level = std::atoi(token(line, i, " \n\r\t").c_str()) & 0xff;
      if (song.level != 0) {
        if (song.level > 11) {
          song.flag = 1;
          song.level -= 10;
        }
        song.id = std::atoi(token(line, i, " \n\r\t").c_str()) & 0xffff;
      }
      cfg.songs.push_back(song);
    } else if (head == "T") {
      StageTitle title;
      title.id = std::atoi(token(line, i, ":\n\r").c_str());
      title.bpm = static_cast<float>(std::atof(token(line, i, ":\n\r").c_str()));
      title.name = token(line, i, ":\n\r");
      cfg.titles.push_back(title);
    } else if (head == "MODE") {
      if (modes <= 8) first[modes++] = static_cast<int>(cfg.songs.size());
    }
  }
  for (int k = 0; k < kLists; ++k) {
    if (k + 1 < modes) {
      cfg.first[k] = first[k];
      cfg.count[k] = first[k + 1] - first[k];
    }
  }
  return cfg;
}

int Machine::countdown() const { return 0x1e - static_cast<int>(since_reset_ / 0xf0); }

void Machine::select_play(Gl2D& gl) {
  if ((pressed_ & input::kTest) != 0) {
    state_ = 0x1c;
    return;
  }
  switch (select_phase_) {
    case 0: select_load(); break;
    case 1: select_mode_in(gl); break;
    case 2: select_mode(gl); break;
    case 3: select_mode_out(gl); break;
    case 7:
    case 11: select_list_start(); break;
    case 8: select_list_load(gl); break;
    case 9:
      select_frame_ = 0;
      since_reset_ = 0;
      select_phase_ = 10;
      break;
    case 10: select_list(gl); break;
    default: break;  // 4 to 6: the SE's BATTLE cards, never reached.
  }
  // In the phases 2, 6 and 10 a player can still join, and the pads type codes.
  if (select_phase_ == 2 || select_phase_ == 6 || select_phase_ == 10) {
    select_join();
    select_codes();
  }
  ++select_frame_;
  select_background_ += 2;
}

void Machine::select_load() {
  host_.stop_track();
  // Always 99.dat: the program asks for the language and does nothing with it.
  load_bga(screen_, "99");
  digits_ = host_.texture("png/99/02");
  bga_color(1, 1);
  select_frame_ = 0;
  select_mode_ = 0;
  select_phase_ = 1;
  select_choice_ = -1;
  select_last_ = -1;
  host_.play_track(kSelectTrack);
}

void Machine::draw_mode_buttons(Gl2D& gl, bool animate) {
  for (int i = 0; i < 4; ++i) {
    int base = kModeButton;
    if (i == 1) base = kModeButtonUpRight;
    if (i == 2) base = (players_ & 3) == 3 ? kModeButtonDownLeft2 : kModeButtonDownLeft1;
    if (i == 3) base = (players_ & kModeCrazy) != 0 ? kModeButtonCrazy : kModeButtonDownRight;
    const int t = animate && i == select_choice_ ? select_frame_ % 0x4b : 0;
    draw_bga(gl, screen_, base + t);
  }
}

void Machine::draw_players(Gl2D& gl, bool list) {
  // One layer per player, at its frame + frame % 30.
  const int k = select_frame_ % 0x1e;
  const bool chosen = select_choice_ != -1;
  for (int p = 0; p < 2; ++p) {
    const PlayerLayer* table = list ? kListPlayers[p] : kModePlayers[p];
    int row = 4;
    if ((players_ & (1u << p)) != 0) {
      row = chosen ? 1 : 0;
    } else if ((players_ & 0x20) != 0) {
      row = 2;
    } else if (credits() != 0) {
      row = 3;
    }
    draw_layer(gl, screen_, table[row].layer, table[row].t + k);
  }
}

void Machine::draw_modifiers(Gl2D& gl) {
  // The icons of the codes, the stage and the DEMO mark.
  gl.color(1, 1, 1, 1);
  if ((players_ & 0x40) == 0) {
    if ((players_ & 0x1000) != 0) ui_.piece(gl, 4, 0x118, kPieceMirror);
    if ((players_ & 0x2000) != 0) ui_.piece(gl, 4, 0x118, kPieceRandom);
  }
  // Each player's modifiers down his side (P1 x 4, P2 x 600); DOUBLE shows them once.
  for (int k = 0; k < 2; ++k) {
    if ((players_ & 0x20) != 0 && (players_ & (k == 0 ? 2u : 1u)) != 0) continue;
    const std::uint32_t m = mods_[k];
    const int x = k == 0 ? 4 : 600;
    if ((m & 0x0e) != 0) ui_.piece(gl, x, 0xf0, 0x1b);   // speed
    if ((m & 0x200) != 0) ui_.piece(gl, x, 0xf0, 0x32);  // random speed
    if ((m & 0x10) != 0) ui_.piece(gl, x, 200, 0x1a);    // VANISH
    if ((m & 0x100) != 0) ui_.piece(gl, x, 200, 0x23);   // APPEAR
    if ((m & 0x20) != 0) ui_.piece(gl, x, 0xa0, 0x19);   // MIRROR
    if ((m & 0x40) != 0) ui_.piece(gl, x, 0x78, 0x20);   // RANDOM
    if ((m & 0x80) != 0) ui_.piece(gl, x, 0x50, 0x1f);   // no arrows
  }
  if (state_ != 2 || game_phase_ != 0) return;
  // The stage, at (279, 440): 0x2c 1st, 0x2d 2nd, 0x2e the last (always in EVENT, and the
  // 2nd of REMIX), 0x2f the 4th.
  int piece = -1;
  switch (stage_) {
    case 0: piece = config_.game_mode == 1 ? 0x2e : 0x2c; break;
    case 1: piece = (players_ & 0xc00) != 0 ? 0x2e : 0x2d; break;
    case 2: piece = 0x2e; break;
    case 3: piece = 0x2f; break;
    default: break;
  }
  if (piece >= 0) ui_.piece(gl, 0x117, 0x1b8, piece);
  if ((players_ & 0x100000) != 0) {
    // DEMO, blinking, at (120, 20) and (520, 20): piece 38 of arrow542.
    if (steady_hud_) {
      // Anti screen burn: blends like the two frames together (0.5 * yellow + 0.5 * half black).
      gl.color(0.6667f, 0.6667f, 0.1333f, 0.75f);
    } else if (game_frame_ % 2 != 0) {
      gl.color(1, 1, 0.2f, 1);
    } else {
      gl.color(0, 0, 0, 0.5f);
    }
    gl.push();
    gl.translate(120, 20);
    if (38 < static_cast<int>(ui_.arrow542.pieces.size())) draw_piece(gl, ui_.arrow542.pieces[38]);
    gl.translate(400, 0);
    if (38 < static_cast<int>(ui_.arrow542.pieces.size())) draw_piece(gl, ui_.arrow542.pieces[38]);
    gl.pop();
  }
}

void Machine::draw_countdown(Gl2D& gl, int seconds) {
  // The Collection: in yellow, two cells of 48x40 of the screen's 02.tga (five a row from
  // v = 0.6328), the units at (584, 429) and the tens 40 px to their left.
  if (!digits_.valid()) return;
  gl.color(1, 1, 0, 1);
  int value = seconds;
  int x = 0x248;
  for (int i = 0; i < 2; ++i) {
    const int d = value % 10;
    const float u0 = static_cast<float>(d % 5) * 0.1875f;
    const float v0 = static_cast<float>(d / 5) * 0.15625f + 0.6328125f;
    const float u1 = u0 + 0.1875f, v1 = v0 + 0.15625f;
    const auto fx = static_cast<float>(x);
    gl.tile(digits_.id, digits_.width, digits_.height, {fx, 0x1ad + 40, u0, v0}, {fx, 0x1ad, u0, v1}, {fx + 48, 0x1ad, u1, v1},
            {fx + 48, 0x1ad + 40, u1, v0});
    value /= 10;
    x -= 0x28;
  }
}

void Machine::select_mode_in(Gl2D& gl) {
  // The Collection: 99.dat at min(k, 30), the wave, then the buttons fading in from
  // k = 10; the mode screen after k = 25 (k = frame / 2). No players yet.
  const int k = select_frame_ / 2;
  draw_bga(gl, screen_, k < 0x1e ? k : 0x1e);
  draw_wave(gl);
  bga_color(1, static_cast<float>(k - 10) * 0.1f);
  draw_mode_buttons(gl, false);
  bga_color(1, 1);
  if (k >= 0x19) {
    select_frame_ = 0;
    since_reset_ = 0;
    select_phase_ = 2;
  }
}

void Machine::select_mode(Gl2D& gl) {
  const int seconds = countdown();
  draw_bga(gl, screen_, 0x1e);
  draw_countdown(gl, seconds);
  draw_wave(gl);
  draw_mode_buttons(gl, true);
  draw_players(gl, false);
  draw_modifiers(gl);
  draw_hud(gl);
  if (select_frame_ > 3) {
    for (int player = 0; player < 2; ++player) {
      if ((players_ & (1u << player)) == 0) continue;
      for (int i = 0; i < 4; ++i) {
        // In EVENT with both players in, down-left (BATTLE) does nothing.
        if (i == 2 && (players_ & 3) == 3 && config_.game_mode == 1) continue;
        if ((pressed_ & kChoicePanels[i] << (player * input::kPlayer2Shift)) != 0) {
          select_last_ = select_choice_;
          select_choice_ = i;
        }
      }
    }
  }
  if (select_choice_ != -1) {
    switch (select_choice_) {
      case 0: select_mode_ = 1; break;
      case 1: select_mode_ = 2; break;
      case 2: select_mode_ = (players_ & 3) == 3 ? 5 : 4; break;
      case 3: select_mode_ = (players_ & kModeCrazy) != 0 ? 6 : 3; break;
      default: select_mode_ = 0; break;
    }
  }
  if ((select_choice_ == select_last_ && select_last_ != -1) || seconds < 1) {
    if (select_choice_ == -1) select_mode_ = 1, select_choice_ = 0;
    // The CRAZY code only stays with the CRAZY button.
    players_ = (players_ & ~kModeCrazy) | kModeBits[select_mode_];
    select_phase_ = 3;
    select_frame_ = 0;
    host_.play_sound(kSoundConfirm, kChannelConfirm, false);
  }
}

void Machine::select_mode_out(Gl2D& gl) {
  // One layer of 99.dat per button (UL 0x19, UR 0x15, DL 0xd or 9 with two players, DR
  // 0x11 or 5 with CRAZY): the chosen one at t = frame + 2100, the others fading out
  // (alpha (20 - frame) x 0.05) at t = frame + 2040. The Collection fades the background
  // and the wave too: alpha (40 - frame) x 0.025.
  bga_color(1, static_cast<float>(0x28 - select_frame_) * 0.025f);
  draw_bga(gl, screen_, select_background_ % 0x3b + 0x78);
  draw_wave(gl);
  constexpr int kLayer[4] = {0x19, 0x15, 0xd, 0x11};
  for (int i = 0; i < 4; ++i) {
    int layer = kLayer[i];
    if (i == 2 && (players_ & 3) == 3) layer = 9;
    if (i == 3 && (players_ & kModeCrazy) != 0) layer = 5;
    if (i == select_choice_) {
      bga_color(1, 1);
      draw_layer(gl, screen_, layer, select_frame_ + 0x834);
    } else {
      const float alpha = static_cast<float>(0x14 - select_frame_) * 0.05f;
      bga_color(1, alpha > 0.0f ? alpha : 0.0f);
      draw_layer(gl, screen_, layer, select_frame_ + 0x7f8);
    }
  }
  // 0x3c frames, then every mode goes to its list (phase 8); BATTLE marks 0x1000 first.
  if (select_frame_ < 0x3c) return;
  host_.stop_track();
  if ((players_ & 0x40) != 0) players_ = (players_ & ~0x3000u) | 0x1000u;
  select_phase_ = 8;
}

void Machine::draw_layer(Gl2D& gl, const LoadedBga& bga, int layer, int t) {
  if (!bga.player) return;
  bga.player->draw_layer(gl.list(), layer, static_cast<float>(t < 0 ? 0 : t), bga_brightness_, 0.0f, 0.0f, bga_alpha_,
                         list_matrix(gl));
}

int Machine::list_index(int i) const {
  // The original wraps once each way, so an offset left from a longer list can read past
  // the end: the buffer keeps what the longer list wrote there.
  if (i < 0) i += list_count_;
  if (i >= list_count_) i -= list_count_;
  return i >= 0 && i < static_cast<int>(sizeof(list_songs_) / sizeof(list_songs_[0])) ? list_songs_[i].id : 0;
}

const StageSong& Machine::list_song(int i) const {
  static const StageSong kNone{};
  if (i < 0) i += list_count_;
  if (i >= list_count_) i -= list_count_;
  return i >= 0 && i < static_cast<int>(sizeof(list_songs_) / sizeof(list_songs_[0])) ? list_songs_[i] : kNone;
}

void Machine::build_list() {
  // The songs of the list that this credit has not played yet, in stage.cfg's order.
  const int first = stage_cfg_.first[list_ % kLists], count = stage_cfg_.count[list_ % kLists];
  int n = 0;
  for (int i = 0; i < count; ++i) {
    const auto k = static_cast<std::size_t>(first + i);
    if (k >= stage_cfg_.songs.size() || available_[k] == 0) continue;
    if (n < static_cast<int>(sizeof(list_songs_) / sizeof(list_songs_[0]))) list_songs_[n] = stage_cfg_.songs[k];
    ++n;
  }
  list_count_ = n;
}

void Machine::select_list_load(Gl2D& gl) {
  // The mode's picture (first stage) or LOAD%d while 099.dat and the jackets load:
  // LOAD1 the Family Festival of 27 December 2000, LOAD2 the soundtrack, LOAD3 before the
  // bonus stage. From the 28th of December 2000 on, LOAD4 (The Collection) takes LOAD1's place.
  if (load_hold_ < 0) {
    host_.stop_track();
    load_hold_ = stage_ == 0 ? kHoldModeLogo : kHoldStagePicture;
    std::string picture;
    if (stage_ == 0) {
      picture = kModeTitle[select_mode_ % 7];
      // A new credit: every song can be played again.
      available_.assign(stage_cfg_.songs.size(), 1);
    } else if (stage_ == 1 && machine_date() > 20001227) {
      picture = "load4";
    } else {
      picture = "load" + std::to_string(stage_);
    }
    show_picture(picture);
  }
  if (load_hold_ > 0) {
    --load_hold_;
    if (title_ready_) {
      const Color keep = gl.color();
      gl.color(1, 1, 1, 1);
      gl.quad(title_texture_.id, {0, 480, 0, 0}, {640, 480, 1, 0}, {640, 0, 1, 1}, {0, 0, 0, 1});
      gl.color(keep);
    }
    return;
  }
  load_hold_ = -1;
  load_bga(screen_, "099");
  digits_ = host_.texture("png/099/02");
  for (int i = 0; i < kJacketSheets; ++i) {
    char name[24];
    std::snprintf(name, sizeof name, "png/90/cd%02d", i + 1);
    jackets_[i] = host_.texture(name);
  }
  bga_color(1, 1);
  since_reset_ = 0;
  select_frame_ = 0;
  select_choice_ = -1;
  select_last_ = -1;
  list_offset_ = 0;
  select_phase_ = 9;
  // The list: EASY, HARD, DOUBLE, REMIX, REMIXDB, REMIXCZ, CRAZY; BATTLE plays EASY's,
  // HARD's and REMIX's, one a stage.
  if ((players_ & 0x40) != 0) {
    list_ = stage_ == 0 ? kListEasy : stage_ == 1 ? kListHard : stage_ == 2 ? kListRemix : kListEasy;
  } else if ((players_ & 0x800) != 0) {
    list_ = kListRemixDb;
  } else if ((players_ & 0x20) != 0) {
    list_ = kListDouble;
  } else if ((players_ & 0x400) != 0) {
    list_ = (players_ & kModeCrazy) != 0 ? kListRemixCz : kListRemix;
  } else if ((players_ & kModeCrazy) != 0) {
    list_ = kListCrazy;
  } else if ((players_ & 0x200) != 0) {
    list_ = kListHard;
  } else {
    list_ = kListEasy;
  }
  build_list();
}

void Machine::draw_jacket(Gl2D& gl, int song, float x, float y, float scale) {
  // 200x142 around (x, y), from the sheet that holds the song: its quarter (two by two,
  // 128x96 each of the 256x256 texture).
  for (int s = 0; s < kJacketSheets; ++s) {
    for (int k = 0; k < 4; ++k) {
      if (kJacketSongs[s][k] != song) continue;
      if (!jackets_[s].valid()) return;
      const float u0 = static_cast<float>(k % 2) * 0.5f, u1 = u0 + 0.5f;
      const float v0 = static_cast<float>(k / 2) * 0.375f, v1 = v0 + 0.375f;
      const float w = 100.0f * scale, h = 71.0f * scale;
      gl.tile(jackets_[s].id, jackets_[s].width, jackets_[s].height, {x - w, y - h, u0, v1}, {x + w, y - h, u1, v1}, {x + w, y + h, u1, v0},
              {x - w, y + h, u0, v0});
      return;
    }
  }
  // Songs 1 and 2 would draw 90.dat's MV_LEFT / MV_RIGHT ("next music"); no list has them.
}

void Machine::draw_jackets(Gl2D& gl, float dx) {
  // White; four jackets from (153, 333) every 335 px to the right, two more to the left.
  gl.color(1, 1, 1, 1);
  for (int i = -2; i < 4; ++i) {
    draw_jacket(gl, list_index(list_offset_ + i), 153.0f + 335.0f * static_cast<float>(i) + dx, 333.0f, 1.0f);
  }
}

void Machine::draw_jacket_glow(Gl2D& gl, int choice, int frame) {
  // The marked jacket again, three times bigger and fading: f = frame / 2 % 50, scale
  // 1 + f/150 with alpha 1 - f/30; while f < 40, 1 + f/100 and 1 - f/20; while f < 20,
  // 1 + f/50 and 1 - f/10.
  const int f = frame / 2 % 0x32;
  const float x = choice == 0 ? 153.0f : 488.0f;
  const int song = list_index(list_offset_ + choice);
  const float ff = static_cast<float>(f);
  struct Echo {
    int below;
    float grow, fade;
  };
  constexpr Echo kEchoes[3] = {{60, 0.00666667f, 0.0333333f}, {40, 0.01f, 0.05f}, {20, 0.02f, 0.1f}};
  for (const Echo& e : kEchoes) {
    if (f >= e.below) continue;
    gl.color(1, 1, 1, 1.0f - ff * e.fade);
    draw_jacket(gl, song, x, 333.0f, 1.0f + ff * e.grow);
  }
}

void Machine::draw_list_stars(Gl2D& gl) {
  // The level of the two jackets shown: a star (a layer of 099.dat by mode, at
  // t = 180 + counter % 20) every 16 px, centred on y = -140, at x 272 and 355.
  if (!screen_.player) return;
  const int layer = kStarLayer[select_mode_ % 7];
  const int t = 0xb4 + select_background_ % 0x14;
  for (int s = 0; s < 2; ++s) {
    const int level = list_song(list_offset_ + s).level;
    const float x = s == 0 ? 272.0f : 355.0f;
    for (int i = 0; i < level; ++i) {
      const int y = 0x8c - 8 * (level - 1) + 16 * i;
      screen_.player->draw_layer(gl.list(), layer, static_cast<float>(t), bga_brightness_, x,
                                 static_cast<float>(y), bga_alpha_);
    }
  }
}

void Machine::select_list(Gl2D& gl) {
  // The Collection's list: the mode's layer of 099.dat turning behind (0.03 degrees per
  // counter step), 099.dat at 0, the arrows down-left (layers 0x1b, 0x1c) and down-right
  // (0x1e, 0x1f), the jackets, 30 seconds.
  const int seconds = countdown();
  gl.push();
  gl.translate(320, 240);
  gl.rotate(static_cast<float>(select_background_) * 0.03f);
  gl.translate(-320, -240);
  const int turning = (players_ & 0x40) != 0 ? 6 : kListTurningLayer[list_ % kLists];
  draw_layer(gl, screen_, turning, select_background_ % 0x5a + 0x258);
  gl.pop();
  draw_bga(gl, screen_, 0);
  for (int i = 2; i < 4; ++i) {
    const int t = (i == select_choice_ && select_frame_ < 0x5a ? select_frame_ : 0) + 0x5a;
    draw_layer(gl, screen_, i == 2 ? 0x1b : 0x1e, t);
    draw_layer(gl, screen_, i == 2 ? 0x1c : 0x1f, t);
  }
  // Moving the list slides the row in from the side, 20 px a frame for 32 frames.
  float dx = 0;
  if (select_choice_ == 2 && select_frame_ < 0x20) dx = static_cast<float>(select_frame_ * 20 - 0x280);
  if (select_choice_ == 3 && select_frame_ < 0x20) dx = static_cast<float>(0x280 - select_frame_ * 20);
  draw_jackets(gl, dx);
  if (select_choice_ == 0 || select_choice_ == 1) draw_jacket_glow(gl, select_choice_, select_frame_);
  if (dx == 0) {
    gl.color(1, 1, 1, 1);
    draw_list_stars(gl);
  }
  draw_countdown(gl, seconds);
  draw_players(gl, true);
  draw_modifiers(gl);
  draw_hud(gl);
  if (select_frame_ > 3) {
    for (int player = 0; player < 2; ++player) {
      if ((players_ & (1u << player)) == 0) continue;
      for (int i = 0; i < 4; ++i) {
        if ((pressed_ & kChoicePanels[i] << (player * input::kPlayer2Shift)) != 0) {
          select_frame_ = 0;
          select_last_ = select_choice_;
          select_choice_ = i;
        }
      }
      // Held arrows move the list again every 13 frames, with effect 0x10.
      if (select_frame_ > 0xc) {
        const std::uint32_t held = held_ >> (player * input::kPlayer2Shift);
        if ((select_choice_ == 2 && (held & input::kDownLeft) != 0) || (select_choice_ == 3 && (held & input::kDownRight) != 0)) {
          select_frame_ = 0;
          host_.play_sound(0x10, 4, false);
        }
      }
    }
  }
  if (select_frame_ == 0) {
    host_.stop_track();
    if (select_choice_ == 2) {
      list_offset_ -= 2;
      if (list_offset_ < 0) list_offset_ = list_count_ - 2;
    } else if (select_choice_ == 3) {
      list_offset_ += 2;
      if (list_offset_ >= list_count_) list_offset_ = 0;
    }
  } else if (select_choice_ != select_last_ && select_frame_ == 0x1e && (select_choice_ == 0 || select_choice_ == 1)) {
    // The preview: AUDIO\D<song>.AUD.
    host_.stop_track();
    host_.play_preview(list_index(list_offset_ + select_choice_));
  }
  if ((select_last_ == select_choice_ && select_last_ != -1 && select_choice_ < 2) || seconds < 1) {
    if (select_choice_ < 0 || select_choice_ > 1) select_choice_ = 0;
    song_choice_ = select_choice_;
    since_reset_ = 0;
    select_phase_ = 11;
    select_frame_ = 0;
    host_.play_sound(kSoundConfirm, kChannelConfirm, false);
  }
}

void Machine::select_list_start() {
  // The chart: BATTLE plays E1 on its first stage and H1 on the others; DOUBLE and
  // REMIXDB "_DB" (P2's modifiers go to P1 when P2 is in); the rest chart 1 alone (or with
  // a code of P2's steps) and 2 for two players: E for EASY, H for HARD and REMIX,
  // H3 and H4 for CRAZY and REMIXCZ. The song leaves this credit's list. Then T<song>.PNZ
  // and "run <chart> -S|-D <song>".
  host_.stop_track();
  const int song = list_index(list_offset_ + (song_choice_ & 1));
  std::string chart;
  if ((players_ & 0x40) != 0) {
    chart = stage_ >= 1 && stage_ <= 2 ? "_h1" : "_e1";
    chart_flag_ = "-S";
  } else if ((players_ & 0x20) != 0) {
    if ((players_ & 2) != 0) mods_[0] = mods_[1];
    chart = "_db";
    chart_flag_ = "-D";
  } else {
    const bool crazy = (players_ & kModeCrazy) != 0;
    const bool hard = (players_ & 0x600) != 0;  // HARD or REMIX.
    const bool second = (players_ & 3) == 3 && (players_ & 0x3000) == 0;
    if (crazy) {
      chart = second ? "_h4" : "_h3";
    } else if (hard) {
      chart = second ? "_h2" : "_h1";
    } else {
      chart = second ? "_e2" : "_e1";
    }
    chart_flag_ = "-S";
  }
  chart_ = three_digits(song) + chart;
  song_id_ = song;
  // The song leaves the list this credit plays (the same song stays in the other lists).
  const int first = stage_cfg_.first[list_ % kLists], count = stage_cfg_.count[list_ % kLists];
  for (int i = 0; i < count; ++i) {
    const auto k = static_cast<std::size_t>(first + i);
    if (k < stage_cfg_.songs.size() && stage_cfg_.songs[k].id == song) available_[k] = 0;
  }
  show_picture("t" + three_digits(song));
  state_ = kStateSongLoad;
}

void Machine::demo_start(int turn) {
  // One of EASY's songs in its order, "run <song>_e2.stf -demo <song>".
  const int count = stage_cfg_.count[kListEasy];
  const int index = count > 0 ? stage_cfg_.first[kListEasy] + turn % count : -1;
  const int song = index >= 0 && index < static_cast<int>(stage_cfg_.songs.size()) ? stage_cfg_.songs[static_cast<std::size_t>(index)].id : 0;
  chart_ = three_digits(song) + "_e2";
  chart_flag_ = "-demo";
  song_id_ = song;
  players_ = 0x100013;
  title_ready_ = false;
  stage_ = 0;
  if (!game_start()) {
    players_ = 0;
    state_ = 0;
  }
}

void Machine::show_picture(const std::string& name) {
  // SE: TITLE\<name>.PNZ, a 640x480 PNG, written straight to the Voodoo's frame buffer
  // in RGB565, so the low bits of each color are lost.
  title_ready_ = false;
  const std::optional<Pixels> image = host_.pixels("png/title/" + name);
  if (!image || image->channels < 3 || image->width < 640 || image->height < 480) return;
  Pixels screen{640, 480, 3, std::vector<std::uint8_t>(640 * 480 * 3, 0)};
  for (int y = 0; y < 480; ++y) {
    for (int x = 0; x < 640; ++x) {
      const std::uint8_t* in = &image->data[(static_cast<std::size_t>(y) * static_cast<std::size_t>(image->width) + static_cast<std::size_t>(x)) *
                                            static_cast<std::size_t>(image->channels)];
      std::uint8_t* out = &screen.data[(static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3];
      out[0] = static_cast<std::uint8_t>(in[0] & 0xf8);
      out[1] = static_cast<std::uint8_t>(in[1] & 0xfc);
      out[2] = static_cast<std::uint8_t>(in[2] & 0xf8);
    }
  }
  title_texture_ = host_.upload(title_texture_.id, screen);
  title_ready_ = true;
}

void Machine::select_join() {
  // Start of a player who has not joined, while there are credits and the mode is
  // not DOUBLE for one.
  if (credits() == 0 || select_mode_ == 4 || (players_ & 0x20) != 0) return;
  for (int k = 0; k < 2; ++k) {
    if ((players_ & (1u << k)) == 0 && (pressed_ & input::kCenter << (k * input::kPlayer2Shift)) != 0) {
      host_.play_sound(kSoundStart, kChannelStart, false);
      spend_credit();
      players_ |= 1u << k;
      if (config_.game_mode == 1) players_ |= 0x1000;
    }
  }
}

void Machine::select_codes() {
  // SE: each player's last 8 panels (1 DL, 2 DR, 4 C, 8 UL, 0x10 UR),
  // not in BATTLE. The 3rd's codes of both pads are gone.
  constexpr std::uint8_t kPanels[5] = {1, 2, 4, 8, 0x10};
  const bool couple = (players_ & 0x40) != 0;
  for (int k = 0; k < 2; ++k) {
    if ((players_ & (1u << k)) == 0 || couple) continue;
    for (int i = 0; i < 5; ++i) {
      if ((pressed_ & static_cast<std::uint32_t>(kPanels[i]) << (k * input::kPlayer2Shift)) == 0) continue;
      std::memmove(code_pad_[k], code_pad_[k] + 1, 7);
      code_pad_[k][7] = kPanels[i];
    }
  }
  for (int k = 0; k < 2; ++k) {
    if (((pressed_ >> (k * input::kPlayer2Shift)) & 0x1f) != 0) {
      check_codes(k);
      host_.play_sound(kSoundStart, kChannelStart, false);
    }
  }
}

void Machine::check_codes(int player) {
  // The SE's 15 codes (the 3rd's 13, then REMIXDB and CRAZY), and a 16th that matches
  // and does nothing: UR C DL UR UL C DR UL.
  static constexpr std::uint8_t kPadCodes[16][8] = {
      {4, 4, 4, 4, 4, 4, 4, 4},      {4, 4, 16, 8, 4, 2, 1, 4},   {4, 4, 1, 4, 16, 2, 4, 8},
      {4, 4, 1, 4, 2, 4, 4, 4},      {4, 4, 2, 4, 4, 8, 4, 4},    {4, 4, 8, 4, 4, 4, 16, 4},
      {4, 1, 4, 2, 4, 16, 4, 8},     {8, 16, 4, 8, 16, 4, 8, 16}, {4, 4, 8, 16, 8, 16, 4, 4},
      {4, 4, 16, 8, 16, 8, 4, 4},    {1, 2, 4, 8, 2, 1, 4, 16},   {8, 16, 4, 1, 2, 4, 8, 16},
      {8, 16, 2, 4, 1, 4, 2, 1},     {1, 8, 1, 4, 16, 2, 16, 4},  {4, 1, 4, 2, 4, 1, 4, 2},
      {16, 4, 1, 16, 8, 4, 2, 8}};
  if ((players_ & 0x40) != 0) return;
  const std::uint32_t before_players = players_;
  std::uint32_t& mods = mods_[player];
  const std::uint32_t before_mods = mods;
  for (int code = 0; code < 16; ++code) {
    if (std::memcmp(code_pad_[player], kPadCodes[code], 8) != 0) continue;
    switch (code) {
      case 0: players_ &= 0xfff, mods = 0; break;                    // all off
      case 1: mods = (mods ^ 0x10) & ~0x100u; break;                // vanish
      case 2: mods ^= 0x20; break;                                  // mirror
      case 3: mods = (mods & ~0x206u) ^ 8; break;                   // speed 8
      case 4: mods = (mods & ~0x20au) ^ 4; break;                   // speed 4
      case 5: mods = (mods & ~0x20cu) ^ 2; break;                   // speed 2
      case 6: mods = (mods ^ 0x40) & ~0x100u; break;                // random
      case 7: mods ^= 0x80; break;                                  // no arrows
      case 8: players_ = (players_ & ~0x2000u) ^ 0x1000; break;     // P2 the same steps
      case 9: players_ = (players_ & ~0x1000u) ^ 0x2000; break;     // P2 the mirrored steps
      case 10: players_ ^= 0x4000; break;                           // DOUBLE: both halves
      case 11: mods = (mods & ~0x50u) ^ 0x100; break;               // appear
      case 12: mods = (mods & ~0x0eu) ^ 0x200; break;               // random speed
      case 13:
        // REMIX of one player: the list of REMIXDB. The offset in the list stays.
        if ((players_ & 0x400) != 0 && (players_ & kModeCrazy) == 0 && (players_ & 3) != 3) {
          players_ = (players_ & ~0xff0u) | 0x820u;
          list_ = kListRemixDb;
          build_list();
        }
        break;
      case 14:
        // On the mode screen, CRAZY (the button). In REMIX's list, the list of REMIXCZ
        // (The Collection; the SE gave REMIX CRAZY's charts). The offset in the list stays.
        if (select_phase_ == 2) {
          players_ |= kModeCrazy;
        } else if (select_phase_ == 10 && (players_ & 0x400) != 0 && (players_ & (kModeCrazy | 0x800)) == 0) {
          players_ = (players_ & ~0xff0u) | 0x410u | kModeCrazy;
          list_ = kListRemixCz;
          build_list();
        }
        break;
      default: break;
    }
    std::memset(code_pad_[player], 0, 8);
    break;
  }
  if (before_players != players_ || before_mods != mods) host_.play_sound(2, 1, false);
}

void Machine::song_load_play(Gl2D& gl) {
  // Loads the chart and the BGA (or the tunnel), then waits for 1,200 ticks since the
  // choice (5 s); the screen keeps the title.
  if (title_ready_) {
    const Color keep = gl.color();
    gl.color(1, 1, 1, 1);
    gl.quad(title_texture_.id, {0, 480, 0, 0}, {640, 480, 1, 0}, {640, 0, 1, 1}, {0, 0, 0, 1});
    gl.color(keep);
  }
  if (since_reset_ < 0x4b0) return;
  if (!game_start()) {
    // "%-12s - file not found": state 0.
    players_ = 0;
    stage_ = 0;
    state_ = 0;
  }
}

}  // namespace piu
