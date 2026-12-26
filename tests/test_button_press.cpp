// A button tile's press, run: components/smart_display/button_press.h. The app's words for a tap or a hold, the page
// that must be on this screen, a part this firmware does not know, and the second tap a button that asks waits for.
#include "components/smart_display/button_press.h"
#include <cassert>
using button_press::parse;

int main() {
  {  // An action in Home Assistant, then a page.
    auto p = parse("e+p3", 8);
    assert(p.event && p.page == 3 && p.local == button_press::NONE);
  }
  {  // Two digits on a screen of more than nine pages; a page past the screen's is left out.
    assert(parse("p12", 16).page == 12);
    assert(parse("p12", 8).page == 0);
    assert(parse("p0", 8).page == 0 && parse("p03", 8).page == 0);
  }
  {  // The screen's own.
    assert(parse("standby", 8).local == button_press::STANDBY);
    assert(parse("back", 8).local == button_press::BACK);
    assert(parse("settings", 8).local == button_press::SETTINGS);
  }
  {  // The own card, own switch and nothing of a tile that is no button.
    assert(parse("card", 8).local == button_press::CARD);
    assert(parse("toggle", 8).local == button_press::TOGGLE);
    assert(parse("none", 8).local == button_press::NOTHING);
  }
  {  // A newer app's part and an empty press do nothing.
    auto p = parse("e+wiggle", 8);
    assert(p.event && !p.page && !p.local);
    auto q = parse("", 8);
    assert(!q.event && !q.page && !q.local);
  }
  {  // A second tap within four seconds acts, across the millisecond counter's wrap too.
    assert(button_press::armed(1000, 4999));
    assert(!button_press::armed(1000, 5000));
    assert(!button_press::armed(0, 10));
    assert(button_press::armed(0xFFFFFF00u, 0x00000100u));
  }
  return 0;
}
