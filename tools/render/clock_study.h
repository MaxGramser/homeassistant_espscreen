#pragma once
// Host-only design study of a new clock card (12-10). No device firmware includes this file.
// Every size comes from the board's own fonts, grid, density and the room a card gets; nothing is drawn for one board.
// The card is the canvas, as the screensaver's faces take the whole glass: what a face draws follows the card's own
// outline (its rounded corners, its width and height), never a square box in its middle.
//
// Five faces:
//   1 Rim      the card is the dial: 60 ticks follow the card's rounded outline, hands from its middle.
//   2 Stack    the time as large as the card allows: hours over minutes on a squarish card, one line on a long one.
//   3 Corner   a card like the others: the day where a card has its name, the time where a card has its value.
//   4 Ring     the hour so far as a track along the card's outline, the time in the middle.
//   5 Dial     a round dial (Braun-like) with the day beside or under it when the card has the room.
// Options (Opt): seconds, date, numerals (0, 4, 12), accent minutes, 12 hours.
#include "esphome/components/lvgl/lvgl_esphome.h"
#include "../../components/smart_display/ui_scale.h"
#include "../../components/smart_display/theme.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
namespace clock_study {

struct Fonts {const lv_font_t *label,*note,*note_big,*headline,*value,*icon_mini; std::vector<const lv_font_t*> digits;};
struct Board {const char *name,*look; int width,height,dpi,cols,rows,top,footer,margin,gx,gy,radius,pad; Fonts f;};
struct Rect {int x,y,w,h;};
struct Opt {bool seconds=true,date=true,accent=false,h12=false; int numerals=4; int hour=10,minute=8,second=36;};

inline int cuts=0;
inline std::string where;
constexpr float PI=3.14159265f;

inline lv_obj_t *box(lv_obj_t *parent,Rect r,uint32_t color,int radius=0){
  auto *o=lv_obj_create(parent);lv_obj_remove_style_all(o);lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_pos(o,r.x,r.y);lv_obj_set_size(o,std::max(1,r.w),std::max(1,r.h));
  lv_obj_set_style_bg_color(o,lv_color_hex(color),0);lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
  lv_obj_set_style_radius(o,radius,0);return o;
}
inline int width_of(const std::string &s,const lv_font_t *f){lv_point_t p;lv_text_get_size(&p,s.c_str(),f,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);return p.x;}
inline int H(const lv_font_t *f){return lv_font_get_line_height(f);}
// The box the digits fill inside the font's line: its top and height.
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
// Digits whose visible top is at y (the font's room above them left out).
inline lv_obj_t *digits(lv_obj_t *p,const std::string &s,int x,int y,int w,const lv_font_t *f,uint32_t color,lv_text_align_t align=LV_TEXT_ALIGN_LEFT){
  int t,h;digit_box(f,t,h);return text(p,s,x,y-t,w,f,color,align);
}
// The largest digit step whose `s` is at most w wide and whose digits are at most h tall.
inline const lv_font_t *largest(const std::vector<const lv_font_t*> &steps,const std::string &s,int w,int h){
  for(auto *f:steps)if(f && width_of(s,f)<=w && DH(f)<=h)return f;
  return nullptr;
}

// ---- colours: the card's roles
struct Tones {uint32_t card,ink,soft,faint,tick,minor,accent,track,hand,second;};
inline Tones tones(){
  Tones k;k.card=theme::hex(theme::CARD);k.ink=theme::hex(theme::INK);k.soft=theme::hex(theme::MUTED);
  k.faint=theme::mix(k.ink,k.card,70);k.tick=theme::mix(k.ink,k.card,235);k.minor=theme::mix(k.ink,k.card,95);
  k.accent=theme::foreground(theme::ha::ORANGE);k.track=theme::hex(theme::TRACK);k.hand=k.ink;k.second=k.accent;return k;
}

// ---- marks painted in one draw event (lines with round or square ends, filled circles), as the saver's faces do
struct Paint {
  struct Mark{bool dot;float x1,y1,x2,y2;int w;uint32_t c;bool round;};
  std::vector<Mark> marks;
  struct Tri{float x[3],y[3];uint32_t c;};
  std::vector<Tri> tris;  // drawn first, under the marks
  void tri(float x1,float y1,float x2,float y2,float x3,float y3,uint32_t c){tris.push_back({{x1,x2,x3},{y1,y2,y3},c});}
  void line(float x1,float y1,float x2,float y2,int w,uint32_t c,bool round=true){marks.push_back({false,x1,y1,x2,y2,std::max(1,w),c,round});}
  void dot(float x,float y,float r,uint32_t c){marks.push_back({true,x,y,r,0,0,c,false});}
};
inline void paint_draw(lv_event_t *e){
  auto *p=static_cast<Paint*>(lv_event_get_user_data(e));auto *layer=lv_event_get_layer(e);
  lv_area_t a;lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_target(e)),&a);
  for(const auto &t:p->tris){lv_draw_triangle_dsc_t d;lv_draw_triangle_dsc_init(&d);d.color=lv_color_hex(t.c);d.opa=LV_OPA_COVER;
    for(int i=0;i<3;++i){d.p[i].x=a.x1+(lv_value_precise_t)t.x[i];d.p[i].y=a.y1+(lv_value_precise_t)t.y[i];}lv_draw_triangle(layer,&d);}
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
  lv_obj_set_size(o,lv_pct(100),lv_pct(100));auto *p=new Paint();paints.push_back(p);
  lv_obj_add_event_cb(o,paint_draw,LV_EVENT_DRAW_MAIN,p);return *p;
}

// ---- the card's outline: a rounded rectangle centred on (0,0), half sizes hx, hy, corner r
inline float rect_sdf(float x,float y,float hx,float hy,float r){
  const float qx=std::fabs(x)-(hx-r),qy=std::fabs(y)-(hy-r);
  return std::hypot(std::max(qx,0.f),std::max(qy,0.f))+std::min(std::max(qx,qy),0.f)-r;
}
inline float ring_edge(float theta,float hx,float hy,float r){
  const float dx=std::sin(theta),dy=-std::cos(theta);float lo=0,hi=hx+hy;
  for(int i=0;i<32;++i){const float m=(lo+hi)/2;(rect_sdf(m*dx,m*dy,hx,hy,r)<0?lo:hi)=m;}
  return lo;
}
// A point at `t` (0..1) along the outline, clockwise from the top middle.
inline void outline_at(float t,float hx,float hy,float r,float &x,float &y){
  const float sx=2*(hx-r),sy=2*(hy-r),arc=PI*r/2,L=2*sx+2*sy+4*arc;float d=t*L;
  auto seg=[&](float len){if(d<=len)return true;d-=len;return false;};
  if(seg(sx/2)){x=d;y=-hy;return;}
  if(seg(arc)){float a=d/r;x=hx-r+r*std::sin(a);y=-(hy-r)-r*std::cos(a);return;}
  if(seg(sy)){x=hx;y=-(hy-r)+d;return;}
  if(seg(arc)){float a=d/r;x=hx-r+r*std::cos(a);y=(hy-r)+r*std::sin(a);return;}
  if(seg(sx)){x=(hx-r)-d;y=hy;return;}
  if(seg(arc)){float a=d/r;x=-(hx-r)-r*std::sin(a);y=(hy-r)+r*std::cos(a);return;}
  if(seg(sy)){x=-hx;y=(hy-r)-d;return;}
  if(seg(arc)){float a=d/r;x=-(hx-r)-r*std::cos(a);y=-(hy-r)-r*std::sin(a);return;}
  x=std::min(d,sx/2)-sx/2;y=-hy;
}

// ---- words of the day (Dutch, as the owner's screens speak)
inline const char *weekday(){return "Donderdag";}
inline const char *weekday_short(){return "Do";}
inline std::string date_long(){return "10 december";}
inline std::string date_short(){return "10 dec";}
inline std::string hours(const Opt &o){char b[4];snprintf(b,sizeof b,o.h12?"%d":"%02d",o.h12?(o.hour%12?o.hour%12:12):o.hour);return b;}
inline std::string minutes(const Opt &o){char b[4];snprintf(b,sizeof b,"%02d",o.minute);return b;}
inline std::string time_of(const Opt &o){return hours(o)+":"+minutes(o);}
inline std::string ampm(const Opt &o){return o.h12?(o.hour<12?"AM":"PM"):"";}

// ---- the hands, as the saver's Glass draws them: a thin stem, then a capsule; the seconds a thin accent line
inline void hands(Paint &p,const Tones &k,float cx,float cy,float hour_len,float min_len,float sec_len,int blade,const Opt &o){
  auto hand=[&](float a,float len){
    const float dx=std::sin(a),dy=-std::cos(a),stem=std::max<float>(ui::px(5),len*0.16f);
    p.line(cx,cy,cx+dx*stem,cy+dy*stem,std::max(2,blade/3),k.hand);
    p.line(cx+dx*stem,cy+dy*stem,cx+dx*len,cy+dy*len,blade,k.hand);
  };
  hand((o.hour%12+o.minute/60.f)*PI/6,hour_len);
  hand(o.minute*PI/30,min_len);
  p.dot(cx,cy,blade*0.62f,k.hand);
  if(o.seconds){
    const float a=o.second*PI/30,dx=std::sin(a),dy=-std::cos(a),tail=sec_len*0.18f;
    p.line(cx-dx*tail,cy-dy*tail,cx+dx*sec_len,cy+dy*sec_len,std::max(1,blade/4),k.second);
    p.dot(cx,cy,blade*0.42f,k.second);p.dot(cx,cy,std::max(1.f,blade*0.15f),k.card);
  }
}

