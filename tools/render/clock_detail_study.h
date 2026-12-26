#pragma once
// Host-only design study (2026-12-18): the clock tile's own page, the card a long press opens. No device firmware
// includes this file. Drawn by real LVGL with each board's own fonts, density and the detail bar's sizes; it uses only
// the digit steps a board already has, so the page would cost no new font.
//
// What the page shows, top to bottom (or left and right on wide glass):
//   the time as large as its room allows, the seconds beside it in the accent, and a scale of 60 ticks under it that
//   fills with the minute's seconds; the day in words and the zone;
//   how far the day, the week, the month and the year have come, as four slim bars;
//   nine facts on small cards: ISO week, day of the year, month and quarter, leap year, time zone, the next change of
//   summer time, when the clock last synchronised and with what, Unix time, and the moon.
#include "esphome/components/lvgl/lvgl_esphome.h"
#include "../../components/smart_display/ui_scale.h"
#include "../../components/smart_display/theme.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
namespace clock_detail {

struct Fonts {const lv_font_t *label,*note,*note_big,*headline,*value; std::vector<const lv_font_t*> digits;};
struct Board {const char *name,*look; int width,height,dpi,radius; Fonts f;};
struct Rect {int x,y,w,h;};

inline int cuts=0;
inline std::string where;
constexpr float PI=3.14159265f;

// ---- the moment drawn: Friday 18 December 2026, 10:08:36 in Amsterdam (all figures worked out by the driver)
struct Fact {const char *label,*value,*note; int mark;};  // mark: 0 none, 1 a green dot (synchronised), 2 the moon; on a card with room: 3 the weeks, 4 the months, 5 the leap cycle, 6 the days
inline const char *TIME="10:08",*SECONDS="36",*DAY="Vrijdag 18 december 2026",*ZONE="Europe/Amsterdam · CET, UTC+1";
inline const int SECOND=36;
struct Part {const char *label,*left; float done;};
inline const Part PARTS[4]={{"Vandaag","nog 13 u 51 min",0.4230f},{"Deze week","dag 5 van 7",0.6319f},
                            {"December","dag 18 van 31",0.5620f},{"2026","nog 13 dagen",0.9628f}};
inline const Fact FACTS[9]={
  {"Weeknummer","51","ISO, van de 53",3},
  {"Dag van het jaar","352","van de 365",6},
  {"Maand","12","december, kwartaal 4",4},
  {"Schrikkeljaar","Nee","het volgende is 2028",5},
  {"Tijdzone","UTC+1","CET, wintertijd",0},
  {"Zomertijd","28 mrt","klok een uur vooruit",0},
  {"Gesynchroniseerd","4 min","geleden, Home Assistant",1},
  {"Unix-tijd","1797584916","seconden sinds 1970",0},
  {"Maan","66 %","wassend, vol op 24 dec",2}};
constexpr float MOON_LIT=0.66f;

// ---- drawing helpers, as the clock study has them
inline lv_obj_t *box(lv_obj_t *parent,Rect r,uint32_t color,int radius=0){
  auto *o=lv_obj_create(parent);lv_obj_remove_style_all(o);lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_pos(o,r.x,r.y);lv_obj_set_size(o,std::max(1,r.w),std::max(1,r.h));
  lv_obj_set_style_bg_color(o,lv_color_hex(color),0);lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
  lv_obj_set_style_radius(o,radius,0);return o;
}
inline int width_of(const std::string &s,const lv_font_t *f){lv_point_t p;lv_text_get_size(&p,s.c_str(),f,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);return p.x;}
inline int H(const lv_font_t *f){return lv_font_get_line_height(f);}
inline void digit_box(const lv_font_t *f,int &top,int &h){
  lv_font_glyph_dsc_t g;
  if(f && lv_font_get_glyph_dsc(f,&g,'0',0) && g.box_h>0){h=g.box_h;top=lv_font_get_line_height(f)-f->base_line-g.box_h-g.ofs_y;return;}
  h=H(f)*7/10;top=(H(f)-h)/2;
}
inline int DH(const lv_font_t *f){int t,h;digit_box(f,t,h);return h;}
inline lv_obj_t *text(lv_obj_t *p,const std::string &s,int x,int y,int w,const lv_font_t *f,uint32_t color,lv_text_align_t align=LV_TEXT_ALIGN_LEFT){
  if(width_of(s,f)>w){++cuts;fprintf(stderr,"CUT %s \"%s\" %d>%d\n",where.c_str(),s.c_str(),width_of(s,f),w);}
  auto *o=lv_label_create(p);lv_obj_remove_style_all(o);lv_label_set_text(o,s.c_str());
  lv_obj_set_style_text_font(o,f,0);lv_obj_set_style_text_color(o,lv_color_hex(color),0);
  lv_label_set_long_mode(o,LV_LABEL_LONG_DOT);lv_obj_set_style_text_align(o,align,0);
  lv_obj_set_pos(o,x,y);lv_obj_set_size(o,std::max(1,w),H(f));return o;
}
inline lv_obj_t *digits(lv_obj_t *p,const std::string &s,int x,int y,int w,const lv_font_t *f,uint32_t color,lv_text_align_t align=LV_TEXT_ALIGN_LEFT){
  int t,h;digit_box(f,t,h);return text(p,s,x,y-t,w,f,color,align);
}

struct Paint {
  struct Mark{bool dot;float x1,y1,x2,y2;int w;uint32_t c;bool round;};
  std::vector<Mark> marks;
  void line(float x1,float y1,float x2,float y2,int w,uint32_t c,bool round=true){marks.push_back({false,x1,y1,x2,y2,std::max(1,w),c,round});}
  void dot(float x,float y,float r,uint32_t c){marks.push_back({true,x,y,r,0,0,c,false});}
};
inline void paint_draw(lv_event_t *e){
  auto *p=static_cast<Paint*>(lv_event_get_user_data(e));auto *layer=lv_event_get_layer(e);
  lv_area_t a;lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_target(e)),&a);
  for(const auto &m:p->marks){
    if(m.dot){lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);d.bg_color=lv_color_hex(m.c);d.bg_opa=LV_OPA_COVER;d.radius=LV_RADIUS_CIRCLE;
      const int r=std::max(1,(int)std::lround(m.x2)),x=a.x1+(int)std::lround(m.x1),y=a.y1+(int)std::lround(m.y1);
      lv_area_t q{x-r,y-r,x+r-1,y+r-1};lv_draw_rect(layer,&d,&q);continue;}
    lv_draw_line_dsc_t d;lv_draw_line_dsc_init(&d);d.color=lv_color_hex(m.c);d.width=m.w;d.opa=LV_OPA_COVER;d.round_start=d.round_end=m.round;
    d.p1.x=a.x1+(lv_value_precise_t)m.x1;d.p1.y=a.y1+(lv_value_precise_t)m.y1;d.p2.x=a.x1+(lv_value_precise_t)m.x2;d.p2.y=a.y1+(lv_value_precise_t)m.y2;
    lv_draw_line(layer,&d);
  }
}
inline std::vector<Paint*> paints;
inline Paint &painter(lv_obj_t *parent){
  auto *o=lv_obj_create(parent);lv_obj_remove_style_all(o);lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(o,lv_pct(100),lv_pct(100));auto *p=new Paint();paints.push_back(p);
  lv_obj_add_event_cb(o,paint_draw,LV_EVENT_DRAW_MAIN,p);return *p;
}

