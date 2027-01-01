#pragma once
// The screen's own keyboard, planned (docs/KEYBOARD.md): a layout's keys, what a key does to what is typed, and the
// sheet a caller shows at the bottom of the glass: the field with the key that sends it, a row of suggestions, and four
// rows of keys. A long press on a letter shows its accents in a strip above it.
//
// What it knows: a layout (a table: the letters, the capitals, a page of digits and one of signs, the accents of a
// letter), and the Spec a caller hands it: the layout, the hint in the empty field, the suggestions, whether their row
// keeps its room, what the send key shows (an icon or a word), the most bytes and characters the field holds, the
// fewest it sends, and whether it shows dots for what is typed (a password). It plans rectangles, texts and the places
// a finger may hit, as the calendar card does (calendar_card.h Scene). What it does not know: LVGL, Home Assistant, who
// asked for it. keyboard_lvgl.h shows a plan on the glass and hears the finger; the caller decides what a sent text
// does and whether the keyboard stays up.
//
// Header only, and nothing in it is made unless a caller uses it: a board whose firmware has no user of the keyboard
// (the CYD, without the to-do card) carries none of it. Pure: tests/test_keyboard.cpp checks it on a PC, with a second
// layout of its own and a send key that is a word; tests/test_keyboard_glyphs.py checks that the screens' fonts have
// every character of every layout here.
#include "calendar_card.h"
#include "ui_scale.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace keyboard {
namespace cc = calendar_card;

// ---- A layout: three rows of letters (at most 10, 10 and 7 keys: the third stands between shift and backspace), the
// same number of keys on every page, and the labels of the keys that change the page. A new layout is a new table
// like qwerty() and a line in layout(); the planner and the callers stay as they are.
// The most accents a letter has: a strip of ten is as wide as the grid of ten keys under it, so it fits on every glass.
constexpr int MOST_ACCENTS = 10;
struct Accents {
  const char *key;                                        // the letter, as the lower-case page has it
  const char *lower[MOST_ACCENTS], *upper[MOST_ACCENTS];  // nullptr after the last
};

struct Layout {
  const char *name;
  uint8_t rows[3];
  const char *const *letters, *const *capitals, *const *digits, *const *signs;
  const Accents *accents;
  uint8_t accented;  // how many letters have accents
  const char *to_digits, *to_signs, *to_letters;
  bool bilingual = false;
};

inline int keys(const Layout &l) { return l.rows[0] + l.rows[1] + l.rows[2]; }

// QWERTY, with a page of digits (`123`) and one of signs (`#+=`). Every character is one the screens' text fonts have
// (packages/core.yaml, the `label` font's glyphs).
inline const Layout &qwerty() {
  static const char *const LOWER[26] = {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "a", "s", "d",
                                        "f", "g", "h", "j", "k", "l", "z", "x", "c", "v", "b", "n", "m"};
  static const char *const UPPER[26] = {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "A", "S", "D",
                                        "F", "G", "H", "J", "K", "L", "Z", "X", "C", "V", "B", "N", "M"};
  static const char *const DIGITS[26] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "/",  ":",
                                         ";", "(", ")", "€", "&", "@", ".", ",", "?", "!", "'", "\"", "+"};
  static const char *const SIGNS[26] = {"[", "]", "{", "}", "#", "%", "^", "*", "=", "_", "\\", "|", "~",
                                        "<", ">", "$", "£", "¥", "·", ".", ",", "?", "!", "'",  "°", "…"};
  static const Accents ACCENTS[] = {
      {"a", {"á", "à", "â", "ä", "ã", "å", "æ"}, {"Á", "À", "Â", "Ä", "Ã", "Å", "Æ"}},
      {"e", {"é", "è", "ê", "ë", "ę", nullptr}, {"É", "È", "Ê", "Ë", "Ę", nullptr}},
      {"i", {"í", "ì", "î", "ï", nullptr, nullptr}, {"Í", "Ì", "Î", "Ï", nullptr, nullptr}},
      {"o", {"ó", "ò", "ô", "ö", "õ", "ø"}, {"Ó", "Ò", "Ô", "Ö", "Õ", "Ø"}},
      {"u", {"ú", "ù", "û", "ü", nullptr, nullptr}, {"Ú", "Ù", "Û", "Ü", nullptr, nullptr}},
      {"c", {"ç", "ć", "č", nullptr, nullptr, nullptr}, {"Ç", "Ć", "Č", nullptr, nullptr, nullptr}},
      {"n", {"ñ", "ń", nullptr, nullptr, nullptr, nullptr}, {"Ñ", "Ń", nullptr, nullptr, nullptr, nullptr}},
      {"s", {"ß", "ś", "š", nullptr, nullptr, nullptr}, {"Ś", "Š", nullptr, nullptr, nullptr, nullptr}},
      {"y", {"ý", "ÿ", nullptr, nullptr, nullptr, nullptr}, {"Ý", "Ÿ", nullptr, nullptr, nullptr, nullptr}},
      {"z", {"ž", "ź", "ż", nullptr, nullptr, nullptr}, {"Ž", "Ź", "Ż", nullptr, nullptr, nullptr}},
      {"l", {"ł", nullptr, nullptr, nullptr, nullptr, nullptr}, {"Ł", nullptr, nullptr, nullptr, nullptr, nullptr}},
  };
  static const Layout LAYOUT{"qwerty", {10, 9, 7}, LOWER,   UPPER,
                             DIGITS,   SIGNS,      ACCENTS, uint8_t(sizeof(ACCENTS) / sizeof(*ACCENTS)),
                             "123",    "#+=",      "abc"};
  return LAYOUT;
}

