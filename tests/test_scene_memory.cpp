// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_scene_memory.cpp -o /tmp/test_scene_memory && /tmp/test_scene_memory
// What a sky, a lamp's glow and the questions for pictures take goes through roomy.h, PSRAM first (GitHub #631): a plain
// `new`, std::vector or std::string takes the few kilobytes inside an ESP32-S3, and aborts the screen when they are out.
// On a PC roomy.h is malloc, so every call of the plain operator new counted here is one that would land inside the chip.
#include "../components/smart_display/light_glow.h"
#include "../components/smart_display/picture_question.h"
#include "../components/smart_display/weather_sky.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <string>

static size_t inside = 0;
void *operator new(size_t bytes) {
  ++inside;
  if (void *p = std::malloc(bytes)) return p;
  std::abort();
}
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, size_t) noexcept { std::free(p); }

template <class Work> static size_t taken(Work &&work) {
  const size_t before = inside;
  work();
  return inside - before;
}

int main() {
  // The count itself works.
  assert(taken([] { std::make_unique<int>(1); }) == 1);

  // A sky: built, its row of cells while it is painted, and the half picture doubled.
  constexpr int W = 200, H = 120;
  roomy::List<uint16_t> px(size_t(W) * H);
  rgb565::Into out;
  out.pixels = px.data();
  out.stride = out.x1 = W;
  out.y1 = H;
  weather_sky::Scene sky;
  assert(taken([&] { assert(sky.build({W, H, 0xDBE8F7, 0xFFFFFF, 0xF0F5FF, 0xB7B4FF, weather_sky::Spec::LEFT})); }) == 0);
  assert(taken([&] { sky.backdrop(out); }) == 0);
  weather_sky::Spec large{W, H, 0xDBE8F7, 0xFFFFFF, 0xF0F5FF, 0xB7B4FF, weather_sky::Spec::LEFT};
  large.fine = 1;  // as a sky of more pixels than the chip works out one by one: painted at half its size
  assert(sky.build(large));
  assert(taken([&] { sky.backdrop(out); }) == 0);

  // A lamp's glow, the object itself.
  assert(taken([] { std::make_unique<light_glow::Scene>(); }) == 0);

  // The questions for pictures: the list, and names too long for a string's own buffer.
  const std::string kind = "live", entity = "media_player.the_speaker_in_the_living_room_upstairs";
  picture_question::Numbers numbers;
  uint32_t last = 0;
  assert(taken([&] {
           for (uint32_t i = 0; i < 2 * picture_question::Numbers::KEPT; ++i) last = numbers.ask(kind, entity, i);
         }) == 0);
  assert(roomy::same(numbers.find(last)->entity, entity) && numbers.find(1) == nullptr);
  std::puts("test_scene_memory: ok");
  return 0;
}