struct Tones {uint32_t page,card,ink,soft,faint,tick,accent,track,line,key,green;};
inline Tones tones(){
  Tones k;k.page=theme::hex(theme::PAGE);k.card=theme::hex(theme::CARD);k.ink=theme::hex(theme::INK);k.soft=theme::hex(theme::MUTED);
  k.faint=theme::mix(k.ink,k.card,70);k.tick=theme::hex(theme::TRACK);k.accent=theme::foreground(theme::ha::ORANGE);
  k.track=theme::hex(theme::TRACK);k.line=theme::hex(theme::LINE);k.key=theme::hex(theme::KEY);k.green=theme::foreground(theme::ha::GREEN);return k;
}

// ---- the detail bar, as detail_bar.h lays it out: a capsule across the glass, a round back key at its left end, the
// name in the glass's middle.
inline int bar_bottom(){const bool large=ui::large();const int inset=ui::px(large?4:3),bar_y=ui::px(large?8:4);
  const int key=std::max(ui::px(large?60:40),ui::large_glass()?ui::mm(11):0);return bar_y+key+2*inset;}
inline void detail_bar(lv_obj_t *root,const Board &b,const Tones &k){
  const bool large=ui::large();
  const int inset=ui::px(large?4:3),bar_x=ui::px(large?12:7),bar_y=ui::px(large?8:4);
  const int key=std::max(ui::px(large?60:40),ui::large_glass()?ui::mm(11):0);
  auto *cap=box(root,{bar_x,bar_y,b.width-2*bar_x,key+2*inset},k.card,LV_RADIUS_CIRCLE);
  lv_obj_set_style_border_width(cap,1,0);lv_obj_set_style_border_color(cap,lv_color_hex(k.line),0);
  auto *back=box(root,{bar_x+inset,bar_y+inset,key,key},k.key,LV_RADIUS_CIRCLE);
  auto &p=painter(back);const float c=key/2.f,a=key*0.17f,w=std::max(2,key/18);
  p.line(c-a,c,c+a,c,w,k.ink);p.line(c-a,c,c-a*0.15f,c-a*0.85f,w,k.ink);p.line(c-a,c,c-a*0.15f,c+a*0.85f,w,k.ink);
  const int side=inset+key+ui::px(8)+bar_x;
  text(root,"Klok",side,bar_y+inset+(key-H(b.f.headline))/2,b.width-2*side,b.f.headline,k.ink,LV_TEXT_ALIGN_CENTER);
}