// ---- 1 Rim: the card is the dial
inline void rim(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  const int S=std::min(W,Hh);
  const float cx=W/2.f,cy=Hh/2.f,m=std::max<float>(ui::px(5),b.pad*0.55f);
  const float hx=cx-m,hy=cy-m,r=std::max(0.f,b.radius-m*0.8f);
  const bool small=S<ui::mm(22);
  const float major=std::max<float>(ui::px(6),S*0.085f),minor=std::max<float>(ui::px(3),S*0.035f);
  const int wmaj=std::max(2,(int)std::lround(S*0.016f)),wmin=std::max(1,(int)std::lround(S*0.006f));
  // numerals: 12 numbers on a large card, the four quarters on a middle one, none on a small one
  const int numerals=small?0:o.numerals;
  const lv_font_t *nf=nullptr;
  for(auto *g:{f.headline,f.value,f.note_big,f.label})if(g && DH(g)<=S*(numerals==12?0.085f:0.11f)){nf=g;break;}
  if(!nf)nf=f.label;
  auto &p=painter(c);
  for(int i=0;i<60;++i){
    const bool hour=i%5==0;if(small&&!hour)continue;
    const int n=i/5==0?12:i/5;
    if(hour&&numerals&&(numerals==12||n%3==0))continue;
    const float a=i*PI/30,dx=std::sin(a),dy=-std::cos(a),e=ring_edge(a,hx,hy,r),len=hour?major:minor;
    p.line(cx+dx*e,cy+dy*e,cx+dx*(e-len),cy+dy*(e-len),hour?wmaj:wmin,hour?k.tick:k.minor,false);
  }
  if(numerals)for(int n=1;n<=12;++n){
    if(numerals==4&&n%3)continue;
    const float a=n*PI/6,dx=std::sin(a),dy=-std::cos(a),e=ring_edge(a,hx,hy,r);
    const std::string s=std::to_string(n);const float w=width_of(s,nf),h=DH(nf);
    const float d=e-minor*0.6f-(std::fabs(dx)*w/2+std::fabs(dy)*h/2)-ui::px(2);
    digits(c,s,(int)std::lround(cx+dx*d-w/2)-1,(int)std::lround(cy+dy*d-h/2),(int)w+2,nf,k.ink,LV_TEXT_ALIGN_CENTER);
  }
  const float inner=std::min(hx,hy);
  // The date in a small window toward 6 where there is room below the middle.
  if(o.date && !small){
    const std::string s=std::string(weekday_short())+" 10";const lv_font_t *df=f.label;
    const int pw=width_of(s,df)+ui::px(14),ph=H(df)+ui::px(4);
    const int y=(int)(cy+inner*0.42f);
    if(y+ph<cy+inner-major){auto *w=box(c,{(int)cx-pw/2,y,pw,ph},k.track,ph/2);text(w,s,0,ui::px(2),pw,df,k.soft,LV_TEXT_ALIGN_CENTER);}
  }
  const int blade=std::max(ui::px(4),(int)std::lround(S*0.038f));
  // Each hand reaches toward the card's own outline at its angle: on a long card the minute hand pointing at 3 is
  // longer than at 12, and always ends just inside the ticks, as on the screensaver's Glass.
  auto &hp=painter(c);
  const float ah=(o.hour%12+o.minute/60.f)*PI/6,am=o.minute*PI/30,as=o.second*PI/30;
  const float lh=std::min(inner*0.75f,(ring_edge(ah,hx,hy,r)-major)*0.58f);
  const float lm=ring_edge(am,hx,hy,r)-major*(numerals?1.6f:1.15f);
  const float ls=ring_edge(as,hx,hy,r)-minor*0.6f;
  hands(hp,k,cx,cy,lh,lm,ls,blade,o);
}

// ---- 2 Stack: the time as large as the card allows
inline void stack(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  const std::string hh=hours(o),mm=minutes(o),line=time_of(o);
  const uint32_t min_c=o.accent?k.accent:k.ink;
  // date line on top where the card has a name, when it leaves the digits most of the card
  const lv_font_t *df=f.label;const int dl=H(df)+ui::px(4);
  auto plan=[&](bool stacked,bool with_date,const lv_font_t *&font,int &gap){
    const int room_h=Hh-(with_date?dl:0);
    font=nullptr;gap=0;
    for(auto *g:f.digits){
      const int dh=DH(g),gp=std::max(ui::px(2),dh/7);
      const int need_w=stacked?width_of("00",g):width_of(line,g);
      const int need_h=stacked?2*dh+gp:dh;
      if(need_w<=W&&need_h<=room_h){font=g;gap=gp;return DH(g)*(stacked?2:1);}
    }
    return 0;
  };
  const lv_font_t *f1,*f2;int g1,g2;
  const bool date=o.date;
  // date only when it does not shrink the digits
  int a_one=plan(false,false,f1,g1),a_stack=plan(true,false,f2,g2);
  const bool stacked=f2 && (!f1 || DH(f2)>DH(f1)*1.25f);
  const lv_font_t *font=stacked?f2:f1;int gap=stacked?g2:g1;
  if(!font)return;
  const lv_font_t *fd;int gd;bool show_date=false;
  if(date){plan(stacked,true,fd,gd);if(fd==font)show_date=true;}
  (void)a_one;(void)a_stack;
  const int dh=DH(font),block=stacked?2*dh+gap:dh;
  const int top=show_date?dl:0,y0=top+(Hh-top-block)/2;
  // The digits stand at the card's left like every card's value; a block narrower than the card stays at its left.
  if(show_date){std::string d=std::string(weekday())+" "+date_long();if(width_of(d,df)>W)d=std::string(weekday_short())+" "+date_short();text(c,d,0,0,W,df,k.accent);}
  if(stacked){
    digits(c,hh,0,y0,W,font,k.ink);
    digits(c,mm,0,y0+dh+gap,W,font,min_c);
  }else{
    const int hw=width_of(hh+":",font);
    digits(c,hh+":",0,y0,hw+2,font,k.ink);
    digits(c,mm,hw,y0,W-hw,font,min_c);
  }
  if(o.h12){const std::string ap=ampm(o);const int aw=width_of(ap,f.label);
    const int x=stacked?width_of(mm,font)+ui::px(6):width_of(line,font)+ui::px(6);
    if(x+aw<=W)text(c,ap,x,y0+block-H(f.label)+f.label->base_line/2,aw+2,f.label,k.soft);
  }
}

// ---- 3 Corner: the day where a card has its name, the time where it has its value
inline void corner(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  const std::string t=time_of(o),ap=ampm(o);
  // The day grows with the card: a card of a page's size names it in the headline, a large one in the value font.
  const bool huge=Hh>=ui::mm(55),big=Hh>=ui::mm(32);
  const lv_font_t *name=huge?f.headline:f.label,*sub=huge?f.value:big?f.note_big:f.note;
  const bool two=Hh>=H(name)+H(sub)+ui::px(4)+DH(f.digits.back())+ui::px(12);
  const int head=H(name)+(two?H(sub):0);
  const int aw=ap.empty()?0:width_of(ap,f.label)+ui::px(4);
  const lv_font_t *font=largest(f.digits,t,W-aw,Hh-head-ui::px(8));
  // too low for the day over the time: the time alone, the weekday beside it if it fits
  if(!font){font=largest(f.digits,t,W-aw,Hh);if(!font)return;digits(c,t,0,(Hh-DH(font))/2,W,font,k.ink);return;}
  text(c,W>=width_of(weekday(),name)?weekday():weekday_short(),0,0,W,name,k.accent);
  if(two)text(c,W>=width_of(date_long(),sub)?date_long():date_short(),0,H(name),W,sub,k.soft);
  const int dh=DH(font),y=Hh-dh;
  digits(c,t,0,y,width_of(t,font)+2,font,k.ink);
  if(!ap.empty())text(c,ap,width_of(t,font)+ui::px(4),Hh-H(f.label)+f.label->base_line/2,aw,f.label,k.soft);
}

// ---- 4 Ring: the hour so far along the card's outline, the time in the middle
// W, Hh: the whole card. The track runs in its padding with the card's own corner.
inline void ring(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o,int pad){
  const int S=std::min(W,Hh);
  const float tw=std::max<float>(ui::px(4),S*0.03f),in=std::max<float>(ui::px(4),pad*0.45f);
  const float hx=W/2.f-in-tw/2,hy=Hh/2.f-in-tw/2,r=std::max(tw,b.radius-in-tw/2);
  const float cx=W/2.f,cy=Hh/2.f;
  auto &p=painter(c);
  const float L=4*(hx-r)+4*(hy-r)+2*PI*r;const int n=std::max(60,(int)(L/ui::px(3)));
  const float done=(o.minute+o.second/60.f)/60.f;
  float px,py;outline_at(0,hx,hy,r,px,py);
  for(int i=1;i<=n;++i){float x,y;outline_at(i/(float)n,hx,hy,r,x,y);
    p.line(cx+px,cy+py,cx+x,cy+y,(int)tw,(i/(float)n)<=done+0.0001f?k.accent:k.track,true);px=x;py=y;}
  float ex,ey;outline_at(done,hx,hy,r,ex,ey);p.dot(cx+ex,cy+ey,tw*0.9f,k.accent);p.dot(cx+ex,cy+ey,tw*0.35f,k.card);
  const int edge=(int)(in+tw)+ui::px(6),iw=W-2*std::max(edge,pad),ih=Hh-2*std::max(edge,pad),ix=(W-iw)/2;
  const std::string t=time_of(o);
  const lv_font_t *df=Hh>=ui::mm(40)?f.value:f.note_big;
  const lv_font_t *font=largest(f.digits,t,iw,ih-(o.date?H(df)+ui::px(4):0));
  bool with_date=o.date && font;
  if(!font){font=largest(f.digits,t,iw,ih);with_date=false;}
  if(!font)return;
  const int dh=DH(font),gap=ui::px(6),total=dh+(with_date?gap+H(df):0),y=(Hh-total)/2;
  digits(c,t,ix,y,iw,font,k.ink,LV_TEXT_ALIGN_CENTER);
  if(with_date){std::string d=std::string(weekday())+" "+date_long();if(width_of(d,df)>iw)d=std::string(weekday_short())+" "+date_short();
    text(c,d,ix,y+dh+gap,iw,df,k.soft,LV_TEXT_ALIGN_CENTER);}
}