// Hebrew, with all five final forms as their own keys. Compact rows fit the existing keyboard's ten-key grid.
// There is no case in Hebrew; the same table serves both shift states. The language key returns to QWERTY.
inline const Layout &hebrew() {
  static const char *const LETTERS[27] = {"ק", "ר", "א", "ט", "ו", "ן", "ם", "פ", "ץ", "ף", "ש", "ד", "ג", "כ",
                                          "ע", "י", "ח", "ל", "ך", "ת", "ז", "ס", "ב", "ה", "נ", "מ", "צ"};
  static const char *const DIGITS[27] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "/",  ":", ";",
                                         "(", ")", "₪", "&", "@", "€", ".", ",", "?", "!", "'", "\"", "+"};
  static const char *const SIGNS[27] = {"[", "]", "{", "}", "#", "%", "^", "*", "=", "_", "\\", "|", "~", "<",
                                        ">", "$", "£", "¥", "·", "°", ".", ",", "?", "!", "׳",  "״", "…"};
  static const Layout LAYOUT{"hebrew", {10, 10, 7}, LETTERS, LETTERS, DIGITS, SIGNS,
                             nullptr,  0,           "123",   "#+=",   "אבג",  true};
  return LAYOUT;
}

// The layouts the screens have, by name; none for a name it does not know.
inline const Layout *layout(const std::string &name) {
  if (name == hebrew().name) return &hebrew();
  if (name == qwerty().name) return &qwerty();
  return nullptr;
}

// ---- What a caller asks for.
struct Spec {
  const Layout *layout = nullptr;        // none: QWERTY
  std::string hint;                      // in the empty field
  std::vector<std::string> suggestions;  // above the keys, a tap on one is the caller's
  bool keep_row = false;                 // the row of suggestions keeps its room while it has none to show
  const char *send_glyph = nullptr;      // the send key: an icon of the screens' icon font ...
  std::string send_word;                 // ... or a word, which takes the place of the icon
  size_t most = 120;                     // the most bytes the field holds
  // The most characters the field holds, as Home Assistant counts a text (Python's len(): code points); 0 for none
  // beyond `most`. A text entity's `max`.
  size_t chars = 0;
  // The fewest characters the send key takes: with fewer it is faded and sends nothing, as Home Assistant's own field
  // refuses a text shorter than its `minlength`. A text entity's `min`.
  size_t least = 0;
  // The field shows a dot for every character instead of the text (a text entity in mode password).
  bool mask = false;
  // The field and its send key above the keys. Off, the sheet is the keys alone and the check key at the bottom right
  // sends: for a caller that shows the text itself (a text entity's text area). It has no close key then either, so
  // such a caller keeps the field where the keyboard takes the whole glass.
  bool field = true;
};