// ---- the time: hours and minutes as large as `w` and `h` take, the seconds beside them in the accent, standing on the
// same line; under them a scale of 60 ticks for the minute's seconds. Returns the height used.
inline int hero(lv_obj_t *p,const Board &b,const Tones &k,int x,int y,int w,int h,bool centred){
  const lv_font_t *big=nullptr,*sec=nullptr;
  for(auto *f:b.f.digits){
    if(DH(f)>h)continue;
    // the seconds: the largest step at most 42% of the hours' digits
    const lv_font_t *s=nullptr;for(auto *g:b.f.digits)if(DH(g)<=DH(f)*42/100){s=g;break;}
    if(!s)s=b.f.value;
    const int gap=std::max(ui::px(6),DH(f)/10);
    if(width_of(TIME,f)+gap+width_of("00",s)<=w){big=f;sec=s;break;}
  }
  if(!big){big=b.f.digits.back();sec=b.f.value;}
  const int gap=std::max(ui::px(6),DH(big)/10),tw=width_of(TIME,big),sw=width_of("00",sec);
  const int x0=centred?x+(w-tw-gap-sw)/2:x;
  digits(p,TIME,x0,y,tw+2,big,k.ink);
  digits(p,SECONDS,x0+tw+gap,y+DH(big)-DH(sec),sw+2,sec,k.accent);
  int yy=y+DH(big)+std::max(ui::px(10),DH(big)/5);
  // the seconds' scale: 60 ticks as wide as the time, every fifth a little taller, those gone by in the accent
  const int sw2=tw+gap+sw,th=std::max(ui::px(8),DH(big)/9),tw2=std::max(2,sw2/150);
  auto *scale=box(p,{x0,yy,sw2,th+ui::px(4)},k.page);lv_obj_set_style_bg_opa(scale,LV_OPA_TRANSP,0);
  auto &pa=painter(scale);
  for(int i=0;i<60;++i){
    const float tx=tw2/2.f+(sw2-tw2)*i/59.f;const bool five=i%5==0;const float top=five?0:th*0.35f;
    const uint32_t c=i<SECOND?k.accent:i==SECOND?k.ink:k.tick;
    pa.line(tx,top+(i==SECOND?0:0),tx,th,i==SECOND?tw2+1:tw2,c,true);
  }
  yy+=th+ui::px(4)+std::max(ui::px(12),DH(big)/5);
  text(p,DAY,centred?x:x0,yy,w,b.f.headline,k.ink,centred?LV_TEXT_ALIGN_CENTER:LV_TEXT_ALIGN_LEFT);yy+=H(b.f.headline);
  text(p,ZONE,centred?x:x0,yy,w,b.f.note_big,k.soft,centred?LV_TEXT_ALIGN_CENTER:LV_TEXT_ALIGN_LEFT);yy+=H(b.f.note_big);
  return yy-y;
}

