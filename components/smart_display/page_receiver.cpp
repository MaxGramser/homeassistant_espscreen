// Protocol parsing: what ESP Screens sends a screen, read into the model (runtime_tiles.h declares receive()).
//
// Compiled on its own, not inline in main.cpp (firmware 0.3.3+). On Xtensa (the ESP32 and the ESP32-S3) ESP-IDF puts
// the literal pool of an object file in front of all of that file's code, and an l32r instruction reaches at most
// 256 KB back to its literal. Every header of this component lands in main.cpp, and with the 0.3.8 features its code
// grew past that range: the S3 boards failed to link with "dangerous relocation: l32r: literal target out of range",
// in this very function, and the CYD was 1.5 KB from the same error. Its own file gives it its own literal pool and
// takes some 30 KB out of main.cpp. docs/RELEASING.md tells how to recognise the limit.
//
// What is here is who reads what, and when a message may come; the readers are in receive_*.h, one function per kind of
// message. Proven by tests/test_page_delivery.py and tools/compare_glass.py, whose every tile arrives through it.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/log.h"
#include "runtime_tiles.h"

#include <memory>

// The readers walk lists that ArduinoJson hands back from the document, and GCC 14 cannot tell such a handle apart from
// a reference into the temporary it was asked of: `for (JsonVariant v : msg["slots"].as<JsonArray>())` raises
// -Wdangling-reference. The document outlives every loop, so the warning is wrong here, and it stays on everywhere
// else.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdangling-reference"
#define PAGE_RECEIVER
#include "receive_message.h"
#include "receive_layout.h"
#include "receive_options.h"
#include "receive_types.h"
#include "receive_tile.h"
#include "receive_events.h"
#include "receive_answers.h"
#include "receive_bench.h"
#undef PAGE_RECEIVER