inline const Layout &layout_of(const Spec &k) { return k.layout ? *k.layout : qwerty(); }

// Icons the screens' fonts already carry (screen_manager/app/tile_icons.py): close, the arrows that stand for backspace
// and shift, and the check of the key that sends.
constexpr const char *I_CLOSE = "\U000F0156", *I_BACK = "\U000F004D", *I_SHIFT = "\U000F005D", *I_CHECK = "\U000F012C";
// What a masked field shows for every character: the dot a browser's password field shows.
constexpr const char *MASK = "•";

// ---- Places a finger may hit, as calendar_card's Hit. These five are the keyboard's; a caller that puts the keyboard
// into a scene of its own keeps its own kinds off them (the to-do card's run from 64 to 78 around them).
constexpr cc::HitKind KEY = cc::HitKind(69), SUGGESTION = cc::HitKind(70), SEND = cc::HitKind(71),
                      HIDE = cc::HitKind(72), PANEL = cc::HitKind(73);
// The one colour of its own, as a place in the painter's colour list: a key that is no letter (keyboard_lvgl.h paints
// it the theme's BUTTON).
constexpr uint8_t SPECIAL = 0;

// ---- What is typed.
// A key: a place on the page (0 .. keys(layout) - 1), a key of the accent strip (ACCENT + its place), or one of K_*.
// K_ENTER is the caller's: it sends what the field holds.
constexpr int K_SHIFT = -1, K_BACK = -2, K_PAGE = -3, K_SPACE = -4, K_ENTER = -5, K_SIGNS = -6, K_LANGUAGE = -7;
constexpr int ACCENT = 1000;
struct Entry {
  std::string text;
  uint8_t page = 0;   // 0 letters, 1 digits, 2 signs
  bool shift = true;  // the next letter is a capital
  bool latin = false;
  int accents = -1;  // the letter key whose accents show, or none
  // Where what is typed goes, and what backspace erases before: a byte offset into `text`, at the start of a character.
  // reset() puts it at the end; a caller that shows the text itself may put it elsewhere (place()).
  size_t at = 0;
};

inline const Layout &active_layout(const Spec &k, const Entry &e) {
  const Layout &base = layout_of(k);
  return base.bilingual && e.latin ? qwerty() : base;
}

inline const char *const *page_keys(const Layout &l, uint8_t page, bool shift) {
  return page == 1 ? l.digits : page == 2 ? l.signs : shift ? l.capitals : l.letters;
}

// The accents of a letter key, at most MOST_ACCENTS; none for a key that has none.
inline std::vector<const char *> accents_of(const Layout &l, int key, bool shift) {
  std::vector<const char *> out;
  if (key < 0 || key >= keys(l)) return out;
  const char *base = l.letters[key];
  for (int i = 0; i < l.accented; ++i)
    if (!std::strcmp(l.accents[i].key, base))
      for (const char *a : shift ? l.accents[i].upper : l.accents[i].lower)
        if (a) out.push_back(a);
  return out;
}

// The cursor, inside the text and at the start of a character, whatever a caller did to the entry.
inline size_t caret(const Entry &e) {
  size_t at = std::min(e.at, e.text.size());
  while (at > 0 && at < e.text.size() && (static_cast<unsigned char>(e.text[at]) & 0xC0) == 0x80) --at;
  return at;
}

// Puts the cursor at a byte offset (a finger in the caller's text), on the start of the character there.
inline void place(Entry &e, size_t at) {
  e.at = at;
  e.at = caret(e);
  e.accents = -1;
}

// Erases the character before the cursor.
inline void erase_last(Entry &e) {
  size_t at = caret(e);
  if (at == 0) return;
  size_t from = at - 1;
  while (from > 0 && (static_cast<unsigned char>(e.text[from]) & 0xC0) == 0x80) --from;
  e.text.erase(from, at - from);
  e.at = from;
}