// ---- how far the day, the week, the month and the year have come: four slim bars in a card. Returns the height.
inline int progress(lv_obj_t *p,const Board &b,const Tones &k,int x,int y,int w,int rows_h){
  const int pad=ui::px(ui::large()?18:10),bar=std::max(ui::px(6),ui::mm(1)),row=H(b.f.label)+ui::px(6)+bar;
  int gap=ui::px(ui::large()?16:10);
  int need=2*pad+4*row+3*gap;
  if(rows_h>need)gap=(rows_h-2*pad-4*row)/3,need=2*pad+4*row+3*gap;
  auto *card=box(p,{x,y,w,need},k.card,b.radius);
  lv_obj_set_style_border_width(card,1,0);lv_obj_set_style_border_color(card,lv_color_hex(k.line),0);
  const int iw=w-2*pad-2;
  for(int i=0;i<4;++i){
    const auto &r=PARTS[i];const int ry=pad+i*(row+gap);
    text(card,r.label,pad,ry,iw/2,b.f.label,k.ink);
    char pct[16];snprintf(pct,sizeof pct,"%d %%",(int)std::lround(r.done*100));
    const std::string right=std::string(r.left)+"  ·  "+pct;
    const int rw=width_of(right,b.f.note)+2;
    text(card,right,pad+iw-rw,ry+H(b.f.label)-H(b.f.note),rw,b.f.note,k.soft,LV_TEXT_ALIGN_RIGHT);
    const int by=ry+H(b.f.label)+ui::px(6);
    box(card,{pad,by,iw,bar},k.track,LV_RADIUS_CIRCLE);
    box(card,{pad,by,std::max(bar,(int)(iw*r.done)),bar},k.accent,LV_RADIUS_CIRCLE);
  }
  return need;
}

// ---- the moon: a disc lit from the right by `lit`, drawn as rows of the disc (a waxing moon)
inline void moon(lv_obj_t *p,int cx,int cy,int r,const Tones &k){
  auto *o=box(p,{cx-r-1,cy-r-1,2*r+2,2*r+2},k.card);lv_obj_set_style_bg_opa(o,LV_OPA_TRANSP,0);
  auto &pa=painter(o);
  const uint32_t dark=theme::dark?theme::mix(k.ink,k.card,40):theme::mix(k.ink,k.card,40),lit=theme::dark?0xF1EBD9:0xE8C96A;
  pa.dot(r+1,r+1,r,dark);
  // the terminator is an ellipse of half width |1-2*lit|*r: on a waxing moon the lit part runs from it to the right rim
  const float e=(1-2*MOON_LIT);  // negative past the half: the lit part crosses the middle
  for(int yy=-r;yy<=r;++yy){
    const float half=std::sqrt(std::max(0.f,(float)r*r-(float)yy*yy));
    const float from=e*half,to=half;
    if(to-from>0.5f)pa.line(r+1+from,r+1+yy,r+1+to,r+1+yy,1,lit,false);
  }
}

