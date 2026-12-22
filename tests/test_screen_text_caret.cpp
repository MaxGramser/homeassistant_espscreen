// Native test of a caret in a BiDi line. tools/probe_hebrew_caret.py also runs this against pinned LVGL's C source.
#include "../components/smart_display/screen_text_caret.h"
#include "../components/smart_display/module_text_edit.h"
#include <cassert>
#include <cstdio>

using screen_text_caret::offsets;
using screen_text_caret::RTL;
static int width(uint32_t cp, uint32_t) { return cp >= '0' && cp <= '9' ? 8 : 10; }

#ifdef TESSERA_TEST_LVGL_BIDI
enum lv_base_dir_t { LV_BASE_DIR_LTR, LV_BASE_DIR_RTL, LV_BASE_DIR_AUTO, LV_BASE_DIR_NEUTRAL, LV_BASE_DIR_WEAK };
extern "C" void lv_bidi_process_paragraph(const char *, char *, uint32_t, lv_base_dir_t, uint16_t *, uint16_t);
static std::vector<int> real(const std::string &text, const std::string &expected_visual) {
  const auto marked = screen_text_runs::mark_ltr_runs(text);
  std::string visual(marked.size() + 1, '\0');
  std::vector<uint16_t> map(screen_text_caret::codepoints(marked).size(), UINT16_MAX);
  lv_bidi_process_paragraph(marked.c_str(), visual.data(), marked.size(), LV_BASE_DIR_AUTO, map.data(), map.size());
  visual.resize(marked.size());
  std::string visible = visual;
  for (size_t at; (at = visible.find(screen_text_runs::LRM)) != std::string::npos;) visible.erase(at, 3);
  assert(visible == expected_visual);
  return offsets(text, marked, visual, map, width);
}

static void lvgl_cases() {
  assert(real("שלום", "םולש") == (std::vector<int>{40, 30, 20, 10, 0}));
  // Numbers keep their order, with a distinct position for each digit; the added LRM bytes do not get carets.
  const auto clock = real("דוד 12:30", "12:30 דוד");
  assert(clock.size() == 10);
  assert(clock[5] < clock[6] && clock[6] < clock[7] && clock[7] < clock[8] && clock[8] < clock[9]);
  const auto name = real("מזגן AC 2", "AC 2 ןגזמ");
  assert(name.size() == 10 && name[0] > name[1] && name[1] > name[2] && name[2] > name[3]);
  assert(name[6] < name[7] && name[7] < name[8] && name[8] < name[9]);
  const auto mixed = real("דוד פועל (12:30)", "(12:30) לעופ דוד");
  assert(mixed.size() == keyboard::characters("דוד פועל (12:30)") + 1);
}
#endif

int main() {
  const std::vector<uint16_t> reverse{RTL | 3, RTL | 2, RTL | 1, RTL | 0};
  const std::vector<int> rtl{40, 30, 20, 10, 0};
  assert(offsets("שלום", "שלום", "םולש", reverse, width) == rtl);
  assert(offsets("שלום", "שלום", "םולש", {3, 3, 1, 0}, width).empty());
  assert(offsets("שלום", "שלום", "םולש", {3, 2, 1}, width).empty());
  // One marker surrounds the Latin run on each side, neither is a logical position or consumes width.
  const std::string marked = "א " "\u200e" "AB" "\u200e";
  const std::string visual = "\u200e" "AB" "\u200e" " א";
  const auto mixed = offsets("א AB", marked, visual, {2, 3, 4, 5, RTL | 1, RTL | 0}, width);
  assert(mixed == (std::vector<int>{40, 30, 20, 10, 20}));
  assert(offsets("א", "אב", "בא", {1, 0}, width).empty());
  // The planner and touching the same visual boundary must agree on the logical UTF-8 byte offset.
  ui::configure(170, "standard");
  calendar_card::Measure m;
  m.line.fill(22);
  m.width = [](calendar_card::Face, const std::string &text) { return int(keyboard::characters(text)) * 10; };
  const keyboard::CaretMap map = [&](calendar_card::Face, const std::string &text) {
    return text == "שלום" ? rtl : std::vector<int>{};
  };
  keyboard::Entry e;
  keyboard::reset(e, "שלום");
  for (size_t i = 0; i < rtl.size(); ++i) {
    keyboard::place(e, i * 2);
    calendar_card::Scene scene;
    const auto area = text_edit::plan_area(scene, m, 0, 0, 260, 200, e, false, map);
    assert(area.lines.size() == 1 && area.lines[0].positions == rtl);
    assert(scene.boxes.back().x == area.pad + rtl[i] + ui::px(1));
    assert(text_edit::caret_at(area, m, e.text, area.pad + rtl[i], area.lines[0].y) == i * 2);
  }
  calendar_card::Scene masked;
  const auto area = text_edit::plan_area(masked, m, 0, 0, 260, 200, e, true, map);
  assert(area.shown == "••••" && area.lines[0].positions.empty());
  assert(text_edit::caret_at(area, m, e.text, area.pad + 20, area.lines[0].y) == 4);
  // A keyboard-only field has the same visual caret (pure RTL: at the end is 40 pixels left of the beginning).
  keyboard::Spec spec;
  spec.layout = &keyboard::hebrew();
  auto caret_x = [&](size_t byte) {
    keyboard::place(e, byte);
    calendar_card::Scene scene;
    keyboard::plan(scene, m, 480, 480, ui::px(120), e, spec, map);
    for (const auto &box : scene.boxes)
      if (box.paint.role == calendar_card::ACCENT && box.w == std::max(2, ui::px(2))) return box.x;
    return -1000;
  };
  assert(caret_x(0) - caret_x(e.text.size()) == 40);
#ifdef TESSERA_TEST_LVGL_BIDI
  lvgl_cases();
#endif
  puts("Hebrew caret: ok");
}
