#include "screen_text_en.h"
#include "components/smart_display/runtime_model.h"
#include "components/smart_display/screen_input.h"
#include <cassert>

int main() {
  screen_input::TouchGuard guard;
  guard.begin(0); guard.consume();
  assert(!guard.accept(100,1)); assert(!guard.accept_slider(100,1));
  guard.begin(200); assert(guard.accept(300,1));

  // A tile keeps the fingerprint of its last state message, not the message itself.
  auto rev=[](const char *state){ return runtime_tiles::state_revision(state,""); };
  runtime_tiles::Tile t;
  t.entity="light.lamp";
  t.revision=rev("off"); t.begin(100);
  // Nothing shows in the first second, so a command Home Assistant confirms in 350 ms looks instant. A second
  // finger is ignored from the first moment all the same.
  assert(t.waiting(200)); assert(!t.loading(200));
  assert(!t.loading(1099)); assert(t.loading(1100));
  t.observe(rev("off")); assert(!t.confirmed);
  t.observe(rev("on")); assert(t.confirmed);
  assert(!t.waiting(500)); assert(!t.loading(500));

  // Without a state the wait runs on past the ten seconds without an answer (watch_call) that end it.
  t.begin(2000); t.observe(rev("on"));
  assert(t.waiting(12999)); assert(t.loading(3000)); assert(!t.loading(2999));
  assert(!t.waiting(13000)); assert(!t.loading(13000));

  // "It worked" without a new state (a stop on a cover that already stands still) ends the wait 800 ms later.
  t.begin(2000); t.observe(rev("on")); t.answered_at=2600;
  assert(t.waiting(3399)); assert(!t.waiting(3400)); assert(!t.loading(3400));
  t.begin(2000); assert(t.answered_at==0);

  // A tap that opens a card shows no wait at all, and the clock wrapping around changes nothing.
  t.begin(100,true);
  assert(!t.waiting(200)); assert(!t.loading(1099));
  t.begin(0xFFFFFFF0); t.observe(rev("on"));
  assert(t.waiting(20)); assert(!t.loading(20)); assert(t.loading(0xFFFFFFF0+1000));

  // A switch changes state with identical attributes. That still confirms at once, and within the first second
  // nothing showed anyway.
  runtime_tiles::Tile sw;
  sw.entity="switch.printer";
  sw.revision=runtime_tiles::state_revision("off","{}"); sw.begin(100);
  assert(!sw.loading(249));
  sw.observe(runtime_tiles::state_revision("on","{}"));
  assert(!sw.waiting(250)); assert(!sw.loading(500));
  sw.begin(300); sw.observe(runtime_tiles::state_revision("on","{}"));
  assert(sw.waiting(1000)); // Repeated identical data is not confirmation.
  assert(!sw.waiting(11300));

  // On / off, a mode, play or pause: what a finger changed shows through a wish (optimistic.h, tests/test_optimistic.cpp),
  // which keeps the Hue room of #159 too: a message that still says the word from before the tap is no answer.

  // A tile that said "No response" says so until something new is heard of it.
  runtime_tiles::Tile lamp;
  lamp.entity="light.lamp"; lamp.revision=rev("off"); lamp.refused_at=5000; lamp.unanswered=true;
  lamp.observe(rev("off")); assert(lamp.unanswered && lamp.refused_at==5000);
  lamp.observe(rev("on")); assert(!lamp.unanswered && lamp.refused_at==0);

  // The fingerprint follows state and attributes, and the streaming writer (what receive() hands to
  // ArduinoJson) gives the same value as hashing the joined text.
  assert(runtime_tiles::state_revision("on","{\"brightness\":255}")!=runtime_tiles::state_revision("on","{\"brightness\":254}"));
  assert(runtime_tiles::state_revision("on","{}")!=runtime_tiles::state_revision("off","{}"));
  assert(runtime_tiles::state_revision("o","n{}")!=runtime_tiles::state_revision("on","{}"));
  runtime_tiles::Fingerprint f; f.add("on"); f.write('\n');
  const char json[]="{\"a\":1}"; f.write(reinterpret_cast<const uint8_t*>(json),sizeof(json)-1);
  assert(f.value==runtime_tiles::state_revision("on","{\"a\":1}"));
  // A select's option in Home Assistant's word (GitHub #606): its own word, none where the option is its own word, none
  // for what is no option or without words from the app.
  runtime_tiles::Extra select;
  select.options={"now","smart","off"};
  assert(select.option_word("now").empty());
  select.option_labels={"Fast","smart","Off"};
  assert(select.option_word("now")=="Fast"); assert(select.option_word("off")=="Off");
  assert(select.option_word("smart").empty()); assert(select.option_word("gone").empty());
}
