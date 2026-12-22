// The doorbell on the glass (module doorbell, tier full; docs/DOORBELL.md): someone rings, the screen wakes, chimes and
// opens the doorbell's camera full screen, live with its sound. What the module's header promises, on the camera full
// view of runtime_tiles.h (camera_open), which builds the view and streams it; this file gives it the doorbell's parts.
//
// The view: the doorbell's disc where the back key stands, its name and how long ago it rang beside it, the close key
// at the right; the picture in the room under that bar, beside the keys on glass lying down and above them on glass
// that is square or stands up. The keys: Door when the ring has one (doorbell_door.h: two taps open its lock or its
// action, which ESP Screens performs), Talk where the screen has a microphone and Home Assistant has two-way audio for
// the camera (the op's `tk`, talk_uplink.h: a tap turns it on, a tap off) and Sound where it has a speaker (hw::caps);
// one above the other beside the picture, or side by side under it. Nothing of LVGL lies over that room: a live picture
// is written to the glass past LVGL (live_view.h), so a key over it would be painted over 15 times a second.
//
// A ring stays open while someone looks: the first touch says "answered" (ESP Screens then closes it on the other
// screens), and it closes ANSWERED_MS after the last touch or ring. Nobody touched it: it closes the ring's timeout
// after the last ring and says "missed", and the top bar shows the ring until someone opens it again.
//
// Compiled on its own, as module_vacuum_tile.cpp is: on Xtensa the literal pool of one object file must stay within
// reach of all of its code, and the full tier holds S3 boards too.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#ifdef SD_MOD_DOORBELL
#include <cmath>
#include <vector>
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "runtime_tiles.h"
#include "module_doorbell.h"
#include "doorbell_door.h"
#include "doorbell_ring.h"
#include "hw.h"
#include "plugin_host.h"
#include "settings_screen.h"
#include "talk_uplink.h"
#include "kept_sound.h"
#ifdef USE_SPEAKER
#include "plugin_sound.h"
#include "roomy.h"
#endif

