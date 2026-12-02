// Tests of The Collection's extractor with synthetic data (no game files).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "extractor/formats.h"

namespace {

int failures = 0;
void check(bool ok, const char* what) {
  if (!ok) {
    std::printf("FALLA: %s\n", what);
    ++failures;
  }
}

using piu::extract::Bytes;

void put32(Bytes& b, std::size_t at, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) b[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
}

// The 3rd's cipher: XOR with 0xD2, plus 0x95 per byte.
void cipher(std::uint8_t* p, std::size_t n) {
  std::uint8_t k = 0xD2;
  for (std::size_t i = 0; i < n; ++i, k = static_cast<std::uint8_t>(k + 0x95)) p[i] ^= k;
}

void test_res_v2() {
  Bytes d(20 + 28, 0);
  std::memcpy(d.data(), "RES\0", 4);
  put32(d, 4, 2);
  put32(d, 8, 1);
  put32(d, 12, 3);
  std::memcpy(&d[20], "A.SPR", 5);
  put32(d, 20 + 16, 3);
  put32(d, 20 + 20, 0);
  cipher(&d[20], 28);
  Bytes file = {'T', 'Y', 'P'};
  cipher(file.data(), file.size());
  d.insert(d.end(), file.begin(), file.end());
  Bytes copy = d;
  const auto entries = piu::extract::parse_res(d);
  check(entries && entries->size() == 1, "una entrada");
  check(entries && (*entries)[0].name == "A.SPR", "nombre descifrado");
  check(entries && std::memcmp(&d[(*entries)[0].offset], "TYP", 3) == 0, "archivo descifrado");
  copy[4] = 1;
  check(!piu::extract::parse_res(copy).has_value(), "rechaza la version 1");
  copy[4] = 2;
  copy.pop_back();
  check(!piu::extract::parse_res(copy).has_value(), "rechaza un tamano que no cuadra");
}

Bytes make_not() {
  Bytes d(8 + 128, 0);
  put32(d, 0, 2);
  const float bpm[4] = {146.1f, 180.2f, 195.0f, 120.0f};
  std::memcpy(&d[8], bpm, 16);
  put32(d, 8 + 0x10, 0);
  put32(d, 8 + 0x14, 502);
  put32(d, 8 + 0x18, 490);
  put32(d, 8 + 0x20, 4200);
  put32(d, 8 + 0x24, 10000);
  put32(d, 8 + 0x30, 4);
  put32(d, 8 + 0x34, 4);
  put32(d, 8 + 0x38, 33);
  d[8 + 0x7C] = 0x10;
  d[8 + 0x7E] = 0x20;
  Bytes rec = {5, 0, 0x00, 0x88, 0xFF, 0x07, 0x08, 0x00};  // fila 5: columnas 0 y 4; fila 2047: columna 12
  cipher(rec.data(), rec.size());
  d.insert(d.end(), rec.begin(), rec.end());
  return d;
}

void test_not_chart() {
  const Bytes d = make_not();
  const std::string json = piu::extract::not_to_json(d, "MIX7_1.NOT");
  check(!json.empty(), "chart valido");
  check(json.find("\"bpm\":[146.1,180.2,195]") != std::string::npos, "tres bpm");
  check(json.find("\"start\":[0,502,490]") != std::string::npos, "inicio por tramo");
  check(json.find("\"change\":[4200,10000]") != std::string::npos, "cambios de bpm");
  check(json.find("\"rows_per_beat\":4") != std::string::npos, "filas por tiempo");
  check(json.find("\"cd_track\":33") != std::string::npos, "pista");
  check(json.find("\"last_row\":[16,32]") != std::string::npos, "ultima fila por jugador");
  check(json.find("{\"row\":5,\"cells\":\"1000100000000\"}") != std::string::npos, "fila 5");
  check(json.find("{\"row\":2047,\"cells\":\"0000000000001\"}") != std::string::npos, "fila 2047");
  Bytes bad = d;
  bad.pop_back();
  check(piu::extract::not_to_json(bad, "x").empty(), "rechaza un tamano que no cuadra");
  bad = d;
  bad[136] ^= 0x08;  // fila 5 -> fila 13: sigue valida
  check(!piu::extract::not_to_json(bad, "x").empty(), "otra fila sigue siendo valida");
  bad = d;
  bad[136 + 2] ^= 0x01;  // bit bajo de la mascara
  check(piu::extract::not_to_json(bad, "x").empty(), "rechaza bits fuera de las 13 columnas");
}

void test_intro_sheet() {
  // Two frames of one 8x8 block each: the sheet is 16 frames wide, one row.
  const Bytes ptx = {'P', 'T', 'X', 0, 0, 1, 1, 0, 1, 0, 0x81, 0, 50, 0, 0, 0, 0x28, 0x00, 0x00};
  Bytes d(12 + 8, 0);
  std::memcpy(d.data(), "PTX\0", 4);
  put32(d, 4, 2);
  put32(d, 8, static_cast<std::uint32_t>(ptx.size() * 2));
  put32(d, 12, 0);
  put32(d, 16, static_cast<std::uint32_t>(ptx.size()));
  d.insert(d.end(), ptx.begin(), ptx.end());
  d.insert(d.end(), ptx.begin(), ptx.end());
  const auto sheet = piu::extract::intro_sheet(d);
  check(sheet && sheet->width == 8 * 16 && sheet->height == 8, "hoja de 16 columnas");
  // 128 in 565: red and blue end at 132, green at 130.
  check(sheet && sheet->pixels[0] == 132 && sheet->pixels[1] == 130 && sheet->pixels[8 * 3] == 132, "los dos cuadros, en 565");
  Bytes same = d;
  same.resize(same.size() - ptx.size());  // both frames start at the same place
  put32(same, 8, static_cast<std::uint32_t>(ptx.size()));
  put32(same, 12, 0);
  put32(same, 16, 0);
  const auto shared = piu::extract::intro_sheet(same);
  check(shared && shared->pixels[8 * 3] == 132, "un cuadro con el offset del siguiente se ve igual");
  d.pop_back();
  check(!piu::extract::intro_sheet(d).has_value(), "rechaza un tamano que no cuadra");
}

}  // namespace

