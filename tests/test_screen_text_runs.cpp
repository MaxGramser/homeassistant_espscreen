#include "components/smart_display/screen_text_runs.h"
#include <cassert>
#include <string>
#include <vector>
#include <utility>

int main() {
  using namespace screen_text_runs;
  const std::string m(LRM);
  const std::vector<std::pair<std::string, std::string>> cases = {
      {"שלום עולם", "שלום עולם"},
      {"הודעה: שלום", "הודעה: שלום"},
      {"AC 2 (12:30)", "AC 2 (12:30)"},
      {"", ""},
      {"מזגן AC 2", "מזגן " + m + "AC 2" + m},
      {"טמפרטורה 24.5°C", "טמפרטורה " + m + "24.5°C" + m},
      {"טמפרטורה: 24.5", "טמפרטורה: " + m + "24.5" + m},
      {"דוד פועל (12:30)", "דוד פועל (" + m + "12:30" + m + ")"},
      {"דוד פועל 12:30", "דוד פועל " + m + "12:30" + m},
      {"דוד -12.5", "דוד " + m + "-12.5" + m},
      {"דוד 60%", "דוד " + m + "60%" + m},
      {"19/12/2026 תאריך", m + "19/12/2026" + m + " תאריך"},
      {"25°C דוד", m + "25°C" + m + " דוד"},
      {"מחיר 120 ₪", "מחיר " + m + "120 ₪" + m},
      {"מחיר ₪ 120", "מחיר " + m + "₪ 120" + m},
      {"שעה 08:45 עד 12:30", "שעה " + m + "08:45" + m + " עד " + m + "12:30" + m},
      {"(12:30) דוד", "(" + m + "12:30" + m + ") דוד"},
      {"מזגן Wi-Fi 6, סלון", "מזגן " + m + "Wi-Fi 6" + m + ", סלון"},
      {"קפה Café 2", "קפה " + m + "Café 2" + m},
      {"חיישן 12.5 µg/m³", "חיישן " + m + "12.5 µg/m³" + m},
      {"דוד 12:30\nמזגן 24°C", "דוד " + m + "12:30" + m + "\nמזגן " + m + "24°C" + m},
      {"דוד " + m + "12:30" + m + " ומזגן AC 2", "דוד " + m + "12:30" + m + " ומזגן " + m + "AC 2" + m},
      {"דוד 12:30 " + m, "דוד " + m + "12:30" + m + " " + m},
  };
  for (const auto &c : cases) {
    const auto out = mark_ltr_runs(c.first);
    assert(out == c.second);
    assert(mark_ltr_runs(out) == out);
    assert(!has_hebrew("English 1234"));
  }
  const std::string invalid("\xD7", 1);
  assert(mark_ltr_runs(invalid) == invalid);
}
