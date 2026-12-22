// One tile drawn on its card: its name, its state, its icon, the form its size takes and its colours.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: when a tile is drawn (redraw_lvgl.h) and where its card stands (place_page_lvgl.h).
// What proves it: tests/test_layout_audit.py, web/wasm/test_kept_colour.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// A key that shows its value instead of an icon (firmware 0.8.0+): what is read, not switched, such as a temperature.
inline bool key_shows_value(const Tile &t){
  const auto d=t.domain();
  if(d==Domain::WEATHER)return std::isfinite(t.current);
  return (d==Domain::SENSOR||d==Domain::NUMBER||d==Domain::INPUT_NUMBER) && !t.state.empty() && t.state!="unknown";
}
// The value in a key: a temperature as its number and degree sign ("19,5°"), a percentage with its sign, any other
// number alone; the name under the key says what it is.
inline std::string key_value(const Tile &t){
  if(t.domain()==Domain::WEATHER)return screen_text::decimal(t.current,1)+"°";
  char *end=nullptr;const float number=strtof(t.state.c_str(),&end);
  if(!end||*end||!std::isfinite(number))return t.state;
  const std::string text=screen_text::localize(t.state);
  if(t.unit.rfind("°",0)==0)return text+"°";
  if(t.unit=="%")return screen_text::percent((int)std::lround(number));
  return text;
}
// One card: name, status, icon, layout and palette. Everything reads the model; nothing is created
// unless the card's custom parts or controls change kind.
inline void render_slot(size_t slot) {
  swipe_profile::SlotTimer slot_timer(slot);
  swipe_profile::Lap lap;
  auto &w=widgets[slot];
  if(!w.tile || w.index>=model.count)return;
#ifdef SD_MOD_SECTIONS
  // A card in a section whose tiles follow its contrast (docs/PAGES.md "Sections") is painted in the other look: every
  // role it asks for while it is drawn comes in that look, and what it takes from the shared paints is set on it in that
  // look once it is drawn (module_sections.h follow). A card that leaves such a section gives those back.
  CardScope look(w);  // the card's look for the whole paint (docs/THEME.md "A card's look"); without sections, the screen's
#endif
  const auto &t = model.tiles[w.index];
  auto d=t.domain();
  // A slot that showed a button under a finger stands its parts where they belong again (button_view::press).
  if(w.cap_sink&&!t.is_button()){
    lv_anim_delete(w.tile,nullptr);w.cap_sink=0;
    for(auto *o:{w.circle,w.title,w.value})lv_obj_set_style_translate_y(o,0,0);
  }
  // A slot is another tile on another page: only a camera card that waits for its picture keeps a spinner.
  if(w.loading&&!(t.live()||t.is_map()||t.favorite()))lv_obj_add_flag(w.loading,LV_OBJ_FLAG_HIDDEN);
  // A name wider than its room rolls by and stands still when it fits (dev, Tile::name_scroll), as the second line
  // does below; with the scroll off it ends in dots. The mode goes before the words, which LVGL's dots write into.
  // A still glass rolls nothing (screen_motion::still(), docs/MOTION.md): there the name ends in dots too.
  if(t.name_scroll&&!screen_motion::still())marquee(w.title,true);
  else if(lv_label_get_long_mode(w.title)!=LV_LABEL_LONG_DOT)lv_label_set_long_mode(w.title,LV_LABEL_LONG_DOT);
  label(w.title, t.name.empty() ? (t.is_button() ? std::string() : t.entity) : t.name);
  label(w.icon, icon_for(t));
  bool watch=t.display=="watch";
  // Home Assistant's own words for the value (a duration in hours and minutes, firmware 0.56.0+) carry their units.
  std::string unit=watch&&t.extra().state_word.empty()?t.unit:"";
  std::string value = t.state;
  // What the second line was set to wins over every word the screen would work out itself (firmware 0.2.90+),
  // but not over the two that say the screen cannot answer: an unavailable entity and a refused tap still say so.
  std::string chosen;
  const bool set_by_hand = chosen_subtitle(t, chosen);
  const bool refused = t.refused_at && esphome::millis() - t.refused_at < 4000;
  // A tile of a plugin this screen does not have (docs/PLUGINS.md) is a plain card that says so; one it has draws itself.
  if (t.is_plugin())
    value = plugin_host::known(t) ? std::string() : std::string(tr(txt::plugin_missing));
  // Nothing in Home Assistant stands behind a built-in card, so it says its own line with the link down too.
  // A button says its own second line or none, and "Tap again" while it waits for the second tap (docs/BUTTON.md).
  else if (t.is_button())
    value = button_view::asking(w.index) ? std::string(tr(txt::tile_tap_again)) : set_by_hand ? chosen : std::string();
  else if (t.is_settings() || t.is_page() || t.is_call())
    value = set_by_hand ? chosen
          : t.is_settings() || t.is_call() ? std::string(tr(txt::tile_tap_to_open))
          : fill(txt::tile_page, "n", t.page_target());
  else if (!fresh() || !t.available()) value = tr(txt::ha_unavailable);
  else if (refused) value = tr(t.unanswered ? txt::tile_no_answer : txt::tile_refused);
  else if (set_by_hand) value = chosen;
  // A text's value as it is (docs/TEXT_ENTITY.md): "on" is no On here, and an empty value leaves the line empty.
  else if (tile_controls::text_value(t)) value = tile_controls::text_shown(t);
  else if (d == Domain::LIGHT && t.state == "on" && tile_controls::effect_running(t.extra().effect)) value = t.extra().effect;
  else if (d == Domain::LIGHT && t.state == "on" && std::isfinite(t.brightness)) value = screen_text::percent(static_cast<int>(std::lround(std::clamp(t.brightness, 0.0f, 255.0f) * 100 / 255)));
  // A thermostat says the parts its tile chose, its mode, the temperature it is set to and the room's by default:
  // "Cool · 19° · Now 22.5°", or Off and the room's temperature (firmware 0.68.0, tile_controls::climate_tile_line).
  else if (tile_controls::degrees(t)) value = tile_controls::climate_tile_line(t, tile_controls::climate_parts(t.subtitle), false);
  // A humidifier says what it is doing (or On, Off) and the humidity it measures: Home Assistant's tile line for it,
  // state and current_humidity, with its action in the state's place, as its dialog writes it (firmware 0.42.0+).
  else if (d == Domain::HUMIDIFIER) value = tile_controls::climate_card_status(t, true);
  else if (d == Domain::PERSON) value = t.state=="home"?tr(txt::ha_person_home):t.state=="not_home"?tr(txt::ha_person_not_home):t.state;
  else if (d == Domain::SUN) value = !t.extra().sunrise.empty() && !t.extra().sunset.empty() ? screen_text::clock_text(t.extra().sunrise,screen_settings::current.clock_24h!=0,true)+" - "+screen_text::clock_text(t.extra().sunset,screen_settings::current.clock_24h!=0,true) : tr(t.state=="above_horizon"?txt::ha_sun_above_horizon:txt::ha_sun_below_horizon);
  else if (d == Domain::TIMER) value = timer_text(t);
  else if (d == Domain::SCRIPT || d == Domain::SCENE || d == Domain::BUTTON || d == Domain::INPUT_BUTTON) value = t.state == "on" ? std::string(tr(txt::script_running)) : last_run_text(t.last_run);
  // An automation that runs on a tap says what a script's button says, and Off while it is switched off: its actions
  // still run on a tap then, but nothing starts them on their own (firmware 0.7.0+).
  // A remote that runs an activity names it, as the Harmony hub does (firmware 0.22.0+); otherwise On or Off.
  else if (d == Domain::REMOTE && t.state == "on" && !t.extra().activity.empty()) value = t.extra().activity;
  else if (t.runs()) value = t.running ? std::string(tr(txt::script_running)) : t.state == "off" ? std::string(tr(txt::ha_off)) : last_run_text(t.last_run);
  else if (d == Domain::CAMERA) value = tr(t.state == "streaming" ? txt::camera_live : t.state == "recording" ? txt::camera_recording : txt::camera_tap_to_view);
  else if (d == Domain::IMAGE) value = tr(t.last_run ? txt::camera_tap_to_view : txt::camera_no_image_yet);
  else if (d == Domain::BINARY_SENSOR && (value == "on" || value == "off")) value = tile_controls::binary_state_text(t.device_class, value == "on");
  else if (d == Domain::ALARM_CONTROL_PANEL) value = alarm_status(t, false);
  else if (d == Domain::LOCK) value = lock_status(t, false);
  else if (value == "on") value = tr(txt::ha_on);
  else if (value == "off") value = tr(txt::ha_off);
  else if (value == "cleaning") value = tr(txt::ha_vacuum_cleaning);
  else if (value == "docked") value = tr(txt::ha_vacuum_docked);
  // Home Assistant's word where the screen has none of its own (firmware 0.2.58+): a cover says Open, a washer Rinsing.
  // A favourite says what it plays and where (firmware 0.24.0+), never the player's state.
  else if (t.favorite()) value = favorite_line(t);
  else if (!t.extra().state_word.empty()) value = t.extra().state_word;
  // A player's state in the screen's own words where Home Assistant sent none (firmware 0.2.64+).
  else if (d == Domain::MEDIA_PLAYER) value = tile_controls::media_state_text(t.state);
  // A measurement in the screen's number format ("21,5 °C" in Dutch), as Home Assistant writes a state with a unit; a
  // number without one (a code, a year) stays as it is, as there.
  else if (!t.unit.empty() && !watch) value = screen_text::with_unit(screen_text::localize(value), t.unit);
  else if (!t.unit.empty() || d == Domain::NUMBER || d == Domain::INPUT_NUMBER) value = screen_text::localize(value);
  bool pending=t.loading(esphome::millis());
  if(d==Domain::WEATHER && std::isfinite(t.current)) {value=screen_text::decimal(t.current,1);if(!watch)value=screen_text::with_unit(value,t.unit);}
  // What a narrow tile falls back to once its room is known (fit_value): another wording of the whole line, and the
  // end that must stay readable whatever happens to the words in front of it.
  std::string value_short,value_tail;
  if((d==Domain::SCRIPT||d==Domain::SCENE||d==Domain::BUTTON||d==Domain::INPUT_BUTTON) && t.state!="on")value_short=last_run_text(t.last_run,true);
  if(t.runs() && !t.running && t.state=="on")value_short=last_run_text(t.last_run,true);
  // A lock-only tile's word where the whole of it does not fit.
  if(d==Domain::LOCK&&lock_noting(t))value_short=tr(txt::lock_lock_only_short);
  // A thermostat's line without the room's temperature, then without its mode as well, where the whole has no room.
  if(tile_controls::degrees(t)&&fresh()&&t.available()&&!refused&&!set_by_hand){
    const unsigned parts=tile_controls::climate_parts(t.subtitle);
    value_short=tile_controls::climate_tile_shorter(t,parts,false);
  }
  // A vacuum's status ends on its battery; the unavailable and refused words and a line chosen by hand do not (#293).
  if(fresh() && t.available() && !refused){value_tail=tile_controls::vacuum_tail(t);value+=value_tail;}
  // A humidifier's humidity stays readable when its action word does not fit ("Humidif… · 38%").
  if(d==Domain::HUMIDIFIER && fresh() && t.available() && std::isfinite(t.current) && !set_by_hand)value_tail=" · "+tile_controls::humidity_text(t.current);
  // Direct controls: only a wide card in the standard layout has room for the panel.
  // A small slider on a double-width card is that panel's slider: it stands beside the name, where every other
  // control of a wide card stands and where the editor's mockup draws it. A single card keeps the strip under
  // its head (mini below), and so does a wide card too narrow for a panel.
  const bool taller=t.row_span()>1 && !w.full;
  // A page at rest (calm_look) has no panel and no slider: nothing there is worked until the screen wakes.
  const bool inline_panel=!calm_look && (w.wide||taller) && !w.full && t.inline_control=="slider" && !tile_controls::inline_kind(d).empty();
  bool with_panel=!calm_look && (w.wide||taller||preset_cell(w,t)) && !t.builtin() && !watch && fresh() && t.available() &&
                  (inline_panel || (!t.controls.empty() && t.inline_control!="slider"));
  // A panel needs its own width plus the icon and some name; a narrow wide card stays a plain card. What it
  // needs is what it takes: the cells its controls fill (layout_panel), or the toggle and the run key their own
  // width. The editor leaves them out by the same rule (ui-scale.ts panelFits), so what it draws is on the glass.
  if(with_panel && !w.full && !taller && w.wide){
    const bool lt=ui::large();
    const PanelMetrics pm=panel_metrics(lt);
    const std::string kind=tile_controls::panel_kind(t);
    const int panel_need=kind=="toggle"?pm.toggle_w:kind=="run"?pm.key_w*3/2:rest_content_width(w);
    if(content_width(w)<panel_need+pm.text_gap+ui::px(lt?54:36)+ui::px(60))with_panel=false;
  }
  // A wide card with a panel says what its control is doing, unless the second line was set by hand.
  // A thermostat's is its own line with what its -/+ already shows left out (tile_controls::climate_tile_line).
  if(with_panel && !set_by_hand){
    std::string status=tile_controls::degrees(t)?tile_controls::climate_tile_line(t,tile_controls::climate_parts(t.subtitle),tile_controls::panel_kind(t)=="setpoint"):tile_controls::status_text(t);
    if(!status.empty()){
      value=status;value_tail.clear();
      value_short=tile_controls::degrees(t)?tile_controls::climate_tile_shorter(t,tile_controls::climate_parts(t.subtitle),tile_controls::panel_kind(t)=="setpoint"):std::string();
    }
  }
  // A wish Home Assistant takes long to square says so where the state stands (docs/OPTIMISTIC.md).
  if(!t.builtin() && wish_slow(t.entity,esphome::millis())){value=tr(txt::tile_updating);value_short.clear();value_tail.clear();}
  // A second line wider than its room rolls by and stands still when it fits (dev, Tile::sub_scroll); with the scroll
  // off it ends in dots, as before. A big number never rolls: it takes a smaller face instead (the watch block below).
  // The mode goes first: LVGL's dots write themselves into the text, the roll keeps it whole. A still glass rolls
  // nothing, so the line takes its shorter wording there (fit_value) instead of words nobody gets to see.
  const bool roll=t.sub_scroll&&!watch&&!screen_motion::still();
  if(roll)marquee(w.value,true);
  else if(lv_label_get_long_mode(w.value)!=LV_LABEL_LONG_DOT)lv_label_set_long_mode(w.value,LV_LABEL_LONG_DOT);
  label(w.value, value);
  // Only a thermostat with controls takes a tap on its circle (climate_circle_event); every other card's circle is
  // part of the card and the card's own tap.
  // And only while its power key can do something (tile_controls::climate_power).
  if(tile_controls::thermostat(t)&&with_panel&&tile_controls::climate_power(t)!=tile_controls::ClimatePower::NONE)lv_obj_add_flag(w.circle,LV_OBJ_FLAG_CLICKABLE);else lv_obj_remove_flag(w.circle,LV_OBJ_FLAG_CLICKABLE);
  bool mini=!calm_look && t.inline_control=="slider" && !watch && t.available() && !with_panel;
  // The card's size class is the look's, never the cell's momentary height: a class that flips when the rows
  // grow (page buttons off) would reuse a clock's numeral labels as tick lines.
  bool large_tile=ui::large();
  lap(swipe_profile::TEXT);
  // Cards that replace the name/status layout entirely.
  bool bedside=t.is_bedside() && w.full;
  // The days ahead (forecast), or the next hours (hourly), which keep the days where a forecast has no hours.
  const bool by_day=t.display=="forecast" || t.display=="hourly", by_hour=t.display=="hourly" && t.extra().hours.size()>=2;
  bool clock=t.is_clock(), forecast=d==Domain::WEATHER && by_day && w.wide && (t.extra().forecast.size()>0 || by_hour) && fresh() && t.available();
  bool sunpath=d==Domain::SUN && t.display=="sunpath" && w.wide && !t.extra().sunrise.empty() && !t.extra().sunset.empty() && fresh() && t.available();
  bool graph=d==Domain::SENSOR && t.display=="graph" && t.has_history && !clock;
  // The energy card (firmware 0.47.0+) draws its own diagram, on any size it takes.
  bool energy=t.is_energy();
  // The calendar card (firmware 0.56.0+) draws its own head and what its room allows, on any size (calendar_card.h).
  bool calendar=d==Domain::CALENDAR && !w.key;
  // A sensor's meter (firmware 0.56.0+): a ring, a tape or a bar of cells, drawn on any size (meter_card.h). A key of a
  // bedside clock stays a key.
  bool meter=t.is_meter() && !w.key;
  // A plugin's tile (docs/PLUGINS.md) draws itself too, when this screen has its plugin; else it is a plain card.
  bool plugin=t.is_plugin() && plugin_host::known(t);
#ifdef SD_MOD_VACUUM_CARD
  // A robot's larger tile (docs/VACUUM.md, "A larger tile"): a map, rooms or routines with its keys, on a tall card.
  bool vacuum=d==Domain::VACUUM && !w.key && vacuum_face::shows(t);
#else
  constexpr bool vacuum=false;
#endif
  // A light as its glow, a weather tile as its sky (docs/SCENES.md): over the whole card, on any size.
#ifdef SD_MOD_SCENE_TILES
  const bool scene=!w.key && scene_tiles::shows(t);
#else
  constexpr bool scene=false;
#endif
  // The template tile (module text_card, firmware 0.58.0+) draws the rows Home Assistant rendered, on any size.
#ifdef SD_MOD_TEXT_CARD
  bool text=t.is_text();
#else
  constexpr bool text=false;
#endif
  // Used today and Solar today (module energy_history) draw today's hours beside or under their number.
#ifdef SD_MOD_ENERGY_HISTORY
  bool today=t.is_energy_today();
#else
  constexpr bool today=false;
#endif
  // The to-do card (module todo, firmware 0.61.0+) draws its list on any size; without the module a to-do list is a
  // tile like any other, with the number of open items as its state.
#ifdef SD_MOD_TODO
  bool todo_list=d==Domain::TODO && !w.key;
#else
  constexpr bool todo_list=false;
#endif
  bool custom=clock||forecast||sunpath||bedside||energy||plugin||calendar||meter||vacuum||text||todo_list||today||scene;
  if(!large_tile)pad_vertical(w.tile,watch||custom||graph?2:4);
  // A big value that stepped up to the setpoint's digits (the watch block below) keeps them until that block
  // decides again, so a card is not restyled twice a render. Only a card that goes through that block: a full card
  // (render_full) never decides again, and kept the digits of what its cell showed before, 30 px too tall, its value
  // under the card (the layout audit on the 3.5-inch, 2026-11-16; a redraw between two layouts used to hide it).
  const bool full_card=w.full && !bedside;
  if(!(watch && !full_card && setpoint_font && lv_obj_get_style_text_font(w.value,LV_PART_MAIN)==setpoint_font))
    set_font(w.value,watch && watch_value_font ? watch_value_font : w.value_font);
  // Both text boxes are one line high; the sizes come from the styles, not from a layout pass.
  int title_height=lv_font_get_line_height(lv_obj_get_style_text_font(w.title,LV_PART_MAIN));
  int value_height=lv_font_get_line_height(lv_obj_get_style_text_font(w.value,LV_PART_MAIN));
  lv_obj_set_height(w.value,value_height);
  int content_w=content_width(w),content_h=content_height(w);
  lap(swipe_profile::LAYOUT);
  w.busy_drawn = pending && !t.builtin();
  // A light drawn as its glow stands where the finger left it: no sheet over it, which would take the next finger too.
  set_busy(w,w.busy_drawn && !scene,large_tile);
  lap(swipe_profile::BUSY);
  for(auto *o:{w.title,w.value,w.circle,w.unit})set_hidden(o,custom);  // a big-value card on a short cell hides its circle again below
  if(!w.key)set_hidden(w.icon,plugin);  // a key that showed a value hid its icon; a plugin tile draws its own
  if(custom && w.picture)lv_obj_add_flag(w.picture,LV_OBJ_FLAG_HIDDEN);
  if(w.key){
    // A key of a bedside clock: the card is the key, round, with the tile's icon in the middle, or its value where
    // the value is what it is for (a temperature). Its name stands under it, drawn by its clock (render_bedside).
    lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);hide_panel(w);hide_extra(w);
    for(auto *o:{w.title,w.unit})set_hidden(o,true);
    const int d=std::max(1,std::min(content_w,content_h));
    lv_obj_set_size(w.circle,d,d);lv_obj_set_pos(w.circle,(content_w-d)/2,(content_h-d)/2);set_hidden(w.circle,false);
    std::string shown;
    if(fresh() && t.available() && key_shows_value(t))shown=key_value(t);
    set_hidden(w.icon,!shown.empty());set_hidden(w.value,shown.empty());
    if(shown.empty()){if(lv_obj_get_style_text_font(w.icon,LV_PART_MAIN)!=w.icon_font)set_font(w.icon,w.icon_font);center_icon(w.icon);}
    else{
      const lv_font_t *face=control_font && text_width(shown,control_font)<=d-ui::px(8)?control_font:w.value_font;
      set_font(w.value,face);set_text_align(w.value,LV_TEXT_ALIGN_CENTER);label(w.value,shown);
      const int vh=lv_font_get_line_height(face);lv_obj_set_size(w.value,d,vh);lv_obj_set_pos(w.value,(content_w-d)/2,(content_h-vh)/2);
    }
    lap(swipe_profile::GEOMETRY);
  }else if(t.is_button()){
    button_view::layout(w,t,value,content_w,content_h,title_height,value_height);
    lap(swipe_profile::GEOMETRY);
  }else if(energy){
    lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);hide_panel(w);lv_obj_add_flag(w.progress,LV_OBJ_FLAG_HIDDEN);
    lap(swipe_profile::GEOMETRY);
    energy_view::render(w,t,content_w,content_h);
    lap(swipe_profile::CUSTOM);
  }else if(calendar){
    lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);hide_panel(w);lv_obj_add_flag(w.progress,LV_OBJ_FLAG_HIDDEN);
    if(w.picture)lv_obj_add_flag(w.picture,LV_OBJ_FLAG_HIDDEN);
    lap(swipe_profile::GEOMETRY);
    calendar_view::render(w,t,content_w,content_h);
    lap(swipe_profile::CUSTOM);