// ---- 5 Dial: a round dial, the day beside it (long card) or under it (tall card)
inline void dial(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  const bool side=W>=Hh*1.35f,under=Hh>=W*1.35f;
  int D=std::min(W,Hh);
  float cx=W/2.f,cy=Hh/2.f;
  // the day column
  const lv_font_t *big=nullptr;std::string num="10";
  if(o.date && side){
    const int room=W-D-ui::px(12);
    big=largest(f.digits,num,room,Hh*45/100);
    if(big && room>=width_of(weekday(),f.label)){
      const int col=std::max({width_of(weekday(),f.label),width_of(num,big),width_of("december",f.note_big)});
      const int gx=std::min(ui::px(24),(W-D-col)/2),x0=(W-(D+gx+col))/2;
      cx=x0+D/2.f;
      const int h=H(f.label)+DH(big)+ui::px(12)+H(f.note_big),y=(Hh-h)/2,x=x0+D+gx;
      text(c,weekday(),x,y,col+2,f.label,k.accent);
      digits(c,num,x,y+H(f.label)+ui::px(4),col+2,big,k.ink);
      text(c,"december",x,y+H(f.label)+DH(big)+ui::px(10),col+2,f.note_big,k.soft);
    }
  } else if(o.date && under){
    const lv_font_t *df=f.note_big;const std::string s=std::string(weekday())+" "+date_long();
    const int dh=H(df)+ui::px(12);D=std::min(W,Hh-dh);cy=(Hh-dh)/2.f;
    text(c,s,0,(int)(cy+D/2.f)+ui::px(10),W,df,k.soft,LV_TEXT_ALIGN_CENTER);
  }
  const float R=D/2.f-1;
  box(c,{(int)(cx-R),(int)(cy-R),(int)(2*R),(int)(2*R)},k.track,LV_RADIUS_CIRCLE);
  auto &p=painter(c);
  const bool small=R<ui::mm(10);
  for(int i=0;i<60;++i){const bool hour=i%5==0;if(!hour&&small)continue;
    if(hour&&!small&&o.numerals&&(o.numerals==12||(i/5)%3==0))continue;
    const float a=i*PI/30,dx=std::sin(a),dy=-std::cos(a),ro=R*0.92f,len=hour?R*0.12f:R*0.05f;
    p.line(cx+dx*ro,cy+dy*ro,cx+dx*(ro-len),cy+dy*(ro-len),hour?std::max(2,(int)(R*0.035f)):std::max(1,(int)(R*0.012f)),hour?k.tick:k.minor,false);}
  if(!small&&o.numerals){
    const lv_font_t *nf=nullptr;for(auto *g:{f.headline,f.value,f.note_big,f.label})if(DH(g)<=R*(o.numerals==12?0.15f:0.2f)){nf=g;break;}
    if(nf)for(int n=1;n<=12;++n){if(o.numerals==4&&n%3)continue;const float a=n*PI/6,dx=std::sin(a),dy=-std::cos(a);
      const std::string s=std::to_string(n);const float w=width_of(s,nf),h=DH(nf),d=R*0.92f-R*0.12f-ui::px(3)-(std::fabs(dx)*w/2+std::fabs(dy)*h/2);
      digits(c,s,(int)(cx+dx*d-w/2)-1,(int)(cy+dy*d-h/2),(int)w+2,nf,k.ink,LV_TEXT_ALIGN_CENTER);}
  }
  const int blade=std::max(ui::px(4),(int)(R*0.075f));
  auto &hp=painter(c);hands(hp,k,cx,cy,R*0.5f,R*0.76f,R*0.84f,blade,o);
}

// ---- 6 California (Apple's California and Typograph): every hour as a large numeral along the card's outline, the
// minutes as a row of dots at its very edge, hands from the middle.
inline void california(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  const int S=std::min(W,Hh);
  const float cx=W/2.f,cy=Hh/2.f,m=std::max<float>(ui::px(4),b.pad*0.45f);
  const float hx=cx-m,hy=cy-m,r=std::max(0.f,b.radius-m);
  auto &p=painter(c);
  const float dot=std::max(1.f,S*0.0075f);
  for(int i=0;i<60;++i){if(i%5==0)continue;const float a=i*PI/30,e=ring_edge(a,hx,hy,r)-dot;p.dot(cx+std::sin(a)*e,cy-std::cos(a)*e,dot,k.minor);}
  // The numerals as large as the outline allows: the largest step in which 11, 12 and 1 keep a gap.
  std::vector<const lv_font_t*> cand{f.headline,f.value};for(auto *g:f.digits)cand.insert(cand.begin(),g);
  const int count=S<ui::mm(24)?4:12;
  const lv_font_t *nf=f.label;
  for(auto *g:cand){
    if(!g||DH(g)>S*(count==12?0.2f:0.26f))continue;
    bool ok=true;float px=0,py=0,pw=0;
    for(int n=0;n<=2&&ok;++n){const int h=n==0?11:(n==1?12:1);if(count==4&&h!=12)continue;
      const float a=h*PI/6,dx=std::sin(a),dy=-std::cos(a),e=ring_edge(a,hx,hy,r);const std::string s=std::to_string(h);
      const float w=width_of(s,g),hh=DH(g),d=e-dot*3-(std::fabs(dx)*w/2+std::fabs(dy)*hh/2);
      const float x=cx+dx*d;if(n>0&&count==12&&x-w/2<px+pw/2+ui::px(6))ok=false;px=x;pw=w;(void)py;}
    if(ok){nf=g;break;}
  }
  for(int n=1;n<=12;++n){if(count==4&&n%3)continue;
    const float a=n*PI/6,dx=std::sin(a),dy=-std::cos(a),e=ring_edge(a,hx,hy,r);const std::string s=std::to_string(n);
    const float w=width_of(s,nf),hh=DH(nf),d=e-dot*3-(std::fabs(dx)*w/2+std::fabs(dy)*hh/2);
    digits(c,s,(int)std::lround(cx+dx*d-w/2)-1,(int)std::lround(cy+dy*d-hh/2),(int)w+2,nf,n%3?k.soft:k.ink,LV_TEXT_ALIGN_CENTER);}
  const float inner=std::min(hx,hy);const int blade=std::max(ui::px(4),(int)std::lround(S*0.04f));
  auto &hp=painter(c);hands(hp,k,cx,cy,inner*0.5f,inner*0.78f,inner*0.86f,blade,o);
}

// ---- 7 Fan (Apple's Palette and Gradient): the hour so far as a soft field that sweeps from 12 to the minute hand
// over the whole card, to its rounded corners.
inline void fan(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  const int S=std::min(W,Hh);const float cx=W/2.f,cy=Hh/2.f,R=std::hypot(cx,cy)+2;
  lv_obj_set_style_clip_corner(c,true,0);
  auto &p=painter(c);
  const float end=o.minute*PI/30;const uint32_t soft=theme::mix(k.accent,k.card,theme::dark?70:48);
  const int steps=std::max(2,(int)(end/(PI/90)));
  for(int i=0;i<steps;++i){const float a0=end*i/steps,a1=end*(i+1)/steps;
    p.tri(cx,cy,cx+std::sin(a0)*R,cy-std::cos(a0)*R,cx+std::sin(a1)*R+0.5f,cy-std::cos(a1)*R,soft);}
  // the edge of the field: a firmer line along the minute hand
  const float m=std::max<float>(ui::px(5),b.pad*0.55f),hx=cx-m,hy=cy-m,r=std::max(0.f,b.radius-m);
  for(int i=0;i<12;++i){const float a=i*PI/6,e=ring_edge(a,hx,hy,r),len=std::max<float>(ui::px(5),S*0.05f);
    p.line(cx+std::sin(a)*e,cy-std::cos(a)*e,cx+std::sin(a)*(e-len),cy-std::cos(a)*(e-len),std::max(2,(int)(S*0.014f)),i%3?k.minor:k.tick,false);}
  const float inner=std::min(hx,hy);const int blade=std::max(ui::px(4),(int)std::lround(S*0.04f));
  const float ah=(o.hour%12+o.minute/60.f)*PI/6;
  auto &hp=painter(c);
  hands(hp,k,cx,cy,std::min(inner*0.7f,(ring_edge(ah,hx,hy,r))*0.55f),ring_edge(end,hx,hy,r)-ui::px(4),ring_edge(o.second*PI/30,hx,hy,r)-ui::px(2),blade,o);
}

