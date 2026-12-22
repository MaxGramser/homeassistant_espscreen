// Four times a second: what moves on by itself, and what is drawn again when the look or the rest of the page changes.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: tests/test_kept_pages.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
inline uint32_t last_live_second=0;
inline int last_clock_minute=-2;
inline bool was_fresh=false;
inline void saver_wish_tick(uint32_t now);
inline void saver_motion_tick(uint32_t now);
inline void tick() {
  // A finger's wish on the screensaver's player goes out, or comes back without a word (saver_wish).
  saver_wish_tick(esphome::millis());
  // A photo of the screensaver that moves takes its next pixel.
  saver_motion_tick(esphome::millis());
#ifndef ESP_SCREEN_HOST
  // Asked to hang the other way (hang): the answer went out, the preferences are written, the screen starts again.
  if (turn_restart_at && esphome::millis() - turn_restart_at > 500) { turn_restart_at = 0; esphome::App.safe_reboot(); }
#endif
  // The network lost or found again changes the whole glass: the Wi-Fi message over everything, or the pages back.
  static bool wifi_shown = false;
  if (const bool shown = wifi_status::problem().shown; shown != wifi_shown) {
    wifi_shown = shown;
    if (shown) ESP_LOGW("wifi_status", "No Wi-Fi: the glass says how to fix it");
    else ESP_LOGI("wifi_status", "Wi-Fi back: the pages again");
    if (room_label) { mark_all(redraw_log::Why::wifi); render(room_label); } else refresh_all(redraw_log::Why::wifi);
  }
  if(detail_root && !lv_obj_has_flag(detail_root,LV_OBJ_FLAG_HIDDEN) && detail_tile()){
    auto &t=*detail_tile();bool waiting=t.loading(esphome::millis());
    // The history the card waits for: drawn once it is here (a finger on the screen holds that back), asked for
    // again every 30 s, and after 8 s without it (an app from before 0.2.59, Home Assistant away) the card says so.
    if(history_chart.status&&!history_chart.ready){
      const uint32_t now=esphome::millis();
      if(history_fits(t))refresh_detail(detail_index);
      else if(now-history_asked_at>30000)history_request(t.entity,history_hours);
      else if(now-history_asked_at>8000)label(history_chart.status,tr(txt::history_unavailable));
    }
    // The card's keys wait with it; only a change touches them, and then the parts that fade for a reason of their own
    // paint that again (docs/CARD_PARTS.md).
    const bool blocked=waiting||!fresh()||!t.available();
    if(blocked!=card_blocked){
      card_blocked=blocked;
      for(unsigned i=0;i<detail_action_count;++i){if(blocked)lv_obj_add_state(detail_actions[i],LV_STATE_DISABLED);else lv_obj_remove_state(detail_actions[i],LV_STATE_DISABLED);}
      card_repaint(t);
    }
    std::string status=waiting?std::string(tr(t.confirmed?txt::tile_confirmed:txt::tile_command_sent)):card_status(t,detail_status_brief);
    if(detail_status)label(detail_status,waiting?status:screen_text::with_unit(status,t.unit));
    // The vacuum card lays its state out with the room and battery beside it, so a new text draws the
    // card again; once Home Assistant answered, the new state says enough.
    if(detail_badge_status && t.domain()==Domain::VACUUM){
      status=vacuum_badge_text(t);
      if(status!=lv_label_get_text(detail_badge_status))refresh_detail(detail_index);
    }else if(detail_badge_status)label(detail_badge_status,status);
    if(detail_switch && !lv_obj_has_state(detail_switch,LV_STATE_PRESSED)){
      if(t.state=="on")lv_obj_add_state(detail_switch,LV_STATE_CHECKED);
      else lv_obj_remove_state(detail_switch,LV_STATE_CHECKED);
    }
  }
  if(!enabled)return;
  // A failed update says so for five seconds, then the pages come back (ota_status.h).
  if(ota_status::now.phase==ota_status::Phase::failed){
    static uint32_t failed_at=0;
    if(!failed_at)failed_at=esphome::millis()|1;
    else if(esphome::millis()-failed_at>5000){failed_at=0;ota_status::now={};ota_forget();refresh_all(redraw_log::Why::update_status_gone);}
  }
  // The starting screen follows every step as it happens (firmware 0.38.0): drawn again whenever what it says changes,
  // the seconds of a step that takes long included.
  if(room_label && !model.configured && model.refusal.empty() && protocol_problem==ProtocolProblem::none && !wifi_shown){
    static std::string said;
    const auto view=boot_view(esphome::millis());
    std::string now_said=view.title+'\x1f'+view.facts+'\x1f'+view.hint;
    for(const auto &step:view.steps)now_said+='\x1f'+step;
    if(now_said!=said || !boot_panel){said=std::move(now_said);boot_status(lv_obj_get_parent(room_label),view.title.c_str(),view.steps.empty(),false,view.facts,view.hint,std::string(),view.steps);}
  }
  // "This screen" on the settings page tells its network and links again every two seconds while it is open.
  if(settings_screen::root && settings_screen::current_page==4){
    static uint32_t told=0;
    if(esphome::millis()-told>(screen_motion::still()?30000u:2000u)){told=esphome::millis();settings_screen::refresh();}
  }
  // The Wi-Fi item follows the signal (firmware 0.38.0) and the battery item its level and charging (firmware 0.41.0):
  // looked at every five seconds, drawn when what one of them says changes.
  if(const auto *bar=shown_bar()){
    static uint32_t looked=0;
    static std::string said;
    if(esphome::millis()-looked>5000){
      looked=esphome::millis();
      const auto device=header_device();
      std::string now_said;
      for(size_t i=0;i<bar->count;++i){
        const auto kind=bar->items[i].kind;
        if(kind!=header_bar::Kind::wifi && kind!=header_bar::Kind::battery && kind!=header_bar::Kind::plugin)continue;
        const auto now_shown=header_bar::device_item(bar->items[i],device);
        now_said+=std::to_string(now_shown.shown)+':'+std::to_string(now_shown.icon)+':'+now_shown.text+':'+std::to_string(now_shown.has_color?now_shown.color:0)+'\x1f';
      }
      if(now_said!=said){said=std::move(now_said);refresh_header_only();}
    }
  }
  media_library::tick(esphome::millis());
  // Only the cards that change are drawn again: a clock or a finished command redraws its own card.
  bool redraw=false;
  auto card=[&](size_t index){ mark_tile(index, redraw_log::TileWhy::tick); redraw=true; };
  // HA dropping or returning and the feed timing out change every card at once.
  bool now_fresh=fresh();
  if(now_fresh!=was_fresh){was_fresh=now_fresh;ESP_LOGI("render","the feed is %s (Home Assistant %s, the app's feed %s, protocol %s, transfer %s/%s, model %s)",now_fresh?"fresh again":"no longer fresh",ha_connected()?"connected":"away",feed_alive()?"alive":"silent",protocol_problem==ProtocolProblem::none?"ok":"problem",transfer.active?"active":"inactive",transfer.begun?"begun":"not begun",model.ready()?"ready":"not ready");mark_all(now_fresh?redraw_log::Why::feed_fresh_again:redraw_log::Why::feed_no_longer_fresh);redraw=true;}
#ifdef USE_API_HOMEASSISTANT_ACTION_RESPONSES
  expire_calls(esphome::millis());
#endif
  alarm_tick();
  lock_tick();
  for(size_t i=0;i<model.tiles.size();++i){
    auto &t=model.tiles[i];
    if(t.refused_at && esphome::millis()-t.refused_at>=4000){t.refused_at=0;card(i);}
    // A held slider whose light never got there shows what Home Assistant last reported again.
    if(std::isfinite(t.slider_sent) && !t.slider_holding(esphome::millis())){t.release_slider();card(i);}
    // A cover that gave no sign of getting where it was sent shows where Home Assistant last said it is.
    if(t.travelling() && !cover_travel::holding(t.travel,esphome::millis())){t.release_travel();card(i);card_follows(t.entity);}
    if(!t.pending || t.waiting(esphome::millis()))continue;
    end_wait(i);card(i);
  }
  // A -/+ edit goes out as one call once the finger rests; a value HA never reports is dropped after a while.
  for(size_t i=0;i<model.count;++i){
    auto &t=model.tiles[i];if(!std::isfinite(t.edit_value)&&!std::isfinite(t.edit_high))continue;
    uint32_t now=esphome::millis();
    if(!t.edit_sent){
      if(now-t.edit_since<700 || t.waiting(now))continue;
      auto a=tile_controls::edit_action(t,t.edit_value);
      // The number already shows the value: nothing greys or waits while Home Assistant takes it (docs/OPTIMISTIC.md).
      if(a.valid()){t.edit_sent=true;t.edit_since=now;action(a.service,t.entity,a.key,a.value,true,a.key2,a.value2,false);}else{t.edit_value=NAN;t.edit_high=NAN;}
    }else if(now-t.edit_since>10000){t.edit_value=NAN;t.edit_high=NAN;card(i);}
  }
  // Running timers advance once per second without any HA traffic; clocks show hours and minutes,
  // so they are drawn again only when the minute (or the time's validity) changes.
  uint32_t second=esphome::millis()/1000;
  if(second!=last_live_second){
    last_live_second=second;
    // A still glass (docs/PAPER.md): what runs each second here runs each minute there, and a time that counts down
    // is drawn when its step changes (still_glass.h), so a print keeps up with it.
    const bool still=screen_motion::still();
    const bool beat=!still||second%60==0;
    const auto counts=[still](Widgets &w,uint32_t left){
      if(!still)return true;
      const uint32_t step=still_glass::counted(left);
      if(step==w.counted)return false;
      w.counted=step;return true;
    };
    // Every plugin card on the glass counts on its own clock (docs/PLUGINS.md).
    if(beat)plugin_host::tick_cards(now_epoch());
    // The media card's bar runs on while the track plays (firmware 0.2.64+). A wait of its face that ran out paints the
    // card again (media_face_follow): a cover that waited for its colour long enough is asked for without it, and an old
    // cover whose next one did not come goes.
    if(detail_root && !lv_obj_has_flag(detail_root,LV_OBJ_FLAG_HIDDEN) && detail_index<model.count && model.tiles[detail_index].domain()==Domain::MEDIA_PLAYER){
      if(media_face.recheck && static_cast<int32_t>(esphome::millis()-media_face.recheck)>=0){media_face.recheck=0;refresh_detail(detail_index);}
      if(media_progress_fill && !media_seeking && beat)media_bar_now(model.tiles[detail_index]);
    }
    auto now=now_time?now_time():esphome::ESPTime{};
    int minute=now.is_valid()?now.day_of_year*1440+now.hour*60+now.minute:-1;
    bool new_minute=minute!=last_clock_minute;last_clock_minute=minute;
    if(new_minute)calendar_view::minute();
#ifdef SD_MOD_CLOCK_PAGE
    // The clock's page: its seconds move on in place, and a new minute builds it again.
    if(beat)clock_view::second(new_minute);
#endif
#ifdef SD_MOD_CLOCK_FACES
    // The seconds of the clock tiles on the glass (the tile's option): one step on, only what they cover drawn again.
    if(!still && awake())clock_faces::tick_tiles(now);
#endif
    for(size_t slot=0;slot<grid.slots();++slot){
      auto &w=widgets[slot];if(!w.tile || w.index>=model.count || lv_obj_has_flag(w.tile,LV_OBJ_FLAG_HIDDEN))continue;
      const auto &t=model.tiles[w.index];
      if(((t.is_clock() || t.is_bedside() || t.domain()==Domain::CALENDAR) && new_minute) || (t.domain()==Domain::TIMER && t.state=="active" && counts(w,timer_left(t.extra().timer_end,now_epoch(),t.extra().duration))) || (t.domain()==Domain::SUN && second%60==0))card(w.index);
      // An alarm's delay counts down on its tile; its heartbeat stops while the screen sleeps and starts when it wakes.
      if(t.domain()==Domain::ALARM_CONTROL_PANEL){if(const uint32_t left=alarm_left(t);left&&counts(w,left))card(w.index);alarm_tile_look(slot,&t);}
      if(t.domain()==Domain::LOCK)alarm_tile_look(slot,&t);
      // A favourite whose start never came stops saying it starts (firmware 0.24.0+).
      if(t.favorite()&&w.index<TILES_MAX&&favorite_started_at[w.index]&&!favorite_starting(w.index,t))card(w.index);
      // A media tile over the whole page: its bar runs on while the track plays (firmware 0.2.64+).
      if(beat && (w.extra_mode=="media" || w.extra_mode=="media_large") && w.extra && !lv_obj_has_flag(w.extra,LV_OBJ_FLAG_HIDDEN) && w.parts[5] && !lv_obj_has_flag(w.parts[5],LV_OBJ_FLAG_HIDDEN) && media_card::has_track(t.state))media_progress(t,w.parts[5],w.parts[6],w.media_bar_w);
      // A cover kept while the next one was on its way, whose wait ran out: the card draws itself again without it. A
      // stream that just became one (media_live) draws it again with "Live".
      if(w.extra_mode=="media" && ((w.cover_hold && static_cast<int32_t>(esphome::millis()-w.cover_hold)>=0) || media_live(t)!=w.media_live))refresh_tile(w.index, redraw_log::TileWhy::picture);
      // The second hand moves on its own: only its line is redrawn, and it hides during standby. Only while the
      // slot's parts are a dial: right after a page switch the slot already names the clock while its parts still
      // belong to the card drawn before (a forecast's hour labels take part 18 too), until the fill draws the dial.
      // A single dial is drawn as "calendar", a wide or full one as "analog"; firmware 0.2.62-0.2.64 moved only the
      // latter, so the hand of a single clock stood still (0.2.65). Part 18 must be the hand's own line either way.
      else if(!still && w.parts[18] && lv_obj_check_type(w.parts[18],&lv_line_class) && w.points &&
              (((w.extra_mode=="analog" || w.extra_mode=="calendar") && t.display=="analog") || (w.extra_mode=="calm" && t.display=="dial")) && t.is_clock())second_hand(w,now);
    }
  }
  if(redraw && refresh)refresh();
}
// A change of look (Dark mode). The paints follow by themselves (theme::set_dark); what the tiles, the top bar and an
// open card painted in code is drawn again here, in the same pass, so no frame shows half of each look.
inline void restyle() {
  // On a glass of ink the whole look changed: one whole print, which leaves no trace of the other look.
  glass_moment::whole(esphome::millis());
  each_card([](Widgets &w) { w.paint_again(); w.panel_dirty = true; });
  if (nav_number && applied_bar && applied_page >= 0)
    page_bar::dots(nav_number, model.page_data.ordinal(applied_page), model.page_data.count());
  header_renderer.restyle();
#ifdef SD_MOD_SECTIONS
  ::sections::restyle();
#endif
  if (room_label) { mark_all(redraw_log::Why::look_changed); render(room_label); }
  if (detail_root && !lv_obj_has_flag(detail_root, LV_OBJ_FLAG_HIDDEN) && detail_tile()) show_detail(detail_index);
  media_library::restyle();
}
// The page at rest, or awake again (screen_standby.h, Glass::calm; docs/PAPER.md, "Standby is rest"). Every card and
// the page bar are drawn again in the other look, as one change of the whole page.
inline void calm(bool on) {
  if (calm_look == on) return;
  calm_look = on;
  ESP_LOGI("tiles", "The page %s", on ? "at rest: calm, no page bar" : "awake again");
  each_card([](Widgets &w) { w.paint_again(); w.panel_dirty = true; });
  if (room_label) {
    if (applied_page >= 0 && navigation_ready()) place_page(applied_page, true);
    mark_all(redraw_log::Why::look_changed);
    render(room_label);
  }
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
