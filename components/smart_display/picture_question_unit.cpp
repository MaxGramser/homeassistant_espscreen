// Separate Xtensa literal pools; host keeps original inline implementation.
#define SD_GLOBALS_ELSEWHERE
#ifdef ESP_PLATFORM
#include "esphome/core/log.h"
#include "picture_question.h"
namespace picture_question {
Fields legacy(const Question &q) {
  Fields out;
  const std::string first = q.sources.empty() ? std::string() : q.sources.front();
  const std::string kind = kind_of(first), ref = ref_of(first);
  const Place place = q.places.empty() ? Place{} : q.places.front();
  const std::string look = q.dark ? "1" : "0";
  const bool larger = q.cap > picture_store::MAX_BYTES;
  auto stream = [&]() {
    if (q.live_w > 0 && q.live_h > 0) {
      out.emplace_back("live", std::to_string(q.live_w) + "x" + std::to_string(q.live_h));
      if (q.sound) out.emplace_back("sound", "1");
    }
  };
  switch (q.owner) {
    case Owner::VIEW:
    case Owner::SAVER: {
      const bool map = kind == "map";
      if (q.owner == Owner::SAVER)
        out.emplace_back("saver", kind == "cover" ? "media" : kind == "camera" ? "camera" : "photos");
      if (larger) out.emplace_back("cap", std::to_string(q.cap));
      stream();
      out.emplace_back("entity", map || kind == "photos" ? q.of : ref);
      out.emplace_back("size", "");
      out.emplace_back("bg", "");
      if (map) {
        out.emplace_back("idx", ref);
        out.emplace_back("dark", look);
        out.emplace_back("focus", param_of(first, "focus"));
        out.emplace_back("move", param_of(first, "move"));
      }
      break;
    }
    case Owner::CARD:
      if (kind == "vacuum") {
        out.emplace_back("entity", ref);
        out.emplace_back("vmap", std::to_string(q.w) + "x" + std::to_string(q.h));
        out.emplace_back("bg", hex(place.ground));
        out.emplace_back("dark", look);
      } else {
        out.emplace_back("entity", ref);
        out.emplace_back("size", std::to_string(q.w));
        out.emplace_back("bg", hex(place.ground));
      }
      break;
    case Owner::LIBRARY: {
      std::string items;
      for (const auto &s : q.sources) {
        const std::string r = ref_of(s);
        items += (items.empty() ? "" : ",") + r.substr(r.find('/') + 1);
      }
      out.emplace_back("entity", ref.substr(0, ref.find('/')));
      out.emplace_back("lib", items);
      out.emplace_back("atlas", atlas_of(q));
      out.emplace_back("bg", hex(place.ground));
      break;
    }
    default: {
      // A tile's own picture, or a plugin's places: the question of a page of one tile (tile_picture.h).
      const bool plugin = q.owner != Owner::TILE;
      out.emplace_back("tiles", plugin ? q.key : q.of);
      out.emplace_back("idx", std::to_string(std::max(0, q.index)));
      out.emplace_back("size", std::to_string(std::max(CIRCLE_MIN, std::min(CIRCLE_MAX, q.circle))));
      out.emplace_back("bg", hex(place.ground));
      out.emplace_back("dark", look);
      out.emplace_back("atlas", atlas_of(q));
      if (plugin) {
        std::string src = "[", fit = "[", turn = "[", mirror = "[";
        bool styled = false;
        for (size_t i = 0; i < q.places.size(); ++i) {
          const Place &p = q.places[i];
          const std::string &s = i < q.sources.size() ? q.sources[i] : first;
          src += (i ? "," : "") + quoted(s);
          fit += std::string(i ? "," : "") + (p.fit == Fit::WITHIN ? "\"contain\"" : "\"cover\"");
          turn += std::string(i ? "," : "") + (p.turn == 1 ? "\"left\"" : p.turn == 2 ? "\"right\"" : "\"\"");
          mirror += std::string(i ? "," : "") + (p.mirror ? "1" : "0");
          styled = styled || p.turn || p.mirror;
        }
        out.emplace_back("src", src + "]");
        out.emplace_back("fit", fit + "]");
        if (styled) {
          out.emplace_back("turn", turn + "]");
          out.emplace_back("mirror", mirror + "]");
        }
        if (q.owner == Owner::PLUGIN_CARD) {
          out.emplace_back("card", "1");
          out.emplace_back("for", q.of);
        }
        if (q.owner == Owner::PLUGIN_SAVER) {
          out.emplace_back("saver", "1");
          out.emplace_back("for", q.of);
        }
      } else {
        stream();
      }
      break;
    }
  }
  return out;
}
}
#endif
