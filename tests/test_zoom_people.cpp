// The people of a Zoom meeting as a screen keeps them (zoom_people.h).
#include <cassert>
#include <cstdio>
#include "../components/smart_display/zoom_people.h"
using namespace zoom_people;

int main() {
  Meeting m;
  m.begin("a", true);
  m.host = true;
  assert(!m.take({{1, MIC | TALKS, "Eva"}, {2, 0, "Noah"}}, false, true));   // the first of two parts shows nothing yet
  assert(m.rows.empty());
  assert(m.take({{9, WAITS, "Sam"}}, true, false));
  m.total = 3;
  assert(m.rows.size() == 3 && m.waiting() == 1 && m.people() == 2);

  // A host mutes at once, and asks; who was asked says so until their microphone is on.
  assert(m.microphone(1) == "mute 1" && !m.find(1)->is(MIC) && !m.find(1)->is(TALKS));
  assert(m.microphone(2) == "unmute 2" && !m.find(2)->is(MIC));
  assert(note_of(*m.find(2), m.was_asked(2)) == Note::ASKED);
  assert(m.take({{1, 0, "Eva"}, {2, MIC, "Noah"}}, false, false));
  assert(!m.was_asked(2) && note_of(*m.find(2), m.was_asked(2)) == Note::NONE);
  assert(m.microphone(9).empty() && m.microphone(77).empty());
  m.host = false;
  assert(m.microphone(2).empty());                                           // a guest mutes nobody

  // What matters most is what the line says.
  assert(note_of({1, WAITS | HAND, ""}, false) == Note::WAITS);
  assert(note_of({1, HAND | TALKS | PINNED, ""}, false) == Note::HAND);
  assert(note_of({1, TALKS | PINNED | HOST, ""}, false) == Note::TALKS);
  assert(note_of({1, PINNED | HOST, ""}, false) == Note::PINNED);
  assert(note_of({1, HOST, ""}, false) == Note::HOST);

  assert(letter("eva") == "E" && letter("  (Sam)") == "S" && letter("") == "?" && letter("  ") == "?");
  assert(letter("\u00c9lodie") == "\u00c9" && letter("\u0416\u0435\u043d\u044f") == "\u0416");

  // Another call begins empty; the same call said again keeps its people.
  m.begin("a", true);
  assert(m.rows.size() == 2);
  m.begin("b", false);
  assert(m.rows.empty() && !m.zoom && m.people() == 0);
  std::puts("zoom people: ok");
}