// The characters of a text as Home Assistant counts them (code points): every byte that does not continue one.
inline size_t characters(const std::string &text) {
  size_t n = 0;
  for (unsigned char c : text) n += (c & 0xC0) != 0x80;
  return n;
}

// The byte offset after the first `n` characters of a text.
inline size_t after_chars(const std::string &text, size_t n) {
  size_t at = 0;
  while (at < text.size() && n) {
    ++at;
    while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80) ++at;
    --n;
  }
  return at;
}

// What a field shows of a text: the text, or a dot for every character of it.
inline std::string shown_text(const std::string &text, bool mask) {
  if (!mask) return text;
  std::string dots;
  for (size_t i = characters(text); i > 0; --i) dots += MASK;
  return dots;
}

// Whether the send key takes what the field holds: at least `least` characters.
inline bool sendable(const Entry &e, const Spec &k) { return characters(e.text) >= k.least; }
inline void type(Entry &e, const char *s, const Spec &k) {
  const std::string add = s ? s : "";
  if (add.empty() || e.text.size() + add.size() > k.most) return;
  if (k.chars && characters(e.text) + characters(add) > k.chars) return;
  const size_t at = caret(e);
  // No space at the start, and none beside another.
  if (add == " " && (at == 0 || e.text[at - 1] == ' ' || (at < e.text.size() && e.text[at] == ' '))) return;
  e.text.insert(at, add);
  e.at = at + add.size();
  e.shift = false;
}

inline void press(Entry &e, int key, const Spec &k) {
  if (key == K_LANGUAGE && layout_of(k).bilingual) {
    e.latin = !e.latin;
    e.page = 0;
    e.shift = e.text.empty();
    e.accents = -1;
    return;
  }
  const Layout &l = active_layout(k, e);
  if (key >= ACCENT) {
    const auto strip = accents_of(l, e.accents, e.shift);
    if (size_t(key - ACCENT) < strip.size()) type(e, strip[key - ACCENT], k);
    e.accents = -1;
    return;
  }
  e.accents = -1;
  if (key >= 0 && key < keys(l)) {
    type(e, page_keys(l, e.page, e.shift)[key], k);
    return;
  }
  if (key == K_SHIFT) e.shift = !e.shift;
  else if (key == K_BACK) {
    erase_last(e);
    if (e.text.empty() && e.page == 0) e.shift = true;
  } else if (key == K_PAGE) {
    e.page = e.page ? 0 : 1;
  } else if (key == K_SIGNS) {
    e.page = e.page == 2 ? 1 : 2;
  } else if (key == K_SPACE) type(e, " ", k);
}

// A long press on a letter that has accents shows them; anything else is the key itself.
inline bool hold(Entry &e, int key, const Spec &k) {
  if (e.page != 0 || accents_of(active_layout(k, e), key, e.shift).empty()) return false;
  e.accents = key;
  return true;
}

// A tap on the sheet beside an open accent strip (a key under it, backspace, the field): the strip closes, and the tap
// types and erases nothing. Returns whether a strip was open.
inline bool close_accents(Entry &e) {
  const bool open = e.accents >= 0;
  e.accents = -1;
  return open;
}

// A new entry, empty or with a text to change (a rename, a text entity's value): what is typed goes at its end.
inline void reset(Entry &e, const std::string &text = "") {
  e = Entry();
  e.text = text;
  e.at = text.size();
  e.shift = text.empty();
}

// What the field holds, ready to send: no space at either end.
inline std::string typed(const Entry &e) {
  size_t a = 0, b = e.text.size();
  while (a < b && e.text[a] == ' ') ++a;
  while (b > a && e.text[b - 1] == ' ') --b;
  return e.text.substr(a, b - a);
}

