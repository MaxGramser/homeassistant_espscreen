#pragma once
// A player's cover tile grown large (a 10-inch panel's tile over most of its page): where its parts go. Pure
// arithmetic, free of LVGL and ESPHome, so tests/test_media_large.cpp checks every size on a PC; media_large_lvgl.h
// draws it, web/src/model/media-large.ts ports it for the editor's mockup (tests/test_editor_parity.py compares them).
//
// A tile that shows its album cover over the whole card keeps the picture free: what it says stands at the corners, as
// on the media screensaver. The speaker at the top left, the volume at the top right, the track at the bottom left, the
// playback keys at the bottom right and the track's bar along the foot. Before, the tall card's recipe ran on: small
// words halfway the left side, a volume as high as the glass and the cover dimmed to a third.
//
// What it does not know: which keys a player has (tile_controls.h), and how the cover gets its shade
// (tile_picture.h WORDS, picture_paint.py).
#include <algorithm>
#include "media_card.h"

namespace media_large {
using media_card::Rect;

// From this size, in millimetres of the card's own box, on every board: three cells of three on a 10-inch and on a
// 7-inch, never on a 5-inch or smaller. Under it the tall card's recipe reads well.
constexpr int MIN_W_MM = 100, MIN_H_MM = 55;
inline bool shown(int card_w, int card_h, int min_w, int min_h) { return card_w >= min_w && card_h >= min_h; }

struct Metrics {
  int width = 0, height = 0;         // the card's content
  int margin = 0;                    // from the content's edges: 4 mm of the card, less its padding
  int gap = 0;                       // between two keys
  int space = 0;                     // between the words and the keys, and over the bar (3 mm)
  int key = 0, play = 0, bar = 0;    // a key, the play key, the bar's height
  int icon = 0, name_h = 0;          // the speaker's icon and name
  int line_h = 0;                    // the line under the speaker's name, 0 for none
  int title_h = 0, artist_h = 0;     // one line of each
  int keys = 0, primary = -1;        // how many playback keys, and which is the play key
  bool volume = false;               // the two volume keys
};
struct Layout {
  Rect icon, name, line, title, artist, bar, minus, plus;
  Rect keys[3];
  int words_w = 0;                   // the room a title has beside the keys
};
// `lines` the lines the title takes (1 or 2), `artist` whether there is an artist line.
inline Layout layout(const Metrics &m, int lines, bool artist) {
  Layout l;
  const int x = m.margin, w = std::max(1, m.width - 2 * m.margin), top = m.margin, bottom = m.height - m.margin;
  l.bar = {x, bottom - m.bar, w, m.bar};
  const int foot = l.bar.y - m.space;
  int row = 0;
  for (int n = 0; n < m.keys; ++n) row += (n == m.primary ? m.play : m.key) + (n ? m.gap : 0);
  int kx = x + w - row;
  const int tallest = m.primary >= 0 ? m.play : m.key;
  for (int n = 0; n < m.keys; ++n) {
    const int side = n == m.primary ? m.play : m.key;
    l.keys[n] = {kx, foot - tallest + (tallest - side) / 2, side, side};
    kx += side + m.gap;
  }
  l.words_w = std::max(1, w - (row ? row + 2 * m.space : 0));
  const int artist_h = artist ? m.artist_h : 0;
  l.artist = {x, foot - artist_h, l.words_w, artist_h};
  l.title = {x, l.artist.y - lines * m.title_h, l.words_w, lines * m.title_h};
  int head_w = w;
  if (m.volume) {
    l.plus = {x + w - m.key, top, m.key, m.key};
    l.minus = {l.plus.x - m.gap - m.key, top, m.key, m.key};
    head_w = l.minus.x - m.space - x;
  }
  // The speaker's icon and name on one line; beside the volume keys in their middle.
  const int lines_h = m.name_h + m.line_h, head = std::max({m.icon, lines_h, m.volume ? m.key : 0});
  l.icon = {x, top + (head - m.icon) / 2, m.icon, m.icon};
  const int name_x = x + m.icon + m.gap / 2;
  l.name = {name_x, top + (head - lines_h) / 2, std::max(1, x + head_w - name_x), m.name_h};
  l.line = {name_x, l.name.bottom(), l.name.w, m.line_h};
  return l;
}
}  // namespace media_large