// ---- 8 Sun (Apple's Solar Dial): the card's outline is the whole day, noon at the top and midnight at the bottom;
// the light part of it is the day, a sun stands at the hour, the time and sunset in the middle.
inline void sun(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o,int pad){
  const int S=std::min(W,Hh);
  const float tw=std::max<float>(ui::px(5),S*0.045f),in=std::max<float>(ui::px(4),pad*0.45f);
  const float hx=W/2.f-in-tw/2,hy=Hh/2.f-in-tw/2,r=std::max(tw,b.radius-in-tw/2),cx=W/2.f,cy=Hh/2.f;
  auto at=[](float h){float u=(h-12)/24.f;return u-std::floor(u);};
  const float rise=8+41/60.f,set=16+29/60.f,now=o.hour+o.minute/60.f;
  const uint32_t day=theme::mix(theme::foreground(theme::ha::AMBER),k.card,120),night=k.track;
  auto &p=painter(c);
  const float L=4*(hx-r)+4*(hy-r)+2*PI*r;const int n=std::max(90,(int)(L/ui::px(3)));
  float px,py;outline_at(0,hx,hy,r,px,py);
  const float ur=at(rise),us=at(set);
  for(int i=1;i<=n;++i){float x,y,u=i/(float)n;outline_at(u,hx,hy,r,x,y);
    const bool light=(u>=ur||u<=us);p.line(cx+px,cy+py,cx+x,cy+y,light?(int)tw:std::max(2,(int)(tw*0.45f)),light?day:night,true);px=x;py=y;}
  float sx,sy;outline_at(at(now),hx,hy,r,sx,sy);
  p.dot(cx+sx,cy+sy,tw*1.05f,k.card);p.dot(cx+sx,cy+sy,tw*0.8f,theme::foreground(theme::ha::AMBER));
  const int edge=(int)(in+tw)+ui::px(8),iw=W-2*std::max(edge,pad),ih=Hh-2*std::max(edge,pad),ix=(W-iw)/2;
  const std::string t=time_of(o);const lv_font_t *df=Hh>=ui::mm(40)?f.value:f.note_big;
  const std::string line=std::string("Zon onder 16:29");
  const lv_font_t *font=largest(f.digits,t,iw,ih-H(df)-ui::px(4));bool with=font!=nullptr;
  if(!font){font=largest(f.digits,t,iw,ih);}
  if(!font)return;
  const int dh=DH(font),gap=ui::px(6),total=dh+(with?gap+H(df):0),y=(Hh-total)/2;
  digits(c,t,ix,y,iw,font,k.ink,LV_TEXT_ALIGN_CENTER);
  if(with)text(c,width_of(line,df)<=iw?line:"16:29",ix,y+dh+gap,iw,df,k.soft,LV_TEXT_ALIGN_CENTER);
}

// ======== Round 3: bolder faces ========
// ---- 9 Dots (Nothing's dot matrix): the time in a grid of dots that fills the card, any size without a font: lit
// dots in ink, the rest of the grid faint, so the whole card is a display.
inline const char *glyph5x7(char ch){
  static const char *G[]={"01110100011000110001100011000101110","00100011000010000100001000010001110","01110100010000100010001000100011111","11111000100010000010000011000101110","00010001100101010010111110001000010","11111100001111000001000011000101110","00110010001000011110100011000101110","11111000010001000100010000100001000","01110100011000101110100011000101110","01110100011000101111000010001001100"};
  return ch>='0'&&ch<='9'?G[ch-'0']:"00000000000010000000000100000000000";
}
inline void dots(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  const std::string t=time_of(o);
  // cells across: 4 digits of 5 and a colon of 1, with one cell between; or stacked: 2 digits over 2.
  const int cols_line=4*5+1+5+2,rows_line=9,cols_stack=13,rows_stack=17;  // one cell of air around
  const float c1=std::min(W/(float)cols_line,Hh/(float)rows_line),c2=std::min(W/(float)cols_stack,Hh/(float)rows_stack);
  const bool stack=c2>c1*1.15f;const float cell=stack?c2:c1;
  const int gc=(int)(W/cell),gr=(int)(Hh/cell);
  const float ox=(W-gc*cell)/2,oy=(Hh-gr*cell)/2,rad=cell*0.36f;
  std::vector<uint8_t> lit(gc*gr,0);
  auto put=[&](char ch,int x0,int y0){const char *g=glyph5x7(ch);const int w=ch==':'?1:5;
    for(int y=0;y<7;++y)for(int x=0;x<w;++x){const int gx=x0+x,gy=y0+y;const char v=ch==':'?(y==2||y==4?'1':'0'):g[y*5+x];
      if(gx>=0&&gy>=0&&gx<gc&&gy<gr&&v=='1')lit[gy*gc+gx]=1;}};
  const int w=stack?11:25,h=stack?15:7,x0=(gc-w)/2,y0=(gr-h)/2;
  if(stack){put(t[0],x0,y0);put(t[1],x0+6,y0);put(t[3],x0,y0+8);put(t[4],x0+6,y0+8);}
  else{put(t[0],x0,y0);put(t[1],x0+6,y0);put(':',x0+12,y0);put(t[3],x0+14,y0);put(t[4],x0+20,y0);}
  auto &p=painter(c);
  const uint32_t off=theme::mix(k.ink,k.card,theme::dark?28:18);
  for(int y=0;y<gr;++y)for(int x=0;x<gc;++x){const float px=ox+x*cell+cell/2,py=oy+y*cell+cell/2;
    const bool on=lit[y*gc+x];const bool minute=stack?(y>=y0+8):(x>=x0+14);
    p.dot(px,py,on?rad*1.15f:rad*0.55f,on?(o.accent&&minute?k.accent:k.ink):off);}
}

// ---- 10 Words (a word clock): the card is a grid of letters, the time lit in words, the rest faint; the minutes past
// the five as dots in the corners.
inline void words(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  static const char *grid[]={"HETKISAVIJF","TIENATZVOOR","OVERMEKWART","HALFSPMOVER","VOORTHGEENS","TWEEPVCDRIE","VIERVIJFZES","ZEVENONEGEN","ACHTTIENELF","TWAALFBFUUR"};
  // lit words for 10:08 (VIJF OVER TIEN) and 23:47 (KWART VOOR TWAALF)
  struct Span{int r,a,b;};
  std::vector<Span> on={{0,0,2},{0,4,5}};
  if(o.minute<15){on.push_back({0,7,10});on.push_back({2,0,3});on.push_back({8,4,7});}
  else{on.push_back({2,6,10});on.push_back({1,7,10});on.push_back({9,0,5});}
  const int extra=o.minute%5;
  const float dr=std::max<float>(ui::px(2),std::min(W,Hh)*0.012f),margin=dr*5;
  const float cell=std::min((W-2*margin)/11.f,(Hh-2*margin)/10.f),cw=cell,ch=cell;
  const float gx=(W-11*cell)/2,gy=(Hh-10*cell)/2;
  const lv_font_t *lf=nullptr;for(auto *g:{f.value,f.headline,f.note_big,f.label})if(g&&width_of("W",g)<=cw*0.92f&&DH(g)<=ch*0.8f){lf=g;break;}
  if(!lf){
    // Too small for the grid: the words alone, as large as the card takes them, one or two lines.
    const std::string a=o.minute<15?"vijf over":"kwart voor",bword=o.minute<15?"tien":"twaalf";
    const lv_font_t *pf=nullptr;for(auto *g:{f.digits.size()?f.value:f.value,f.headline,f.value,f.note_big,f.label})if(g&&width_of(a,g)<=W&&2*H(g)<=Hh){pf=g;break;}
    if(!pf)pf=f.label;
    const int y=(Hh-2*H(pf))/2;text(c,a,0,y,W,pf,k.soft);text(c,bword,0,y+H(pf),W,pf,k.ink);return;
  }
  const uint32_t off=theme::mix(k.ink,k.card,theme::dark?45:32);
  for(int r=0;r<10;++r)for(int i=0;i<11;++i){bool lit=false;for(auto &sp:on)if(sp.r==r&&i>=sp.a&&i<=sp.b)lit=true;
    const char s[2]={grid[r][i],0};const int x=(int)(gx+i*cw),y=(int)(gy+r*ch+(ch-H(lf))/2);
    auto *l=lv_label_create(c);lv_obj_remove_style_all(l);lv_label_set_text(l,s);lv_obj_set_style_text_font(l,lf,0);
    lv_obj_set_style_text_color(l,lv_color_hex(lit?k.ink:off),0);lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_set_pos(l,x,y);lv_obj_set_size(l,(int)cw,H(lf));}
  auto &p=painter(c);const float in=dr*2.5f;
  const float pts[4][2]={{in,in},{W-in,in},{W-in,Hh-in},{in,Hh-in}};
  for(int i=0;i<4;++i)p.dot(pts[i][0],pts[i][1],dr,i<extra?k.accent:off);
}

// ---- 11 Tape (a radio's tuning dial, Ressence's turning discs): the hours and the minutes run past a fixed line in
// the card's middle, edge to edge; what passes the line is the time.
inline void tape(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  const bool two=Hh>=ui::mm(18);
  const float hour=o.hour+o.minute/60.f,minute=o.minute+o.second/60.f;
  auto &p=painter(c);
  const int rows=two?2:1;const float rh=Hh/(float)rows;
  for(int row=0;row<rows;++row){
    const bool hours=two?row==0:false;  // one row: the minutes, with the hour in the line
    const float v=hours?hour:minute,span=hours?24:60,step=hours?std::max<float>(W/5.f,ui::mm(12)):std::max<float>(W/22.f,ui::px(9));
    const float y0=row*rh,cy=y0+rh/2;
    const lv_font_t *nf=nullptr;for(auto *g:f.digits)if(DH(g)<=rh*(hours?0.42f:0.3f)&&width_of(hours?"23":"55",g)<=(hours?step*0.7f:step*2.6f)){nf=g;break;}
    if(!nf)nf=f.label;
    for(int i=-40;i<=40;++i){
      const float val=std::floor(v)+i,x=W/2.f+(val-v)*step;if(x<-step||x>W+step)continue;
      const int n=(((int)val)%(int)span+(int)span)%(int)span;
      const bool major=hours||n%5==0;
      const float tl=major?rh*0.16f:rh*0.08f;
      p.line(x,y0+ui::px(2),x,y0+ui::px(2)+tl,major?std::max(2,ui::px(2)):1,major?k.tick:k.minor,false);
      if(hours){for(int q=1;q<4;++q){const float xq=x+q*step/4;p.line(xq,y0+ui::px(2),xq,y0+ui::px(2)+rh*0.07f,1,k.minor,false);}}
      if(major){char s[4];snprintf(s,sizeof s,hours?"%d":"%02d",n);const int w=width_of(s,nf);
        digits(c,s,(int)(x-w/2)-1,(int)(cy-DH(nf)/2+rh*0.08f),w+2,nf,std::fabs(x-W/2.f)<step*0.5f?k.ink:k.soft,LV_TEXT_ALIGN_CENTER);}
    }
    if(row==1)p.line(0,y0,W,y0,1,k.minor,false);
  }
  // the fixed line, the one red thing
  p.line(W/2.f,0,W/2.f,Hh,std::max(2,ui::px(3)),k.accent,false);
  p.dot(W/2.f,ui::px(4),ui::px(5),k.accent);
  if(!two){char s[4];snprintf(s,sizeof s,"%02d",o.hour);text(c,s,ui::px(6),ui::px(4),width_of(s,f.label)+2,f.label,k.accent);}
}

