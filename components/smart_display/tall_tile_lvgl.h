// A tile of two rows or more: its head, and under it what the type has for the room (keys, a slider, a dial, a cover).
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: the places themselves, which tall_tile.h and climate_tile.h work out.
// What proves it: tests/test_layout_audit.py, tests/test_climate_tile.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// A player's volume standing at the right of its taller card (volume_playback on a card wider than high), beside its
// playback keys: one of the card's own parts, so it stays inside the card's content however the keys stand, with the
// tile slider's look (slider_handle_standing) and colours (style_panel's: the fill in the accent over 20 % of it).
constexpr unsigned MEDIA_STANDING_PART=34;
inline void media_standing(Widgets &w,const Tile &t,int x,int y,int width,int height){
  auto *&s=w.parts[MEDIA_STANDING_PART];
  if(s&&!lv_obj_check_type(s,&lv_slider_class)){lv_obj_delete(s);s=nullptr;}
  if(!s){
    s=lv_slider_create(w.extra);
    lv_obj_remove_flag(s,LV_OBJ_FLAG_GESTURE_BUBBLE);lv_obj_remove_flag(s,LV_OBJ_FLAG_SCROLLABLE);
    lv_slider_set_orientation(s,LV_SLIDER_ORIENTATION_VERTICAL);
    lv_obj_set_style_pad_all(s,0,LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s,LV_OPA_COVER,LV_PART_MAIN);lv_obj_set_style_bg_opa(s,LV_OPA_COVER,LV_PART_INDICATOR);
    lv_obj_set_style_radius(s,2,LV_PART_KNOB);lv_obj_add_style(s,theme::style(theme::Paint::knob),LV_PART_KNOB);lv_obj_set_style_bg_opa(s,LV_OPA_COVER,LV_PART_KNOB);
    lv_obj_set_style_border_width(s,0,LV_PART_KNOB);lv_obj_set_style_shadow_width(s,0,LV_PART_KNOB);
    lv_obj_add_event_cb(s,slider_event,LV_EVENT_ALL,(void*)(uintptr_t)w.index);
  }
  lv_obj_set_pos(s,x,y);lv_obj_set_size(s,width,height);slider_handle_standing(s,width,height);
  const lv_color_t fill=t.muted?theme::color(theme::OFF):w.panel_accent,card=lv_color_hex(card_surface(w));
  set_color(s,LV_STYLE_BG_COLOR,lv_color_mix(fill,card,51),LV_PART_MAIN);set_color(s,LV_STYLE_BG_COLOR,fill,LV_PART_INDICATOR);
  if(!lv_obj_has_state(s,LV_STATE_PRESSED) && !(t.pending && !t.confirmed))lv_slider_set_value(s,slider_value(t),LV_ANIM_OFF);
  lv_obj_remove_flag(s,LV_OBJ_FLAG_HIDDEN);
}
// A light's presets on a card of one cell (module light_presets): its heading over a row of the keys, as a taller card
// has its controls under its name.
inline bool preset_cell(const Widgets &w,const Tile &t){
#ifdef SD_MOD_LIGHT_PRESETS
  return !w.wide&&!w.full&&t.row_span()==1&&t.domain()==Domain::LIGHT&&tile_controls::panel_kind(t)=="presets";
#else
  (void)w;(void)t;return false;
#endif
}
// What a thermostat's controls on a taller card are made of (climate_tile.h): its faces as its target needs them.
inline climate_tile::Metrics climate_tile_metrics(const Widgets &w,const Tile &t,int touch,int gap,int caption_h){
  const float value=std::isfinite(t.edit_value)?t.edit_value:tile_controls::edit_target(t);
  // A range's chip carries an icon beside the number (two digits' room for it) and is measured by its widest temperature.
  const std::string target=tile_controls::climate_range(t)?tile_controls::widest_setpoint(t)+"88"
    :std::isfinite(value)?tile_controls::format_value(value,tile_controls::edit_step(t),tile_controls::setpoint_suffix(t)):std::string("--");
  climate_tile::Metrics cm;cm.large=ui::large();cm.touch=touch;cm.gap=gap;cm.max_width=ui::control_max_width();
  // What the - and + stay clear of (ui::wide_key): the widest number of this thermostat and the widest line
  // under it, so a step or a tenth of a degree in the room never moves a key.
  const std::string most=tile_controls::widest_setpoint(t);
  const std::string line=screen_text::fill(txt::climate_now,"value",tile_controls::reading_text(t,tile_controls::humidifier(t)?88.0f:88.8f));
  cm.caption_w=text_width(line,w.value_font);
  const lv_font_t *faces[climate_tile::FACES]={setpoint_font,watch_value_font,control_font?control_font:w.title_font};
  for(int f=0;f<climate_tile::FACES;++f){
    const bool usable=faces[f]&&face_covers(faces[f],target);
    cm.face_h[f]=usable?lv_font_get_line_height(faces[f]):0;cm.face_w[f]=usable?text_width(target,faces[f])+2:0;
    cm.most_w[f]=usable?text_width(most,faces[f])+2:0;
  }
  cm.caption_h=caption_h;
  return cm;
}
// False only for a full-page cover whose slat group cannot be drawn here (no tilt, or too little room): the caller
// then draws the ordinary full card with the primary controls, untouched by this function.
inline bool render_tall(Widgets &w,const Tile &t,bool selected,int width,int height) {
  selected=selected&&tile_controls::panel_available(t);
  const bool large=ui::large();const int gap=ui::px(large?8:4);
  const int touch_base=std::max(ui::touch_min(),ui::px(large?48:34));
  // On large glass the keys grow with the card (ui::grown_key); layout_panel gives a taller card's panel the same key.
  const int touch=ui::grown_key(touch_base,height,std::min(width,ui::control_max_width()),true);
  tall_tile::Metrics m{width,height,(int)lv_font_get_line_height(w.title_font),
    (int)lv_font_get_line_height(w.value_font),w.base_circle,gap,ui::touch_min(),ui::control_max_width(),{touch+2,0},selected?1:0};
  const int media_key=t.domain()==Domain::MEDIA_PLAYER?media_tall_key(touch,height):touch;
  if(media_key!=touch)m.row_heights={media_key+2,0};
  // A player's volume beside its keys: on a card wider than high it stands at the right, the whole height of the card,
  // and the heading, the track and the keys share the rest; on a narrower card it lies over the keys as a second row.
  // Without the room for either, its keys alone.
  // `standing` the volume's height at the card's right, -1 no room for the volume: the keys alone.
  const int whole_w=width;int standing=0;
  if(selected&&!w.full&&tile_controls::media_volume_selected(t)&&(t.supported&tile_controls::feature::MEDIA_VOLUME_SET)){
    const int lane=media_key,inner=width-lane-gap;
    auto beside=m;beside.width=inner;
    if(width*4>=height*5&&inner>=3*media_key+2*gap&&tall_tile::layout(beside).fits){m=beside;standing=height;width=inner;}
    else{
      auto both=m;both.row_heights={media_key+2,media_key+2};both.row_count=2;
      if(tall_tile::layout(both).fits)m=both;else standing=-1;
    }
  }
#ifdef SD_MOD_LIGHT_PRESETS
  // A light's slider with its presets under it: two rows, the second as high as the keys.
  if(selected&&tile_controls::panel_kind(t)=="brightness_presets"&&t.presets){
    auto both=m;both.row_heights={touch+2,light_presets::tile_key()+2*light_presets::ring()};both.row_count=2;
    if(tall_tile::layout(both).fits)m=both;
  }
  // The presets alone: a row as high as their keys and the ring round one, on a card of one cell and on a taller one.
  if(selected&&tile_controls::panel_kind(t)=="presets")m.row_heights={light_presets::tile_key()+2*light_presets::ring(),0};
#endif
  auto cover_metrics=m;cover_metrics.row_count=0;
  auto cover=cover_tile_layout(t,tall_tile::layout(cover_metrics).body,touch,gap,m.state_h);
  // A cover keeps beside a page bar what it has without one, its keys or its slats: the circle beside its name gives what
  // they miss, as a thermostat's does (climate_tile::head_icon).
  if(const int takes=t.domain()==Domain::COVER?page_bar_takes(t):0){
    auto whole=cover_metrics;whole.height+=takes;
    const auto alone=cover_tile_layout(t,tall_tile::layout(whole).body,touch,gap,m.state_h);
    for(auto tight=cover_metrics;cover.tier<alone.tier&&tight.icon>m.name_h+m.state_h;){
      --tight.icon;
      const auto got=cover_tile_layout(t,tall_tile::layout(tight).body,touch,gap,m.state_h);
      if(got.tier>cover.tier){cover=got;m.icon=tight.icon;}
    }
  }
  // A card (not a full page) at least twice as wide as high puts its heading at the left and the cover's controls at the right, where
  // that gives them a richer layout than under the heading (a CYD's 2x2: two bars instead of one and its swap key).
  bool beside=false;
  // Only where the whole name fits the left half: a name cut short is worse than a poorer layout under it.
  const int side_circle=std::min(w.base_circle,width/6);
  // (One row high a window stands there whatever the name, and so do the slats a tile chose on a card of more columns
  // that has no room for them under its name: the name rolls.)
  const bool name_rolls=t.row_span()==1&&(cover_windowed(t)||(t.column_span()>1&&!cover.fits));
  if(!w.full&&width>=2*height&&(name_rolls||text_width(lv_label_get_text(w.title),w.title_font)<=width/2-side_circle-gap)){
    const auto side=cover_tile_layout(t,{width/2+gap,0,width-width/2-gap,height},touch,gap,m.state_h);
    if(side.fits&&(!cover.fits||side.tier>cover.tier)){cover=side;beside=true;}
  }
  if((w.full||t.row_span()==1)&&!cover.fits&&!tile_controls::climate_modes_selected(t)&&!preset_cell(w,t)){if(w.extra_mode=="cover_tilt")hide_extra(w);return false;}
  if(cover.fits){selected=false;m.row_count=0;}
  // A thermostat looks the same with and without a page bar (climate_tile.h): what it would be in the height the bar
  // takes of it as well, and a circle beside its name that gives what the controls miss.
  climate_tile::Layout alone;const int bar_takes=selected&&tile_controls::thermostat(t)?page_bar_takes(t):0;
  if(bar_takes){
    std::array<tile_controls::Key,CLIMATE_MODE_PARTS> modes;
    const int want=tile_controls::climate_modes_selected(t)?(int)tile_controls::climate_bar_keys(t,modes):0;
    const auto cm=climate_tile_metrics(w,t,touch,gap,m.state_h);
    auto body_top=[&](int icon,int more){auto head=m;head.icon=icon;head.height+=more;return tall_tile::layout(head).body.y;};
    alone=climate_tile::layout(cm,width,body_top(m.icon,bar_takes),height+bar_takes,want);
    m.icon=climate_tile::head_icon(cm,width,height,want,alone,m.icon,m.name_h+m.state_h,[&](int icon){return body_top(icon,0);});
  }
  auto l=tall_tile::layout(m);
  // An unusual override can leave too little physical room for the selection.
  // Keep the entity heading and its existing detail action rather than clipping keys.
  if(!l.fits){selected=false;m.row_count=0;l=tall_tile::layout(m);}
  lv_obj_add_flag(w.slider,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(w.unit,LV_OBJ_FLAG_HIDDEN);
  if(!l.fits){hide_extra(w);hide_panel(w);return true;}
  if(t.is_settings()||t.is_page()||t.is_call()){
    const auto action=tall_tile::action(width,height,w.base_circle,lv_font_get_line_height(w.icon_font),
      m.name_h,lv_label_get_text(w.value)[0]?m.state_h:0,gap);
    if(action.fits){
      hide_panel(w);hide_extra(w);
      lv_obj_set_size(w.circle,action.icon.w,action.icon.h);lv_obj_set_pos(w.circle,action.icon.x,action.icon.y);
      set_font(w.icon,action.icon.w>=w.base_circle||!mini_icon_font?w.icon_font:mini_icon_font);center_icon(w.icon);
      set_font(w.title,w.title_font);set_text_align(w.title,LV_TEXT_ALIGN_CENTER);
      lv_obj_set_pos(w.title,action.title.x,action.title.y);lv_obj_set_size(w.title,action.title.w,action.title.h);
      set_font(w.value,w.value_font);set_text_align(w.value,LV_TEXT_ALIGN_CENTER);
      lv_obj_set_pos(w.value,action.state.x,action.state.y);lv_obj_set_size(w.value,action.state.w,std::max(1,action.state.h));
      set_hidden(w.value,action.state.empty());
      return true;
    }
  }
  // An on/off or run card two rows tall is one big key (firmware 0.17.0+, big_key): a large circle, the name in the
  // page's headline size and the state under it, and no switch or run key: the whole card is what you tap.
  if(t.row_span()>=2&&!w.full&&big_key(t)){
    hide_panel(w);hide_extra(w);
    // The page's headline size for the name when the whole name fits the card, else the tile's own title size.
    const lv_font_t *name_font=room_label?lv_obj_get_style_text_font(room_label,LV_PART_MAIN):w.title_font;
    if(text_width(lv_label_get_text(w.title),name_font)>width)name_font=w.title_font;
    const int name_h=lv_font_get_line_height(name_font),side=std::min(width,height)*44/100;
    const auto a=tall_tile::action(width,height,side,lv_font_get_line_height(w.icon_font),name_h,l.state?m.state_h:0,gap);
    if(a.fits){
      const lv_font_t *icon_font=big_icon_font&&font_has(big_icon_font,icon_for(t))&&a.icon.w>=ui::px(96)?big_icon_font:w.icon_font;
      lv_obj_set_size(w.circle,a.icon.w,a.icon.h);lv_obj_set_pos(w.circle,a.icon.x,a.icon.y);
      set_font(w.icon,icon_font);center_icon(w.icon);
      set_font(w.title,name_font);set_text_align(w.title,LV_TEXT_ALIGN_CENTER);lv_obj_set_pos(w.title,a.title.x,a.title.y);lv_obj_set_size(w.title,a.title.w,a.title.h);
      set_text_align(w.value,LV_TEXT_ALIGN_CENTER);lv_obj_set_pos(w.value,a.state.x,a.state.y);lv_obj_set_size(w.value,a.state.w,std::max(1,a.state.h));
      set_hidden(w.value,a.state.empty());
      tile_picture_place(w,t,a.icon.w,a.icon.x,a.icon.y);
    }
    return true;
  }
  int circle=std::min({w.base_circle,l.header.h,width/3});
  const lv_font_t *heading_font=heading_icon(w,circle,l.header.h,width);
  const int tx=circle+gap,tw=std::max(1,width-tx),lines=m.name_h+(l.state?m.state_h:0);
  const int y=(l.header.h-lines)/2;
  lv_obj_set_size(w.circle,circle,circle);lv_obj_set_pos(w.circle,0,(l.header.h-circle)/2);
  set_font(w.icon,heading_font);center_icon(w.icon);
  set_font(w.title,w.title_font);set_text_align(w.title,LV_TEXT_ALIGN_LEFT);
  lv_obj_set_pos(w.title,tx,y);lv_obj_set_size(w.title,tw,m.name_h);
  set_font(w.value,w.value_font);set_text_align(w.value,LV_TEXT_ALIGN_LEFT);
  lv_obj_set_pos(w.value,tx,y+m.name_h);lv_obj_set_size(w.value,tw,m.state_h);set_hidden(w.value,!l.state);
  tile_picture_place(w,t,circle,0,(l.header.h-circle)/2);
  if(cover.fits&&beside){
    // The heading stands in the left half, its circle, name and state centred on the card's height.
    const int half=width/2,lines=m.name_h+m.state_h,ty=(height-lines)/2;
    int c=std::min(w.base_circle,half/3);
    const lv_font_t *font=heading_icon(w,c,height,half);
    lv_obj_set_size(w.circle,c,c);lv_obj_set_pos(w.circle,0,(height-c)/2);
    set_font(w.icon,font);center_icon(w.icon);
    lv_obj_set_pos(w.title,c+gap,ty);lv_obj_set_size(w.title,std::max(1,half-c-gap),m.name_h);
    lv_obj_set_pos(w.value,c+gap,ty+m.name_h);lv_obj_set_size(w.value,std::max(1,half-c-gap),m.state_h);set_hidden(w.value,false);
    tile_picture_place(w,t,c,0,(height-c)/2);
  }
  if(cover.fits){render_cover_tile(w,t,cover,width,height);return true;}
  bool panel=selected&&layout_panel(w,t,large,width,height,standing);
  if(!panel)hide_panel(w);
  if(panel){
    const int pw=lv_obj_get_style_width(w.panel,LV_PART_MAIN),ph=lv_obj_get_style_height(w.panel,LV_PART_MAIN);
    // Its rows together: one row, or the volume's and the keys' with the gap between them.
    const int top=l.rows[0].y,room=(l.count>1?l.rows[1].bottom():l.rows[0].bottom())-top;
    if(pw>width||ph>room){hide_panel(w);panel=false;}
    else lv_obj_set_pos(w.panel,(width-pw)/2,top+(room-ph)/2);
    // Beside a standing volume the keys start at the card's left, under the track and the name: one left edge for the
    // card's words and keys, the volume its counterweight at the right (centred in the room left, they looked off).
    if(panel&&standing>0)lv_obj_set_x(w.panel,0);
  }
  const auto d=t.domain();
  begin_extra(w,"tall",whole_w,height);
  for(auto *part:w.parts)if(part)lv_obj_add_flag(part,LV_OBJ_FLAG_HIDDEN);
  if(panel&&standing>0)media_standing(w,t,width+gap,0,whole_w-width-gap,standing);
  auto text=[&](int i,const std::string &value,const lv_font_t *font,tall_tile::Rect area,lv_text_align_t align){
    if(value.empty()||area.h<(int)lv_font_get_line_height(font))return false;
    auto *p=part_label(w,i,font,area.x,area.y,area.w,align,value);
    if(d==Domain::MEDIA_PLAYER&&i==0)marquee(p,true,tile_picture_marquee_ready(w,t));
    else if(lv_label_get_long_mode(p)!=LV_LABEL_LONG_DOT)lv_label_set_long_mode(p,LV_LABEL_LONG_DOT);
    lv_obj_remove_flag(p,LV_OBJ_FLAG_HIDDEN);
    return true;
  };
  // A card that shows its value large does not repeat it in small type under the name. A second line of the user's
  // own (other words, another value) differs from the headline and stays.
  auto drop_repeat=[&](const std::string &headline){
    if(headline.empty()||lv_obj_has_flag(w.value,LV_OBJ_FLAG_HIDDEN))return;
    const std::string state=lv_label_get_text(w.value);
    if(state!=headline&&state.rfind(headline+" ",0)!=0)return;
    set_hidden(w.value,true);lv_obj_set_y(w.title,(l.header.h-m.name_h)/2);
  };
  if(tile_controls::thermostat(t)&&panel&&w.panel_mode=="setpoint"){
    // Home Assistant's thermostat in two groups (firmware 0.3.3, climate_tile.h): the number between - and + is the
    // first thing, the mode bar the second; off is the circle in the head. The big form stands the number large in
    // the middle with the bar under it, the row form puts a stepper and the bar on one finger's row. Which modes the
    // bar shows is tile_controls::climate_bar_keys: heat and cool first, the current one always.
    std::array<tile_controls::Key,CLIMATE_MODE_PARTS> modes;
    const bool wanted=tile_controls::climate_modes_selected(t);
    const int want=wanted?(int)tile_controls::climate_bar_keys(t,modes):0;
    const lv_font_t *faces[climate_tile::FACES]={setpoint_font,watch_value_font,control_font?control_font:w.title_font};
    const auto cm=climate_tile_metrics(w,t,touch,gap,m.state_h);
    const auto cl=bar_takes?climate_tile::beside_bar(cm,width,l.body.y,height,want,alone):climate_tile::layout(cm,width,l.body.y,height,want);
    if(cl.form!=climate_tile::Form::none){
      w.hand_r=cl.form==climate_tile::Form::row?1:2;
      const bool row=cl.form==climate_tile::Form::row;
      // The big form's number stands taller than its keys and has the "now" line under it: the panel holds all of
      // them, or the digits are cut at its edge and the line lies under the panel.
      const int top_y=std::min(cl.minus.y,cl.number.y);
      const int bottom_y=std::max({cl.minus.bottom(),cl.number.bottom(),cl.caption?cl.caption_box.bottom():0});
      const auto area=row?cl.stepper:climate_tile::Rect{cl.minus.x,top_y,cl.plus.right()-cl.minus.x,bottom_y-top_y};
      lv_obj_set_pos(w.panel,area.x,area.y);lv_obj_set_size(w.panel,area.w,area.h);lv_obj_set_size(w.pill,area.w,area.h);
      for(int n=0;n<2;++n){
        const auto &k=n?cl.plus:cl.minus;
        lv_obj_set_size(w.keys[n],k.w,k.h);lv_obj_set_pos(w.keys[n],k.x-area.x,k.y-area.y);
        lv_obj_set_style_bg_opa(w.keys[n],LV_OPA_COVER,0);lv_obj_set_style_radius(w.keys[n],LV_RADIUS_CIRCLE,0);
        lv_obj_set_ext_click_area(w.keys[n],row?cm.inset():0);key_icon(w.key_icons[n],k.w,k.h);
      }
      const lv_font_t *number=faces[cl.face];
      set_font(w.pill_value,number);
      lv_obj_set_pos(w.pill_value,cl.number.x-area.x,cl.number.y-area.y);lv_obj_set_size(w.pill_value,cl.number.w,cl.number.h);
      range_chip(w,t,cl.number.x-area.x,cl.number.y-area.y,cl.number.w,cl.number.h,cl.number.h,{number,watch_value_font,w.value_font});
      // The "now" line lives in the pill beside the number (its fourth child), so the panel is one block.
      if(lv_obj_get_child_count(w.pill)<4){auto *line=lv_label_create(w.pill);lv_obj_remove_flag(line,LV_OBJ_FLAG_CLICKABLE);
        lv_label_set_long_mode(line,LV_LABEL_LONG_DOT);lv_obj_set_style_text_align(line,LV_TEXT_ALIGN_CENTER,0);}
      auto *now_line=lv_obj_get_child(w.pill,3);
      set_hidden(now_line,!(cl.caption&&std::isfinite(t.current)));
      if(cl.caption&&std::isfinite(t.current)){
        set_font(now_line,w.value_font);label(now_line,screen_text::fill(txt::climate_now,"value",tile_controls::reading_text(t,t.current)));
        set_color(now_line,LV_STYLE_TEXT_COLOR,theme::color(theme::MUTED));
        lv_obj_set_pos(now_line,cl.caption_box.x-area.x,cl.caption_box.y-area.y);lv_obj_set_size(now_line,cl.caption_box.w,cl.caption_box.h);
      }
      if(!cl.bar.empty())draw_mode_bar(w,t,w.extra,w.parts[2],&w.parts[4],cl.bar,cl.room,cm,large);
      return true;
    }
    w.hand_r=0;hide_panel(w);
  }
  if(panel&&w.panel_mode=="toggle"){
    // An on/off card has no value for its body: icon, name, state and the switch stand as one centred stack, the way
    // a built-in action card does, on every grid and glass. Too little room keeps the heading above the switch.
    const int pw=lv_obj_get_style_width(w.panel,LV_PART_MAIN),ph=lv_obj_get_style_height(w.panel,LV_PART_MAIN);
    const auto a=tall_tile::action(width,height,w.base_circle,lv_font_get_line_height(w.icon_font),m.name_h,
      l.state?m.state_h:0,gap,pw,ph);
    if(a.fits){
      lv_obj_set_size(w.circle,a.icon.w,a.icon.h);lv_obj_set_pos(w.circle,a.icon.x,a.icon.y);
      set_font(w.icon,a.icon.w>=w.base_circle||!mini_icon_font?w.icon_font:mini_icon_font);center_icon(w.icon);
      set_text_align(w.title,LV_TEXT_ALIGN_CENTER);lv_obj_set_pos(w.title,a.title.x,a.title.y);lv_obj_set_size(w.title,a.title.w,a.title.h);
      set_text_align(w.value,LV_TEXT_ALIGN_CENTER);lv_obj_set_pos(w.value,a.state.x,a.state.y);lv_obj_set_size(w.value,a.state.w,std::max(1,a.state.h));
      set_hidden(w.value,a.state.empty());
      lv_obj_set_pos(w.panel,a.control.x,a.control.y);
      tile_picture_place(w,t,a.icon.w,a.icon.x,a.icon.y);
    }
    return true;
  }
  auto body=l.body;
  if(d==Domain::MEDIA_PLAYER){
    const auto &x=t.extra();
    const std::string title=fresh()&&t.available()&&media_card::has_track(t.state)?x.media_title:std::string();
    const std::string artist=media_card::subtitle(x.media_artist,x.media_album);
    // The largest step of the board's text fonts that fits (docs/RESPONSIVE.md, "One set of fonts"): on a large card
    // the track in the large value's face with its artist in the top bar's, then the page headline over the small text,
    // then the tile's name. The large face only where the whole title fits the width (a marquee that size reads badly)
    // and leaves its artist line room; the artist gives way before the title steps down.
    const lv_font_t *headline=room_label?lv_obj_get_style_text_font(room_label,LV_PART_MAIN):w.title_font;
    struct Step{const lv_font_t *title,*artist;bool whole;};
    const Step steps[]={{watch_value_font,control_font?control_font:w.value_font,true},{headline,w.value_font,false},{w.title_font,w.value_font,false}};
    const lv_font_t *font=w.title_font,*small=w.value_font;bool secondary=false;
    for(const auto &step:steps){
      if(!step.title||!face_covers(step.title,title))continue;
      const int th=lv_font_get_line_height(step.title),ah=lv_font_get_line_height(step.artist);
      if(th>body.h||(step.whole&&(title.empty()||text_width(title,step.title)>width)))continue;
      const bool both=!artist.empty()&&body.h>=th+ah+gap/2;
      if(step.whole&&!artist.empty()&&!both)continue;
      font=step.title;small=step.artist;secondary=both;break;
    }
    const int fh=lv_font_get_line_height(font),ah=lv_font_get_line_height(small);
    int y=body.y+std::max(0,(body.h-fh-(secondary?ah+gap/2:0))/2);
    if(text(0,title,font,{0,y,width,fh},LV_TEXT_ALIGN_LEFT))drop_repeat(title);
    if(secondary)text(1,artist,small,{0,y+fh+gap/2,width,ah},LV_TEXT_ALIGN_LEFT);
  }else if(tile_controls::thermostat(t)&&std::isfinite(t.current)){
    const auto *font=watch_value_font&&lv_font_get_line_height(watch_value_font)<=body.h?watch_value_font:w.value_font;
    text(0,tile_controls::reading_text(t,t.current),font,{0,body.y+std::max(0,(body.h-static_cast<int>(lv_font_get_line_height(font)))/2),width,body.h},LV_TEXT_ALIGN_CENTER);
  }else if(tile_controls::text_value(t)&&!t.secret){
    // A text's value (docs/TEXT_ENTITY.md) fills the body under the head, from its top, over as many lines as it holds,
    // the last ending in dots: a long note reads whole, and the name stays at the top. One line of a short value stands
    // in the middle of the body, as any value does. A card of one row keeps its one line under the name.
    const std::string value=tile_controls::text_shown(t);
    const lv_font_t *font=w.value_font;
    const int lh=lv_font_get_line_height(font),lines=std::min(8,lh>0?body.h/lh:0);
    const bool one=text_width(value,font)<=width;
    if(lines>0&&text(0,value,font,{0,one?body.y+(body.h-lh)/2:body.y,width,body.h},LV_TEXT_ALIGN_LEFT)){
      if(!one){lv_label_set_long_mode(w.parts[0],LV_LABEL_LONG_DOT);lv_obj_set_height(w.parts[0],lines*lh);}
      // The body is the value: the line under the name would repeat it (cut short, which drop_repeat cannot see).
      set_hidden(w.value,true);lv_obj_set_y(w.title,(l.header.h-m.name_h)/2);
    }
  }else if(!t.builtin() && fresh() && t.available()){
    const std::string value=d==Domain::LIGHT?light_value_text(t):card_status(t,true);
    const lv_font_t *font=w.value_font;
    // A light's percentage that cannot take the large face (its slider and presets under it) steps down to the controls'
    // regular face, never the bold name's: a value, not a heading.
    const lv_font_t *second=d==Domain::LIGHT&&control_font?control_font:w.title_font;
    for(const auto *candidate:{watch_value_font,second,w.value_font})
      if(candidate&&face_covers(candidate,value)&&tall_tile::fits_text(body,text_width(value,candidate),lv_font_get_line_height(candidate))){font=candidate;break;}
    if(text(0,value,font,{0,body.y+std::max(0,(body.h-static_cast<int>(lv_font_get_line_height(font)))/2),width,body.h},LV_TEXT_ALIGN_CENTER))
      drop_repeat(value);
  }
  return true;
}
inline void media_large_style(Widgets &w,const Tile &t);
inline void style_tall(Widgets &w,const Tile &t){
  if(w.extra_mode=="media_large"){media_large_style(w,t);return;}
  // A thermostat's stepper (render_tall, climate_tile.h): a grey pill with white keys on one row, or the keys alone
  // in grey beside a big number. The number is grey while the thermostat is off.
  if(tile_controls::thermostat(t)&&w.extra_mode=="tall"&&w.panel_mode=="setpoint"&&w.pill&&(w.hand_r==1||w.hand_r==2)){
    const bool row=w.hand_r==1;
    lv_obj_set_style_bg_opa(w.pill,row?LV_OPA_COVER:LV_OPA_TRANSP,0);set_color(w.pill,LV_STYLE_BG_COLOR,theme::color(theme::TRACK));
    // On a glass of ink a key is paper in a rim (theme::rim): the pill's rim holds its two keys on a row, and the keys
    // that stand alone beside a big number each have their own. Without it a plus and a minus stood loose on the card.
    theme::rim(w.pill,row);
    for(int n=0;n<2;++n)if(w.keys[n]){
      theme::rim(w.keys[n],!row);
      set_color(w.keys[n],LV_STYLE_BG_COLOR,theme::color(row?theme::STEPPER_KEY:theme::TRACK));
      set_color(w.keys[n],LV_STYLE_BG_COLOR,theme::color(row?theme::STEPPER_KEY_PRESSED:theme::KEY_PRESSED),LV_STATE_PRESSED);
      if(w.key_icons[n])set_color(w.key_icons[n],LV_STYLE_TEXT_COLOR,theme::color(theme::INK));
    }
    set_color(w.pill_value,LV_STYLE_TEXT_COLOR,theme::color(tile_controls::climate_off(t)?theme::MUTED:theme::INK));
  }
  // A favourite over its picture (firmware 0.24.0+): light words on the dimmed picture, a white key with a dark glyph;
  // while the picture is on its way, the card's own words and the accent key.
  if(w.extra_mode=="favorite"){
    const bool photo=w.picture&&!lv_obj_has_flag(w.picture,LV_OBJ_FLAG_HIDDEN);
    set_color(w.title,LV_STYLE_TEXT_COLOR,theme::color(photo?theme::CAMERA_INK:theme::INK));
    set_color(w.value,LV_STYLE_TEXT_COLOR,theme::color(photo?theme::CAMERA_INK:theme::MUTED));
    if(w.parts[0]){
      set_color(w.parts[0],LV_STYLE_BG_COLOR,theme::color(photo?theme::CAMERA_INK:theme::ACCENT));
      set_color(w.parts[0],LV_STYLE_BG_COLOR,theme::color(photo?theme::CAMERA_NOTE:theme::ACCENT_PRESSED),LV_STATE_PRESSED);
      if(auto *icon=lv_obj_get_child(w.parts[0],0))set_color(icon,LV_STYLE_TEXT_COLOR,theme::color(photo?theme::CAMERA_PAGE:theme::ON_ACCENT));
    }
    return;
  }
  // An album cover over a card of one row (card_art): light words on the dimmed picture and the icon in a dark circle,
  // as on a taller card; while the picture is on its way, or for a player without one, the card's own colours.
  if(w.extra_mode!="tall"&&t.cover_tile()&&t.row_span()==1&&!t.full){
    if(!card_art(t)||!w.picture||lv_obj_has_flag(w.picture,LV_OBJ_FLAG_HIDDEN))return;
    const auto ink=theme::color(theme::CAMERA_INK);
    set_color(w.title,LV_STYLE_TEXT_COLOR,ink);set_color(w.value,LV_STYLE_TEXT_COLOR,ink);
    set_color(w.circle,LV_STYLE_BG_COLOR,theme::color(theme::CAMERA_TRACK));set_color(w.icon,LV_STYLE_TEXT_COLOR,ink);
    return;
  }
  if(w.extra_mode!="tall"||(!t.live()&&!t.is_map()&&(t.row_span()<2||t.full)))return;
  const bool photo=card_art(t)&&w.picture&&!lv_obj_has_flag(w.picture,LV_OBJ_FLAG_HIDDEN);
  const auto ink=theme::color(photo?theme::CAMERA_INK:theme::INK),muted=theme::color(photo?theme::CAMERA_INK:theme::MUTED);
  set_color(w.title,LV_STYLE_TEXT_COLOR,ink);set_color(w.value,LV_STYLE_TEXT_COLOR,muted);
  for(unsigned i=0;i<2;++i)if(w.parts[i])set_color(w.parts[i],LV_STYLE_TEXT_COLOR,i?muted:ink);
  if(photo){set_color(w.circle,LV_STYLE_BG_COLOR,theme::color(theme::CAMERA_TRACK));set_color(w.icon,LV_STYLE_TEXT_COLOR,ink);}
  if(w.panel_mode=="playback"){
    for(unsigned n=0;n<3;++n)if(w.keys[n]){
      lv_obj_set_style_radius(w.keys[n],LV_RADIUS_CIRCLE,0);lv_obj_set_ext_click_area(w.keys[n],0);
      const bool primary=w.key_commands[n]==tile_controls::MEDIA_PLAY_PAUSE;
      set_color(w.keys[n],LV_STYLE_BG_COLOR,theme::color(primary?(photo?theme::CAMERA_INK:theme::ACCENT):theme::TRACK));
      lv_obj_set_style_bg_opa(w.keys[n],photo&&!primary?LV_OPA_TRANSP:LV_OPA_COVER,0);
      if(w.key_icons[n])set_color(w.key_icons[n],LV_STYLE_TEXT_COLOR,theme::color(primary?(photo?theme::CAMERA_PAGE:theme::ON_ACCENT):(photo?theme::CAMERA_INK:theme::INK)));
    }
  }
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