void test_tunnel() {
  // T01: one vertex, one texture coordinate, one triangle in two parts; the parts take the
  // program's textures (wav02, b_w), not the names in the file. The camera keys are x 0.1.
  std::vector<Bytes> models(19, Bytes(60, 0));
  Bytes& t01 = models[0];
  t01.assign(60, 0);
  put32(t01, 0, 1);   // vertices
  put32(t01, 4, 1);   // texture coordinates
  put32(t01, 16, 1);  // polygons
  put32(t01, 20, 2);  // elements
  const auto f32 = [](Bytes& b, float v) {
    std::uint32_t bits;
    std::memcpy(&bits, &v, 4);
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(bits >> (8 * i)));
  };
  f32(t01, 1.5f), f32(t01, 2.0f), f32(t01, 3.0f);   // vertex
  f32(t01, 0.25f), f32(t01, 0.5f), f32(t01, 0.0f);  // texture coordinate
  t01.resize(t01.size() + 36, 0);                   // polygon 0: all zero
  for (int e = 0; e < 2; ++e) {
    const std::size_t at = t01.size();
    t01.resize(at + 88 + 72, 0);
    put32(t01, at, 1);
    std::memcpy(&t01[at + 4 + 0x14], "light04", 7);  // what the file names
    put32(t01, at + 88 + 64, 0);
    put32(t01, at + 88 + 68, e == 0 ? 1 : 0);
  }
  Bytes camera = {1, 0};
  for (float v : {10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 5.0f}) f32(camera, v);
  const std::string json = piu::extract::tunnel_to_json(models, camera);
  check(!json.empty(), "tunel valido");
  check(json.find("\"camera\":[[1,2,3,0,0,0.5]]") != std::string::npos, "camara por 0.1");
  check(json.find("{\"material\":\"wav02\",\"faces\":[[0,0,0,0,0,0]]}") != std::string::npos, "parte 1: wav02");
  check(json.find("{\"material\":\"b_w\",\"faces\":[]}") != std::string::npos, "parte 2: b_w");
  check(json.find("light04\":\"tex1/light04\"") != std::string::npos, "texturas de TEX1.DAT");
  models[1].resize(59);
  check(piu::extract::tunnel_to_json(models, camera).empty(), "modelo danado");
}

int main() {
  test_tunnel();
  test_res_v2();
  test_not_chart();
  test_intro_sheet();
  if (failures != 0) {
    std::printf("%d fallas\n", failures);
    return EXIT_FAILURE;
  }
  std::printf("extract_test: todo bien\n");
  return EXIT_SUCCESS;
}