namespace runtime_tiles {
namespace doorbell {

std::function<void(const std::string &, const std::string &)> report;

namespace {
const char *const TAG = "doorbell";
const char *const DOORBELL = "\U000F12E6", *const CLOSE = "\U000F0156", *const SOUND = "\U000F057E",
                  *const SILENT = "\U000F0581";
const char *const MICROPHONE = "\U000F036C";
// Nobody touched it: it closes the ring's timeout after the last ring (the event's, a minute unless it says). Someone
// did: five minutes after the last touch or ring, as a battery doorbell stops streaming after a few minutes anyway.
constexpr uint32_t ANSWERED_MS = 300000;
uint32_t untouched_ms = doorbell_ring::untouched_ms(0);
// The ring around the disc while it rings.
constexpr uint32_t RINGING_MS = 15000;
// Talk turns itself off after a minute without a voice, and a key that could not connect says so for a moment.
constexpr uint32_t TALK_SILENT_MS = 60000, TALK_SAID_MS = 3000;
// The ring's claim on speaker and microphone, for as long as the ring is up (audio_owner.h).
constexpr uint32_t CLAIM_ID = 77;

struct Ring {
  std::string camera, name, key;
  uint32_t rang = 0;  // unix time, 0 when the app did not say
  unsigned door = 0;  // the op's `d` (doorbell_door::kind_of)
  std::string door_state;
  bool quiet = false;  // its view opens with Sound off (the automation's `sound: false`)
  std::string link;    // the stream the app made for this screen as the event came (the op's `l`), or empty
  std::string talk;    // where this screen sends its voice (the op's `tk`), or empty: no Talk key
};

Ring now_ring, last_ring;  // the ring on the glass, and the last one this screen showed (the top bar opens it again)
bool active = false, touched = false, ended = false;
uint32_t ring_ms = 0, touch_ms = 0;
live_view::Rect room{};
lv_obj_t *disc = nullptr, *halo = nullptr, *note = nullptr, *sound_key = nullptr, *sound_icon = nullptr,
         *sound_text = nullptr;
std::string note_said;
// The door key of the ring on the glass, and what it shows now (painted again only when that changes).
doorbell_door::Door door;
lv_obj_t *door_key = nullptr, *door_icon = nullptr, *door_text = nullptr, *door_line = nullptr;
doorbell_door::Look door_shown{};
std::string door_line_said;
// Where pill() put the door key's word: its left, and its top with a line under it and without one, so a new line
// moves it up or down and never sideways.
int door_word_x = 0, door_word_top = 0, door_word_alone = 0;
// The Talk key (talk_uplink.h), what it shows now, and the voice's bars at its end while it talks.
constexpr int TALK_BARS = 5;
lv_obj_t *talk_key = nullptr, *talk_icon = nullptr, *talk_text = nullptr, *talk_line = nullptr,
         *talk_bars[TALK_BARS] = {};
// Whether the bars fit beside the words: on a narrow key (three side by side on a glass standing up) the blue key and
// its words say it alone.
bool talk_bars_fit = false;
lv_timer_t *talk_timer = nullptr;
talk_uplink::State talk_shown = talk_uplink::State::OFF;
int talk_bar_h = 0;
uint32_t talk_said_ms = 0;
talk_uplink::State talk_said = talk_uplink::State::OFF;

void say(const char *what) {
  ESP_LOGI(TAG, "%s (%s)", what, now_ring.camera.c_str());
  if (report) report(what, now_ring.key);
}

// A finger on the view: the first says the ring is answered, every one keeps it open.
void touch() {
  touch_ms = esphome::millis();
  if (!active || touched) return;
  touched = true;
  say("answered");
}

// ---- The chime: two notes of a door chime, a bell's partials dying away, made once at 16 kHz ----
#ifdef USE_SPEAKER
esphome::speaker::Speaker *speaker = nullptr;
tessera::SoundPlayer player;
tessera::Sound chime_sound;
// In PSRAM (roomy.h): 60 KB, made at the first ring, when a full screen may have no block that large inside the chip. A
// plain vector there aborted a Tab5 with nine plugins and six pages at its first ring (TR-YVP7YV, 2026-10-25). Only the
// sound player reads it, through the speaker's copy.
roomy::List<int16_t> chime_samples;

void make_chime() {
  constexpr int RATE = 16000;
  constexpr float LENGTH = 1.9f, SECOND = 0.55f, DECAY = 0.42f, ATTACK = 0.006f;
  constexpr float NOTES[2] = {659.25f, 523.25f};  // E5, then C5
  constexpr float PARTIALS[3][2] = {{1.0f, 1.0f}, {2.0f, 0.32f}, {3.0f, 0.1f}};
  chime_samples.assign(static_cast<size_t>(LENGTH * RATE), 0);
  for (size_t i = 0; i < chime_samples.size(); ++i) {
    const float t = static_cast<float>(i) / RATE;
    float sum = 0;
    for (int n = 0; n < 2; ++n) {
      const float u = t - n * SECOND;
      if (u < 0) continue;
      const float envelope = std::min(1.0f, u / ATTACK) * std::exp(-u / DECAY);
      for (const auto &p : PARTIALS)
        sum += p[1] * envelope * std::sin(2.0f * static_cast<float>(M_PI) * NOTES[n] * p[0] * u);
    }
    chime_samples[i] = static_cast<int16_t>(std::max(-1.0f, std::min(1.0f, sum * 0.33f)) * 32767.0f);
  }
  chime_sound.data = reinterpret_cast<const uint8_t *>(chime_samples.data());
  chime_sound.length = chime_samples.size() * sizeof(int16_t);
  chime_sound.rate = RATE;
  chime_sound.channels = 1;
}
#endif

// The chime chosen in the app (docs/SOUNDS.md): the ring's `ch`, a file kept by its name (kept_sound.h). A ring waits
// at most kept_sound::WAIT_MS for a file it does not have yet (`chime_due`), then chimes with the screen's own.
std::string chime_link;
uint32_t chime_due = 0;
#ifdef USE_SPEAKER
kept_sound::Kept chosen_chime("chime");
#endif

void chime_now() {
#ifdef USE_SPEAKER
  chime_due = 0;
  if (!speaker || kept_sound::silent(chime_link)) return;
  if (!chime_link.empty() && chosen_chime.has(chime_link)) {
    player.play(chosen_chime.sound());
    return;
  }
  if (chime_samples.empty()) make_chime();
  player.play(chime_sound);
#endif
}

void chime() {
#ifdef USE_SPEAKER
  if (!chime_link.empty() && !kept_sound::silent(chime_link) && !chosen_chime.has(chime_link)) {
    chosen_chime.want(chime_link, []() {
      if (player.playing(chosen_chime.sound())) player.stop();
    });
    if (chosen_chime.waiting(esphome::millis())) {
      chime_due = esphome::millis() | 1;  // it chimes as the file comes, or without it
      return;
    }
  }
  chime_now();
#endif
}

// ---- The view's parts ----
const lv_font_t *title_font() { return watch_font ? watch_font : detail_font; }

// Where everything goes, from the bar's sizes (detail_bar) and the glass: the picture as large as a doorbell's 4:3
// picture can be beside the keys on glass lying down, and over them on glass that is square or stands up.
struct Plan {
  live_view::Rect picture;
  int keys_x, keys_y, keys_w, key_h, gap;
  bool column;  // the keys one above the other beside the picture, else side by side under it
};

Plan plan() {
  const auto m = detail_bar::metrics();
  const int w = overlay_card::screen_width(), h = overlay_card::screen_height();
  const int top = detail_bar::bottom() + m.gap, key_h = std::max(ui::touch_min(), m.key * 135 / 100);
  Plan p{};
  p.key_h = key_h;
  p.gap = m.gap;
  p.column = w * 10 > h * 12;
  if (p.column) {
    const int high = h - top - m.y;
    int wide = high * 4 / 3, column = w - 3 * m.x - wide;
    if (column < m.key * 4) {
      column = m.key * 4;
      wide = w - 3 * m.x - column;
    }
    p.picture = {m.x, top, wide, high};
    p.keys_x = 2 * m.x + wide;
    p.keys_w = column;
  } else {
    p.picture = {m.x, top, w - 2 * m.x, h - top - m.y - m.gap - key_h};
    p.keys_x = m.x;
    p.keys_w = w - 2 * m.x;
  }
  p.keys_y = h - m.y - key_h;
  return p;
}

// Key `i` of `n`, the first at the top of the column or at the left of the row, the last (Sound) where it always stood.
live_view::Rect slot(const Plan &p, int i, int n) {
  if (p.column) return {p.keys_x, p.keys_y - (n - 1 - i) * (p.key_h + p.gap), p.keys_w, p.key_h};
  const int each = std::max(1, (p.keys_w - (n - 1) * p.gap) / n);
  return {p.keys_x + i * (each + p.gap), p.keys_y, each, p.key_h};
}

void paint_sound() {
  if (!sound_key) return;
  const bool on = !camera_muted;
  lv_obj_set_style_bg_color(sound_key, theme::color(on ? theme::ACCENT : theme::CAMERA_TRACK), 0);
  lv_obj_set_style_bg_color(sound_key, theme::color(on ? theme::ACCENT_PRESSED : theme::KEY_PRESSED), LV_STATE_PRESSED);
  lv_label_set_text(sound_icon, on ? SOUND : SILENT);
  lv_label_set_text(sound_text,
                    screen_text::tr(on ? screen_text::txt::doorbell_sound_on : screen_text::txt::doorbell_sound_off));
}

// Where a key's word starts: its glyph a padding in from the left, the word a quarter of the key's height after it.
int word_at(int key_h) {
  const int glyph = mini_icon_font ? lv_font_get_line_height(mini_icon_font) : key_h / 2;
  return key_h * 42 / 100 + glyph + key_h / 4;
}

// The tops of a key's word and of the line under it, the two on the key's middle a little apart; and the word's top
// alone.
struct Rows {
  int top, line, alone;
};

Rows two_rows(int key_h) {
  const lv_font_t *word = title_font();
  const int high = word ? lv_font_get_line_height(word) : key_h / 3;
  const int low = detail_font ? lv_font_get_line_height(detail_font) : high / 2, gap = std::max(1, low / 6);
  const int top = (key_h - high - gap - low) / 2;
  return {top, top + high + gap, (key_h - high) / 2};
}

// A key of the view: a pill as wide as its place, its glyph and its word at the left, as the keys of a card are; with
// `line`, a smaller line under the word (the door's state, Talk's "Coming soon").
lv_obj_t *pill(lv_obj_t *root, const live_view::Rect &at, lv_obj_t *&icon, lv_obj_t *&text, lv_obj_t **line = nullptr) {
  auto *key = kit::box(root, {.at = at, .radius = kit::ROUND});
  lv_obj_set_style_bg_opa(key, LV_OPA_COVER, 0);
  lv_obj_add_flag(key, LV_OBJ_FLAG_CLICKABLE);
  kit::gives(key);
  // The glyph a padding in from the left, the word a quarter of the key's height after it, both on its middle line
  // (this LVGL has no flex layout).
  // The words end a quarter of the key's height before its round end: three keys side by side under the picture of
  // a glass standing up leave each about a fifth of the glass, and "Sound on" broke onto two lines with the glyph's
  // padding on both sides (a render of the reTerminal D1001 standing, 2026-11-11). One line each: a longer word dots.
  const int pad = at.h * 42 / 100, word_x = word_at(at.h), words = std::max(1, at.w - word_x - at.h / 4);
  icon = kit::icon(key, "", {.font = mini_icon_font, .ink = theme::ON_ACCENT});
  lv_obj_align(icon, LV_ALIGN_LEFT_MID, pad, 0);
  // The word in the name's font, readable from a step back, as large as the doorbell's name.
  text = kit::words(key, "", {.w = words, .font = title_font(), .ink = theme::ON_ACCENT});
  lv_obj_align(text, LV_ALIGN_LEFT_MID, word_x, 0);
  if (line) {
    // The word and the line together on the key's middle, a sixth of the line's height apart, the line in the card's
    // detail font. Placed from the key's top: offsets from its middle left the line on the word (2026-10-28, a photo).
    *line = kit::words(key, "", {.w = words, .font = detail_font, .ink = theme::ON_ACCENT});
    const auto rows = two_rows(at.h);
    lv_obj_align(text, LV_ALIGN_TOP_LEFT, word_x, rows.top);
    lv_obj_align(*line, LV_ALIGN_TOP_LEFT, word_x, rows.line);
  }
  return key;
}

// The door key as the door is now (doorbell_door::look): its colour, glyph and line, painted when one of them changed.
void paint_door(uint32_t now) {
  if (!door_key) return;
  using doorbell_door::Line;
  const auto look = doorbell_door::look(door, now, theme::hex(theme::CAMERA_TRACK));
  std::string line;
  if (look.line == Line::STATE)
    line =
        door.state == "unavailable" ? screen_text::tr(screen_text::txt::ha_unavailable) : lock_state_text(door.state);
  else if (look.line == Line::TAP_AGAIN) line = screen_text::tr(screen_text::txt::doorbell_door_confirm);
  else if (look.line == Line::UNLOCKING) line = screen_text::tr(screen_text::txt::ha_lock_unlocking);
  else if (look.line == Line::SENT) line = screen_text::tr(screen_text::txt::doorbell_door_sent);
  if (look.color == door_shown.color && look.glyph == door_shown.glyph && line == door_line_said) return;
  door_shown = look;
  door_line_said = line;
  const uint32_t bg = theme::state(look.color);
  lv_obj_set_style_bg_color(door_key, lv_color_hex(bg), 0);
  lv_obj_set_style_bg_color(door_key, lv_color_hex(theme::key_pressed(bg)), LV_STATE_PRESSED);
  lv_label_set_text(door_icon, look.glyph);
  lv_label_set_text(door_line, line.c_str());
  // Without a line (an action's key at rest) the word stands on the key's middle.
  lv_obj_align(door_text, LV_ALIGN_TOP_LEFT, door_word_x, line.empty() ? door_word_alone : door_word_top);
  if (line.empty()) lv_obj_add_flag(door_line, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_remove_flag(door_line, LV_OBJ_FLAG_HIDDEN);
}

// The Talk key's words and colour for how far the talk is: off is grey with "Tap to talk", a talk on its way or live
// blue, a talk that could not start says why for a moment and is off.
void paint_talk(talk_uplink::State state) {
  if (!talk_key) return;
  using talk_uplink::State;
  const uint32_t now = esphome::millis();
  State show = state;
  if (show == State::OFF && talk_said != State::OFF && now - talk_said_ms < TALK_SAID_MS) show = talk_said;
  if (show == talk_shown) return;
  talk_shown = show;
  const bool blue = show == State::LIVE || show == State::CONNECTING;
  lv_obj_set_style_bg_color(talk_key, theme::color(blue ? theme::ACCENT : theme::CAMERA_TRACK), 0);
  lv_obj_set_style_bg_color(talk_key, theme::color(blue ? theme::ACCENT_PRESSED : theme::KEY_PRESSED),
                            LV_STATE_PRESSED);
  using screen_text::tr;
  namespace txt = screen_text::txt;
  lv_label_set_text(talk_text, tr(show == State::LIVE ? txt::doorbell_talking : txt::doorbell_talk));
  lv_label_set_text(talk_line, tr(show == State::LIVE         ? txt::doorbell_tap_stop
                                  : show == State::CONNECTING ? txt::doorbell_connecting
                                  : show == State::BUSY       ? txt::doorbell_talk_busy
                                  : show == State::FAILED     ? txt::doorbell_talk_failed
                                                              : txt::doorbell_tap_talk));
  for (auto *bar : talk_bars) {
    if (show == State::LIVE && talk_bars_fit) lv_obj_remove_flag(bar, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
  }
}

// The bars' heights from the voice, a tenth of a second at a time, the middle bar the tallest as on a phone's call.
void talk_bars_step(lv_timer_t *) {
  if (!talk_key) return;
  const float bar = talk_uplink::bar();
  static const float SHAPE[TALK_BARS] = {0.55f, 0.85f, 1.0f, 0.75f, 0.5f};
  for (int i = 0; i < TALK_BARS; ++i) {
    const int high = std::max(ui::px(3), static_cast<int>(talk_bar_h * (0.2f + 0.8f * bar * SHAPE[i])));
    if (lv_obj_get_height(talk_bars[i]) != high) lv_obj_set_height(talk_bars[i], high);
  }
}

void talk_stop_timer() {
  if (talk_timer) lv_timer_delete(talk_timer);
  talk_timer = nullptr;
}

// A tap on Talk: on, or off.
void talk_tap() {
  using talk_uplink::State;
  const State state = talk_uplink::state();
  if (state == State::LIVE || state == State::CONNECTING) {
    talk_uplink::stop();
    talk_stop_timer();
    talk_said = State::OFF;
    paint_talk(State::OFF);
    return;
  }
  talk_said = State::OFF;
  if (!now_ring.talk.empty() && talk_uplink::start(now_ring.talk)) {
    paint_talk(State::CONNECTING);
    if (!talk_timer && !screen_motion::still()) talk_timer = lv_timer_create(talk_bars_step, 100, nullptr);
  }
}

void talk_off() {
  talk_uplink::stop();
  talk_stop_timer();
  talk_said = talk_uplink::State::OFF;
}

// ---- The view, built part by part ----
// The disc where the back key stands, in the doorbell's amber, with a ring around it while it rings. Both are a mark on
// the dark stage (theme::stage_mark), the ring a little fainter (theme::whole).
void build_disc(lv_obj_t *root, const kit::Rect &at) {
  const int grow = at.h * 13 / 100;
  halo = kit::box(root, {.at = {at.x - grow, at.y - grow, at.w + 2 * grow, at.h + 2 * grow}, .radius = kit::ROUND});
  lv_obj_set_style_border_color(halo, lv_color_hex(theme::stage_mark(theme::MARK_AMBER)), 0);
  lv_obj_set_style_border_width(halo, std::max(2, ui::px(3)), 0);
  lv_obj_set_style_border_opa(halo, theme::whole(LV_OPA_60), 0);
  disc = kit::box(root, {.at = at, .ground = theme::stage_mark(theme::MARK_AMBER), .radius = kit::ROUND});
  lv_obj_center(kit::icon(disc, DOORBELL,
                          {.font = detail_bar::icon_font, .ink = theme::CAMERA_PAGE}));  // black on amber in both looks
}

// The name and, under it, how long ago it rang, between the disc and the keys at the right.
void build_name(lv_obj_t *root, const std::string &name, const kit::Rect &home) {
  const int gap = detail_bar::metrics().gap, left = home.x + home.w + gap * 3 / 2;
  const int width = std::max(1, detail_bar::right_slot(root, 1).x - gap - left);
  const lv_font_t *big = title_font();
  const int line = big ? lv_font_get_line_height(big) : home.h / 2,
            small = detail_font ? lv_font_get_line_height(detail_font) : line / 2;
  const int y = home.y + std::max(0, (home.h - line - small) / 2);
  camera_title = kit::words(root, name, {.x = left, .y = y, .w = width, .font = big, .ink = theme::CAMERA_INK});
  note = kit::words(root, "", {.x = left, .y = y + line, .w = width, .font = detail_font, .ink = theme::CAMERA_NOTE});
  note_said.clear();
}

// Closed by a finger is answered too: ESP Screens closes it on the other screens.
void close_tapped(lv_event_t *) {
  if (active && !ended) {
    touched = ended = true;
    say("closed");
  }
  lv_async_call([](void *) { camera_close(); }, nullptr);
}

// Two taps open the door (doorbell_door.h); the second says "door", and ESP Screens performs it.
void door_tapped(lv_event_t *) {
  touch();
  const uint32_t now = esphome::millis();
  if (door.tap(now)) say("door");
  paint_door(now);
}

void build_door(lv_obj_t *root, const live_view::Rect &at) {
  door_shown = {};
  door_line_said = "-";
  door_key = pill(root, at, door_icon, door_text, &door_line);
  door_word_x = word_at(at.h);
  door_word_top = two_rows(at.h).top;
  door_word_alone = two_rows(at.h).alone;
  lv_label_set_text(door_text, screen_text::tr(screen_text::txt::doorbell_door));
  lv_obj_add_event_cb(door_key, door_tapped, LV_EVENT_SHORT_CLICKED, nullptr);
  paint_door(esphome::millis());
}

int width_of(const char *words, const lv_font_t *font) {
  lv_point_t size;
  lv_text_get_size(&size, words, font ? font : lv_font_get_default(), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return static_cast<int>(size.x);
}

// The voice's bars at the end of the Talk key, `key_h` high: each a small pill, thin as a tenth of the key's height.
// Returns the room they take from the key's end.
int build_talk_bars(int key_h) {
  const int thin = std::max(2, key_h / 18), step = thin * 2, right = key_h * 42 / 100;
  talk_bar_h = key_h * 44 / 100;
  for (int i = 0; i < TALK_BARS; ++i) {
    auto *bar = talk_bars[i] =
        kit::box(talk_key, {.at = {0, 0, thin, talk_bar_h / 2}, .ground = theme::ON_ACCENT, .radius = kit::ROUND});
    lv_obj_align(bar, LV_ALIGN_RIGHT_MID, -(right + (TALK_BARS - 1 - i) * step), 0);
    lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
  }
  return right + (TALK_BARS - 1) * step + thin;
}

// Talk: a tap turns it on, a tap off (a held finger would cover the key, and a wall screen is tiring to hold). Blue
// while it talks, with the level of one's own voice at its end, as the render shows (docs/DOORBELL.md, "Talk").
void build_talk(lv_obj_t *root, const live_view::Rect &at) {
  talk_key = pill(root, at, talk_icon, talk_text, &talk_line);
  lv_label_set_text(talk_icon, MICROPHONE);
  talk_shown = talk_uplink::State::CONNECTING;  // anything else than OFF, so the first paint paints
  talk_said = talk_uplink::State::OFF;
  // The words while it talks, measured as drawn, against the room the bars leave them.
  const int words_w = at.w - word_at(at.h) - build_talk_bars(at.h) - at.h / 8;
  talk_bars_fit = width_of(screen_text::tr(screen_text::txt::doorbell_talking), title_font()) <= words_w &&
                  width_of(screen_text::tr(screen_text::txt::doorbell_tap_stop), detail_font) <= words_w;
  lv_obj_add_event_cb(
      talk_key,
      [](lv_event_t *) {
        touch();
        talk_tap();
      },
      LV_EVENT_SHORT_CLICKED, nullptr);
  paint_talk(talk_uplink::State::OFF);
}

// Sound, on at a ring unless its automation says it opens quiet: a tap turns it on or off, as the sound key of the
// camera's view does.
void build_sound(lv_obj_t *root, const live_view::Rect &at) {
  sound_key = pill(root, at, sound_icon, sound_text);
  lv_obj_add_event_cb(
      sound_key,
      [](lv_event_t *) {
        touch();
        camera_muted = !camera_muted;
        live_view::mute(camera.stream.handle, camera_muted);
        paint_sound();
      },
      LV_EVENT_SHORT_CLICKED, nullptr);
  paint_sound();
}

// The keys: Door when the ring has one, Talk where the screen hears, Sound where it plays; a key it cannot use is not
// there at all (doorbell_ring::keys).
void build_keys(lv_obj_t *root, const Plan &p) {
  const auto have = doorbell_ring::keys(door.kind != doorbell_door::Kind::NONE, hw::caps().microphone,
                                        talk_uplink::available(), !now_ring.talk.empty(), hw::caps().speaker);
  int i = 0;
  const auto next = [&] { return slot(p, i++, have.count()); };
  if (have.door) build_door(root, next());
  if (have.talk) build_talk(root, next());
  if (have.sound) build_sound(root, next());
}

// The camera's note and its first spinner in the middle of the picture's room, not of the glass.
void centre_waiting() {
  if (camera_note)
    lv_obj_align(camera_note, LV_ALIGN_TOP_LEFT, room.x + room.w / 2 - lv_obj_get_width(camera_note) / 2,
                 room.y + room.h / 2);
  if (!camera_spinner) return;
  lv_obj_update_layout(camera_spinner);
  const int s = lv_obj_get_width(camera_spinner);
  lv_obj_align(camera_spinner, LV_ALIGN_TOP_LEFT, room.x + (room.w - s) / 2, room.y + (room.h - s) / 2);
}
}  // namespace

void bind_speaker(esphome::speaker::Speaker *s) {
#ifdef USE_SPEAKER
  speaker = s;
  player.set_speaker(s);
#else
  (void) s;
#endif
}

void talk_toggle() {
  if (active && talk_key) talk_tap();
}

bool shown() { return active; }
bool holds() { return active && camera_root != nullptr; }
live_view::Rect area() { return room; }

void build(lv_obj_t *root, const std::string &name) {
  const auto p = plan();
  room = p.picture;
  // The top bar's capsule under everything of it, a haze of the camera's ink over the dark stage.
  detail_bar::hazy(detail_bar::capsule(root), theme::hex(theme::CAMERA_INK));
  const auto home = detail_bar::back_slot(root);
  build_disc(root, home);
  build_name(root, name, home);
  kit::key(root, {.at = detail_bar::right_slot(root, 0), .icon = CLOSE, .on_tap = close_tapped});
  build_keys(root, p);
  // A finger anywhere on the view keeps it open and answers it.
  lv_obj_add_event_cb(root, [](lv_event_t *) { touch(); }, LV_EVENT_PRESSED, nullptr);
  centre_waiting();
  tick(esphome::millis());
}

void picture_shown(lv_obj_t *picture) {
  if (!picture) return;
  const auto *src = static_cast<const lv_image_dsc_t *>(lv_image_get_src(picture));
  if (!src) return;
  const int w = src->header.w, h = src->header.h;
  lv_obj_align(picture, LV_ALIGN_TOP_LEFT, room.x + (room.w - w) / 2, room.y + (room.h - h) / 2);
  lv_obj_move_background(picture);
}

void sound_changed() { paint_sound(); }

void spinner_place(lv_obj_t *spinner, int size) {
  if (!spinner || !camera_root) return;
  const auto slot = detail_bar::right_slot(camera_root, 1);
  lv_obj_set_pos(spinner, slot.x + (slot.w - size) / 2, slot.y + (slot.h - size) / 2);
}

void closing() {
  if (!active) return;
  if (!ended) {
    ended = true;
    say("closed");
  }
  active = false;
  talk_off();
  audio_owner::the().release(audio_owner::Side::BOTH, audio_owner::Role::DOORBELL, CLAIM_ID);
  talk_key = talk_icon = talk_text = talk_line = nullptr;
  for (auto *&bar : talk_bars) bar = nullptr;
  disc = halo = note = sound_key = sound_icon = sound_text = nullptr;  // they go with the view
  door_key = door_icon = door_text = door_line = nullptr;
  room = {};
}

void tick(uint32_t now) {
#ifdef USE_SPEAKER
  if (chime_due && (chosen_chime.has(chime_link) || !chosen_chime.waiting(now))) chime_now();
  player.loop();
#endif
  if (!active || !camera_root) return;
  paint_door(now);  // the end of a "tap again", of "Sent", of the wait for the lock's new state
  if (talk_key) {
    using talk_uplink::State;
    const State state = talk_uplink::state();
    // A talk that failed says why for a moment; a minute without a voice turns it off, as a key forgotten on.
    if ((state == State::BUSY || state == State::FAILED) && talk_said != state) {
      talk_said = state;
      talk_said_ms = now;
      talk_stop_timer();
    }
    if (state == State::LIVE && now - talk_uplink::voice_at() > TALK_SILENT_MS) {
      ESP_LOGI(TAG, "talk: a minute without a voice");
      talk_tap();
    }
    paint_talk(state == State::BUSY || state == State::FAILED ? State::OFF : state);
  }
  // How long ago it rang, in the top bar's words ("Just now", "2 min ago"), from the app's moment.
  if (note) {
    // A screen's clock a few seconds behind Home Assistant's never says the ring is still to come.
    const uint32_t now_s = now_epoch();
    const std::string text = header_bar::ago_text(now_s && now_ring.rang > now_s ? now_s : now_ring.rang, now_s);
    if (text != note_said) {
      note_said = text;
      lv_label_set_text(note, text.c_str());
    }
  }
  if (halo) {
    const bool ringing = now - ring_ms < RINGING_MS;
    if (ringing == lv_obj_has_flag(halo, LV_OBJ_FLAG_HIDDEN)) {
      if (ringing) lv_obj_remove_flag(halo, LV_OBJ_FLAG_HIDDEN);
      else lv_obj_add_flag(halo, LV_OBJ_FLAG_HIDDEN);
    }
  }
  if (!touched && now - ring_ms > untouched_ms) {
    ended = true;
    say("missed");
    camera_close();
  } else if (touched && now - std::max(ring_ms, touch_ms) > ANSWERED_MS) {
    ended = true;
    camera_close();
  }
}

// The ring takes the speaker and the microphone for as long as it is up: the wake word rests, music stays paused, and
// nothing takes them from it; closing() gives them back (audio_owner.h, PLATFORM_PLAN.md 3.4).
void claim_ring() {
  audio_owner::Claim claim;
  claim.role = audio_owner::Role::DOORBELL;
  claim.id = CLAIM_ID;
  audio_owner::the().claim(audio_owner::Side::BOTH, claim);
}

// The door of a ring onto the key: what it is and its lock's state, waiting for nothing.
void take_door(const Ring &r) {
  door = doorbell_door::Door{};
  door.kind = doorbell_door::kind_of(r.door);
  door.set_state(r.door_state);
}

void ring(const std::string &camera_entity, const std::string &name, const std::string &key, uint32_t rang,
          uint32_t untouched_s, unsigned door_kind, const std::string &door_state_now, bool quiet, bool chimes,
          const std::string &link, const std::string &talk, const std::string &chime_file) {
  chime_link = chime_file;
  if (!camera_supported() || domain_of(camera_entity) != Domain::CAMERA || !valid_entity(camera_entity)) return;
  const uint32_t now = esphome::millis();
  ring_ms = now;
  glass_moment::news(now);  // someone is at the door (a glass of ink prints it at once, paper_print.h)
  untouched_ms = doorbell_ring::untouched_ms(untouched_s);
  const auto what = doorbell_ring::ring(
      active && camera_root && camera.entity == camera_entity && doorbell_door::kind_of(door_kind) == door.kind, quiet,
      chimes);
  if (what.again) {
    // It rings again while it shows (and with the same door): the chime again, the moment it rang, its ring around the
    // disc.
    now_ring.key = key;
    now_ring.rang = rang;
    now_ring.door = door_kind;
    now_ring.door_state = door_state_now;
    now_ring.talk = talk;
    door.set_state(door_state_now);
    last_ring = now_ring;
    ended = false;
    if (what.chime) chime();
    tick(now);
    return;
  }
  // Out of standby and Sleep, over any card, the settings page, an alert, a camera or another ring. Under the alarm's
  // keypad the view waits hidden, chimes all the same, and its minute runs on (glass_owner.h).
  if (plugin_host::wake) plugin_host::wake("doorbell", false);
  // Claimed before the old view closes, so nothing that waits shows in between.
  glass_owner::the().claim(glass_owner::View::DOORBELL);
  camera_set_aside();  // a camera someone had open comes back after the ring
  camera_close();
  // A ring is to be heard, unless its automation says the screen stands somewhere quiet.
  if (what.sets_sound) camera_muted = what.muted;
  now_ring = last_ring = Ring{camera_entity, name, key, rang, door_kind, door_state_now, quiet, link, talk};
  take_door(now_ring);
  claim_ring();
  active = true;
  touched = ended = false;
  touch_ms = 0;
  camera_open(camera_entity, name);  // its stream at once when the app made one (link()), else the view asks
  if (!camera_root) {
    active = false;
    glass_owner::the().release(glass_owner::View::DOORBELL);
    return;
  }
  // The ring's view claims the speaker as DOORBELL when its stream opens (runtime_tiles live_begin, audio_owner.h):
  // music pauses, a camera's sound and the voice assistant step back, and nothing takes it from a ring. The chime
  // itself goes through the announcement input and mixes; an automation with `chime: false` rings without it.
  if (what.chime) chime();
}

void door_state(const std::string &key, const std::string &state) {
  if (last_ring.key == key) last_ring.door_state = state;
  if (now_ring.key != key) return;
  now_ring.door_state = state;
  door.set_state(state);
  if (active) paint_door(esphome::millis());
}

void close_ring(const std::string &key) {
  if (!active || now_ring.key != key) return;
  ESP_LOGI(TAG, "answered on another screen");
  ended = true;  // the screen that answered said so
  camera_close();
}

const std::string &link() { return now_ring.link; }

void reopen() {
  if (last_ring.camera.empty() || !camera_supported()) return;
  camera_close();
  now_ring = last_ring;
  now_ring.link.clear();  // minutes later its stream may be gone: the view asks for one
  now_ring.talk.clear();  // and nobody is at the door to talk to; a new ring brings a new link
  take_door(now_ring);
  camera_muted = now_ring.quiet;
  claim_ring();
  active = true;
  touched = true;
  ended = false;
  ring_ms = esphome::millis() - RINGING_MS;  // opened by a finger: no ring around the disc
  touch_ms = esphome::millis();
  camera_open(now_ring.camera, now_ring.name);
  if (!camera_root) {
    active = false;
    return;
  }
  say("seen");
}

}  // namespace doorbell
}  // namespace runtime_tiles
#endif