namespace runtime_tiles {
namespace receiver {

// When a message may come. Each step needs the ones before it.
enum class When : uint8_t {
  ANY,      // outside the app's session: a greeting, and what a bench sends
  SESSION,  // of the app this screen gave a session, about a revision this screen may not know yet
  LAYOUT,   // about the layout on its way here, or the one that stands
  WHOLE,    // about the layout that stands
};

struct Reader {
  const char *op;
  When when;
  bool (*read)(Message &);
};

static constexpr Reader READERS[] = {
    {"hello", When::ANY, on_hello},
#ifdef SD_MOD_CALL
    {"call_bench", When::ANY, on_call_bench},
#endif
#ifdef SWIPE_PROFILE
    {"swipe_test", When::ANY, on_swipe_test},
    {"heap_walk", When::ANY, on_heap_walk},
    {"kept_pages", When::ANY, on_kept_pages},
#endif
    // A layout.
    {"begin", When::SESSION, on_begin},
    {"appearance", When::SESSION, on_appearance},
    {"lock", When::SESSION, on_lock},  // before the layout, so a page that locks never comes up open
    {"ping", When::LAYOUT, on_ping},
    {"page", When::LAYOUT, on_page},
    {"tile", When::LAYOUT, on_tile},
    {"commit", When::LAYOUT, on_commit},
    // What changes of it.
    {"state", When::WHOLE, on_tile},
    {"value", When::WHOLE, on_value},
    {"bar", When::LAYOUT, on_bar},
    {"bar_value", When::LAYOUT, on_bar_value},
#ifdef SD_MOD_SECTIONS
    {"sums", When::LAYOUT, on_sums},
#endif
#ifdef SD_MOD_VACUUM_CARD
    {"robot", When::LAYOUT, on_robot},
#endif
    // What happens in the house.
    {"call", When::WHOLE, on_call},
    {"room", When::WHOLE, on_room},
    {"contacts", When::WHOLE, on_contacts},
    {"sound", When::WHOLE, on_sound},
    {"doorbell", When::WHOLE, on_doorbell},
    {"alert", When::WHOLE, on_alert},
    {"saver", When::WHOLE, on_saver},
#ifdef SD_MOD_SAVER_MENU
    {"saver_menu", When::WHOLE, on_saver_menu},
#endif
    // Answers to what the screen asked.
    {"camera", When::WHOLE, on_camera},
    {"history", When::WHOLE, on_history},
    {"options", When::WHOLE, on_options},
    {"browse", When::WHOLE, on_browse},
    {"calendar_event", When::WHOLE, on_calendar_event},
#ifdef SD_MOD_ENERGY_HISTORY
    {"energy", When::WHOLE, on_energy},
#endif
#if defined(USE_SD_CARD) && defined(SCREEN_PICTURES)
    {"storage", When::WHOLE, on_storage},
#endif
    {"plugin", When::WHOLE, on_plugin},
};

static const Reader *reader_of(const std::string &op) {
  for (const Reader &reader : READERS)
    if (op == reader.op) return &reader;
  return nullptr;
}

// A message of another version of the protocol: the screen says so, on its glass as well, until one it reads comes.
static bool other_version(Message &msg) {
  const auto problem = is_one(msg["v"]) ? ProtocolProblem::old_addon : ProtocolProblem::unsupported;
  if (protocol_problem != problem) {
    protocol_problem = problem;
    cancel_layout_input(false);
    refresh_all(redraw_log::Why::protocol_problem);
  }
  return msg.refuse(problem == ProtocolProblem::old_addon ? "Configuration problem. Update add-on."
                                                          : "Error: protocol version");
}

// The message's place in the app's session, and what it was: kept once its reader took it, so the same message sent
// again is answered and not done twice.
struct Packet {
  uint32_t hash = 0;
  uint32_t sequence = 0;
  bool sequenced = false;
};

static bool read(Message &msg, Packet &packet) {
  if (msg["v"].as<int>() != page_protocol::VERSION) return other_version(msg);
  const Reader *reader = reader_of(msg.op);
  const When when = reader ? reader->when : When::WHOLE;
  if (when == When::ANY) return reader->read(msg);

  uint64_t session;
  if (!page_protocol::key(string(msg["session"]), session) || !page_protocol::key(string(msg["rev"]), msg.revision) ||
      !msg["seq"].is<unsigned>())
    return false;
  packet.sequence = msg["seq"].as<unsigned>();
  const auto known = transfer.packet(session, packet.sequence, packet.hash);
  if (known == page_protocol::Packet::reject) return msg.refuse("Error: obsolete message");
  if (known == page_protocol::Packet::duplicate)
    return msg.answer(transfer.whole(model.ready()) ? "Synced" : "Loading tiles");
  packet.sequenced = true;

  if (when >= When::LAYOUT && !transfer.matches(msg.revision)) return msg.refuse("Resend needed");
  if (when >= When::WHOLE && !transfer.active) return msg.refuse("Resend needed");
  return reader && reader->read(msg);
}

}  // namespace receiver

std::string receive(const std::string &payload) {
  reply_memory = false;
  if (!enabled) return "Use the Easy Setup profile";
  if (payload.size() > 4096) return "Error: message too large";
  receiver::Message msg;
  receiver::Packet packet;
  Fingerprint hash;
  hash.add(payload);
  packet.hash = hash.value;
  const bool accepted = esphome::json::parse_json(payload, [&](JsonObject root) -> bool {
    msg.root = root;
    msg.op = receiver::string(root["op"]);
    reply_memory = msg.op == "hello" || msg.op == "ping";
    return receiver::read(msg, packet);
  });
  if (accepted && packet.sequenced) transfer.accepted(packet.sequence, packet.hash);
  return msg.result;
}
#pragma GCC diagnostic pop

void storage_boot() {
#if defined(USE_SD_CARD) && defined(SCREEN_PICTURES)
  storage_link::report = [](const char *state, uint32_t n) {
    library_event("esphome.screen_storage", {{"state", state}, {"n", std::to_string(n)}});
  };
#endif
}
}  // namespace runtime_tiles