// ---- The plan.
namespace draw {
inline void box(cc::Scene &s, int x, int y, int w, int h, int radius, cc::Paint p) {
  cc::Box b;
  b.x = x;
  b.y = y;
  b.w = w;
  b.h = h;
  b.radius = radius;
  b.paint = p;
  s.boxes.push_back(b);
}

inline void framed(cc::Scene &s, int x, int y, int w, int h, int radius, cc::Paint p, cc::Paint line) {
  cc::Box b;
  b.x = x;
  b.y = y;
  b.w = w;
  b.h = h;
  b.radius = radius;
  b.paint = p;
  b.border = 1;
  b.line = line;
  s.boxes.push_back(b);
}

inline void words(cc::Scene &s, const cc::Measure &m, int x, int y, int w, cc::Face f, cc::Paint p,
                  const std::string &text, cc::Align align = cc::LEFT) {
  if (w <= 0) return;
  cc::Text t;
  t.x = x;
  t.y = y;
  t.w = w;
  t.face = f;
  t.paint = p;
  t.align = align;
  t.s = cc::fit(m, f, text, w);
  s.texts.push_back(std::move(t));
}

// A glyph or a short label centred in a box.
inline void glyph(cc::Scene &s, const cc::Measure &m, int x, int y, int w, int h, cc::Face f, cc::Paint p,
                  const char *g) {
  cc::Text t;
  t.x = x;
  t.y = y + (h - cc::L(m, f)) / 2;
  t.w = w;
  t.face = f;
  t.paint = p;
  t.align = cc::CENTRE;
  t.s = g;
  s.texts.push_back(std::move(t));
}

inline void hit(cc::Scene &s, int x, int y, int w, int h, cc::HitKind kind, int arg = 0) {
  cc::Hit a;
  a.x = x;
  a.y = y;
  a.w = w;
  a.h = h;
  a.kind = kind;
  a.arg = arg;
  s.hits.push_back(a);
}

inline void round_key(cc::Scene &s, const cc::Measure &m, int x, int y, int d, const char *g, cc::HitKind kind,
                      cc::Paint ground, cc::Paint ink) {
  box(s, x, y, d, d, d / 2, ground);
  glyph(s, m, x, y, d, d, cc::ICON, ink, g);
  hit(s, x, y, d, d, kind);
}
}  // namespace draw

// The keyboard's sheet at the bottom of a glass of `W` x `H`, never above `top`: the field with the key that sends it,
// the suggestions, and four rows of keys. Never wider than two hands need; a key never taller than 9 mm. On glass too
// short for keys a finger can hit below `top` it takes the whole glass (`whole`), with a key that puts it away.
// Returns where the sheet begins.
// Coordinates of the insertion boundaries, in logical character order, measured from the same origin as the ink.
// The painter can supply its BiDi mapping; a plain native plan or a non-BiDi screen keeps the old LTR measurement.
using CaretMap = std::function<std::vector<int>(cc::Face, const std::string &)>;
inline std::vector<int> caret_positions(cc::Face f, const std::string &s, const CaretMap &map = {}) {
  if (map) {
    auto positions = map(f, s);
    if (positions.size() == characters(s) + 1) return positions;
  }
  return {};  // non-BiDi: keep the original prefix measurement, without a per-character allocation
}

inline int caret_x(const cc::Measure &m, cc::Face f, const std::string &s, size_t index,
                   const std::vector<int> &positions) {
  if (index < positions.size()) return positions[index];
  return index ? m.width(f, s.substr(0, after_chars(s, index))) : 0;
}

struct Place {
  int top = 0;
  bool whole = false;
};

// Where the parts of the sheet stand, worked out before anything is drawn.
struct Sheet {
  int x, y, w, h;                 // the sheet, a card that floats or the foot of the glass
  bool whole, floats;             // it has the whole glass; it is narrower than the glass
  int left, inner;                // its room between the edges
  int gap, field;                 // between two keys; the field's height (0 without one)
  int field_y, chips_y, chips_h;  // the suggestions' row (0 high without one)
  int keys_y, key_w, key_h;       // the first row of keys and one key of ten

