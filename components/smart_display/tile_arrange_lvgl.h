#pragma once
// A tile's icon, name and value put where the theme wants them (docs/THEMES.md, `tiles`): measures the letters this
// screen has, asks tile_arrange.h for the places and sets the tile's own labels there. It runs after a tile laid itself
// out in the standard way and only ever moves what stands there, so a theme without an arrangement, or one that does not
// fit a tile, leaves that layout as it is. Empty in a theme without `tiles`.
//
// Part of runtime_tiles.h, which includes it in its place among the others. ESPHome also lists every header of a component
// on its own (esphome.h): there this file is empty, which is what RUNTIME_TILES_PARTS is for.
#ifdef RUNTIME_TILES_PARTS
#include "tile_arrange.h"
namespace runtime_tiles {

#ifdef THEME_HAS_TILES
// The empty room of a face above its capitals and below its line, where these words have nothing.
inline void empty_room(const std::string &words,const lv_font_t *f,int &over,int &under){
  over=under=0;
  lv_font_glyph_dsc_t digit;
  if(!f||!lv_font_get_glyph_dsc(f,&digit,'8',0))return;
  bool plain=true,low=false;
  for(const unsigned char c:words){plain&=c<0x80||c==0xC2||c==0xB0;low|=std::strchr(",;()[]{}/|_@$gjpqyQ",c)!=nullptr;}
  if(plain)over=std::max(0,(int)lv_font_get_line_height(f)-(int)f->base_line-(digit.box_h+digit.ofs_y)-1);
  if(plain&&!low)under=std::max(0,(int)f->base_line-1);
}
// The faces a word can be written in, smallest first from the tile's `own`: every larger one that has all its letters
// (the faces of large values are digits and signs alone).
// A face larger than the tile's own counts without its empty room, `over` and `under`, so a number is as large as its
// digits have room for.
// Measuring is what an arrangement costs on every page turn, so it stops at `grow` faces above the tile's own and at the
// first one that is larger than the room.
struct Faces { const lv_font_t *at[tile_arrange::Sizes::MOST]{}; int over[tile_arrange::Sizes::MOST]{},under[tile_arrange::Sizes::MOST]{}; };
inline tile_arrange::Sizes sizes_of(const std::string &words,const lv_font_t *own,Faces &faces,int grow,int width,int height,int beside=0){
  tile_arrange::Sizes s;s.cut=true;
  const lv_font_t *all[]={detail_font,wide_name_font,control_font,watch_font,room_label?lv_obj_get_style_text_font(room_label,LV_PART_MAIN):nullptr,
                          watch_value_font,setpoint_font,large_setpoint_font};
  const auto add=[&](const lv_font_t *f){
    int over=0,under=0;
    if(s.count)empty_room(words,f,over,under);
    faces.at[s.count]=f;faces.over[s.count]=over;faces.under[s.count]=under;
    s.at[s.count++]={text_width(words,f)+2+beside,(int)lv_font_get_line_height(f)-over-under,(int)f->base_line-under};
  };
  add(own);
  while(s.count<tile_arrange::Sizes::MOST&&s.count<=grow){
    const lv_font_t *next=nullptr;const int above=lv_font_get_line_height(faces.at[s.count-1]);
    for(const auto *f:all)if(f&&lv_font_get_line_height(f)>above+1&&(!next||lv_font_get_line_height(f)<lv_font_get_line_height(next))&&face_covers(f,words))next=f;
    if(!next)break;
    add(next);
    if(s.at[s.count-1].w>width||s.at[s.count-1].h>height){--s.count;break;}
  }
  return s;
}
#endif
// `x`, `y`, `width`, `height`: the room of the three on the card. `value` as it is written in full, with the shorter
// wordings and the end that stays (fit_value); `unit` where it is written apart (a large value), else it is taken off a
// measurement by itself, so its number can be large.
inline bool arrange_tile(Widgets &w,const Tile &t,theme::Form form,int x,int y,int width,int height,std::string value,const std::string &shorter,
                         const std::string &tail,std::string unit="",bool roll=false,bool strip=false){
#ifdef THEME_HAS_TILES
  const auto wanted=theme::arranged(form);
  if(!wanted.given()||(w.picture&&card_art(t)))return false;
  if(unit.empty()&&!t.unit.empty()&&value.size()>t.unit.size()&&value.compare(value.size()-t.unit.size(),t.unit.size(),t.unit)==0){
    value.resize(value.size()-t.unit.size());unit=t.unit;
    while(!value.empty()&&value.back()==' ')value.pop_back();
    if(value.size()>1&&(unsigned char)value.back()==0xA0&&(unsigned char)value[value.size()-2]==0xC2)value.resize(value.size()-2);
  }
  const bool large=ui::large();
  const int gap=ui::px(large?8:5),unit_gap=unit.empty()?0:ui::px(large?5:3);
  Faces names,values;
  int grow[4]{};
  for(const auto &p:wanted.at)grow[p.what]=p.size;
  tile_arrange::Sizes sizes[4];
  const int unit_w=unit.empty()?0:text_width(unit,w.value_font)+2;
  // The icon in its disc where the theme has one, else the glyph alone; a strip's head has the small one.
  const bool disc=theme::disc_shown();
  const int base=w.base_circle>0?w.base_circle:ui::px(large?54:36);
  const lv_font_t *glyphs[3]={mini_icon_font&&mini_icon_font!=w.icon_font?mini_icon_font:nullptr,w.icon_font,
                              big_icon_font&&font_has(big_icon_font,icon_for(t))?big_icon_font:nullptr};
  const lv_font_t *icons[3]{};
  auto &icon=sizes[theme::Place::ICON];
  for(int n=0;n<3;++n){
    if(!glyphs[n])continue;
    const int line=lv_font_get_line_height(glyphs[n]),side=!disc?line:n==1?base:n==0?std::min(base*2/3,line*3/2):line*3/2;
    if(n==1)icon.own=strip&&icon.count?0:icon.count;
    icons[icon.count]=glyphs[n];icon.at[icon.count++]={side,side,0};
  }
  sizes[theme::Place::NAME]=sizes_of(lv_label_get_text(w.title),w.title_font,names,grow[theme::Place::NAME],width,height);
  if(!value.empty())sizes[theme::Place::VALUE]=sizes_of(value,w.value_font,values,grow[theme::Place::VALUE],width,height,unit_w+unit_gap);
  const auto placed=tile_arrange::arrange(wanted,sizes,width,height,gap,head_gap());
  if(!placed.fits)return false;
  w.arranged=true;
  set_hidden(w.circle,!placed.icon.there());
  if(placed.icon.there()){
    const auto &at=placed.icon;
    lv_obj_set_size(w.circle,at.w,at.h);lv_obj_set_pos(w.circle,x+at.x,y+at.y);
    set_font(w.icon,icons[at.size]);center_icon(w.icon);
    tile_picture_place(w,t,at.w,x+at.x,y+at.y);
  }
  set_font(w.title,names.at[placed.name.size]);set_text_align(w.title,LV_TEXT_ALIGN_LEFT);
  const int name_over=names.over[placed.name.size];
  lv_obj_set_pos(w.title,x+placed.name.x,y+placed.name.y-name_over);
  lv_obj_set_size(w.title,placed.name.w,placed.name.h+name_over+names.under[placed.name.size]);
  set_hidden(w.value,!placed.value.there());
  if(!placed.value.there()){if(!t.is_page())set_hidden(w.unit,true);return true;}
  const auto &at=placed.value;
  const int room=std::max(1,at.w-unit_w-unit_gap);
  set_font(w.value,values.at[at.size]);set_text_align(w.value,LV_TEXT_ALIGN_LEFT);
  label(w.value,value);fit_value(w.value,value,shorter,tail,room,roll);
  const int over=values.over[at.size],under=values.under[at.size];
  lv_obj_set_pos(w.value,x+at.x,y+at.y-over);lv_obj_set_size(w.value,room,at.h+over+under);
  if(!unit.empty()){
    const auto *f=values.at[at.size];
    const int line=y+at.y+at.h+under-(int)f->base_line,shown=std::min(room,text_width(lv_label_get_text(w.value),f)+2);
    set_font(w.unit,w.value_font);set_text_align(w.unit,LV_TEXT_ALIGN_LEFT);label(w.unit,unit);
    const int unit_h=lv_font_get_line_height(w.value_font);
    lv_obj_set_pos(w.unit,x+at.x+shown+unit_gap,line-(unit_h-(int)w.value_font->base_line));lv_obj_set_size(w.unit,unit_w,unit_h);
    set_hidden(w.unit,false);
  }
  return true;
#else
  return false;
#endif
}

// What holds for a tile in any arrangement, for the glass's test of itself (page_check): the icon and the words stand on
// the card and none lies over another, over the controls or over what is drawn.
inline bool arranged_fits(const Widgets &w,const lv_area_t &content){
#ifdef THEME_HAS_TILES
  lv_area_t boxes[4];int count=0;
  const auto shown=[](lv_obj_t *o){return o&&!lv_obj_has_flag(o,LV_OBJ_FLAG_HIDDEN);};
  const auto apart=[](const lv_area_t &a,const lv_area_t &b){return a.x2<b.x1||b.x2<a.x1||a.y2<b.y1||b.y2<a.y1;};
  if(shown(w.circle))lv_obj_get_coords(w.circle,&boxes[count++]);
  for(auto *o:{w.title,w.value,w.unit})if(shown(o)&&lv_label_get_text(o)[0]){
    auto &box=boxes[count++];lv_obj_get_coords(o,&box);
    int over,under;empty_room(lv_label_get_text(o),lv_obj_get_style_text_font(o,LV_PART_MAIN),over,under);
    box.y1+=over;box.y2-=under;
  }
  bool fits=true;
  for(int i=0;i<count;++i){
    const auto &a=boxes[i];
    fits&=a.x1>=content.x1&&a.x2<=content.x2&&a.y1>=content.y1&&a.y2<=content.y2;
    for(int j=0;j<i;++j)fits&=apart(a,boxes[j]);
    lv_area_t b;
    for(auto *o:{w.slider,w.panel})if(shown(o)){lv_obj_get_coords(o,&b);fits&=apart(a,b);}
    if(shown(w.extra))for(auto *part:w.parts)if(shown(part)){lv_obj_get_coords(part,&b);fits&=apart(a,b);}
  }
  return fits;
#else
  (void)w;(void)content;return true;
#endif
}

}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