// ---- 12 Tide: the hour fills the card like water, from the bottom up; the time stands in the middle and is the card's
// own colour where the water covers it.
inline void tide(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  lv_obj_set_style_clip_corner(c,true,0);
  const float full=(o.minute+o.second/60.f)/60.f;const int level=(int)std::lround(Hh*(1-full));
  const uint32_t water=theme::foreground(theme::ha::LIGHT_BLUE);
  const std::string t=time_of(o);
  const lv_font_t *font=largest(f.digits,t,W*88/100,Hh*70/100);if(!font)font=f.digits.back();
  const int dh=DH(font),tw=width_of(t,font),x=(W-tw)/2,y=(Hh-dh)/2;
  digits(c,t,x,y,tw+2,font,k.ink);
  auto *sea=box(c,{0,level,W,Hh-level+1},water);
  digits(sea,t,x,y-level,tw+2,font,k.card);
  // a thin crest
  box(c,{0,level-std::max(1,ui::px(2)),W,std::max(1,ui::px(2))},theme::mix(water,k.card,140));
  const std::string d=std::string(weekday_short())+" "+date_short();
  if(Hh>=dh+2*H(f.label)+ui::px(16))text(c,d,ui::px(10),ui::px(8),W,f.label,k.soft);
}

// ---- 13 Huge: the hour so large it runs off the card, the minutes tucked into the corner it leaves.
inline void huge(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  lv_obj_set_style_clip_corner(c,true,0);
  const std::string hh=hours(o),mm=minutes(o);
  // the smallest step whose digits are taller than the card, else the largest there is
  const lv_font_t *big=f.digits.front();
  for(auto it=f.digits.rbegin();it!=f.digits.rend();++it)if(DH(*it)>=Hh*1.12f){big=*it;break;}
  const int dh=DH(big),hw=width_of(hh,big);
  const int x=-(int)(hw*0.06f),y=(Hh-dh)/2+(int)(dh*0.08f);
  digits(c,hh,x,y,hw+4,big,k.ink);
  const int room_w=W-(x+hw)-ui::px(8);
  const lv_font_t *small=largest(f.digits,mm,std::max(1,room_w),Hh/2);
  if(!small){small=largest(f.digits,mm,W/3,Hh/3);}
  if(small){const int sw=width_of(mm,small);
    auto *m=box(c,{W-sw-ui::px(16),Hh-DH(small)-ui::px(16),sw+ui::px(16),DH(small)+ui::px(16)},k.card,ui::px(10));
    digits(m,mm,ui::px(8),ui::px(8),sw+2,small,k.accent);}
}

// ---- 14 Rings (Apple's Activity): three tracks along the card's outline, one inside the other: the hours of the day,
// the minutes of the hour, the seconds of the minute, each in its own colour; the time small in the middle.
inline void rings(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o,int pad){
  const int S=std::min(W,Hh);
  const float tw=std::max<float>(ui::px(6),S*0.07f),gap=tw*0.25f,in=std::max<float>(ui::px(4),pad*0.4f);
  const float v[3]={(o.hour%12+o.minute/60.f)/12.f,(o.minute+o.second/60.f)/60.f,o.second/60.f};
  const uint32_t col[3]={theme::foreground(theme::ha::RED),theme::foreground(theme::ha::LIME),theme::foreground(theme::ha::CYAN)};
  auto &p=painter(c);const float cx=W/2.f,cy=Hh/2.f;
  for(int ri=0;ri<3;++ri){
    const float off=in+tw/2+ri*(tw+gap),hx=cx-off,hy=cy-off,r=std::max(tw*0.6f,b.radius-off);
    if(hx<tw||hy<tw)break;
    const float L=4*(hx-r)+4*(hy-r)+2*PI*r;const int n=std::max(60,(int)(L/ui::px(3)));
    const uint32_t dim=theme::mix(col[ri],k.card,theme::dark?55:45);
    float px,py;outline_at(0,hx,hy,r,px,py);
    for(int i=1;i<=n;++i){float x,y;const float u=i/(float)n;outline_at(u,hx,hy,r,x,y);p.line(cx+px,cy+py,cx+x,cy+y,(int)tw,u<=v[ri]+0.001f?col[ri]:dim,true);px=x;py=y;}
    float ex,ey;outline_at(v[ri],hx,hy,r,ex,ey);p.dot(cx+ex,cy+ey,tw*0.5f,col[ri]);
  }
  const float inner=in+3*tw+2*gap+ui::px(6);
  const int iw=W-2*(int)inner,ih=Hh-2*(int)inner;
  if(iw>0&&ih>0){const std::string t=time_of(o);const lv_font_t *font=largest(f.digits,t,iw,ih);
    if(font)digits(c,t,(int)inner,(Hh-DH(font))/2,iw,font,k.ink,LV_TEXT_ALIGN_CENTER);}
}

