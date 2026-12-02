// The list of extraction tasks, run one file at a time.

#include "extractor/extractor.h"

#include "extractor/se_formats.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>

namespace piu::extract {
namespace {

constexpr double kAudioWeightPerByte = 1.0 / 400000.0;

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

std::string stem_of(const std::string& name) {
  const std::size_t dot = name.rfind('.');
  return lower(dot == std::string::npos ? name : name.substr(0, dot));
}

bool has_suffix(const std::string& name, const char* suffix) {
  const std::string lowered = lower(name);
  const std::string wanted = suffix;
  return lowered.size() >= wanted.size() && lowered.compare(lowered.size() - wanted.size(), wanted.size(), wanted) == 0;
}

bool is_ptx(const std::uint8_t* data, std::size_t size) { return size >= 16 && std::memcmp(data, "PTX\0", 4) == 0; }

Bytes to_bytes(const std::string& text) { return Bytes(text.begin(), text.end()); }

}  // namespace

bool Extractor::fail(const std::string& message) {
  error_ = message;
  return false;
}

void Extractor::add_task(double weight, std::function<bool(OutputFile&)> run) {
  total_weight_ += weight;
  tasks_.push_back({weight, std::move(run)});
}

bool Extractor::open(std::unique_ptr<ByteSource> source) {
  if (!cd_.open(std::move(source), error_)) return false;
  return prepare();
}

// Library layout (The Collection):
//   stage.cfg, piu.bin
//   png/<res>/<stem>.png      textures inside Piu/BGA/<res>.DAT (RES v2, PNG)
//   png/tex1/<stem>.png       the tunnel's textures, Piu/3D/TEX1.DAT
//   png/title/<stem>.png      Piu/TITLE/*.PNZ (encrypted 640x480 PNGs)
//   spr/<res>/<name>          .SPR and .SP2 inside each .DAT, as they are
//   bga/<res>.json            the BGA inside each .DAT
//   charts/<stem>.json        Piu/STEP/*.NOT
//   mp3/<stem>.mp3            Piu/AUDIO/*.AUD (encrypted MP3): nnn = song, dnnn = preview
//   model/tunnel.json         Piu/3D/T01-T19.3DM and TUNNEL.CAM
// The Collection keeps one copy of its data in Piu itself (the SE had DATA1 and DATA2).
// The dancer's files of the 2nd (RAGE, Bnn, TEX2.DAT) are on the disc but the game never
// loads them, so they are left out.
bool Extractor::prepare() {
  const auto copy_file = [this](const std::string& path, const std::string& name, double weight) {
    add_task(weight, [this, path, name](OutputFile& out) {
      auto file = cd_.read_file(path);
      if (!file) return fail("wrong-disc");
      out = {name, std::move(*file)};
      return true;
    });
  };
  const std::string data = "Piu";
  if (cd_.list(data + "/BGA").empty()) return fail("wrong-disc");

  // The key of the .AUD and .PNZ files lives in the game's program: none ships with this one.
  auto exe = cd_.read_file("Piu/PIU.EXE");
  if (!exe) return fail("wrong-disc");
  const auto key = se_key(*exe);
  if (!key) return fail("wrong-disc");
  key_ = *key;

  copy_file("Piu/STAGE.CFG", "stage.cfg", 1.0);
  copy_file("Piu/PIU.BIN", "piu.bin", 1.0);

  bool any_res = false;
  std::vector<std::string> res_files;
  for (const IsoEntry& container : cd_.list(data + "/BGA")) {
    if (has_suffix(container.name, ".dat")) res_files.push_back("BGA/" + container.name);
  }
  res_files.push_back("3D/TEX1.DAT");
  for (const std::string& path : res_files) {
    const IsoEntry container{path.substr(path.find('/') + 1), 0, 0, false};
    auto bytes = cd_.read_file(data + "/" + path);
    if (!bytes) return fail("read-failed");
    auto shared = std::make_shared<Bytes>(std::move(*bytes));
    const auto entries = parse_res(*shared);
    if (!entries) return fail("damaged");
    any_res = true;
    containers_.push_back(shared);
    const std::string res = stem_of(container.name);
    for (const ResEntry& entry : *entries) {
      const std::uint8_t* raw = shared->data() + entry.offset;
      if (has_suffix(entry.name, ".bga")) {
        add_task(0.3, [this, shared, entry, res](OutputFile& out) {
          const Bytes file(shared->begin() + static_cast<std::ptrdiff_t>(entry.offset),
                           shared->begin() + static_cast<std::ptrdiff_t>(entry.offset + entry.size));
          const std::string json = bga_to_json(file, entry.name);
          if (json.empty()) return fail("damaged");
          out = {"bga/" + res + ".json", to_bytes(json)};
          return true;
        });
      } else if (has_suffix(entry.name, ".spr") || has_suffix(entry.name, ".sp2")) {
        add_task(0.1, [shared, entry, res](OutputFile& out) {
          const auto begin = shared->begin() + static_cast<std::ptrdiff_t>(entry.offset);
          out = {"spr/" + res + "/" + lower(entry.name), Bytes(begin, begin + static_cast<std::ptrdiff_t>(entry.size))};
          return true;
        });
      } else if (has_suffix(entry.name, ".ptx") || has_suffix(entry.name, ".png")) {
        const bool png = has_suffix(entry.name, ".png");
        if (!png && !is_ptx(raw, entry.size)) return fail("damaged");
        add_task(1.0, [this, shared, entry, res, png](OutputFile& out) {
          const std::uint8_t* bytes = shared->data() + entry.offset;
          const auto image = png ? decode_png(bytes, entry.size) : decode_ptx(bytes, entry.size);
          if (!image) return fail("damaged");
          out = {"png/" + res + "/" + stem_of(entry.name) + ".png", encode_png(image->width, image->height, image->channels, image->pixels)};
          return true;
        });
      }
    }
  }
  if (!any_res) return fail("wrong-disc");

  for (const IsoEntry& entry : cd_.list(data + "/TITLE")) {
    if (!has_suffix(entry.name, ".pnz")) continue;
    add_task(1.0, [this, entry, data](OutputFile& out) {
      auto file = cd_.read_file(data + "/TITLE/" + entry.name);
      if (!file) return fail("read-failed");
      const auto plain = se_decrypt(*file, key_);
      if (!plain) return fail("damaged");
      const auto image = decode_png(plain->data(), plain->size());
      if (!image) return fail("damaged");
      out = {"png/title/" + stem_of(entry.name) + ".png", encode_png(image->width, image->height, image->channels, image->pixels)};
      return true;
    });
  }

  bool any_chart = false;
  for (const IsoEntry& entry : cd_.list(data + "/STEP")) {
    if (!has_suffix(entry.name, ".not")) continue;
    any_chart = true;
    add_task(0.3, [this, entry, data](OutputFile& out) {
      auto file = cd_.read_file(data + "/STEP/" + entry.name);
      if (!file) return fail("read-failed");
      const std::string json = not_to_json(*file, entry.name);
      if (json.empty()) return fail("damaged");
      out = {"charts/" + stem_of(entry.name) + ".json", to_bytes(json)};
      return true;
    });
  }
  if (!any_chart) return fail("wrong-disc");

  bool any_audio = false;
  for (const IsoEntry& entry : cd_.list(data + "/AUDIO")) {
    if (!has_suffix(entry.name, ".aud")) continue;
    any_audio = true;
    add_task(entry.size * kAudioWeightPerByte, [this, entry, data](OutputFile& out) {
      auto file = cd_.read_file(data + "/AUDIO/" + entry.name);
      if (!file) return fail("read-failed");
      auto plain = se_decrypt(*file, key_);
      if (!plain) return fail("damaged");
      out = {"mp3/" + stem_of(entry.name) + ".mp3", std::move(*plain)};
      return true;
    });
  }
  if (!any_audio) return fail("wrong-disc");

  add_task(2.0, [this, data](OutputFile& out) {
    std::vector<Bytes> models;
    for (int i = 1; i <= 19; ++i) {
      char name[24];
      std::snprintf(name, sizeof(name), "/3D/T%02d.3DM", i);
      auto model = cd_.read_file(data + name);
      if (!model) return fail("wrong-disc");
      models.push_back(std::move(*model));
    }
    auto camera = cd_.read_file(data + "/3D/TUNNEL.CAM");
    if (!camera) return fail("wrong-disc");
    const std::string json = tunnel_to_json(models, *camera);
    if (json.empty()) return fail("damaged");
    out = {"model/tunnel.json", to_bytes(json)};
    return true;
  });
  return true;
}

bool Extractor::next(OutputFile& out) {
  if (!error_.empty() || index_ >= tasks_.size()) return false;
  Task& task = tasks_[index_];
  if (!task.run(out)) return false;
  done_weight_ += task.weight;
  ++index_;
  return true;
}

}  // namespace piu::extract