  int right() const { return left + inner; }
  int step() const { return key_w + gap; }
  int row_y(int row) const { return keys_y + row * (key_h + gap); }
  int wide() const { return 2 * key_w + gap; }        // the keys at the ends of the last row
  int side() const { return (3 * key_w + gap) / 2; }  // shift and backspace
  // The first two rows stand on a grid of ten keys, a shorter one in its middle; the third between shift and backspace.
  int row_x(const Layout &lay, int row) const {
    const int n = lay.rows[row];
    if (row < 2) return left + (10 - n) * step() / 2;
    return left + side() + gap + ((inner - 2 * side() - 2 * gap) - (n * step() - gap)) / 2;
  }
};

inline Sheet sheet_for(int W, int H, int top, const Spec &k) {
  Sheet a{};
  const int edge = ui::px(10), margin = ui::px(16), least_key = ui::mm(7);
  const int g = a.gap = std::max(3, ui::px(6));
  a.w = std::min(W, ui::mm(165));
  if (W - a.w < ui::mm(24)) a.w = W;
  a.floats = a.w < W;
  a.field = k.field ? ui::touch_min() : 0;
  // Without the field the keys begin at the top of the sheet: its height and the gaps around it go.
  const int around = 2 * edge + a.field + (k.field ? 5 * g : 3 * g + g / 2);
  a.whole = H - top - (a.floats ? margin : 0) < around + 4 * least_key;
  const int room = (a.whole ? H : H - top - (a.floats ? margin : 0)) - around;
  // The row of suggestions keeps its room while the caller says so, also when it has none to show: the keys never
  // move under a finger that is typing.
  int chips = ui::mm(6) + g;
  if ((k.suggestions.empty() && !k.keep_row) || (room - chips) / 4 < ui::mm(13) / 2) chips = 0;
  a.chips_h = chips ? chips - g : 0;
  a.key_h = std::max(ui::px(20), std::min(ui::mm(9), (room - chips) / 4));
  a.h = a.whole ? H : around + chips + 4 * a.key_h;
  a.x = (W - a.w) / 2;
  a.y = a.whole ? 0 : H - a.h - (a.floats ? margin : 0);
  a.left = a.x + edge;
  a.inner = a.w - 2 * edge;
  a.key_w = (a.inner - 9 * g) / 10;
  a.field_y = a.y + edge;
  a.chips_y = a.field_y + (k.field ? a.field + g : 0);
  a.keys_y = a.field_y + (k.field ? a.field + g + g / 2 : 0) + chips;
  // On the whole glass the keys stand at its bottom, where the thumbs are.
  if (a.whole) {
    a.keys_y = std::max(a.keys_y, H - edge - 4 * a.key_h - 3 * g);
    a.x = 0;
    a.w = W;
  }
  return a;
}

// The end of a text that is as wide as `room`: what is typed last stays in view.
inline std::string tail_of(const cc::Measure &m, std::string text, int room) {
  while (!text.empty() && m.width(cc::CONTROL, text) > room) {
    const auto lead = static_cast<unsigned char>(text[0]);
    text.erase(0, lead < 0xC0 ? 1 : lead < 0xE0 ? 2 : 3);
  }
  return text;
}

// Draws the sheet's parts into the scene.
struct Drawer {
  cc::Scene &s;
  const cc::Measure &m;
  const Sheet &a;
  const Entry &e;
  const Spec &k;
  const CaretMap &map;
  const Layout &lay = active_layout(k, e);
  const bool ready = sendable(e, k);
  const cc::Face letter =
      a.key_h >= 2 * cc::L(m, cc::HEADLINE) - ui::px(8) && a.key_w >= ui::mm(11) ? cc::HEADLINE : cc::CONTROL;
  const cc::Paint special = cc::cal(cc::CAL_KEY, SPECIAL);

  int in_middle(int height, cc::Face face) const { return (height - cc::L(m, face)) / 2; }
  // A tap on the sheet beside everything else: it goes no further.
  void sheet_takes_taps() { draw::hit(s, a.x, a.y, a.w, a.h, PANEL); }

  void ground() {
    if (a.whole) draw::box(s, a.x, a.y, a.w, a.h, 0, {cc::CARD});
    else draw::framed(s, a.x, a.y, a.w, a.h, a.floats ? ui::px(20) : 0, {cc::CARD}, {cc::GRID});
    sheet_takes_taps();
  }

