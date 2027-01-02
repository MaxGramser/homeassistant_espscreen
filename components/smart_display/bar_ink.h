#pragma once
// The ink of the two bars over a page a tile took over (docs/PLUGINS.md "Takeover"): the page's title at the top and the
// page bar at the foot, on a plugin's radar, a photo or a player's cover. What reads on a drawing is ground_ink.h's;
// this is only how the two go together.
//
// Pure: no LVGL, no screen (tests/test_bar_ink.cpp).
#include "ground_ink.h"

namespace bar_ink {
using namespace ground_ink;
using ground_ink::choose;

// The top bar and the page bar together: one ink for both where it reads under both, for a page is one picture; else
// each its own. A dusk is never laid for that alone.
inline std::array<Choice, 2> choose(const Ground &top, const Ground &foot, std::array<Choice, 2> now) {
  const std::array<Choice, 2> own{choose(top, now[0]), choose(foot, now[1])};
  // A bar without words (a page alone has no page bar) goes with the other.
  if (!top.seen) return {Choice{own[1].ink, false}, own[1]};
  if (!foot.seen) return {own[0], Choice{own[0].ink, false}};
  if (own[0].ink == own[1].ink) return own;
  const auto least = [&](int ink) {
    const float a = own[0].dusk ? (ink == LIGHT ? WELL : 0) : top.stands[ink];
    const float b = own[1].dusk ? (ink == LIGHT ? WELL : 0) : foot.stands[ink];
    return std::min(a, b);
  };
  const int first = now[0].ink >= 0 && now[0].ink == now[1].ink ? now[0].ink
                    : least(LIGHT) > least(DARK)                ? LIGHT
                                                                : DARK;
  for (int ink : {first, 1 - first})
    if (least(ink) >= READS) return {Choice{ink, own[0].dusk}, Choice{ink, own[1].dusk}};
  return own;
}

}  // namespace bar_ink
