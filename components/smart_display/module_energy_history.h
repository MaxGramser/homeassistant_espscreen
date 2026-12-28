#pragma once
// The energy history's full screen (module energy_history, tier full; docs/ENERGY_HISTORY.md): what runtime_tiles.h
// reaches of it. The card itself is module_energy_history.cpp, a compilation unit of its own; a lite screen has
// neither.
#ifdef SD_MOD_ENERGY_HISTORY
#include <memory>
#include <string>

#include "energy_history.h"

typedef struct _lv_obj_t lv_obj_t;

namespace energy_history_view {
// The card's own key in the detail overlay: show_detail builds it for a "tile" of this entity.
constexpr const char *ENTITY = "screen.energy_history";
// Opens the card on a view for today: the house's use, its solar, its devices, or one device by its energy (or power)
// sensor, which the app knows from the Energy settings.
void start(energy_history::What what, const std::string &id = "", const std::string &name = "");
// Builds the card in the detail overlay's root (show_detail, for the entity above).
void open(lv_obj_t *root);
// An answer from the app (op "energy"): drawn when it answers what the card asks.
void receive(std::shared_ptr<const energy_history::Data> data);
}  // namespace energy_history_view

namespace runtime_tiles {
struct Widgets;
struct Tile;
}  // namespace runtime_tiles
namespace energy_history_view {
// Used today or Solar today on the glass: its name, the day's number and today's hours, in the card's room.
void render_tile(runtime_tiles::Widgets &w, const runtime_tiles::Tile &t, int width, int height);
}  // namespace energy_history_view
#endif