#ifdef SD_MOD_ENERGY_HISTORY
  }else if(today){
    lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);hide_panel(w);lv_obj_add_flag(w.progress,LV_OBJ_FLAG_HIDDEN);
    if(w.picture)lv_obj_add_flag(w.picture,LV_OBJ_FLAG_HIDDEN);
    lap(swipe_profile::GEOMETRY);
    energy_history_view::render_tile(w,t,content_w,content_h);
    lap(swipe_profile::CUSTOM);
#endif
#ifdef SD_MOD_TEXT_CARD
  }else if(text){
    lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);hide_panel(w);lv_obj_add_flag(w.progress,LV_OBJ_FLAG_HIDDEN);
    if(w.picture)lv_obj_add_flag(w.picture,LV_OBJ_FLAG_HIDDEN);
    lap(swipe_profile::GEOMETRY);
    text_card_view::render(w,t,content_w,content_h);
    lap(swipe_profile::CUSTOM);
#endif
#ifdef SD_MOD_TODO
  }else if(todo_list){
    lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);hide_panel(w);lv_obj_add_flag(w.progress,LV_OBJ_FLAG_HIDDEN);
    if(w.picture)lv_obj_add_flag(w.picture,LV_OBJ_FLAG_HIDDEN);
    lap(swipe_profile::GEOMETRY);
    todo_view::render(w,t,content_w,content_h);
    lap(swipe_profile::CUSTOM);