// ======== Round 4: characteristic watches ========
inline void sword(Paint &p,float cx,float cy,float a,float len,float w,uint32_t c){
  // a hand that widens and ends in a point: a line and a triangle at its end
  const float dx=std::sin(a),dy=-std::cos(a),nx=-dy,ny=dx,tip=len,base=len*0.78f;
  p.line(cx,cy,cx+dx*base,cy+dy*base,(int)w,c);
  p.tri(cx+dx*base+nx*w*0.9f,cy+dy*base+ny*w*0.9f,cx+dx*base-nx*w*0.9f,cy+dy*base-ny*w*0.9f,cx+dx*tip,cy+dy*tip,c);
}
// ---- 15 Tank (Cartier's Tank): a railway track along the card's outline, Roman hours stretched to the rectangle,
// blue sword hands.
inline void tank(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  const int S=std::min(W,Hh);const float cx=W/2.f,cy=Hh/2.f,m=std::max<float>(ui::px(6),b.pad*0.6f);
  auto &p=painter(c);
  const float o1=m,o2=m+std::max<float>(ui::px(5),S*0.05f);
  for(float off:{o1,o2}){const float hx=cx-off,hy=cy-off,r=std::max(0.f,b.radius-off);const int n=240;float px,py;outline_at(0,hx,hy,r,px,py);
    for(int i=1;i<=n;++i){float x,y;outline_at(i/(float)n,hx,hy,r,x,y);p.line(cx+px,cy+py,cx+x,cy+y,1,k.ink,true);px=x;py=y;}}
  for(int i=0;i<60;++i){const float a=i*PI/30;const float e1=ring_edge(a,cx-o1,cy-o1,std::max(0.f,b.radius-o1)),e2=ring_edge(a,cx-o2,cy-o2,std::max(0.f,b.radius-o2));
    p.line(cx+std::sin(a)*e1,cy-std::cos(a)*e1,cx+std::sin(a)*e2,cy-std::cos(a)*e2,1,k.ink,false);}
  static const char *R[]={"XII","I","II","III","IIII","V","VI","VII","VIII","IX","X","XI"};
  const lv_font_t *nf=f.label;for(auto *g:{f.headline,f.value,f.note_big,f.label})if(g&&DH(g)<=S*0.13f){nf=g;break;}
  const bool few=S<ui::mm(24);
  for(int n=0;n<12;++n){if(few&&n%3)continue;const float a=n*PI/6,dx=std::sin(a),dy=-std::cos(a);
    const float e=ring_edge(a,cx-o2,cy-o2,std::max(0.f,b.radius-o2));const float w=width_of(R[n],nf),h=H(nf);
    const float d=e-ui::px(4)-(std::fabs(dx)*w/2+std::fabs(dy)*h/2);
    text(c,R[n],(int)(cx+dx*d-w/2)-1,(int)(cy+dy*d-h/2),(int)w+2,nf,k.ink,LV_TEXT_ALIGN_CENTER);}
  const uint32_t blue=0x1d3f8f;const float inner=std::min(cx-o2,cy-o2);const float w=std::max<float>(ui::px(3),S*0.022f);
  const float ah=(o.hour%12+o.minute/60.f)*PI/6,am=o.minute*PI/30;
  auto &hp=painter(c);
  sword(hp,cx,cy,ah,std::min(inner*0.7f,ring_edge(ah,cx-o2,cy-o2,b.radius)*0.5f),w,blue);
  sword(hp,cx,cy,am,ring_edge(am,cx-o2,cy-o2,std::max(0.f,b.radius-o2))-H(nf)-ui::px(4),w*0.8f,blue);
  hp.dot(cx,cy,w*0.9f,blue);
}
// ---- 16 Cockpit (Bell & Ross): the card is a black instrument case with four screws, a round dial in it, big 12 3 6 9.
inline void cockpit(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &,int W,int Hh,const Opt &o){
  lv_obj_set_style_bg_color(c,lv_color_hex(0x161616),0);
  const uint32_t white=0xf2f2f2,lume=0xe8f0dc,dim=0x6a6a6a;
  const float cx=W/2.f,cy=Hh/2.f,S=std::min(W,Hh),R=S/2.f-std::max<float>(ui::px(8),S*0.05f);
  auto &p=painter(c);
  const float sr=std::max<float>(ui::px(4),S*0.035f),si=std::max<float>(ui::px(8),S*0.08f)+sr;
  for(int i=0;i<4;++i){const float x=i%2?W-si:si,y=i/2?Hh-si:si;p.dot(x,y,sr,0x3a3a3a);p.line(x-sr*0.6f,y-sr*0.3f,x+sr*0.6f,y+sr*0.3f,std::max(1,(int)(sr*0.25f)),0x101010,false);}
  p.dot(cx,cy,R,0x0b0b0b);
  for(int i=0;i<60;++i){const float a=i*PI/30,dx=std::sin(a),dy=-std::cos(a);const bool h=i%5==0;
    p.line(cx+dx*R*0.96f,cy+dy*R*0.96f,cx+dx*R*(h?0.86f:0.92f),cy+dy*R*(h?0.86f:0.92f),h?std::max(2,(int)(R*0.025f)):1,h?white:dim,false);}
  const lv_font_t *nf=nullptr;for(auto *g:f.digits)if(DH(g)<=R*0.24f){nf=g;break;}if(!nf)nf=f.label;
  for(int n=3;n<=12;n+=3){const float a=n*PI/6,dx=std::sin(a),dy=-std::cos(a);const std::string s=std::to_string(n);const float w=width_of(s,nf),h=DH(nf);
    const float d=R*0.82f-(std::fabs(dx)*w/2+std::fabs(dy)*h/2);digits(c,s,(int)(cx+dx*d-w/2)-1,(int)(cy+dy*d-h/2),(int)w+2,nf,white,LV_TEXT_ALIGN_CENTER);}
  auto &hp=painter(c);const float w=std::max<float>(ui::px(4),R*0.07f);
  const float ah=(o.hour%12+o.minute/60.f)*PI/6,am=o.minute*PI/30;
  for(auto [a,l]:{std::pair<float,float>{ah,R*0.5f},{am,R*0.78f}}){const float dx=std::sin(a),dy=-std::cos(a);hp.line(cx,cy,cx+dx*l,cy+dy*l,(int)w,white);hp.line(cx+dx*l*0.35f,cy+dy*l*0.35f,cx+dx*l*0.95f,cy+dy*l*0.95f,std::max(1,(int)(w*0.45f)),lume);}
  if(o.seconds){const float a=o.second*PI/30;hp.line(cx-std::sin(a)*R*0.15f,cy+std::cos(a)*R*0.15f,cx+std::sin(a)*R*0.86f,cy-std::cos(a)*R*0.86f,std::max(1,(int)(w*0.3f)),0xe0402a);}
  hp.dot(cx,cy,w*0.8f,white);
}
// ---- seven segments: a digit of rects, the unlit ones faint
inline void seg7(Paint &p,char ch,float x,float y,float w,float h,float t,uint32_t on,uint32_t off){
  static const uint8_t M[]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
  const uint8_t m=ch>='0'&&ch<='9'?M[ch-'0']:0;const float g=t*0.25f,hh=h/2;
  struct S{float x1,y1,x2,y2;} sg[7]={{x+t/2+g,y+t/2,x+w-t/2-g,y+t/2},{x+w-t/2,y+t/2+g,x+w-t/2,y+hh-g},{x+w-t/2,y+hh+g,x+w-t/2,y+h-t/2-g},
    {x+t/2+g,y+h-t/2,x+w-t/2-g,y+h-t/2},{x+t/2,y+hh+g,x+t/2,y+h-t/2-g},{x+t/2,y+t/2+g,x+t/2,y+hh-g},{x+t/2+g,y+hh,x+w-t/2-g,y+hh}};
  for(int i=0;i<7;++i)p.line(sg[i].x1,sg[i].y1,sg[i].x2,sg[i].y2,(int)t,(m>>i)&1?on:off,false);
}
// ---- 17 LCD (Casio's F-91W): a grey-green panel with seven-segment digits and their ghosts, the seconds small, the day.
inline void lcd(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &,int W,int Hh,const Opt &o){
  lv_obj_set_style_bg_color(c,lv_color_hex(0x9fa892),0);
  const uint32_t on=0x1e2418,off=0x929b85;
  auto &p=painter(c);
  const std::string t=time_of(o);char sec[4];snprintf(sec,sizeof sec,"%02d",o.second);
  const float pad=std::max<float>(ui::px(8),std::min(W,Hh)*0.08f);
  const bool top=Hh>=ui::mm(16);const float head=top?H(f.label)+ui::px(4):0;
  // four big digits and a small pair: widths 4 units + colon 0.5 + seconds 2*0.62 units
  const float unitw=(W-2*pad)/(4*1.18f+0.5f+2*0.75f),dh=std::min(unitw*1.75f,(Hh-2*pad-head));const float dw=dh/1.75f,t2=std::max(2.f,dw*0.16f);
  float x=(W-(4*1.18f*dw+0.5f*dw+2*0.75f*dw))/2;const float y=pad+head+(Hh-2*pad-head-dh)/2;
  for(int i=0;i<5;++i){if(t[i]==':'){p.dot(x+dw*0.2f,y+dh*0.3f,t2*0.55f,on);p.dot(x+dw*0.2f,y+dh*0.7f,t2*0.55f,on);x+=dw*0.5f;continue;}
    seg7(p,t[i],x,y,dw,dh,t2,on,off);x+=dw*1.18f;}
  const float sw=dw*0.6f,sh=dh*0.6f;for(int i=0;i<2;++i){seg7(p,sec[i],x+i*sw*1.22f,y+dh-sh,sw,sh,std::max(2.f,t2*0.7f),on,off);}
  if(top){text(c,"DO",(int)pad,(int)(pad*0.7f),width_of("DO",f.label)+2,f.label,on);
    const std::string d="10-12";text(c,d,W-(int)pad-width_of(d,f.label)-2,(int)(pad*0.7f),width_of(d,f.label)+2,f.label,on);}
}
// ---- 18 Station (the Swiss railway clock): thick black bars, a red second hand ending in a disc, on a white disc.
inline void station(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  const float cx=W/2.f,cy=Hh/2.f,R=std::min(W,Hh)/2.f-ui::px(4);
  auto &p=painter(c);p.dot(cx,cy,R,theme::dark?0x1c1c1c:0xffffff);
  const uint32_t ink=theme::dark?0xf0f0f0:0x111111,red=0xd8261c;
  for(int i=0;i<60;++i){const float a=i*PI/30,dx=std::sin(a),dy=-std::cos(a);const bool h=i%5==0;
    p.line(cx+dx*R*0.95f,cy+dy*R*0.95f,cx+dx*R*(h?0.72f:0.88f),cy+dy*R*(h?0.72f:0.88f),h?std::max(3,(int)(R*0.075f)):std::max(1,(int)(R*0.025f)),ink,false);}
  auto &hp=painter(c);const float ah=(o.hour%12+o.minute/60.f)*PI/6,am=o.minute*PI/30;
  auto bar=[&](float a,float back,float len,float w0){const float dx=std::sin(a),dy=-std::cos(a);hp.line(cx-dx*back,cy-dy*back,cx+dx*len,cy+dy*len,(int)w0,ink,false);};
  bar(ah,R*0.2f,R*0.62f,std::max(4.f,R*0.11f));bar(am,R*0.2f,R*0.92f,std::max(3.f,R*0.08f));
  if(o.seconds){const float a=o.second*PI/30,dx=std::sin(a),dy=-std::cos(a);hp.line(cx-dx*R*0.3f,cy-dy*R*0.3f,cx+dx*R*0.62f,cy+dy*R*0.62f,std::max(2,(int)(R*0.025f)),red,false);
    hp.dot(cx+dx*R*0.62f,cy+dy*R*0.62f,R*0.1f,red);hp.dot(cx,cy,R*0.03f,red);}
}
// ---- 19 Diver (Rolex's Submariner): a black bezel ring with a 60-minute scale and a pip, lume dots and batons, a
// triangle at 12, the hour hand with its ring.
inline void diver(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &,int W,int Hh,const Opt &o){
  const float cx=W/2.f,cy=Hh/2.f,R=std::min(W,Hh)/2.f-ui::px(3);
  const uint32_t black=0x111214,white=0xf4f1e8,bez=0x1b1c1f,silver=0xc9ccd1;
  auto &p=painter(c);p.dot(cx,cy,R,silver);p.dot(cx,cy,R*0.97f,bez);p.dot(cx,cy,R*0.78f,black);
  const lv_font_t *bf=nullptr;for(auto *g:{f.note_big,f.label,f.note})if(g&&DH(g)<=R*0.1f){bf=g;break;}
  for(int i=0;i<60;++i){const float a=i*PI/30,dx=std::sin(a),dy=-std::cos(a);
    if(i==0){p.tri(cx,cy-R*0.8f,cx-R*0.07f,cy-R*0.93f,cx+R*0.07f,cy-R*0.93f,white);p.dot(cx,cy-R*0.86f,R*0.018f,0xd0d0d0);continue;}
    if(i%10==0&&bf){const std::string s=std::to_string(i);const int w=width_of(s,bf);digits(c,s,(int)(cx+dx*R*0.875f-w/2)-1,(int)(cy+dy*R*0.875f-DH(bf)/2),w+2,bf,white,LV_TEXT_ALIGN_CENTER);continue;}
    if(i<15||i%5==0)p.line(cx+dx*R*0.93f,cy+dy*R*0.93f,cx+dx*R*0.84f,cy+dy*R*0.84f,i%5==0?std::max(2,(int)(R*0.03f)):1,white,false);}
  for(int n=1;n<=12;++n){const float a=n*PI/6,dx=std::sin(a),dy=-std::cos(a),r=R*0.66f;
    if(n==12)p.tri(cx,cy-R*0.56f,cx-R*0.08f,cy-R*0.73f,cx+R*0.08f,cy-R*0.73f,white);
    else if(n%3==0)p.line(cx+dx*R*0.58f,cy+dy*R*0.58f,cx+dx*R*0.73f,cy+dy*R*0.73f,std::max(3,(int)(R*0.06f)),white,false);
    else p.dot(cx+dx*r,cy+dy*r,R*0.045f,white);}
  auto &hp=painter(c);const float w=std::max(3.f,R*0.045f);const float ah=(o.hour%12+o.minute/60.f)*PI/6,am=o.minute*PI/30;
  {const float dx=std::sin(ah),dy=-std::cos(ah);hp.line(cx,cy,cx+dx*R*0.42f,cy+dy*R*0.42f,(int)w,white);hp.dot(cx+dx*R*0.36f,cy+dy*R*0.36f,R*0.07f,white);hp.dot(cx+dx*R*0.36f,cy+dy*R*0.36f,R*0.04f,black);}
  {const float dx=std::sin(am),dy=-std::cos(am);hp.line(cx,cy,cx+dx*R*0.66f,cy+dy*R*0.66f,(int)w,white);}
  if(o.seconds){const float a=o.second*PI/30,dx=std::sin(a),dy=-std::cos(a);hp.line(cx-dx*R*0.12f,cy-dy*R*0.12f,cx+dx*R*0.7f,cy+dy*R*0.7f,std::max(1,(int)(w*0.35f)),white);hp.dot(cx+dx*R*0.5f,cy+dy*R*0.5f,R*0.035f,white);}
  hp.dot(cx,cy,w*0.9f,white);
}
// ---- 20 Balls (George Nelson's Ball Clock): twelve coloured balls on spokes, no dial at all.
inline void balls(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  const float cx=W/2.f,cy=Hh/2.f,rx=W/2.f-ui::px(4),ry=Hh/2.f-ui::px(4);
  const uint32_t cols[]={0xe8432e,0xf2a31b,0x2a6fb8,0x2f9e5b,0xe8432e,0xf2a31b,0x2a6fb8,0x2f9e5b,0xe8432e,0xf2a31b,0x2a6fb8,0x2f9e5b};
  auto &p=painter(c);const float br=std::max<float>(ui::px(5),std::min(rx,ry)*0.11f);const uint32_t rod=theme::dark?0x8a8a8a:0x2b2b2b;
  for(int n=0;n<12;++n){const float a=n*PI/6,dx=std::sin(a),dy=-std::cos(a);
    // the spokes reach the card's own shape: an ellipse on a long card
    const float ex=cx+dx*(rx-br),ey=cy+dy*(ry-br);p.line(cx,cy,ex,ey,std::max(2,(int)(br*0.22f)),rod,true);p.dot(ex,ey,br,cols[n]);}
  auto &hp=painter(c);const float ah=(o.hour%12+o.minute/60.f)*PI/6,am=o.minute*PI/30;const float R=std::min(rx,ry);
  auto hand=[&](float a,float l,float w){const float dx=std::sin(a),dy=-std::cos(a);hp.line(cx,cy,cx+dx*l,cy+dy*l,(int)w,rod,true);};
  hand(ah,R*0.45f,std::max(4.f,R*0.07f));hand(am,R*0.7f,std::max(3.f,R*0.045f));hp.dot(cx,cy,br*0.6f,rod);
}
// ---- 21 Wandering hour (Urwerk): the hour itself travels along a scale of the minutes; where it stands is the minutes.
inline void wander(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  auto &p=painter(c);
  const bool tall=Hh>W*0.9f;
  const float pad=std::max<float>(ui::px(10),std::min(W,Hh)*0.08f);
  const std::string h=std::to_string(o.hour);const float frac=o.minute/60.f;
  const lv_font_t *nf=nullptr;for(auto *g:f.digits)if(DH(g)<=Hh*(tall?0.3f:0.5f)&&width_of("23",g)<=W*0.35f){nf=g;break;}if(!nf)nf=f.value;
  const lv_font_t *sf=f.label;
  if(!tall){
    const float y=Hh-pad-H(sf)-ui::px(6),x0=pad,x1=W-pad;
    p.line(x0,y,x1,y,std::max(2,ui::px(2)),k.tick,true);
    for(int m=0;m<=60;m+=5){const float x=x0+(x1-x0)*m/60.f;p.line(x,y,x,y-(m%15==0?ui::px(10):ui::px(5)),std::max(1,ui::px(2)),k.tick,false);
      if(m%15==0){char s[4];snprintf(s,sizeof s,"%d",m);const int w=width_of(s,sf);text(c,s,(int)(x-w/2),(int)y+ui::px(6),w+2,sf,k.soft,LV_TEXT_ALIGN_CENTER);}}
    const float x=x0+(x1-x0)*frac;p.line(x0,y,x,y,std::max(3,ui::px(4)),k.accent,true);
    const int w=width_of(h,nf);int hx=(int)(x-w/2);hx=std::max(0,std::min(W-w,hx));
    digits(c,h,hx,(int)(y-ui::px(14)-DH(nf)),w+2,nf,k.ink,LV_TEXT_ALIGN_CENTER);
    p.tri(x,y-ui::px(4),x-ui::px(6),y-ui::px(12),x+ui::px(6),y-ui::px(12),k.accent);
  }else{
    // an arc of 120 degrees over the card, the hour riding it
    const float cx=W/2.f,cy=Hh*0.72f,R=std::min(W/2.f-pad,Hh*0.6f);
    for(int i=0;i<=60;++i){const float a=(-60+i*2)*PI/180,dx=std::sin(a),dy=-std::cos(a);
      p.line(cx+dx*R,cy+dy*R,cx+dx*R*(i%15==0?0.9f:0.95f),cy+dy*R*(i%15==0?0.9f:0.95f),i%15==0?std::max(2,ui::px(2)):1,i<=o.minute?k.accent:k.tick,false);}
    const float a=(-60+frac*120)*PI/180;const int w=width_of(h,nf);
    digits(c,h,(int)(cx+std::sin(a)*R*0.62f-w/2),(int)(cy-std::cos(a)*R*0.62f-DH(nf)/2),w+2,nf,k.ink,LV_TEXT_ALIGN_CENTER);
    char s[8];snprintf(s,sizeof s,":%02d",o.minute);text(c,s,0,(int)(cy+ui::px(4)),W,f.value,k.soft,LV_TEXT_ALIGN_CENTER);
  }
}
// ---- 22 Nixie: four glass tubes, a warm orange digit in each, the other numerals faint behind it.
inline void nixie(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &,int W,int Hh,const Opt &o){
  lv_obj_set_style_bg_color(c,lv_color_hex(0x120c09),0);
  const std::string t=hours(o)+minutes(o);const bool stack=Hh>W*0.85f;
  const int cols=stack?2:4,rows=stack?2:1;const float gap=std::max<float>(ui::px(4),W*0.02f),pad=std::max<float>(ui::px(6),std::min(W,Hh)*0.05f);
  const float tw=(W-2*pad-(cols-1)*gap-(stack?0:gap))/cols,th=(Hh-2*pad-(rows-1)*gap)/rows;
  const lv_font_t *nf=nullptr;for(auto *g:f.digits)if(DH(g)<=th*0.74f&&width_of("0",g)<=tw*0.8f){nf=g;break;}if(!nf)nf=f.digits.back();
  auto &p=painter(c);
  for(int i=0;i<4;++i){const int col=stack?i%2:i,row=stack?i/2:0;
    const float x=pad+col*(tw+gap)+(!stack&&col>=2?gap:0),y=pad+row*(th+gap);
    auto *tube=box(c,{(int)x,(int)y,(int)tw,(int)th},0x22160f,(int)std::min(tw,th)/4);
    lv_obj_set_style_border_width(tube,1,0);lv_obj_set_style_border_color(tube,lv_color_hex(0x4a3428),0);
    for(int gy=1;gy<8;++gy)box(tube,{0,(int)(th*gy/8),(int)tw,1},0x2c1d14);
    const char gh[2]={"8"[0],0};const int w=width_of("0",nf);
    digits(tube,"0",(int)(tw-w)/2-1,(int)(th-DH(nf))/2,w+2,nf,0x3a2618,LV_TEXT_ALIGN_CENTER);
    digits(tube,gh,(int)(tw-w)/2-1,(int)(th-DH(nf))/2,w+2,nf,0x3a2618,LV_TEXT_ALIGN_CENTER);
    const char d[2]={t[i],0};digits(tube,d,(int)(tw-w)/2-1,(int)(th-DH(nf))/2,w+2,nf,0xff8a2a,LV_TEXT_ALIGN_CENTER);}
  if(!stack){p.dot(W/2.f,Hh*0.4f,ui::px(3),0xff8a2a);p.dot(W/2.f,Hh*0.6f,ui::px(3),0xff8a2a);}
}
// ---- 23 One dot (Movado's Museum dial): an empty card, one dot at 12, two slim hands.
inline void onedot(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &k,int W,int Hh,const Opt &o){
  const float cx=W/2.f,cy=Hh/2.f,R=std::min(W,Hh)/2.f-ui::px(6);
  auto &p=painter(c);const uint32_t gold=0xb8913a;p.dot(cx,cy-R*0.82f,R*0.11f,gold);
  auto &hp=painter(c);const float ah=(o.hour%12+o.minute/60.f)*PI/6,am=o.minute*PI/30;
  auto hand=[&](float a,float l,float w){const float dx=std::sin(a),dy=-std::cos(a);hp.line(cx,cy,cx+dx*l,cy+dy*l,(int)w,k.ink,true);};
  hand(ah,R*0.5f,std::max(2.f,R*0.035f));hand(am,R*0.8f,std::max(2.f,R*0.025f));hp.dot(cx,cy,std::max(2.f,R*0.04f),k.ink);
}