// ---- one fact on a small card: its name, its value large, a line under it
inline int fact_pad=0;  // the facts' padding; 0: the look's
inline int fpad(){return fact_pad?fact_pad:ui::px(ui::large()?14:8);}
inline int fact_height(const Board &b){const int pad=fpad();return 2*pad+H(b.f.label)+H(b.f.value)+H(b.f.note);}
inline void fact(lv_obj_t *p,const Board &b,const Tones &k,const Fact &f,Rect r){
  const int pad=fpad();
  auto *card=box(p,r,k.card,b.radius);
  lv_obj_set_style_border_width(card,1,0);lv_obj_set_style_border_color(card,lv_color_hex(k.line),0);
  const int iw=r.w-2*pad-2;
  const int body=H(b.f.label)+H(b.f.value)+H(b.f.note);
  text(card,f.label,pad,pad,iw,b.f.label,k.soft);
  const int y0=r.h-pad-body;  // the value and its line stand at the card's foot
  int vx=pad;
  const lv_font_t *vf=b.f.value;
  if(width_of(f.value,vf)>iw)vf=b.f.headline;
  if(f.mark==1){const int d=std::max(ui::px(5),H(vf)/7);auto &pa=painter(card);pa.dot(pad+d,y0+H(b.f.label)+H(vf)/2,d,k.green);vx+=2*d+ui::px(6);}
  text(card,f.value,vx,y0+H(b.f.label)+(H(b.f.value)-H(vf))/2,iw-(vx-pad),vf,k.ink);
  text(card,f.note,pad,y0+H(b.f.label)+H(b.f.value),iw,b.f.note,k.soft);
  // a card with room between its name and its value shows the fact as a picture there
  const int top=pad+H(b.f.label),room=y0-top;
  if(f.mark>=3&&room>=ui::px(ui::large()?44:26)){
    auto *band=box(card,{pad,top,iw,room},k.card);lv_obj_set_style_bg_opa(band,LV_OPA_TRANSP,0);auto &pa=painter(band);
    const float cy=room/2.f,th=std::max(ui::px(10),room/5);
    if(f.mark==3){for(int i=0;i<53;++i){const float x=1+(iw-3)*i/52.f;pa.line(x,cy-th/2,x,cy+th/2,std::max(2,iw/140),i<50?k.soft:i==50?k.accent:k.tick);}}
    else if(f.mark==4){const int g=ui::px(4),sw=(iw-11*g)/12;for(int i=0;i<12;++i)box(band,{i*(sw+g),(int)(cy-th/2),sw,(int)th},i<11?k.soft:k.accent,ui::px(3));}
    else if(f.mark==6){const int bh=std::max(ui::px(6),ui::mm(1));box(band,{0,(int)cy-bh/2,iw,bh},k.track,LV_RADIUS_CIRCLE);box(band,{0,(int)cy-bh/2,iw*352/365,bh},k.accent,LV_RADIUS_CIRCLE);}
    else{const char *years[4]={"2025","2026","2027","2028"};const int cw=iw/4,r=std::max(ui::px(5),(int)th/2);
      const int yy=std::max(r,(int)cy-H(b.f.note)/2);
      for(int i=0;i<4;++i){const float x=cw*i+cw/2.f;
        if(i==3){pa.dot(x,yy,r,k.accent);}else{pa.dot(x,yy,r,i==1?k.ink:k.tick);}
        text(band,years[i],cw*i,yy+r+ui::px(4),cw,b.f.note,i==1?k.ink:k.soft,LV_TEXT_ALIGN_CENTER);}}
  }
  if(f.mark==2){
    if(room>=ui::px(ui::large()?60:34)){const int mr=std::min(room*4/10,iw/4);moon(card,r.w/2,top+room/2,mr,k);}
    else{const int mr=std::min(H(b.f.value)/2,ui::px(ui::large()?22:12));moon(card,r.w-pad-mr-1,y0+H(b.f.label)+H(b.f.value)/2,mr,k);}}
}
// The facts in `cols` columns from (x,y), `w` wide; each row at least fact_height, more when `h` leaves room.
inline int fact_width(const Board &b){
  int need=0;for(auto &f:FACTS)need=std::max({need,width_of(f.label,b.f.label),width_of(f.note,b.f.note),width_of(f.value,b.f.headline)});
  return need+2*fpad()+2;
}
inline int columns_for(const Board &b,int w,int most){
  const int gap=ui::px(ui::large()?12:6);
  for(int c=most;c>1;--c)if((w-(c-1)*gap)/c>=fact_width(b))return c;
  return 1;
}
inline int facts(lv_obj_t *p,const Board &b,const Tones &k,int x,int y,int w,int h,int cols,int first=0,int count=9,int rows=0){
  const int gap=ui::px(ui::large()?12:6),fh=fact_height(b);if(!rows)rows=(count+cols-1)/cols;
  const int rh=std::max(fh,h>0?(h-(rows-1)*gap)/rows:fh),cw=(w-(cols-1)*gap)/cols;
  for(int j=0;j<count&&first+j<9;++j)fact(p,b,k,FACTS[first+j],{x+(j%cols)*(cw+gap),y+(j/cols)*(rh+gap),cw,rh});
  return rows*rh+(rows-1)*gap;
}

