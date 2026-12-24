// The three sizes a card's keys have (components/smart_display/key_sizes.h): on every glass a main key is the largest
// and a chip the smallest, and none is smaller than a finger.
#include "../components/smart_display/key_sizes.h"
#include <cstdio>

int failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); ++failed; } } while (0)

struct Glass { int dpi, w, h; const char *look; };

int main() {
  const Glass glasses[] = {{143, 320, 240, "compact"}, {170, 480, 480, "standard"}, {133, 800, 480, "standard"},
                           {217, 800, 480, "standard"}, {149, 1280, 800, "standard"}, {294, 720, 720, "standard"}, {235, 800, 480, "compact"}};
  for (const auto &g : glasses) {
    ui::configure(g.dpi, g.look, g.w, g.h);
    CHECK(kit::main_key() >= kit::row_key());
    CHECK(kit::row_key() >= kit::chip());
    CHECK(kit::chip() >= ui::touch_min());
  }
  // The two reference looks, in their own pixels.
  ui::configure(170, "standard", 480, 480);
  CHECK(kit::main_key() == 60 && kit::row_key() == 52 && kit::chip() == 48);
  ui::configure(143, "compact", 320, 240);
  CHECK(kit::main_key() == 40);
  CHECK(kit::choices() == 34);
  CHECK(kit::row_key() == ui::touch_min() && kit::chip() == ui::touch_min());  // 7 mm is more than either there
  // Ten inches: 11 mm for the main key.
  ui::configure(149, "standard", 1280, 800);
  CHECK(kit::main_key() == ui::mm(11));
  std::printf(failed ? "%d failed\n" : "key sizes ok\n", failed);
  return failed != 0;
}