  // The field, the key that puts the keyboard away where it covers the caller's own, and the key that sends: round
  // with an icon, or as wide as its word.
  void field() {
    const int y = a.field_y, h = a.field, away = a.whole ? h + a.gap : 0;
    if (a.whole) draw::round_key(s, m, a.left, y, h, I_CLOSE, HIDE, {cc::TRACK}, {cc::INK});
    const int send = k.send_word.empty() ? h : std::max(h, m.width(cc::LABEL, k.send_word) + 2 * ui::px(16));
    const int x = a.left + away, w = a.inner - send - a.gap - away;
    draw::box(s, x, y, w, h, h / 2, {cc::TRACK});
    typed(x + ui::px(16), y + in_middle(h, cc::CONTROL), w - 2 * ui::px(16));
    send_key(a.right() - send, y, send, h);
  }
  // What is typed and the cursor in it, or the hint. A masked field shows a dot for each character.
  void typed(int x, int y, int w) {
    if (e.text.empty()) draw::words(s, m, x + ui::px(6), y, w, cc::CONTROL, {cc::SUBTLE}, k.hint);
    const std::string shown = tail_of(m, shown_text(e.text, k.mask), w - ui::px(4));
    if (!shown.empty()) {
      cc::Text t;
      t.x = x;
      t.y = y;
      t.w = w;
      t.face = cc::CONTROL;
      t.paint = {cc::INK};
      t.s = shown;
      s.texts.push_back(std::move(t));
    }
    // The cursor where what is typed goes: after the characters before it that are in view.
    const size_t before = characters(e.text.substr(0, caret(e))), hidden = characters(e.text) - characters(shown);
    const auto positions = caret_positions(cc::CONTROL, shown, map);
    const size_t visible = before > hidden ? before - hidden : 0;
    draw::box(s, x + caret_x(m, cc::CONTROL, shown, visible, positions) + ui::px(2), y, std::max(2, ui::px(2)),
              cc::L(m, cc::CONTROL), 1, {cc::ACCENT});
  }
  // Too short to send: the key is faded, as the check key at the bottom right is.
  void send_key(int x, int y, int w, int h) {
    const cc::Paint ground{ready ? cc::ACCENT : cc::TRACK}, ink{ready ? cc::ON_NOW : cc::SUBTLE};
    if (k.send_word.empty())
      return draw::round_key(s, m, x, y, h, k.send_glyph ? k.send_glyph : I_CHECK, SEND, ground, ink);
    draw::box(s, x, y, w, h, h / 2, ground);
    draw::words(s, m, x + ui::px(8), y + in_middle(h, cc::LABEL), w - ui::px(16), cc::LABEL, ink, k.send_word,
                cc::CENTRE);
    draw::hit(s, x, y, w, h, SEND);
  }

  void suggestions() {
    const int y = a.chips_y, h = a.chips_h;
    int x = a.left;
    for (size_t i = 0; i < k.suggestions.size(); ++i) {
      const int w = m.width(cc::SMALL, k.suggestions[i]) + 2 * ui::px(14);
      if (x + w > a.right()) break;
      draw::framed(s, x, y, w, h, h / 2, {cc::CARD}, {cc::GRID});
      draw::words(s, m, x, y + in_middle(h, cc::SMALL), w, cc::SMALL, {cc::INK}, k.suggestions[i], cc::CENTRE);
      draw::hit(s, x, y - a.gap / 2, w, h + a.gap, SUGGESTION, int(i));
      x += w + a.gap;
    }
  }