inline void save(lv_obj_t *root,const std::string &path){
  lv_obj_update_layout(root);
  auto *buf=lv_snapshot_take(root,LV_COLOR_FORMAT_RGB888);assert(buf);
  FILE *f=fopen(path.c_str(),"wb");fprintf(f,"P6\n%d %d\n255\n",(int)buf->header.w,(int)buf->header.h);
  for(uint32_t y=0;y<buf->header.h;++y){const uint8_t *row=buf->data+y*buf->header.stride;
    for(uint32_t x=0;x<buf->header.w;++x){const uint8_t px[3]={row[x*3+2],row[x*3+1],row[x*3]};fwrite(px,1,3,f);}}
  fclose(f);lv_draw_buf_destroy(buf);
}

// The page on one glass. A wide glass with room for two columns has the time and the bars at the left and the facts at
// the right, all on the glass; elsewhere they stack and the page scrolls (the picture is then the whole page, and the
// sheet marks where the glass ends).
inline void finish(lv_obj_t *root,const Board &b,const Tones &k,const std::string &file,int page,int pages){
  detail_bar(root,b,k);
  if(pages>1){const int dot=ui::px(6),dg=ui::px(10),y=b.height-ui::px(ui::large()?14:9);
    for(int i=0;i<pages;++i)box(root,{b.width/2+(2*i-pages+1)*(dot+dg)/2-dot/2,y-dot/2,dot,dot},i==page?k.ink:k.tick,LV_RADIUS_CIRCLE);}
  printf("PAGE %s %d/%d\n",file.c_str(),page+1,pages);
  save(root,file);lv_obj_delete(root);for(auto *p:paints)delete p;paints.clear();
}
inline int progress_height(const Board &b){
  return 2*ui::px(ui::large()?18:10)+4*(H(b.f.label)+ui::px(6)+std::max(ui::px(6),ui::mm(1)))+3*ui::px(ui::large()?16:10);
}
inline int hero_height(const Board &b,const Tones &k,int w,int cap,bool centred){
  auto *probe=box(lv_screen_active(),{0,0,1,1},k.page);const int h=hero(probe,b,k,0,0,w,cap,centred);lv_obj_delete(probe);
  for(auto *p:paints)delete p;paints.clear();return h;
}

