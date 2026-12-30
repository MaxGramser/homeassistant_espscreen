// How a cover moves on the glass (cover_motion.h): where Home Assistant says it is, where it was sent, and a finger.
#include "components/smart_display/cover_motion.h"
#include <cassert>
#include <cstdio>

using namespace cover_motion;

constexpr float FRAME = 1 / 30.0f;
// Runs until it rests; how long that took, in seconds.
static float run(Motion &m, float most = 10) {
  float t = 0;
  while (t < most && m.step(FRAME)) t += FRAME;
  return t;
}
static Motion at(float position) { Motion m; m.real = position; m.settle(); return m; }
static bool near(float a, float b, float by = 0.6f) { return std::fabs(a - b) <= by; }

int main() {
  // At rest nothing moves, so nothing is drawn again.
  { Motion m = at(40); assert(!m.step(FRAME) && m.drawn == 40 && m.handle.value == 40); }
  // A report glides in: never past it, never back, and within about a second.
  {
    Motion m = at(20);
    m.real = 80;
    float before = m.drawn, t = 0;
    while (m.step(FRAME) && t < 5) { assert(m.drawn >= before - 0.001f && m.drawn <= 80.001f && near(m.handle.value, m.cover.value)); before = m.drawn; t += FRAME; }
    assert(m.drawn == 80 && t > 0.4f && t < 2.5f);
  }
  // Sent somewhere: the handle goes there and waits, the cover stays where it is until Home Assistant says otherwise.
  {
    Motion m = at(100);
    m.asked = 0;
    run(m);
    assert(m.drawn == 100 && m.handle.value == 0 && m.apart());
    // It reports on its way, and arrives.
    for (float p : {75.f, 50.f, 25.f}) { m.real = p; run(m); assert(near(m.drawn, p) && m.handle.value == 0); }
    m.real = 0; m.asked = NAN;
    run(m);
    assert(m.drawn == 0 && !m.apart());
  }
  // A cover that only reports its end: it glides the whole way once, and the handle never left its place.
  { Motion m = at(100); m.asked = 0; run(m); m.real = 0; m.asked = NAN; float low = 0; while (m.step(FRAME)) low = std::max(low, m.handle.value); assert(m.drawn == 0 && low <= 100); }
  // Opened by hand or by another app: "opening" with the old position, and the new one only when it stands still. It
  // goes along by itself, never back, never says it is there, and comes to rest while it waits.
  {
    Motion m = at(0);
    m.heading = 1;
    float before = 0, t = 0, five = 0;
    while (m.step(FRAME) && t < 90) { assert(m.drawn >= before - 0.001f && near(m.handle.value, m.drawn)); before = m.drawn; t += FRAME; if (t < 5) five = m.drawn; }
    assert(five > 25 && five < 50 && m.drawn > 90 && m.drawn < 97 && t < 60);
    m.real = 100; m.heading = 0; run(m);
    assert(m.drawn == 100);
  }
  // Closing the same way, and stopped half: it stands where Home Assistant says.
  {
    Motion m = at(100);
    m.heading = -1;
    run(m, 4);
    assert(m.drawn < 80 && m.drawn > 50);
    m.real = 85; m.heading = 0; run(m);
    assert(m.drawn == 85);
  }
  // Turned round on its way without a report: it goes back from where it is drawn.
  { Motion m = at(0); m.heading = 1; run(m, 8); const float top = m.drawn; m.heading = -1; run(m, 0.2f); assert(top > 40 && m.drawn > top - 8); run(m, 8); assert(m.drawn < top - 15); }
  // One that reports on its way: its reports count, and one from behind does not take it back.
  {
    Motion m = at(0);
    m.heading = 1;
    run(m, 4);
    const float guessed = m.drawn;
    m.real = 10; run(m, 2);
    assert(m.drawn >= guessed - 0.01f && m.drawn < guessed + 5);
    m.real = 70; run(m); assert(m.drawn == 70);
    m.real = 80; run(m); assert(m.drawn == 80);
  }
  // Sent from this screen to 40: the cover goes along to there, not past it.
  { Motion m = at(0); m.asked = 40; m.heading = 1; run(m, 60); assert(m.drawn > 34 && m.drawn < 40 && m.handle.value == 40); m.real = 40; m.heading = 0; m.asked = NAN; run(m); assert(m.drawn == 40); }
  // Off the glass and back on: from what Home Assistant says, not from an old guess.
  { Motion m = at(0); m.heading = 1; run(m, 8); m.settle(); assert(m.drawn == 0); }
  // Setting off and a new place in one message: that is a report on the way, and it waits there.
  { Motion m = at(40); m.asked = 70; m.heading = 1; m.real = 50; run(m); assert(m.drawn == 50 && m.handle.value == 70); }
  // Stopped on its way: the handle comes back to the cover, quickly.
  {
    Motion m = at(100);
    m.asked = 0; run(m);
    m.real = 60; run(m);
    m.asked = NAN;
    const float t = run(m);
    assert(near(m.handle.value, 60) && m.drawn == 60 && t < 0.6f);
  }
  // A finger: cover and handle follow it to the pixel, from where the handle stood.
  {
    Motion m = at(40);
    Finger f;
    f.land(m, 45, true);                                   // beside the handle: nothing jumps
    m.finger = f.drag(50); m.step(FRAME);
    assert(m.finger == 45 && m.drawn == 45 && m.handle.value == 45);
    m.finger = f.drag(200); m.step(FRAME);
    assert(m.drawn == 100);
    m.finger = f.drag(75); m.step(FRAME);
    assert(m.drawn == 70);
    // A report under the finger does not move it.
    m.real = 10; m.step(FRAME);
    assert(m.drawn == 70 && m.handle.value == 70);
    m.real = 40;
    for (int i = 0; i < 60; ++i) m.step(FRAME);
    assert(m.drawn == 70);
    const auto r = f.lift(m, 75);
    assert(r.end == Finger::End::SET && r.position == 70 && !f.down);
    // Let go: the handle stays where it was put, the cover goes back to where it is.
    m.finger = NAN; m.asked = 70;
    bool passed = false;
    for (int i = 0; i < 60; ++i) { m.step(FRAME); passed = passed || m.drawn < 39.4f; assert(near(m.handle.value, 70)); }
    assert(m.drawn == 40 && !passed);
  }
  // Interrupted: taken again on its way, the drag starts at the place it was sent to, and the new place replaces it.
  {
    Motion m = at(100);
    m.asked = 0; run(m);
    m.real = 70; run(m);
    Finger f;
    f.land(m, 3, true);
    m.finger = f.drag(33); m.step(FRAME);
    assert(m.finger == 30 && m.drawn == 30);
    const auto r = f.lift(m, 33);
    assert(r.end == Finger::End::SET && r.position == 30);
    m.finger = NAN; m.asked = 30; run(m);
    assert(m.drawn == 70 && m.handle.value == 30);
  }
  // A finger taken away by something else (the page turned, an alert): nothing goes out, all goes back.
  {
    Motion m = at(40);
    Finger f; f.land(m, 40, true);
    m.finger = f.drag(90); m.step(FRAME);
    f.cancel(); m.finger = NAN;
    run(m);
    assert(f.lift(m, 90).end == Finger::End::NOTHING && m.drawn == 40 && m.handle.value == 40);
  }
  // A tap sends it to the place it touched.
  { Motion m = at(40); Finger f; f.land(m, 82.4f, true); const auto r = f.lift(m, 82.4f); assert(r.end == Finger::End::SET && r.position == 82); }
  // It does not say where it is: nothing to hold on to, so the finger itself is the handle.
  { Motion m; m.settle(); Finger f; f.land(m, 60, true); assert(!m.known() && f.drag(65) == 65); }
  // Only open and close: pulled, it gives way slowly and lets go past the middle.
  {
    Motion m = at(100);
    Finger f; f.land(m, 95, false);
    assert(f.closing());
    const float little = f.drag(70);
    assert(little > 85 && little < 100);                   // 25 pulled, hardly moved
    assert(f.lift(m, 70).end == Finger::End::NOTHING);
    f.land(m, 95, false);
    assert(f.drag(30) < 20);                               // past the middle it goes over
    assert(f.lift(m, 30).end == Finger::End::CLOSE);
    f.land(m, 90, false);
    assert(f.lift(m, 90).end == Finger::End::NOTHING);     // a tap on the side it is on
    f.land(m, 10, false);
    assert(f.lift(m, 10).end == Finger::End::CLOSE);       // a tap on the other side
    Motion shut = at(0); Finger g; g.land(shut, 5, false);
    g.drag(80); assert(g.lift(shut, 80).end == Finger::End::OPEN);
  }
  // A curtain swings out after it stopped, and comes to rest.
  {
    Motion m = at(0);
    m.real = 100;
    float most = 0; int frames = 0;
    while (m.step(FRAME) && frames < 400) { most = std::max(most, std::fabs(m.wave.velocity)); ++frames; }
    assert(most > 1 && most < 8 && m.wave.velocity == 0 && frames < 200);
  }
  // A long gap between two frames (the screen was busy) ends in the same place.
  { Motion m = at(0); m.real = 100; for (int i = 0; i < 40; ++i) m.step(2.0f); assert(m.drawn == 100); }
  // Built anew it stands at once.
  { Motion m; m.real = 30; m.asked = 80; m.settle(); assert(m.drawn == 30 && m.handle.value == 80); }
}
