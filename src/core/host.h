// What the machine needs from each platform: files, textures, CD audio, sounds and the EEPROM.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/assets.h"

namespace piu {

// A decoded picture, rows from the top.
struct Pixels {
  int width = 0;
  int height = 0;
  int channels = 0;
  std::vector<std::uint8_t> data;
};

// What the engine needs from the platform. Paths are relative to the extracted library,
// without the extension: "bga/81", "spr/00/arrow541", "png/00/font", "charts/tasha_e1".
class Host {
 public:
  virtual ~Host() = default;

  // A text file of the library: .json, .spr, .sp2, stage.cfg.
  virtual std::optional<std::string> read_text(const std::string& path) = 0;
  // A picture of png/, uploaded once and kept. Invalid when missing.
  virtual Texture texture(const std::string& path) = 0;
  // A picture of png/ as pixels, for the screens that build their own frames.
  virtual std::optional<Pixels> pixels(const std::string& path) = 0;
  // Uploads pixels into a texture the engine owns: a new one when id is 0, else replaces it.
  virtual Texture upload(TextureId id, const Pixels& image) = 0;

  // SE music, once from the start: AUDIO\NN.AUD (the 3rd's CD track numbers carried over:
  // 1 intro, 2 selection, 3 how to play, 4-48 songs, 49 game over)...
  virtual void play_track(int track) = 0;
  // ...and a preview, AUDIO\DNN.AUD (CD_ID + 3).
  virtual void play_preview(int track) = 0;
  virtual void stop_track() = 0;
  // One sound call: effect, channel, loop. A new effect replaces its channel's.
  virtual void play_sound(int sound, int channel, bool loop) = 0;
  // Silences every effect.
  virtual void stop_sounds() {}

  // The machine's EEPROM (written from address 0). Empty when the
  // platform keeps none yet: a blank part reads as 0xFF.
  virtual std::optional<std::vector<std::uint8_t>> read_eeprom() { return std::nullopt; }
  virtual void write_eeprom(const std::vector<std::uint8_t>& bytes) { (void)bytes; }
};

}  // namespace piu