// ======== Pride (Apple's Pride faces) ========
// The Pride colours, red to violet, at `u` (0..1).
inline uint32_t pride_colour(float u){
  static const uint32_t S[]={0xff2a1f,0xff7a00,0xffc400,0x3fb34a,0x149be6,0x6a46d6,0xd63aa8};const int n=7;
  u=std::max(0.f,std::min(1.f,u))*(n-1);const int i=std::min(n-2,(int)u);const float t=u-i;
  auto ch=[&](int sh){const int a=(S[i]>>sh)&255,b=(S[i+1]>>sh)&255;return (uint32_t)std::lround(a+(b-a)*t)<<sh;};
  return ch(16)|ch(8)|ch(0);
}
// ---- 24 Pride bands: the six bands of the Pride flag side by side over the whole card, no seams, the time white over them.
inline void pride_bands(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &,int W,int Hh,const Opt &o){
  lv_obj_set_style_clip_corner(c,true,0);
  static const uint32_t BANDS[]={0xe40303,0xff8c00,0xffed00,0x008026,0x004dff,0x750787};
  for(int i=0;i<6;++i){const int x0=W*i/6,x1=W*(i+1)/6;box(c,{x0,0,x1-x0+(i<5?1:0),Hh},BANDS[i]);}
  const std::string t=time_of(o);const float m=std::max<float>(ui::px(8),b.pad);
  const lv_font_t *font=largest(f.digits,t,(int)(W*0.62f),(int)(Hh*0.36f));if(!font)font=f.digits.back();
  const int w=width_of(t,font);
  digits(c,t,W-(int)m-w-2,(int)m+ui::px(2),w+2,font,0xffffff);
}
// ---- 25 Pride: threads that run out of the middle in every colour, white hands over them.
inline void pride_rays(lv_obj_t *c,const Board &b,const Fonts &f,const Tones &,int W,int Hh,const Opt &o){
  lv_obj_set_style_bg_color(c,lv_color_hex(pride_colour(0.5f)),0);lv_obj_set_style_clip_corner(c,true,0);
  const float cx=W/2.f,cy=Hh/2.f,R=std::hypot(cx,cy)+2;auto &p=painter(c);
  const int n=120;const float S=std::min(W,Hh);
  for(int i=0;i<n;++i){const float a0=i*2*PI/n,a1=(i+2.f)*2*PI/n;  // each runs under the next: no seam of the ground between them
    p.tri(cx,cy,cx+std::sin(a0)*R,cy-std::cos(a0)*R,cx+std::sin(a1)*R,cy-std::cos(a1)*R,pride_colour(i/(float)(n-1)));}
  auto &hp=painter(c);const float ah=(o.hour%12+o.minute/60.f)*PI/6,am=o.minute*PI/30;const float r=S/2.f-ui::px(4);
  auto hand=[&](float a,float l,float w){const float dx=std::sin(a),dy=-std::cos(a);hp.line(cx,cy,cx+dx*l,cy+dy*l,(int)w+2,0x3a2a3a,true);hp.line(cx,cy,cx+dx*l,cy+dy*l,(int)w,0xffffff,true);};
  hand(ah,r*0.55f,std::max(4.f,S*0.05f));hand(am,r*0.85f,std::max(3.f,S*0.035f));
  if(o.seconds){const float a=o.second*PI/30;hp.line(cx,cy,cx+std::sin(a)*r*0.9f,cy-std::cos(a)*r*0.9f,std::max(1,(int)(S*0.01f)),0xffffff);}
  hp.dot(cx,cy,std::max(3.f,S*0.035f),0xffffff);
}

