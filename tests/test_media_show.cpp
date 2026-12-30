// A player that takes the page over (media_show.h): on every glass its words and keys stand apart, between the bars and
// off the lit part of the cover, and the colours it takes from a cover read.
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>
#include "components/smart_display/media_show.h"
using media_show::Layout; using media_show::Metrics; using media_show::Shape; using media_card::Rect;
static bool apart(const Rect &a, const Rect &b) { return a.right() <= b.x || b.right() <= a.x || a.bottom() <= b.y || b.bottom() <= a.y; }
static float bright(uint32_t c) { return ((c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255)) / 10.0f; }

struct Glass { const char *name; int w, h, dpi, bar_top, bar_foot; Shape shape; };
int main() {
  using media_show::shape;
  assert(shape(480, 480) == Shape::GLASS && shape(720, 720) == Shape::GLASS && shape(800, 480) == Shape::SIDE && shape(480, 800) == Shape::FOOT);
  int checked = 0, five = 0, under = 0, none = 0;
  const Glass glasses[] = {{"4", 480, 480, 170, 56, 47, Shape::GLASS}, {"4, 720", 720, 720, 254, 84, 70, Shape::GLASS},
                           {"4.3 wide", 800, 480, 217, 64, 60, Shape::SIDE}, {"4.3 upright", 480, 800, 217, 64, 60, Shape::FOOT},
                           {"3.5", 480, 320, 165, 40, 36, Shape::SIDE}, {"5", 800, 480, 187, 60, 52, Shape::SIDE},
                           {"7", 1024, 600, 170, 56, 47, Shape::SIDE}, {"7 upright", 600, 1024, 170, 56, 47, Shape::FOOT},
                           {"8", 1280, 800, 189, 56, 50, Shape::SIDE}, {"10", 1280, 800, 149, 50, 41, Shape::SIDE},
                           {"10 upright", 800, 1280, 149, 50, 41, Shape::FOOT}};
  for (const auto &g : glasses)
    for (int bars : {0, 1, 2}) for (bool keys : {false, true}) for (bool volume : {false, true}) for (int lines : {1, 2}) for (bool words : {true, false}) {
      const auto mm = [&](int n) { return (g.dpi * n + 12) / 25; };
      Metrics m;
      m.width = g.w; m.height = g.h; m.left = mm(4); m.right = g.w - mm(4);
      m.top = bars ? g.bar_top : mm(3); m.foot = g.h - (bars == 2 ? g.bar_foot : mm(3));
      m.gap = mm(2); m.key = mm(8); m.play = mm(g.w * g.h > 900000 && g.dpi < 190 ? 14 : 12); m.disc = mm(10); m.bar = std::max(4, mm(1) * 4 / 5);
      m.title_h = lines * mm(lines == 1 ? 7 : 5); m.artist_h = words ? mm(4) : 0; m.time_h = words ? mm(3) : 0; m.time_w = mm(6);
      m.keys = keys; m.volume = volume;
      const Layout l = media_show::layout(m);
      assert(l.shape == g.shape && l.picture.right() <= g.w && l.picture.bottom() <= g.h);
      std::vector<Rect> parts;
      for (const auto &r : {l.title, l.artist, l.elapsed, l.total, l.bar, l.previous, l.play, l.next, l.minus, l.plus}) if (!r.empty()) parts.push_back(r);
      for (size_t i = 0; i < parts.size(); ++i) {
        const auto &a = parts[i];
        if (!(a.x >= 0 && a.right() <= m.right && a.y >= m.top && a.bottom() <= m.foot))
          std::printf("%s bars %d keys %d volume %d lines %d part %zu: %d,%d %dx%d\n", g.name, bars, keys, volume, lines, i, a.x, a.y, a.w, a.h);
        assert(a.x >= 0 && a.right() <= m.right && a.y >= m.top && a.bottom() <= m.foot);
        // Beside or under a cover: on its last dark strip at the most.
        if (g.shape == Shape::SIDE) assert(a.x >= l.picture.w - m.gap);
        if (g.shape == Shape::FOOT) assert(a.y >= l.picture.h * 9 / 10);
        for (size_t j = i + 1; j < parts.size(); ++j) assert(apart(a, parts[j]));
      }
      const bool all = keys || g.shape != Shape::GLASS;
      assert((all && words) == !l.bar.empty());
      assert(all == !l.previous.empty() && all == l.line.empty() && l.play.w >= m.key);
      assert(l.dusk == 0 || (g.shape == Shape::GLASS && keys && l.dusk < l.title.y));
      if (all && volume) (l.minus.empty() ? none : l.minus.y > l.play.bottom() - 1 ? under : five)++;
      ++checked;
    }
  assert(five && under);
  // The tint of any ground stands off it and carries a dark glyph; the way there and back keeps a colour.
  for (uint32_t c : {0x2D1117u, 0x101C2Du, 0x1B1B1Bu, 0x000000u, 0x0F2D14u, 0x2D2A0Fu}) {
    assert(bright(media_show::tint(c)) - bright(c) > 150);
    const uint32_t back = media_show::rgb(media_show::hsl(c));
    for (int s : {16, 8, 0}) assert(std::abs(int(back >> s & 255) - int(c >> s & 255)) <= 1);
  }
  // Without a cover: a colour of the maker's own, always the same, that light words read on; discs that step up from it,
  // one inside the other, clear of the words where those stand beside or under them; and a grey that stays grey.
  int colours = 0;
  uint32_t seen[8] = {};
  for (const char *who : {"Nova Coast", "Katzroar", "Morning show", "The Harbour", "Live", "Radio Eight", "Office", "A", "B", "C", "D", "E"}) {
    const uint32_t c = media_show::bare_ground(who);
    assert(c == media_show::bare_ground(who) && bright(c) < 60);
    if (std::find(seen, seen + colours, c) == seen + colours) seen[colours++] = c;
  }
  assert(colours >= 4);
  for (const auto &g : glasses) {
    for (int n = 0; n < media_show::RINGS; ++n) {
      const Rect r = media_show::ring(g.w, g.h, n), cover = media_show::picture(g.w, g.h);
      if (g.shape != Shape::GLASS) assert(r.x >= 0 && r.y >= 0 && r.right() <= cover.w && r.bottom() <= cover.h);
      if (n) assert(r.w < media_show::ring(g.w, g.h, n - 1).w);
      for (uint32_t ground : {0x000000u, media_show::bare_ground("Nova Coast"), media_show::bare_ground("Katzroar"), media_show::bare_ground("Morning show"), media_show::bare_ground("Office")}) {
        const uint32_t c = media_show::ring_colour(ground, n), before = n ? media_show::ring_colour(ground, n - 1) : ground;
        assert(bright(c) > bright(before) + 3 && bright(c) < 90);
        // The disc keeps the page's own hue: a step of a 16-bit panel must not turn a blue to a purple.
        const float turn = std::fabs(media_show::hsl(c).hue - media_show::hsl(ground).hue);
        if (ground) assert(std::min(turn, 1 - turn) < 0.03f);
        if (!ground) assert((c >> 16) == (c >> 8 & 255) && (c >> 16) == (c & 255));
      }
    }
  }
  using media_show::Scene;
  assert(media_show::scene(true, true, true, 0) == Scene::COVER && media_show::scene(false, true, true, 0) == Scene::COMING);
  assert(media_show::scene(false, true, true, media_show::COVER_WAIT_S) == Scene::BARE && media_show::scene(false, true, false, 0) == Scene::BARE);
  assert(media_show::scene(false, false, true, 0) == Scene::IDLE);
  std::printf("media_show: %d layouts, volume in the row %d, under it %d, on the card alone %d\n", checked, five, under, none);
}
