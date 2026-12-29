// What the console and the widget column hold on a glass (components/smart_display/spot_rule.h).
#include <cassert>
#include <cstdio>

#include "../components/smart_display/spot_rule.h"

int main() {
  using namespace spot_rule;
  static_assert(slots(43) == 1);   // 2.8 inch standing
  static_assert(slots(56) == 1);   // 4.3 inch standing
  static_assert(slots(72) == 2);   // 4 inch square
  static_assert(slots(94) == 3);   // 4.3 inch lying
  static_assert(slots(92) == 3);   // 7 inch, beside the widget column
  static_assert(slots(154) == 4);  // 7 inch: the cap, not five
  static_assert(slots(217) == 4);  // 10.1 inch lying
  static_assert(slots(0) == 1);
  static_assert(rows(4, 13.8f, 1.8f) == 2);
  static_assert(rows(5, 23.0f, 2.0f) == 2);
  static_assert(rows(2, 13.0f, 2.0f) == 0);  // nothing of the page would be left
  static_assert(columns(6, 217) == 2);
  static_assert(columns(5, 153) == 2);
  static_assert(columns(4, 94) == 0);  // 4.3 inch lying
  static_assert(columns(4, 136) == 0);  // 10.1 inch standing: a console, no column
  puts("spot rule: ok");
}