  struct Look {
    bool icon = false;
    cc::Paint ground{cc::TRACK}, ink{cc::INK};
  };
  void key(int x, int row, int w, const char *label, int code, const Look &look) {
    const int y = a.row_y(row), g = a.gap;
    draw::box(s, x, y, w, a.key_h, ui::px(8), look.ground);
    if (label && *label) draw::glyph(s, m, x, y, w, a.key_h, look.icon ? cc::ICON : letter, look.ink, label);
    // A key's place reaches into the gaps around it, so no touch falls between two keys.
    draw::hit(s, x - g / 2, y - g / 2, w + g, a.key_h + g, KEY, code);
  }
  void letters(int row) {
    const char *const *keys = page_keys(lay, e.page, e.shift);
    const int first = first_of(row), x = a.row_x(lay, row);
    for (int i = 0; i < lay.rows[row]; ++i) key(x + i * a.step(), row, a.key_w, keys[first + i], first + i, {});
  }
  int first_of(int row) const { return (row > 0 ? lay.rows[0] : 0) + (row > 1 ? lay.rows[1] : 0); }

  void keys() {
    letters(0);
    letters(1);
    const int side = a.side(), wide = a.wide(), g = a.gap;
    if (!e.page && lay.bilingual) key(a.left, 2, side, lay.to_signs, K_SIGNS, {false, special});
    else if (e.page) key(a.left, 2, side, e.page == 1 ? lay.to_signs : lay.to_digits, K_SIGNS, {false, special});
    else key(a.left, 2, side, I_SHIFT, K_SHIFT, {true, e.shift ? cc::Paint{cc::ACCENT_TINT} : special});
    letters(2);
    key(a.right() - side, 2, side, I_BACK, K_BACK, {true, special});
    key(a.left, 3, wide, e.page ? lay.to_letters : lay.to_digits, K_PAGE, {false, special});
    int space = a.left + wide + g;
    if (layout_of(k).bilingual) {
      key(space, 3, wide, e.latin ? "אבג" : "ABC", K_LANGUAGE, {false, special});
      space += wide + g;
    }
    key(space, 3, a.right() - wide - g - space, "", K_SPACE, {});
    key(a.right() - wide, 3, wide, I_CHECK, K_ENTER, {true, special, {ready ? cc::INK : cc::SUBTLE}});
  }

  // A letter's accents, in a strip above it: a tap takes one, a tap anywhere else on the sheet closes it (PANEL,
  // close_accents). The strip is the layer above (Scene::lift): the letters of the keys under it are not drawn through.
  void accents() {
    const auto strip = accents_of(lay, e.accents, e.shift);
    if (e.page || strip.empty()) return;
    const int row = e.accents < first_of(1) ? 0 : e.accents < first_of(2) ? 1 : 2, g = a.gap;
    const int n = int(strip.size()), w = n * a.key_w + 2 * g, h = a.key_h + 2 * g;
    const int over = a.row_x(lay, row) + (e.accents - first_of(row)) * a.step();
    const int x = std::min(a.right() - w, std::max(a.left, over - g)), y = a.row_y(row) - h - g / 2;
    sheet_takes_taps();  // a tap beside the strip takes no key under it
    s.lift();
    // Its line is a key's rim on a glass of ink, where the strip's paper is no shape on the card's paper without it.
    cc::Box b;
    b.x = x;
    b.y = y;
    b.w = w;
    b.h = h;
    b.radius = ui::px(8) + g;
    b.paint = {cc::RAISED};
    b.border = 1;
    b.line = {cc::RAISED_LINE};
    b.rim = true;
    s.boxes.push_back(b);
    for (int i = 0; i < n; ++i) {
      const int at = x + g + i * a.key_w;
      if (i == 0) draw::box(s, at, y + g, a.key_w, a.key_h, ui::px(8), {cc::ACCENT});
      draw::glyph(s, m, at, y + g, a.key_w, a.key_h, letter, {i == 0 ? cc::ON_NOW : cc::INK}, strip[i]);
      draw::hit(s, at, y, a.key_w, h, KEY, ACCENT + i);
    }
  }
};

inline Place plan(cc::Scene &s, const cc::Measure &m, int W, int H, int top, const Entry &e, const Spec &k,
                  const CaretMap &map = {}) {
  const Sheet a = sheet_for(W, H, top, k);
  Drawer d{s, m, a, e, k, map};
  d.ground();
  if (k.field) d.field();
  if (a.chips_h) d.suggestions();
  d.keys();
  d.accents();
  return {a.y, a.whole};
}

}  // namespace keyboard
