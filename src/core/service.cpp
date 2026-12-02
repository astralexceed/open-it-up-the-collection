// The Collection's service menu (states 0x1c and 0x1d) and its EEPROM.
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

#include "core/machine.h"

namespace piu {
namespace {

constexpr int kStateChoice = 0;
constexpr int kStateService = 0x1d;

constexpr std::uint32_t kSignature = 0x35554950;  // "PIU5" (the SE: "PIU4", the 3rd: "PIU3")

// glColor3fv tables, three floats apiece.
constexpr Color kRed{1, 0, 0, 1};      // The item under the cursor, a held button.
constexpr Color kYellow{1, 1, 0, 1};
constexpr Color kGreen{0, 1, 0, 1};    // A value at its factory setting.
constexpr Color kCyan{0, 1, 1, 1};
constexpr Color kBlue{0, 0, 1, 1};
constexpr Color kMagenta{1, 0, 1, 1};
constexpr Color kWhite{1, 1, 1, 1};
constexpr Color kBlack{0, 0, 0, 1};

// Text positions of the pages, in OpenGL's y-up pixels.
constexpr int kTitleX = 0x114, kTitleY = 0x1c2;
constexpr int kListY = 0x160, kListStep = 0x14;
constexpr int kItemX = 0xb4, kValueX = 0x194, kCoinValueX = 0x174;

// The Collection adds DATE.
constexpr int kMainItemCount = 8;
constexpr const char* kMainItems[kMainItemCount] = {"I/O TEST",    "EEPROM TEST", "SCREEN TEST", "GAME OPTION",
                                                    "COIN OPTION", "SOUND TEST",  "DATE",        "EXIT"};
constexpr const char* kDateItems[4] = {"YEAR", "MONTH", "DAY", "SAVE AND EXIT"};
// Port: where the shift of DATE SETTING is kept, in bytes the game leaves unused.
constexpr std::size_t kEepromDateShift = 0x60;
// SE: nine items, CD CORRECT is gone.
constexpr int kGameItemCount = 9;
constexpr const char* kGameItems[kGameItemCount] = {"GAME MODE", "LEVEL",           "STAGE BREAK",   "LANGUAGE", "DEMO SOUND",
                                                    "SHOW HELP", "DEFAULT SETTING", "SAVE AND EXIT", "EXIT"};
constexpr const char* kCoinItems[4] = {"COIN SETTING", "DEFAULT SETTING", "SAVE AND EXIT", "EXIT"};
constexpr const char* kSoundItems[3] = {"AUDIO", "EFFECT SOUND", "EXIT"};  // SE
constexpr const char* kLevels[3] = {"1.EASY", "2.NORMAL", "3.HARD"};
constexpr const char* kLanguages[3] = {"ENGLISH", "ENGLISH", "CHINESE"};
constexpr const char* kSwitch[2] = {"OFF", "ON"};

// What the EEPROM TEST writes, with its terminator and the byte after it.
constexpr char kEepromPattern[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
constexpr std::size_t kEepromPatternBytes = sizeof(kEepromPattern) + 1;

constexpr int kTracks = 0x30;   // SOUND TEST: AUDIO\001.AUD to 048.AUD (only 001 to 003 exist).
constexpr int kEffects = 0x25;  // effects 0 to 36.

void put_u32(std::uint8_t* at, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) at[i] = static_cast<std::uint8_t>(value >> (8 * i));
}

std::uint32_t get_u32(const std::uint8_t* at) {
  std::uint32_t value = 0;
  for (int i = 3; i >= 0; --i) value = value << 8 | at[i];
  return value;
}

void write_settings(std::uint8_t* at, const MachineConfig& c) {
  const int values[8] = {c.game_mode, c.level,      c.stage_break,      c.language,
                         c.demo_sound, c.show_help, c.coins_per_credit, c.byte7};
  for (int i = 0; i < 8; ++i) at[i] = static_cast<std::uint8_t>(values[i]);
}

MachineConfig read_settings(const std::uint8_t* at) {
  MachineConfig c;
  c.game_mode = at[0];
  c.level = at[1];
  c.stage_break = at[2];
  c.language = at[3];
  c.demo_sound = at[4];
  c.show_help = at[5];
  c.coins_per_credit = at[6];
  c.byte7 = at[7];
  return c;
}

}  // namespace

std::uint32_t settings_checksum(const std::uint8_t* bytes, std::size_t size) {
  // Adler-32, with a start of 1.
  std::uint32_t a = 1, b = 0;
  for (std::size_t i = 0; i < size; ++i) {
    a = (bytes[i] + a) % 0xfff1;
    b = (b + a) % 0xfff1;
  }
  return b * 0x10000 + a;
}

void Machine::factory_game() {
  // Everything but the coins.
  const int coins = config_.coins_per_credit;
  config_ = MachineConfig{};
  config_.coins_per_credit = coins;
}

void Machine::factory_coin() { config_.coins_per_credit = MachineConfig{}.coins_per_credit; }

void Machine::eeprom_save() {
  // Signature, checksum and the 0x80 bytes from address 0.
  std::uint8_t* at = eeprom_ + kEepromSettings;
  put_u32(at, kSignature);
  write_settings(at + 8, config_);
  put_u32(at + 4, settings_checksum(at + 8, 8));
  put_u32(eeprom_ + kEepromDateShift, static_cast<std::uint32_t>(config_.date_shift_days));
  host_.write_eeprom(std::vector<std::uint8_t>(eeprom_, eeprom_ + kEepromSize));
}

void Machine::eeprom_load() {
  // A part that was never written reads as 0xFF.
  std::memset(eeprom_, 0xff, kEepromSize);
  if (const std::optional<std::vector<std::uint8_t>> bytes = host_.read_eeprom()) {
    std::memcpy(eeprom_, bytes->data(), bytes->size() < kEepromSize ? bytes->size() : kEepromSize);
  }
  const std::uint8_t* at = eeprom_ + kEepromSettings;
  config_ = read_settings(at + 8);
  // Port: a blank shift (0xFFFFFFFF reads as -1 day) is no shift.
  const std::uint32_t shift = get_u32(eeprom_ + kEepromDateShift);
  config_.date_shift_days = shift == 0xffffffffu ? 0 : static_cast<std::int32_t>(shift);
  if (get_u32(at) != kSignature) {
    // "Warning - ident mismatch" on the console: blank, factory values, written back.
    std::memset(eeprom_, 0xff, kEepromSize);
    config_ = MachineConfig{};
    eeprom_save();
  }
  if (settings_checksum(at + 8, 8) != get_u32(at + 4)) {
    // "Warning - EEPROM chksum err": blank and factory values, not written.
    std::memset(eeprom_, 0xff, kEepromSize);
    config_ = MachineConfig{};
    put_u32(eeprom_ + kEepromSettings, kSignature);
    write_settings(eeprom_ + kEepromSettings + 8, config_);
    put_u32(eeprom_ + kEepromSettings + 4, settings_checksum(eeprom_ + kEepromSettings + 8, 8));
  }
}

void Machine::service_enter() {
  state_ = kStateService;
  service_choice_ = 0;
  service_item_ = 0;
  sound_track_ = 0;
  service_page_ = 0;
  lock_ok_ = lock_err_ = 0;  // SE
}

void Machine::service_play(Gl2D& gl) {
  gl.color(kWhite);
  switch (service_page_) {
    case 0: service_main(gl); break;
    case 1: service_io(gl); break;
    case 2: service_eeprom(gl); break;
    case 3: service_screen(gl); break;
    case 4: service_game(gl); break;
    case 5: service_coin(gl); break;
    case 6: service_sound(gl); break;
    case 7: service_date(gl); break;
    case 8:
      // Restarts the attract loop's turns.
      attract_turn_ = 0;
      state_ = kStateChoice;
      break;
    default: break;
  }
  service_footer(gl);
}

void Machine::service_footer(Gl2D& gl) {
  gl.color(kWhite);
  ui_.text(gl, 4, 4, "PUMP IT UP (R5/v3.43)");
  ui_.text(gl, 0x224, 4, "Nov 14 2000");
  if (service_page_ >= 1 && service_page_ <= 3) {
    ui_.text(gl, 0xec, 0x10, "EXIT   - SERVICE BUTTON");
  } else {
    ui_.text(gl, 0xec, 0x24, "MOVE   - TEST    BUTTON");
    ui_.text(gl, 0xec, 0x10, "SELECT - SERVICE BUTTON");
  }
}

void Machine::service_main(Gl2D& gl) {
  gl.color(kWhite);
  ui_.text(gl, kTitleX, kTitleY, "GAME SETTING");
  for (int i = 0; i < kMainItemCount; ++i) {
    gl.color(i == service_choice_ ? kRed : kWhite);
    ui_.text(gl, kTitleX, kListY - kListStep * i, kMainItems[i]);
  }
  // The pages compare the whole input: TEST or SERVICE alone.
  if (pressed_ == input::kTest && ++service_choice_ >= kMainItemCount) service_choice_ = 0;
  if (pressed_ == input::kService) {
    eeprom_tested_ = false;
    service_item_ = 0;
    service_page_ = service_choice_ + 1;
    if (service_page_ == 7) {
      // The page shows the date the machine read last (the port: always its own date).
      const int today = machine_date();
      date_year_ = today / 10000;
      date_month_ = today / 100 % 100;
      date_day_ = today % 100;
    }
  }
  // Every pass still asks the sound board for its lock and counts the answers, as the SE
  // did, but The Collection no longer prints them. The port has no board.
  ++lock_ok_;
}

int Machine::machine_date() const {
  // Port: the machine's clock is the computer's, moved by DATE SETTING's shift. yyyymmdd.
  // The launcher's Family Festival option fixes it on the festival's day.
  if (festival_date_) return 20001227;
  std::time_t now = std::time(nullptr) + static_cast<std::time_t>(config_.date_shift_days) * 86400;
  const std::tm* found = std::localtime(&now);
  if (found == nullptr) return 20000101;
  const std::tm local = *found;
  return (local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 + local.tm_mday;
}

void Machine::service_date(Gl2D& gl) {
  // DATE SETTING: YEAR can only become 2000, MONTH goes round 11 and 12, DAY goes up and
  // wraps after the 30th of November or the 31st of December (any other month never
  // wraps). SAVE AND EXIT sets the clock (_dos_setdate); there is no other way out.
  // It is meant to set a cabinet to the weeks of its launch, around 27 December 2000.
  gl.color(kWhite);
  ui_.text(gl, kTitleX, kTitleY, "DATE SETTING");
  char line[16];
  for (int i = 0; i < 4; ++i) {
    const int y = kListY - kListStep * i;
    gl.color(i == service_item_ ? kRed : kWhite);
    ui_.text(gl, kItemX, y, kDateItems[i]);
    if (i == 0) std::snprintf(line, sizeof line, "%4d", date_year_);
    if (i == 1) std::snprintf(line, sizeof line, "%2d", date_month_);
    if (i == 2) std::snprintf(line, sizeof line, "%2d", date_day_);
    if (i < 3) ui_.text(gl, kCoinValueX, y, line);
  }
  if (pressed_ == input::kTest && ++service_item_ >= 4) service_item_ = 0;
  if (pressed_ != input::kService) return;
  switch (service_item_) {
    case 0: date_year_ = 2000; break;
    case 1:
      if (++date_month_ > 12) date_month_ = 11;
      break;
    case 2:
      ++date_day_;
      if ((date_month_ == 11 && date_day_ > 30) || (date_month_ == 12 && date_day_ > 31)) date_day_ = 1;
      break;
    default: {
      // Port: the shift between the date set and the computer's today, kept in the EEPROM.
      std::tm wanted{};
      wanted.tm_year = date_year_ - 1900;
      wanted.tm_mon = date_month_ - 1;
      wanted.tm_mday = date_day_;
      wanted.tm_hour = 12;
      std::time_t now = std::time(nullptr);
      const std::tm* found = std::localtime(&now);
      if (found == nullptr) break;
      std::tm today = *found;
      today.tm_hour = 12, today.tm_min = 0, today.tm_sec = 0;
      const double days = std::difftime(std::mktime(&wanted), std::mktime(&today)) / 86400.0;
      config_.date_shift_days = static_cast<int>(days < 0 ? days - 0.5 : days + 0.5);
      eeprom_save();
      service_page_ = 0;
      break;
    }
  }
}

void Machine::draw_pad(Gl2D& gl, int x, int y, std::uint32_t sensors) {
  // A grey square and the five panels, each with its four sensors as bars.
  gl.push();
  gl.translate(static_cast<float>(x), static_cast<float>(y));
  gl.color(0.4f, 0.4f, 0.5f, 1);
  gl.fill(white_.id, -10, -10, 260, 260);
  // Nibble 0 is up-left, 1 up-right, 2 center, 3 down-left, 4 down-right.
  struct Panel {
    int x, y, shift;
  };
  constexpr Panel kPanels[5] = {{0, 0, 12}, {0xa0, 0, 16}, {0x50, 0x50, 8}, {0, 0xa0, 0}, {0xa0, 0xa0, 4}};
  for (const Panel& panel : kPanels) {
    const std::uint32_t bits = sensors >> panel.shift & 0xf;
    gl.push();
    gl.translate(static_cast<float>(panel.x), static_cast<float>(panel.y));
    gl.color((bits & 1) != 0 ? kYellow : kBlack);
    gl.fill(white_.id, 10, 0x46, 0x3c, 10);
    gl.color((bits & 2) != 0 ? kYellow : kBlack);
    gl.fill(white_.id, 0x46, 10, 10, 0x3c);
    gl.color((bits & 4) != 0 ? kYellow : kBlack);
    gl.fill(white_.id, 0, 10, 10, 0x3c);
    gl.color((bits & 8) != 0 ? kYellow : kBlack);
    gl.fill(white_.id, 10, 0, 0x3c, 10);
    gl.pop();
  }
  gl.pop();
}

void Machine::service_io(Gl2D& gl) {
  ui_.text(gl, kTitleX, kTitleY, "I/O TEST");
  const std::uint32_t buttons = held_ >> 16;
  gl.color((buttons & 1) != 0 ? kRed : kWhite);
  ui_.text(gl, 0x104, 0x190, "1.TEST  BUTTON");
  gl.color((buttons & 2) != 0 ? kRed : kWhite);
  ui_.text(gl, 0x104, 0x17c, "2.SERVICE BUTTON");
  gl.color((buttons & 4) != 0 ? kRed : kWhite);
  ui_.text(gl, 0x104, 0x168, "3.CLEAR BUTTON");
  gl.color((buttons & 0x10) != 0 ? kRed : kWhite);
  ui_.text(gl, 0x104, 0x154, "4.COIN");
  // The lamps of the cabinet go round every 250 passes; there are none here.
  ++lamp_count_;
  // A key is one switch: each held panel shows its four sensors on.
  const auto sensors = [&](int shift) {
    constexpr int kNibble[5] = {12, 16, 8, 0, 4};  // bits 1 DL, 2 DR, 4 C, 8 UL, 0x10 UR.
    std::uint32_t out = 0;
    for (int panel = 0; panel < 5; ++panel) {
      if ((held_ >> shift & (1u << panel)) != 0) out |= 0xfu << kNibble[panel];
    }
    return out;
  };
  draw_pad(gl, 0x3c, 0x50, sensors(0));
  draw_pad(gl, 0x154, 0x50, sensors(input::kPlayer2Shift));
  if (pressed_ == input::kService) {
    // Waits 100 ms and turns the lamps off.
    service_page_ = 0;
  }
}

void Machine::service_eeprom(Gl2D& gl) {
  ui_.text(gl, kTitleX, kTitleY, "EEPROM TEST");
  if (!eeprom_tested_) {
    // Writes the pattern at address 0 of the part and reads it back; the copy at
    // stays as it was, so a later SAVE puts the old bytes back.
    std::vector<std::uint8_t> part(kEepromSize, 0xff);
    if (const std::optional<std::vector<std::uint8_t>> bytes = host_.read_eeprom()) {
      std::memcpy(part.data(), bytes->data(), bytes->size() < kEepromSize ? bytes->size() : kEepromSize);
    }
    std::memcpy(part.data(), kEepromPattern, kEepromPatternBytes - 1);
    part[kEepromPatternBytes - 1] = 0;
    host_.write_eeprom(part);
    const std::optional<std::vector<std::uint8_t>> back = host_.read_eeprom();
    eeprom_ok_ = back && back->size() >= kEepromPatternBytes &&
                 std::memcmp(back->data(), kEepromPattern, kEepromPatternBytes - 1) == 0 &&
                 (*back)[kEepromPatternBytes - 1] == 0;
    eeprom_read_.clear();
    if (back) {
      for (std::size_t i = 0; i < back->size() && i < kEepromPatternBytes && (*back)[i] != 0; ++i) {
        eeprom_read_.push_back(static_cast<char>((*back)[i]));
      }
    }
    eeprom_tested_ = true;
  }
  ui_.text(gl, 0x78, 0x154, "WRITE  ...");
  ui_.text(gl, 0x78, 0x12c, "READ   ...");
  ui_.text(gl, 0x78, 0x104, "RESULT ...");
  gl.color(kYellow);
  ui_.text(gl, 0xdc, 0x154, kEepromPattern);
  ui_.text(gl, 0xdc, 0x12c, eeprom_read_);
  gl.color(eeprom_ok_ ? kGreen : kRed);
  ui_.text(gl, 0xdc, 0x104, eeprom_ok_ ? "SUCCESS" : "FAIL");
  if (pressed_ == input::kService) service_page_ = 0;
}

void Machine::service_screen(Gl2D& gl) {
  ui_.text(gl, kTitleX, kTitleY, "SCREEN TEST");
  // A grid of GL_LINES every 16 pixels in grey at half alpha.
  gl.color(0.5f, 0.5f, 0.5f, 0.5f);
  gl.line(white_.id, 1, 0, 1, 0x1e0);
  for (int x = 0x10; x <= 0x280; x += 0x10) gl.line(white_.id, static_cast<float>(x), 0, static_cast<float>(x), 0x1e0);
  gl.line(white_.id, 0, 1, 0x280, 1);
  for (int y = 0x10; y <= 0x1e0; y += 0x10) gl.line(white_.id, 0, static_cast<float>(y), 0x280, static_cast<float>(y));
  // Seven bars from black to a color, smooth shading.
  constexpr Color kBars[7] = {kRed, kYellow, kGreen, kCyan, kBlue, kMagenta, kWhite};
  gl.push();
  gl.translate(64, 384);
  for (const Color& color : kBars) {
    gl.shaded(white_.id, {0, 0, kBlack}, {0, 0x20, kBlack}, {0x100, 0x20, color}, {0x100, 0, color});
    gl.translate(0, -32);
  }
  gl.pop();
  // A GL_TRIANGLE_FAN around white, red at the top, smooth shading.
  gl.push();
  gl.translate(480, 304);
  const Gl2D::Point center{0, 0, kWhite};
  const Gl2D::Point ring[7] = {{0, 0x70, kRed},    {0x60, 0x30, kYellow},  {0x60, -0x30, kGreen}, {0, -0x70, kCyan},
                               {-0x60, -0x30, kBlue}, {-0x60, 0x30, kMagenta}, {0, 0x70, kRed}};
  for (int i = 0; i < 6; ++i) gl.shaded(white_.id, center, ring[i], ring[i + 1], ring[i + 1]);
  gl.pop();
  if (pressed_ == input::kService) service_page_ = 0;
}

void Machine::service_game(Gl2D& gl) {
  ui_.text(gl, kTitleX, kTitleY, "GAME OPTION");
  const MachineConfig factory{};
  char line[32];
  for (int i = 0; i < kGameItemCount; ++i) {
    const int y = kListY - kListStep * i;
    gl.color(i == service_item_ ? kRed : kWhite);
    ui_.text(gl, kItemX, y, kGameItems[i]);
    // The value takes the item's color, or green at its factory setting.
    const auto value = [&](bool factory_value, const char* text) {
      if (factory_value) gl.color(kGreen);
      ui_.text(gl, kValueX, y, text);
    };
    switch (i) {
      case 0: value(config_.game_mode == 0, config_.game_mode == 0 ? "NORMAL" : "EVENT"); break;
      case 1: value(config_.level == factory.level, kLevels[config_.level % 3]); break;
      case 2:
        if (config_.stage_break == 0) {
          ui_.text(gl, kValueX, y, "OFF");
        } else {
          std::snprintf(line, sizeof line, "%d STAGE", config_.stage_break);
          value(config_.stage_break == factory.stage_break, line);
        }
        break;
      case 3: value(config_.language == 0, kLanguages[config_.language % 3]); break;
      case 4: value(config_.demo_sound == 0, kSwitch[config_.demo_sound & 1]); break;
      case 5: value(config_.show_help == 0, kSwitch[config_.show_help & 1]); break;
      default: break;
    }
  }
  if (pressed_ == input::kTest && ++service_item_ >= kGameItemCount) service_item_ = 0;
  if (pressed_ != input::kService) return;
  switch (service_item_) {
    case 0: config_.game_mode = config_.game_mode == 0 ? 1 : 0; break;
    case 1: if (++config_.level > 2) config_.level = 0; break;
    case 2: if (++config_.stage_break > 4) config_.stage_break = 0; break;
    case 3: if (++config_.language > 2) config_.language = 0; break;
    case 4: config_.demo_sound = config_.demo_sound == 0 ? 1 : 0; break;
    case 5: config_.show_help = config_.show_help == 0 ? 1 : 0; break;
    case 6: factory_game(); break;
    case 7:
      eeprom_save();
      service_page_ = 0;
      break;
    case 8:
      // EXIT keeps the changes until the power goes off, without writing them.
      service_page_ = 0;
      break;
    default: break;
  }
}

void Machine::service_coin(Gl2D& gl) {
  ui_.text(gl, kTitleX, kTitleY, "COIN OPTION");
  char line[32];
  for (int i = 0; i < 4; ++i) {
    const int y = kListY - kListStep * i;
    gl.color(i == service_item_ ? kRed : kWhite);
    ui_.text(gl, kItemX, y, kCoinItems[i]);
    if (i == 0) {
      if (config_.coins_per_credit == 0) {
        ui_.text(gl, kCoinValueX, y, "FREE");
      } else {
        std::snprintf(line, sizeof line, "1 CREDIT / %2d COINS", config_.coins_per_credit);
        ui_.text(gl, kCoinValueX, y, line);
      }
    }
  }
  if (pressed_ == input::kTest && ++service_item_ >= 4) service_item_ = 0;
  if (pressed_ != input::kService) return;
  switch (service_item_) {
    case 0: if (++config_.coins_per_credit > 10) config_.coins_per_credit = 0; break;
    case 1: factory_coin(); break;
    case 2:
      eeprom_save();
      service_page_ = 0;
      break;
    case 3: service_page_ = 0; break;
    default: break;
  }
}

void Machine::service_sound(Gl2D& gl) {
  ui_.text(gl, kTitleX, kTitleY, "SOUND TEST");
  char line[32];
  for (int i = 0; i < 3; ++i) {
    const int y = kListY - kListStep * i;
    gl.color(i == service_item_ ? kRed : kWhite);
    ui_.text(gl, kItemX, y, kSoundItems[i]);
    if (i == 0) {
      std::snprintf(line, sizeof line, "#%02d", sound_track_);
      ui_.text(gl, kCoinValueX, y, line);
    } else if (i == 1) {
      std::snprintf(line, sizeof line, "#%02d", sound_effect_);
      ui_.text(gl, kCoinValueX, y, line);
    }
  }
  if (pressed_ == input::kTest) {
    host_.stop_track();
    host_.stop_sounds();
    if (++service_item_ >= 3) service_item_ = 0;
  }
  if (pressed_ != input::kService) return;
  if (service_item_ == 0) {
    if (++sound_track_ > kTracks) sound_track_ = 1;
    host_.stop_track();
    host_.play_track(sound_track_);
  } else if (service_item_ == 1) {
    if (++sound_effect_ >= kEffects) sound_effect_ = 0;
    host_.play_sound(sound_effect_, 0, true);
  } else {
    host_.stop_sounds();
    service_page_ = 0;
  }
}

}  // namespace piu
