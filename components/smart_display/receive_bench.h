#pragma once
// Messages from a bench instead of the app, outside its session, so a script can send them: a call to a computer that
// plays the other screen, and the measurements of a page turn.
//
// Part of page_receiver.cpp, which includes it in its place and says what a message is; ESPHome also includes every
// header of a component on its own, and this one is empty there (PAGE_RECEIVER). Proven by hand, on a bench
// (docs/CALLS.md, "Measuring a call from a desk", and docs/SWIPE_PROFILE.md).
#ifdef PAGE_RECEIVER
namespace runtime_tiles::receiver {

#ifdef SD_MOD_CALL
// A call from a bench (docs/CALLS.md, "Measuring a call from a desk"), only with Debug mode on and outside the add-on's
// session: the op `call` as it is, with links to a computer that plays the other screen, so what a screen sends back of
// the far end's voice is measured instead of listened for. `nl`: the canceller's level for this measurement (0 normal,
// 1 aggressive, 2 very aggressive), until a restart.
OWN_STACK bool on_call_bench(Message &msg) {
  if (!settings_screen::debug_mode) return false;
  if (msg["nl"].is<unsigned>() && call::echo_level) call::echo_level(msg["nl"].as<unsigned>());
  if (string(msg["s"], 8).empty()) return msg.answer("Call bench");
  if (string(msg["s"], 8) == "live") zoom_room::begin(string(msg["k"], 16), is_one(msg["zm"]));
  if (msg["mu"].is<unsigned>()) call::start_without(string(msg["k"], 16), msg["mu"].as<unsigned>());
  call::on_call(string(msg["s"], 8), string(msg["k"], 16), string(msg["n"], 60), string(msg["i"], 8), is_one(msg["vd"]),
                string(msg["l"], 200), string(msg["tk"], 200),
                !(msg["pc"].is<unsigned>() && msg["pc"].as<unsigned>() == 0), string(msg["w"], 16),
                msg["vs"].is<unsigned>() ? static_cast<int>(msg["vs"].as<unsigned>() == 1) : -1,
                msg["ec"].is<unsigned>() ? static_cast<int>(msg["ec"].as<unsigned>() == 1) : -1, string(msg["ds"], 32));
  return msg.answer("Call bench");
}
#endif

#ifdef SWIPE_PROFILE
// Diagnostic builds only (docs/SWIPE_PROFILE.md). Page switches without a finger, `n` of them `ms` apart; `back` (ms)
// swipes straight back after each one, like a quick second swipe.
OWN_STACK bool on_swipe_test(Message &msg) {
  swipe_test(msg["n"] | 20u, msg["ms"] | 1200u, msg["back"] | 0u);
  return msg.answer("Swipe test started");
}

// How long one walk of each heap holds its lock, the time the panel's bounce-buffer interrupt waits on that core.
OWN_STACK bool on_heap_walk(Message &msg) {
#ifdef USE_ESP32
  for (const uint32_t caps : {(uint32_t) MALLOC_CAP_INTERNAL, (uint32_t) MALLOC_CAP_SPIRAM}) {
    multi_heap_info_t info;
    const int64_t start = esp_timer_get_time();
    heap_caps_get_info(&info, caps);
    const int64_t took = esp_timer_get_time() - start;
    ESP_LOGI("swipe_prof", "heap walk %s: %lld us, %u blocks (%u free), largest %u",
             caps == MALLOC_CAP_SPIRAM ? "psram" : "internal", (long long) took,
             (unsigned) (info.allocated_blocks + info.free_blocks), (unsigned) info.free_blocks,
             (unsigned) info.largest_free_block);
  }
#endif
  return msg.answer("Heap walked");
}

// At most `n` pages kept beside the one on the glass (kept_pages.h), -1 for as many as fit: the A/B of that round.
OWN_STACK bool on_kept_pages(Message &msg) {
  kept_limit = msg["n"] | -1;
  forget_kept();
  ESP_LOGI("swipe_prof", "kept pages: %d", kept_limit);
  return msg.answer("Kept pages set");
}
#endif

}  // namespace runtime_tiles::receiver
#endif  // PAGE_RECEIVER