// The page on one glass. Wide glass with room for everything: the time and the bars at the left, the facts at the right,
// one page. Otherwise pages, each filling the glass, with dots at the foot: the time (and the bars where they fit), the
// bars, then the facts as many rows as a page holds.
inline void render(const Board &b,const std::string &out,bool dark){
  ui::configure(b.dpi,b.look,b.width,b.height);theme::set_dark(dark);fact_pad=0;
  where=std::string(b.name)+(dark?"-dark":"");
  const Tones k=tones();
  const bool large=ui::large();
  const int m=ui::px(large?20:10),top=bar_bottom()+ui::px(large?18:8);
  const int W=b.width-2*m;
  const bool wide=b.width>=b.height*13/10&&W>=ui::mm(100);
  if(wide){
    const int gap=ui::px(large?28:14),lw=W*45/100,rw=W-lw-gap,avail=b.height-top-m,ph=progress_height(b);
    const int cols=columns_for(b,rw,3),rows=(9+cols-1)/cols,fh=fact_height(b),fg=ui::px(large?12:6);
    const int hh=hero_height(b,k,lw,(avail-ph)*55/100,false);
    if(rows*fh+(rows-1)*fg<=avail&&hh+ui::px(12)+ph<=avail){
      auto *root=box(lv_screen_active(),{0,0,b.width,b.height},k.page);
      const int free=avail-ph;hero(root,b,k,m,top+std::max(0,(free-hh)/2),lw,(avail-ph)*55/100,false);
      progress(root,b,k,m,b.height-m-ph,lw,0);
      facts(root,b,k,m+lw+gap,top,rw,avail,cols);
      finish(root,b,k,out+"/"+where+"-p1.ppm",0,1);return;
    }
  }
  // pages
  fact_pad=ui::px(large?11:6);
  const int dots=ui::px(large?28:18),avail=b.height-top-dots,gap=ui::px(large?24:12),fg=ui::px(large?12:6);
  const int ph=progress_height(b);
  const int cols=columns_for(b,W,wide?3:3),fh=fact_height(b);
  const int rows=std::max(1,(avail+fg)/(fh+fg)),per=rows*cols,fpages=(9+per-1)/per;
  // page 1: the time, with the bars beside it on wide glass or under it where they fit
  int hh=hero_height(b,k,wide?W*48/100:W,(avail-ph-gap)*60/100,!wide);
  const bool with_bars=wide||hh+gap+ph<=avail;
  if(!with_bars)hh=hero_height(b,k,W,avail*55/100,true);
  const int pages=(with_bars?1:2)+fpages;
  int pg=0;
  {
    auto *root=box(lv_screen_active(),{0,0,b.width,b.height},k.page);
    if(wide){const int lw=W*48/100,rw=W-lw-gap;
      hero(root,b,k,m,top+(avail-hh)/2,lw,(avail-ph-gap)*60/100,false);
      progress(root,b,k,m+lw+gap,top+std::max(0,(avail-ph)/2),rw,0);}
    else if(with_bars){const int blk=hh+gap+ph,y=top+(avail-blk)/2;
      hero(root,b,k,m,y,W,(avail-ph-gap)*60/100,true);progress(root,b,k,m,y+hh+gap,W,0);}
    else hero(root,b,k,m,top+(avail-hh)/2,W,avail*55/100,true);
    finish(root,b,k,out+"/"+where+"-p"+std::to_string(pg+1)+".ppm",pg,pages);++pg;
  }
  if(!with_bars){auto *root=box(lv_screen_active(),{0,0,b.width,b.height},k.page);
    progress(root,b,k,m,top,W,avail);finish(root,b,k,out+"/"+where+"-p"+std::to_string(pg+1)+".ppm",pg,pages);++pg;}
  for(int f=0;f<fpages;++f){auto *root=box(lv_screen_active(),{0,0,b.width,b.height},k.page);
    const int left=std::min(per,9-f*per),r=(left+cols-1)/cols;
    facts(root,b,k,m,top,W,avail,cols,f*per,left,r);
    finish(root,b,k,out+"/"+where+"-p"+std::to_string(pg+1)+".ppm",pg,pages);++pg;}
}
}  // namespace clock_detail