// ---- a page with the card in its cells, the rest of the grid as plain neighbours
inline void save(lv_obj_t *root,const std::string &path){
  lv_obj_update_layout(root);
  auto *buf=lv_snapshot_take(root,LV_COLOR_FORMAT_RGB888);assert(buf);
  FILE *fp=fopen(path.c_str(),"wb");assert(fp);fprintf(fp,"P6\n%d %d\n255\n",int(buf->header.w),int(buf->header.h));
  for(int y=0;y<int(buf->header.h);++y)for(int x=0;x<int(buf->header.w);++x){const auto *q=buf->data+y*buf->header.stride+3*x;uint8_t rgb[]={q[2],q[1],q[0]};fwrite(rgb,1,3,fp);}
  fclose(fp);lv_draw_buf_destroy(buf);
}
inline void neighbour(lv_obj_t *root,const Board &b,Rect r,int i){
  auto *o=box(root,r,theme::hex(theme::CARD),b.radius);
  lv_obj_set_style_border_width(o,1,0);lv_obj_set_style_border_color(o,theme::color(theme::LINE),0);
  const char *names[]={"Woonkamer","Keuken","Hal","Slaapkamer"},*states[]={"21,5 °C","Uit","Aan","48 %"};
  const int x=b.pad,w=r.w-2*b.pad;
  if(r.h<H(b.f.label)+H(b.f.note)+2*b.pad)return;
  text(o,names[i%4],x,r.h/2-H(b.f.label),w,b.f.label,theme::hex(theme::INK));
  text(o,states[i%4],x,r.h/2,w,b.f.note,theme::hex(theme::MUTED));
}
// size: "CxR" in cells or "full" for the whole grid.
inline void render(const Board &b,const std::string &out,const std::string &size,int face,const Opt &o,const std::string &tag,bool dark){
  ui::configure(b.dpi,b.look);theme::set_dark(dark);
  where=std::string(b.name)+"-"+size+"-"+std::to_string(face)+"-"+tag+(dark?"-dark":"");
  auto *root=box(lv_screen_active(),{0,0,b.width,b.height},theme::hex(theme::PAGE));
  text(root,"Thuis",b.margin,(b.top-H(b.f.headline))/2,b.width/2,b.f.headline,theme::hex(theme::INK));
  const int cw=(b.width-2*b.margin-(b.cols-1)*b.gx)/b.cols,ch=(b.height-b.top-b.footer-(b.rows-1)*b.gy)/b.rows;
  int sc=b.cols,sr=b.rows;if(size!="full"){sc=size[0]-'0';sr=size[2]-'0';}
  int n=0;
  for(int row=0;row<b.rows;++row)for(int col=0;col<b.cols;++col){if(row<sr&&col<sc)continue;neighbour(root,b,{b.margin+col*(cw+b.gx),b.top+row*(ch+b.gy),cw,ch},n++);}
  const Rect card{b.margin,b.top,sc*cw+(sc-1)*b.gx,sr*ch+(sr-1)*b.gy};
  auto *cardo=box(root,card,theme::hex(theme::CARD),b.radius);
  lv_obj_set_style_border_width(cardo,1,0);lv_obj_set_style_border_color(cardo,theme::color(theme::LINE),0);
  const int pad=b.pad;
  const int W=card.w-2*pad-2,Hh=card.h-2*pad-2;
  const Tones k=tones();
  if(face>=6){
    auto *c=box(cardo,{1,1,card.w-2,card.h-2},k.card,b.radius);
    const int cw2=card.w-2,ch2=card.h-2;
    if(face==9||face==10){auto *in=box(c,{pad,pad,cw2-2*pad,ch2-2*pad},k.card);lv_obj_set_style_bg_opa(in,LV_OPA_TRANSP,0);
      if(face==9)dots(in,b,b.f,k,cw2-2*pad,ch2-2*pad,o);else words(in,b,b.f,k,cw2-2*pad,ch2-2*pad,o);}
    else if(face==11)tape(c,b,b.f,k,cw2,ch2,o);
    else if(face==12)tide(c,b,b.f,k,cw2,ch2,o);
    else if(face==13)huge(c,b,b.f,k,cw2,ch2,o);
    else if(face==14)rings(c,b,b.f,k,cw2,ch2,o,pad);
    else if(face>=15){
      // these draw inside the card's padding, but for Tank and Nixie and LCD and Cockpit, which take the card whole
      if(face==15)tank(c,b,b.f,k,cw2,ch2,o);else if(face==16)cockpit(c,b,b.f,k,cw2,ch2,o);else if(face==17)lcd(c,b,b.f,k,cw2,ch2,o);
      else if(face==22)nixie(c,b,b.f,k,cw2,ch2,o);
      else if(face==24)pride_bands(c,b,b.f,k,cw2,ch2,o);else if(face==25)pride_rays(c,b,b.f,k,cw2,ch2,o);
      else{auto *in=box(c,{pad,pad,cw2-2*pad,ch2-2*pad},k.card);lv_obj_set_style_bg_opa(in,LV_OPA_TRANSP,0);const int iw=cw2-2*pad,ih=ch2-2*pad;
        if(face==18)station(in,b,b.f,k,iw,ih,o);else if(face==19)diver(in,b,b.f,k,iw,ih,o);else if(face==20)balls(in,b,b.f,k,iw,ih,o);
        else if(face==21)wander(in,b,b.f,k,iw,ih,o);else onedot(in,b,b.f,k,iw,ih,o);}
    }
    else if(face==6)california(c,b,b.f,k,card.w-2,card.h-2,o);else if(face==7)fan(c,b,b.f,k,card.w-2,card.h-2,o);else sun(c,b,b.f,k,card.w-2,card.h-2,o,pad);
  }else if(face==1||face==4){
    // these two take the card whole: their own room is the card, not its padding
    auto *c=box(cardo,{1,1,card.w-2,card.h-2},k.card,b.radius);
    if(face==1)rim(c,b,b.f,k,card.w-2,card.h-2,o);
    else ring(c,b,b.f,k,card.w-2,card.h-2,o,pad);
  }else{
    auto *c=box(cardo,{pad+1,pad+1,W,Hh},k.card);lv_obj_set_style_bg_opa(c,LV_OPA_TRANSP,0);
    if(face==2)stack(c,b,b.f,k,W,Hh,o);else if(face==3)corner(c,b,b.f,k,W,Hh,o);else dial(c,b,b.f,k,W,Hh,o);
  }
  if(b.footer>0){const int dot=ui::px(6),dg=ui::px(10),y=b.height-b.footer/2;
    for(int i=0;i<3;++i)box(root,{b.width/2+(i-1)*(dot+dg)-dot/2,y-dot/2,dot,dot},theme::hex(i==0?theme::INK:theme::TICK),LV_RADIUS_CIRCLE);}
  save(root,out+"/"+where+".ppm");
  lv_obj_delete(root);
  for(auto *p:paints)delete p;paints.clear();
}
}  // namespace clock_study
