// The note a plugin's word or block carries (components/smart_display/plugin_note.h): it comes back as it went in, an
// address is never taken for one, and a colour of the plugin's own is told from the one the core gave.
#include "components/smart_display/plugin_note.h"
#include <cassert>
#include <initializer_list>

using namespace plugin_note;

int main() {
  for (int wears = 0; wears < 8; ++wears)
    for (int value : {0, 1, 132, 255})
      for (int color : {0, 0x07E0, 0xFFFF}) {
        const uintptr_t is = pack({uint8_t(wears), uint8_t(value), uint16_t(color)});
        const Note n = unpack(is);
        assert(is_note(is) && n.wears == wears && n.value == value && n.color == color);
        assert(is <= 0xFFFFFFFFu);  // a pointer of the screen holds it
      }
  // Nothing, and the memory of the ESP32, the S3 and the P4 (the P4's uncached half too).
  for (uintptr_t address : {0x0u, 0x3C000000u, 0x3FC88000u, 0x3FFB0000u, 0x42000000u, 0x48000000u, 0x4FF00000u, 0x50000000u,
                            0x60000000u, 0x88000000u, 0x8FF00000u, 0xC0000000u})
    assert(!is_note(address));
  assert(shown(255, 255, 255) == 0xFFFF && shown(0, 0, 0) == 0 && shown(0, 255, 0) == 0x07E0);
  assert(shown(0x2F, 0xA8, 0x4F) != shown(0x2F, 0xA0, 0x4F));  // another green is another colour
  assert(shown(0x28, 0xA8, 0x48) == shown(0x2F, 0xAB, 0x4F));  // what the panel shows alike is alike
}
