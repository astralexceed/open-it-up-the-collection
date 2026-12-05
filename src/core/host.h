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

// The pictures' fully transparent texels keep a colour (often white) that the GPU's bilinear
// filter blends into the edges of what is drawn: scaled up, a light line around each picture.
// They take the average colour of their visible neighbours, two texels deep; the alpha is not
// touched, so nothing else changes.
inline void bleed_transparent(Pixels& p) {
  if (p.channels != 4 || p.width <= 0 || p.height <= 0) return;
  const int w = p.width, h = p.height;
  std::vector<std::uint8_t> known(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
  for (std::size_t i = 0; i < known.size(); ++i) known[i] = p.data[i * 4 + 3] != 0;
  for (int pass = 0; pass < 2; ++pass) {
    std::vector<std::uint8_t> next = known;
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
        if (known[i] != 0) continue;
        int r = 0, g = 0, b = 0, n = 0;
        for (int dy = -1; dy <= 1; ++dy) {
          for (int dx = -1; dx <= 1; ++dx) {
            const int xx = x + dx, yy = y + dy;
            if ((dx == 0 && dy == 0) || xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
            const std::size_t j = static_cast<std::size_t>(yy) * static_cast<std::size_t>(w) + static_cast<std::size_t>(xx);
            if (known[j] == 0) continue;
            r += p.data[j * 4];
            g += p.data[j * 4 + 1];
            b += p.data[j * 4 + 2];
            ++n;
          }
        }
        if (n == 0) continue;
        p.data[i * 4] = static_cast<std::uint8_t>(r / n);
        p.data[i * 4 + 1] = static_cast<std::uint8_t>(g / n);
        p.data[i * 4 + 2] = static_cast<std::uint8_t>(b / n);
        next[i] = 1;
      }
    }
    known.swap(next);
  }
}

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