#endif
  }else if(meter){
    lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);hide_panel(w);lv_obj_add_flag(w.progress,LV_OBJ_FLAG_HIDDEN);
    if(w.picture)lv_obj_add_flag(w.picture,LV_OBJ_FLAG_HIDDEN);
    lap(swipe_profile::GEOMETRY);
    meter_view::render(w,t,content_w,content_h);
    lap(swipe_profile::CUSTOM);
#ifdef SD_MOD_SCENE_TILES
  }else if(scene){
    lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);hide_panel(w);lv_obj_add_flag(w.progress,LV_OBJ_FLAG_HIDDEN);
    lap(swipe_profile::GEOMETRY);
    scene_tiles::render(w,t,value,content_w,content_h);
    lap(swipe_profile::CUSTOM);
#endif
#ifdef SD_MOD_VACUUM_CARD
  }else if(vacuum){
    lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);hide_panel(w);lv_obj_add_flag(w.progress,LV_OBJ_FLAG_HIDDEN);
    if(w.picture)lv_obj_add_flag(w.picture,LV_OBJ_FLAG_HIDDEN);
    lap(swipe_profile::GEOMETRY);
    vacuum_face::render(w,t,content_w,content_h);
    lap(swipe_profile::CUSTOM);
#endif
  }else if(plugin){
    lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);hide_panel(w);lv_obj_add_flag(w.progress,LV_OBJ_FLAG_HIDDEN);
    if(w.picture)lv_obj_add_flag(w.picture,LV_OBJ_FLAG_HIDDEN);
    lap(swipe_profile::GEOMETRY);
    plugin_host::render(w,t,content_w,content_h);
    lap(swipe_profile::CUSTOM);
  }else if((t.live()||t.is_map())&&render_camera_card(w,t,content_w,content_h)){
    lap(swipe_profile::GEOMETRY);
  }else if(t.favorite()&&render_favorite_card(w,t,content_w,content_h)){
    label(w.value,value);
    lap(swipe_profile::GEOMETRY);
  }else if(media_large_card(w,t)){
    render_media_large(w,t,content_w,content_h);
    lap(swipe_profile::GEOMETRY);
  }else if((taller||(w.full&&(tile_controls::cover_tilt_selected(t)||cover_windowed(t)||tile_controls::climate_modes_selected(t)))||
            (!calm_look&&!w.full&&t.row_span()==1&&t.inline_control!="slider"&&(cover_row_card(t)||preset_cell(w,t))))&&!custom&&!watch&&!graph&&
     render_tall(w,t,with_panel,content_w,content_h)){
    lap(swipe_profile::GEOMETRY);
  }else if(w.full && !bedside){
    lap(swipe_profile::GEOMETRY);
    render_full(w,t,custom,clock,sunpath,graph,mini,with_panel,large_tile,value,unit,content_w,content_h);
    lap(swipe_profile::CUSTOM);
  }else if(!custom && !watch && !mini && !graph && !with_panel && !w.wide && tile_height(w)>=2*ui::cell_height()){
    // A cell at least twice the look's height shows its icon above its name and state, like a full card does.
    lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);hide_panel(w);hide_extra(w);lv_obj_add_flag(w.unit,LV_OBJ_FLAG_HIDDEN);
    set_font(w.title,w.title_font);title_height=lv_font_get_line_height(w.title_font);lv_obj_set_height(w.title,title_height);
    const int circle=large_tile?std::min(content_w,content_h*45/100):std::min(content_w,content_h*40/100);
    const int gap=ui::px(large_tile?10:6);
    const int block=circle+gap+title_height+head_gap()+value_height;  // the state head_gap() under the name, as in head_row
    const int top=std::max(0,(content_h-block)/2);
    lv_obj_set_size(w.circle,circle,circle);lv_obj_set_pos(w.circle,(content_w-circle)/2,top);
    if(lv_obj_get_style_text_font(w.icon,LV_PART_MAIN)!=w.icon_font){set_font(w.icon,w.icon_font);}
    center_icon(w.icon);tile_picture_place(w,t,circle,(content_w-circle)/2,top);
    set_text_align(w.title,LV_TEXT_ALIGN_CENTER);set_text_align(w.value,LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(w.title,0,top+circle+gap);lv_obj_set_width(w.title,content_w);
    lv_obj_set_pos(w.value,0,top+circle+gap+title_height+head_gap());lv_obj_set_width(w.value,content_w);
    fit_value(w.value,value,value_short,value_tail,content_w,roll);
    lap(swipe_profile::CUSTOM);
  }else if(custom){
    lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);hide_panel(w);
    // The hidden name back to the card's own font and alignment, so nothing of the card the slot showed before (a
    // centred tall card) stays on it for the next tile to inherit (firmware 0.3.2).
    set_font(w.title,w.title_font);set_text_align(w.title,LV_TEXT_ALIGN_LEFT);set_text_align(w.value,LV_TEXT_ALIGN_LEFT);
    lap(swipe_profile::GEOMETRY);
    if(bedside)render_bedside(w,t,content_w,content_h);
    else if(clock)render_clock(w,t,large_tile,content_w,content_h);
    else if(sunpath)render_sunpath(w,t,large_tile,content_w,content_h);
    else render_forecast(w,t,large_tile,content_w,content_h);
    lap(swipe_profile::CUSTOM);
  }else{
  // A single-width graph takes the slider strip; a wide graph takes the right half.
  bool graph_strip=graph && !w.wide, graph_side=graph && w.wide;
  int chart_w=graph_side?content_w*55/100:0;
  lap(swipe_profile::GEOMETRY);
  int panel_w=with_panel && !graph?layout_panel(w,t,large_tile,content_w,content_h):0;
  if(!panel_w)hide_panel(w);
  lap(swipe_profile::PANEL);
  // A slot that just held a full card gets its own name font, one-line box and left-aligned text back. A name with
  // room gets bigger letters (name_font).
  const lv_font_t *title_face=name_font(w,content_w-chart_w-panel_w);
  set_font(w.title,title_face);set_text_align(w.title,LV_TEXT_ALIGN_LEFT);set_text_align(w.value,LV_TEXT_ALIGN_LEFT);
  title_height=lv_font_get_line_height(title_face);lv_obj_set_height(w.title,title_height);
  int text_height=title_height+head_gap()+value_height;
  int slider_height=ui::px(large_tile?28:8);
  // The circle follows the board's icon size (TILE_ICON_SIZE), so a 73 pt icon on a 294 dpi panel gets its disc;
  // the watch and mini circles keep their ratios to it.
  const int base_circle=w.base_circle>0?w.base_circle:(ui::px(large_tile?54:36));
  int circle_size=watch?(large_tile?base_circle*26/54:base_circle/2):(mini||graph_strip)?base_circle*2/3:base_circle;
  lv_obj_set_size(w.circle,circle_size,circle_size);
  // A strip that leaves the two lines no room takes what is left instead: a board with more rows than the look
  // was drawn for has short cells, and the name and the value were drawn over the slider (or the graph). When even
  // that leaves the strip below its least, the head keeps the room its circle and one line need, and the name and
  // the value share that line (one_line below).
  // The strip and the head were drawn for the look's cell (ui::cell_height). A cell taller than that has surplus,
  // and a graph, which is the card's picture and not a control, takes all of it: on a 10.1 inch (162 px where the
  // look wants 108) the name and the value keep the look's place at the top and the graph runs under them to the
  // bottom of the card, instead of standing thin under a head centred in the air. A slider keeps its thumb-thick
  // strip and its head stands in the room that is left. A cell of the look's height, or a shorter one, is laid
  // out exactly as before.
  if(mini||graph_strip){
    const int least=ui::px(large_tile?14:6),gap=ui::px(large_tile?6:3);
    const int look_h=std::min<int>(content_h,ui::cell_height()-lv_obj_get_style_space_top(w.tile,LV_PART_MAIN)-lv_obj_get_style_space_bottom(w.tile,LV_PART_MAIN));
    const int head_need=look_h-text_height-gap>=least?text_height:std::max(title_height,circle_size);
    slider_height=std::max(least,std::min(slider_height,look_h-head_need-gap));
    if(graph_strip)slider_height+=content_h-look_h;
  }
  int header_height=(mini||graph_strip)?content_h-slider_height-(ui::px(large_tile?6:3)):content_h;
  int text_y=std::max(0,(header_height-text_height)/2);
  // Two lines stay while the value's letters keep two pixels of air above the strip (its line box may hang into
  // the gap, as on a CYD); when the strip would touch them, the name and the value share one line, the value at
  // the right as in a row of Home Assistant (three rows on a 4.3 inch: 39 px above the strip for 58 px of lines).
  const lv_font_t *value_face=lv_obj_get_style_text_font(w.value,LV_PART_MAIN);
  // The plain head (a single or double-width card, with or without a panel) stands by the one rule, head_row,
  // centred on the room it got on this grid. The watch and the strip cards place their smaller circle themselves.
  const bool plain=!watch && !(mini||graph_strip);
  // A card without a strip shares the line the same way when its room is too low for two (tile_widgets_lvgl.h
  // head_shares_line): a card in a section one row high, whose title takes its room from that one row (a reTerminal
  // D1001, 2026-11-29: 33 px of room for 51 px of lines, and the state's line ended 4 px under the card's foot).
  // A strip card places its own head, so the one rule (head_row) does not reach it: it centres a lone name here,
  // by the same "there is only one line" branch it already had for a head squeezed by its strip.
  const bool one_line=plain ? !value.empty() && head_shares_line(header_height,lv_obj_get_style_pad_bottom(w.tile,LV_PART_MAIN),text_height)
      : (mini||graph_strip) && (value.empty() ||
      text_y+title_height+head_gap()+value_height-value_face->base_line+(ui::px(2))>header_height+(ui::px(large_tile?6:3)));
  if(one_line){text_height=title_height;text_y=std::max(0,(header_height-title_height)/2);}
  const lv_font_t *icon_font=watch && watch_icon_font ? watch_icon_font : (mini||graph_strip) && mini_icon_font ? mini_icon_font : w.icon_font;
  if(lv_obj_get_style_text_font(w.icon,LV_PART_MAIN)!=icon_font)set_font(w.icon,icon_font);center_icon(w.icon);
  const HeadRow head=plain?head_row(w,large_tile,circle_size,header_height,title_height,value.empty()||one_line?0:value_height):HeadRow{};
  if(plain){circle_size=head.circle;lv_obj_set_size(w.circle,circle_size,circle_size);}
  int text_x=watch?0:plain?head.text_x:circle_size+(ui::px(large_tile?8:6));
  lv_obj_set_pos(w.title,text_x,watch?0:plain?head.title_y:text_y);
  lv_obj_set_pos(w.value,text_x,watch?(ui::px(large_tile?42:19)):plain?head.value_y:text_y+title_height+head_gap());
  const int circle_y=plain?head.circle_y:watch?0:std::max<int>(2-lv_obj_get_style_space_top(w.tile,LV_PART_MAIN),(header_height-circle_size)/2);
  lv_obj_set_pos(w.circle,0,circle_y);
  tile_picture_place(w,t,circle_size,0,circle_y);
  // Use the requested coordinates: LVGL getters still return the previous
  // layout until its next pass when a slot changes from watch/slider to normal.
  int text_room=content_w-chart_w-(graph_side?(ui::px(large_tile?10:6)):0)-panel_w;
  // A navigation tile ends in a chevron, as a row in Home Assistant's settings does.
  const lv_font_t *chevron_font=mini_icon_font?mini_icon_font:w.icon_font;
  int chevron_w=t.is_page() && !watch?lv_font_get_line_height(chevron_font):0;
  if(chevron_w)text_room-=chevron_w+(ui::px(large_tile?8:4));
  lv_obj_set_width(w.title,std::max(1,text_room-text_x));
  int value_room=std::max(1,text_room-text_x);
  lv_obj_set_width(w.value,value_room);
  fit_value(w.value,value,value_short,value_tail,value_room,roll);
  if(one_line){
    lv_point_t need;lv_text_get_size(&need,lv_label_get_text(w.value),value_face,0,0,LV_COORD_MAX,LV_TEXT_FLAG_EXPAND);
    const int line_w=std::max(1,text_room-text_x),value_w=std::max(1,std::min((int)need.x+2,line_w*55/100));
    set_text_align(w.value,LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_pos(w.value,text_room-value_w,text_y+title_height-value_height);lv_obj_set_width(w.value,value_w);
    lv_obj_set_width(w.title,std::max(1,line_w-value_w-(ui::px(large_tile?6:3))));
    fit_value(w.value,value,value_short,value_tail,value_w,roll);
  }
  if(watch){
    int gap=ui::px(large_tile?6:2),header=std::max(circle_size,title_height);
    set_font(w.unit,w.value_font);set_text_align(w.unit,LV_TEXT_ALIGN_LEFT);
    label(w.unit,unit);
    lv_point_t size;lv_text_get_size(&size,unit.c_str(),w.value_font,0,0,LV_COORD_MAX,LV_TEXT_FLAG_EXPAND);
    int unit_width=unit.empty()?0:std::min((int)size.x,text_room-20);
    const int unit_gap=unit_width?unit_width+(ui::px(large_tile?6:3)):0;
    int number_x=0,number_width=text_room-unit_gap,unit_x=text_room-unit_width;
    // A big value grows into a cell taller than the look was drawn for (a 10.1 inch draws 162 px where the look
    // wants 108): the number takes the setpoint's digits, the largest face a board carries, when they fit under
    // the icon and the name and beside the unit, and the value has no letter that face lacks (it carries digits,
    // a sign, a point, a comma and a degree; a word keeps the value's own face). A 4-inch Guition has no such
    // room and keeps its face.
    const lv_font_t *face=watch_value_font?watch_value_font:w.value_font;
    if(setpoint_font && header+gap+lv_font_get_line_height(setpoint_font)<=content_h && text_width(value,setpoint_font)<=number_width && face_covers(setpoint_font,value))face=setpoint_font;
    if(lv_obj_get_style_text_font(w.value,LV_PART_MAIN)!=face){set_font(w.value,face);label(w.value,value);fit_value(w.value,value,value_short,value_tail,value_room);}
    value_height=lv_font_get_line_height(face);lv_obj_set_height(w.value,value_height);
    // The icon and the name above the number while the three fit the cell, the number in the largest watch face that
    // lets them (firmware 0.35.0): a lower cell keeps its icon with a smaller number before it gives the icon up.
    // Only a cell too short even for the smaller face (three rows on a 4.3 inch before, 65 px) stands the number
    // in the middle of the card with the name small in the top-left corner, and the icon goes.
    bool stacked=header+gap+value_height<=content_h;
    if(!stacked && watch_font && watch_font!=face && header+gap+lv_font_get_line_height(watch_font)<=content_h &&
       text_width(value,watch_font)<=number_width && face_covers(watch_font,value)){
      face=watch_font;set_font(w.value,face);label(w.value,value);fit_value(w.value,value,value_short,value_tail,value_room);
      value_height=lv_font_get_line_height(face);lv_obj_set_height(w.value,value_height);
      stacked=true;
    }
    int group_y=stacked?std::max(0,(content_h-header-gap-value_height)/2):0;
    int value_y=stacked?group_y+header+gap:0;
    set_hidden(w.circle,!stacked);
    if(stacked){
      lv_obj_set_pos(w.circle,0,group_y+(header-circle_size)/2);
      lv_obj_set_pos(w.title,circle_size+(ui::px(large_tile?6:4)),group_y+(header-title_height)/2);
      lv_obj_set_width(w.title,text_room-circle_size-(ui::px(large_tile?6:4)));
    }else{
      set_font(w.title,w.value_font);
      const int name_h=lv_font_get_line_height(w.value_font);
      lv_obj_set_pos(w.title,0,0);lv_obj_set_size(w.title,text_room,name_h);
      // The number under the name, never in its box (firmware 0.35.0): the largest of the board's faces that fits the
      // rest of the card, so a lower cell (a 4-inch with four rows, eleven millimetres) gets a smaller number with air
      // above it instead of the big one pressed against the name. The line may end in the padding, never past the
      // border. Before, the big face stayed and its top space ran into the name's line.
      const int below=name_h+ui::px(2),floor_y=content_h+lv_obj_get_style_space_bottom(w.tile,LV_PART_MAIN)-2;
      const lv_font_t *ladder[]={face,watch_font,w.value_font};
      const lv_font_t *fitted=w.value_font;
      for(const lv_font_t *f:ladder){
        if(!f || (f!=w.value_font && !face_covers(f,value)))continue;
        if(below+lv_font_get_line_height(f)<=floor_y && text_width(value,f)<=number_width){fitted=f;break;}
      }
      if(fitted!=face){face=fitted;set_font(w.value,face);label(w.value,value);}
      value_height=lv_font_get_line_height(face);lv_obj_set_height(w.value,value_height);
      value_y=std::max(below,(content_h-value_height)/2);
      value_y=std::min<int>(value_y,floor_y-value_height);
      fit_value(w.value,value,value_short,value_tail,number_width);
      lv_point_t number;lv_text_get_size(&number,lv_label_get_text(w.value),lv_obj_get_style_text_font(w.value,LV_PART_MAIN),0,0,LV_COORD_MAX,LV_TEXT_FLAG_EXPAND);
      number_width=std::max(1,std::min(number_width,(int)number.x+2));
      number_x=std::max(0,(text_room-number_width-unit_gap)/2);unit_x=number_x+number_width+(unit_gap-unit_width);
    }
    lv_obj_set_pos(w.value,number_x,value_y);lv_obj_set_width(w.value,number_width);
    lv_obj_set_pos(w.unit,unit_x,value_y+value_height-lv_font_get_line_height(w.value_font));
    lv_obj_set_size(w.unit,unit_width,lv_font_get_line_height(w.value_font));
    set_hidden(w.unit,!unit_width);
  }else if(chevron_w){
    set_font(w.unit,chevron_font);set_text_align(w.unit,LV_TEXT_ALIGN_RIGHT);label(w.unit,"\U000F0142");
    lv_obj_set_pos(w.unit,content_w-chevron_w,std::max(0,(header_height-chevron_w)/2));lv_obj_set_size(w.unit,chevron_w,chevron_w);
    lv_obj_remove_flag(w.unit,LV_OBJ_FLAG_HIDDEN);
  }else lv_obj_add_flag(w.unit,LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_size(w.slider,content_w,slider_height);lv_obj_set_ext_click_area(w.slider,slider_zone(w,slider_height));
  slider_handle(w.slider,content_w,slider_height);
  if(mini){lv_obj_remove_flag(w.slider,LV_OBJ_FLAG_HIDDEN);travel_look(w.slider,t,false,true);if(!lv_obj_has_state(w.slider,LV_STATE_PRESSED) && lv_slider_get_value(w.slider)!=slider_value(t))lv_slider_set_value(w.slider,slider_value(t),LV_ANIM_OFF);}
  else lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);
  lap(swipe_profile::GEOMETRY);
  if(graph_strip)render_graph(w,t,large_tile,0,content_h-slider_height,content_w,slider_height);
  else if(graph_side)render_graph(w,t,large_tile,content_w-chart_w,0,chart_w,content_h);
  else hide_extra(w);
  lap(swipe_profile::CUSTOM);
  }
  // Home Assistant's rule (Tile::active): what it calls inactive is grey, such as an airco that is off, a closed
  // blind, a docked robot or a player in standby (firmware 0.2.71+). A built-in card has no state and keeps its colour.
  bool on = t.builtin() || (fresh() && t.active());
  // A closed blind's slider keeps the blind's colour while its card is grey, as in Home Assistant (Tile::slider_active).
  bool slider_on = fresh() && t.slider_active();
  bool available=fresh() && t.available();
  // A locked lock is inactive in Home Assistant and still green, not grey (--state-lock-locked-color); a lock that
  // waits for the second tap is orange.
  const bool lock_tile=d==Domain::LOCK;
  if(lock_tile)on=available;
  int palette_state=(available?2:0)|(on?1:0)|(slider_on?4:0)|((card_art(t)&&w.picture&&!lv_obj_has_flag(w.picture,LV_OBJ_FLAG_HIDDEN))?8:0)|
                    (lock_tile&&lock_asking(t,false)?16:0)|(lock_tile?(int)(lock_panel::color(t.state)&0xFF)<<8:0);
  // An alarm panel's circle beats while it counts down or goes off, and springs once when it arms or disarms.
  if (d == Domain::ALARM_CONTROL_PANEL || d == Domain::LOCK || w.alarm_look || w.alarm_mark) alarm_tile_look(slot, &t);
  // A template tile Home Assistant rendered empty hides its card as "Background: none" does (module text_card).
#ifdef SD_MOD_TEXT_CARD
  const bool bare=t.transparent||(t.is_text()&&text_card_view::empty(t));
#else
  const bool bare=t.transparent;
#endif
  // A plugin tile may give its card a colour of its own (plugin API 0.26, ui::set_card_color): it goes over the tile's.
  const theme::Face face=card_face(w);
#ifdef SD_MOD_SECTIONS
  // The card's look and what lies behind it are part of what it was painted for: a card that moves into or out of a
  // section whose tiles follow its contrast is painted again (sections::place traded its shared styles already).
  const uint64_t paint=uint64_t(face.key())|(bare?1ull<<27:0)|(w.look_other?1ull<<25:0)|(w.ground_other?1ull<<26:0)|(uint64_t(w.ground_role)<<32);
#else
  const uint32_t paint=face.key()|(bare?1u<<25:0);  // a board without sections: every card in the screen's look on the page
#endif
  // Home Assistant's colour for the state (tile_controls::accent), and a lamp's own colour while it is on.
  uint32_t accent=lock_tile?lock_accent(t):tile_controls::accent(t);
  // A lamp's own colour goes through Home Assistant's contrast rule before it reaches the glass
  // (tile_controls::lamp_accent, which the colour card's brightness row asks too, and lamp_color under it, shared with
  // the lamp page of a group): a white bulb keeps the amber of a lamp that is on.
  if(d==Domain::LIGHT && on)
    accent=tile_controls::lamp_accent(t);
  // A button is painted from its key's colour (docs/BUTTON.md).
  // (a key's colour or its neutral look, apart: black is a colour of its own)
  if(t.is_button())accent=t.button&&t.button->colored?t.button->color:1u<<24;
  const bool bold_key=t.is_button()&&t.button&&theme::cap_strong(t.button->paint(),t.button->bold);
  // Everything the pass below reads, compared whole (PaintedFrom): a card whose background alone changed (firmware 0.17.0)
  // or whose colour alone changed (GitHub #349) is painted again, one whose inputs are all as they were is not.
  // A large value's small icon (render_slot's watch block) stands in a disc hardly larger than itself, or smaller, as the
  // glyph comes from one font or the other: two thirds of the disc or more, where a tile's own disc leaves half around it.
  const int disc_size=lv_obj_get_style_width(w.circle,LV_PART_MAIN),glyph_size=lv_font_get_line_height(lv_obj_get_style_text_font(w.icon,LV_PART_MAIN));
  const bool tight=!w.key&&t.display=="watch"&&disc_size*2<glyph_size*3;
  const PaintedFrom from{palette_state, uint64_t(paint)|(t.is_button()?1ull<<60:0)|(bold_key?1ull<<61:0)|(tight?1ull<<62:0), accent, w.key, t.is_page(), letterboxed(w), slider_bar_shown(t, slider_on), w.extra_mode};
  if (w.painted == from && !w.panel_dirty) { style_tall(w,t);ring_favorite(w,t);lap(swipe_profile::GEOMETRY); return; }
  w.painted = from;w.panel_dirty=false;
  uint32_t state_color=on?accent:theme::STATE_OFF;
  auto color=lv_color_hex(theme::state(state_color));
  // A tile's disc and its glyph say on and off as a pair (theme::tile_disc), a key tile's too, whose circle is the
  // tile itself and carries its words.
  const theme::Dress disc_look=theme::tile_disc(state_color,available,w.key,tight);
  auto circle_color=lv_color_hex(disc_look.ground);
  // Very pale bulbs still need a visible icon: a touch darker on a light card, a touch lighter on a dark one.
  auto icon_color=lv_color_hex(disc_look.ink);
  // Off: a grey track without fill or handle, as in Home Assistant.
  const uint32_t fill=slider_on?accent:theme::STATE_OFF;
  auto fill_color=lv_color_hex(theme::state(fill));
  set_color(w.slider,LV_STYLE_BG_COLOR,fill_color,LV_PART_INDICATOR);
  set_color(w.slider,LV_STYLE_BG_COLOR,lv_color_hex(theme::track(fill)),LV_PART_MAIN);
  slider_bar(w.slider,slider_bar_shown(t,slider_on));
  // Every card, the one over the whole page too, is white or its own pastel (firmware 0.2.77+): the state shows in the
  // icon and the controls, as on the other sizes. Firmware 0.2.62 to 0.2.76 tinted a full-page card in its state colour
  // while it was on.
  press_ground(w.tile,letterboxed(w)?theme::color(theme::CAMERA_PAGE):lv_color_hex(theme::surface(face)));
  set_number(w.tile,LV_STYLE_BORDER_WIDTH,1);
  // "Background: none" hides only the card; geometry and padding stay identical, and the press still shows because
  // it lives on the PRESSED state: a shade of what the finger sees, what is behind the card there (the page or its
  // section), the card everywhere else.
  // A button's card stays as it is under a finger: its key sinks instead (button_view::draw).
  set_color(w.tile,LV_STYLE_BG_COLOR,lv_color_hex(bare ? theme::pressed(card_ground(w)) : t.is_button() ? theme::surface(face) : theme::pressed(face)),LV_STATE_PRESSED);
  set_number(w.tile,LV_STYLE_BG_OPA,bare&&!letterboxed(w) ? LV_OPA_TRANSP : LV_OPA_COVER);
  set_number(w.tile,LV_STYLE_BORDER_OPA,bare ? LV_OPA_TRANSP : LV_OPA_COVER);
  // The hairline sets the card off from what is behind it: in a contrast section that is the other look, so a card of
  // the page's own colour takes the other look's line (a light line drew a white frame round a cover on a dark panel).
  uint32_t line;
  {
#ifdef SD_MOD_SECTIONS
    theme::LookScope line_look(w.look_other || (face.kind == theme::Face::CARD && w.ground_role == theme::SECTION_CONTRAST));
#endif
    line = theme::outline(face);
  }
  set_color(w.tile,LV_STYLE_BORDER_COLOR,lv_color_hex(line));
  set_color(w.circle,LV_STYLE_BG_COLOR,circle_color);
  // A button's icon stands on its key with no disc of its own (docs/BUTTON.md).
  set_number(w.circle,LV_STYLE_BG_OPA,t.is_button()?LV_OPA_TRANSP:LV_OPA_COVER);
  theme::rim(w.circle,!w.key&&disc_look.rim>0);
  set_color(w.icon,LV_STYLE_TEXT_COLOR,icon_color);
#ifdef SD_MOD_LIVING_ICONS
  // One thing moves on a tile: where a bar of modes shows the one at work, the tile's own icon stands.
  living_icons::dress(w.icon,available&&!w.key&&tile_controls::at_work(t)&&!mode_bar_segments(w));
#endif
  // A key is its circle: the card takes the circle's colour and its press, with no border (firmware 0.8.0+).
  if(w.key){
    set_color(w.tile,LV_STYLE_BG_COLOR,circle_color);
    set_color(w.tile,LV_STYLE_BG_COLOR,lv_color_hex(theme::pressed(available?theme::tint(state_color,38):theme::hex(theme::TRACK))),LV_STATE_PRESSED);
    set_number(w.tile,LV_STYLE_BG_OPA,LV_OPA_COVER);set_number(w.tile,LV_STYLE_BORDER_OPA,LV_OPA_TRANSP);
    theme::rim(w.tile,disc_look.rim>0);
  }
  auto title_color=theme::color(theme::INK);
  auto value_color=w.key ? lv_color_hex(theme::on_key(state_color,available)) : theme::color(face.kind!=theme::Face::CARD ? theme::SLATE : theme::MUTED);
  set_color(w.unit,LV_STYLE_TEXT_COLOR,theme::color(t.is_page()?theme::CHEVRON:theme::SLATE));
  set_color(w.title,LV_STYLE_TEXT_COLOR,title_color);
  set_color(w.value,LV_STYLE_TEXT_COLOR,value_color);
  // A button is its key (button_view::paint): no card around it, its words in its key's ink.
  if(t.is_button())button_view::paint(w,t,bold_key);
  else set_number(w.tile,LV_STYLE_BG_OPA,LV_OPA_COVER,LV_STATE_PRESSED);
  // The controls take the state's colour even while the card is grey: a closed blind's position slider stays coloured
  // (Tile::slider_active), while the slider of something off turns grey and the Off mode key has a grey of its own.
  style_panel(w,t,lv_color_hex(theme::state(accent)),title_color);
  style_tall(w,t);
  ring_favorite(w,t);
  // Custom parts follow the card palette: text like the title, lines/dots in the accent.
  // The sun path sets its own colours on every render, the sunlit area under its arc too: taking the
  // accent here made that area orange after a palette change and yellow again after the next minute.
  if(w.extra_mode!="sunpath")w.fill_color=lv_color_hex(theme::area(theme::state(state_color)).ground);
  w.graph_line=color;
  // The media tile (firmware 0.2.64+) paints its own parts on every render: keys, the bar and the cover's placeholder
  // in the media colours, not the card's.
  // A clock's minute hand and its centre stand on the card, not on a disc: the icon's colour on a card, which on a
  // glass of ink is ink (the disc's own ink is paper there, and the hand was not there).
  const lv_color_t hand_color=available?lv_color_hex(theme::icon(state_color)):icon_color;
  if(w.extra_mode=="bedside"||w.extra_mode=="library"){}  // render_bedside and the clock library paint their own parts
  else if(w.extra_mode=="calm"||w.extra_mode=="flip")paint_face(w,title_color,value_color,icon_color);
  else for(unsigned i=0;i<w.parts.size() && w.extra_mode!="media" && w.extra_mode!="media_large" && w.extra_mode!="tall" && w.extra_mode!="cover_tilt" && w.extra_mode!="forecast" && w.extra_mode!="forecast_rows" && w.extra_mode!="week" && w.extra_mode!="favorite" && w.extra_mode!="energy" && w.extra_mode!="calendar_card" && w.extra_mode!="meter_card" && w.extra_mode!="scene";++i){
    auto *p=w.parts[i];if(!p)continue;
    bool muted=w.extra_mode=="sunpath" ? i>=1 : w.extra_mode=="calendar" ? i==15||i==17 : w.extra_mode=="digital" ? i==16||i==17 : i==16;
    if(lv_obj_check_type(p,&lv_label_class))set_color(p,LV_STYLE_TEXT_COLOR,muted?value_color:title_color);
    else if(w.extra_mode=="sunpath")continue;
    else if(lv_obj_check_type(p,&lv_line_class))set_color(p,LV_STYLE_LINE_COLOR,w.extra_mode=="graph"?color:i==18?lv_color_hex(theme::foreground(theme::ha::ALARM)):i<12?value_color:i==13?hand_color:title_color);
    else set_color(p,LV_STYLE_BG_COLOR,i==14?hand_color:value_color);
  }
  lap(swipe_profile::PALETTE);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
