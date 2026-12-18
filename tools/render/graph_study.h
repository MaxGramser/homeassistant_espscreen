#pragma once
// Host-only design study (12-09): why a graph's line looked jagged and its fill striped on the glass, and what fixes it.
// No device firmware includes this file. Real LVGL, the board's own density; a wide graph tile's graph and an open
// card's plot, on the card's ground, light and dark, with a day of an energy meter (it resets at midnight) and a bumpy
// power reading.
//
//   A  until 12-09: Catmull-Rom with four steps a sample, its points cut to whole pixels (no LV_USE_FLOAT), which
//      overshoots before a drop and makes a gentle slope a staircase; the fill as two triangles a step at a share of
//      the line's colour (38 dark, 51 light), whose anti-aliased edges blend twice where they meet, a stripe at every
//      step, with a fade over it towards the bottom that 16 bits show as bands.
//   B  now: a monotone curve (history_view::monotone, no overshoot), rounded points about 5 px apart (curve_steps), and
//      one even, light tone under it (theme::fill_opacity() mixed into the card: theme::area_under with a ground).
//   C  B with the data gentled: each average a Gaussian of its neighbours (sigma one sample), a trend to look at.
//   D  an illustration: the same curve as B computed for every pixel column between pixels, the line and the area
//      mixed by how much of each pixel they cover, into a picture of its own (no LVGL line, so no joints or beads).
//   E  D with C's gentled data (the one chosen).   F  D with the data gentled more (sigma two samples).
// Tried and left (12-09): LVGL built with LV_USE_FLOAT and B's points between pixels gives more joints, more beads.
// Drawn as the glass draws: LVGL renders into an RGB565 buffer (16 bits, as every panel here takes), which is then
// widened to 8 bits a channel for the PNG only, so blending and banding are the screen's own.
#include "esphome/components/lvgl/lvgl_esphome.h"
#include "../../components/smart_display/ui_scale.h"
#include "../../components/smart_display/theme.h"
#include "../../components/smart_display/history_view.h"
#include "../../components/smart_display/graph_picture.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
namespace graph_study {

struct Board {const char *name,*look; int width,height,dpi;};

inline lv_obj_t *plain(lv_obj_t *parent,int x,int y,int w,int h) {
  auto *o=lv_obj_create(parent);lv_obj_remove_style_all(o);lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);return o;
}
inline void band(lv_layer_t *layer,lv_area_t a,lv_color_t c,lv_grad_dir_t dir,bool solid_first) {
  lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);d.bg_opa=LV_OPA_COVER;
  d.bg_grad.dir=dir;d.bg_grad.stops_count=2;
  d.bg_grad.stops[0].color=c;d.bg_grad.stops[0].opa=solid_first?LV_OPA_COVER:LV_OPA_TRANSP;d.bg_grad.stops[0].frac=0;
  d.bg_grad.stops[1].color=c;d.bg_grad.stops[1].opa=solid_first?LV_OPA_TRANSP:LV_OPA_COVER;d.bg_grad.stops[1].frac=255;
  lv_draw_rect(layer,&d,&a);
}
// An energy meter of the day: rising, reset at midnight, rising again (the picture a user sent).
inline const float SAMPLES[24]={5.1f,5.3f,5.6f,5.8f,6.0f,6.1f,6.3f,6.6f,6.9f,7.0f,7.3f,0.05f,0.2f,0.4f,0.6f,0.9f,1.2f,1.6f,2.0f,2.4f,2.9f,3.3f,3.7f,3.97f};
inline const float BUMPY[24]={0.9f,2.2f,3.1f,2.4f,1.7f,1.6f,1.1f,1.0f,0.45f,0.35f,0.5f,0.38f,0.36f,0.37f,0.36f,0.62f,0.5f,0.44f,0.52f,0.4f,0.42f,0.38f,0.5f,0.54f};

struct Graph {std::vector<lv_point_precise_t> pts;int base=0,width=0;lv_color_t color,card;bool opaque=false,fade=true;lv_opa_t opa=0;};
inline std::vector<lv_point_precise_t> catmull(const std::vector<lv_point_precise_t> &in) {
  std::vector<lv_point_precise_t> out;const unsigned n=in.size(),steps=4;
  for(unsigned i=0;i+1<n;++i){
    const auto &p0=in[i?i-1:0],&p1=in[i],&p2=in[i+1],&p3=in[i+2<n?i+2:n-1];
    for(unsigned s=0;s<steps;++s){float t=float(s)/steps,t2=t*t,t3=t2*t;
      out.push_back({(lv_value_precise_t)(0.5f*(2*p1.x+(-p0.x+p2.x)*t+(2*p0.x-5*p1.x+4*p2.x-p3.x)*t2+(-p0.x+3*p1.x-3*p2.x+p3.x)*t3)),
                     (lv_value_precise_t)(0.5f*(2*p1.y+(-p0.y+p2.y)*t+(2*p0.y-5*p1.y+4*p2.y-p3.y)*t2+(-p0.y+3*p1.y-3*p2.y+p3.y)*t3))});}
  }
  out.push_back(in.back());return out;
}
inline void fill_draw(lv_event_t *e) {
  auto *o=static_cast<lv_obj_t*>(lv_event_get_current_target(e));auto *g=static_cast<Graph*>(lv_event_get_user_data(e));
  lv_area_t a;lv_obj_get_coords(o,&a);auto *layer=lv_event_get_layer(e);
  const lv_value_precise_t ox=a.x1,oy=a.y1,base=oy+g->base;lv_value_precise_t top=base;
  const lv_color_t tone=g->opaque?lv_color_mix(g->color,g->card,g->opa):g->color;
  const lv_opa_t opa=g->opaque?LV_OPA_COVER:g->opa;
  for(size_t i=0;i+1<g->pts.size();++i){const auto &p=g->pts[i],&q=g->pts[i+1];top=std::min({top,(lv_value_precise_t)(oy+p.y),(lv_value_precise_t)(oy+q.y)});
    theme::area_under(layer,tone,opa,ox+p.x,oy+p.y,ox+q.x,oy+q.y,base);}
  if(g->fade)band(layer,{a.x1,(int32_t)top,a.x1+g->width-1,(int32_t)base-1},g->card,LV_GRAD_DIR_VER,false);
}
// ---- An illustration (D, E, F): the curve computed for every pixel column, between pixels, and its edges mixed by
// how much of each pixel the line and the area cover, into a picture of the graph's own (an RGB565 canvas, as the
// glass takes it). No points, so no joints and no beads: one line, as an illustrator would draw it.
// A monotone cubic (Fritsch-Carlson, as history_view::monotone) that can be read at any x, with its slope.
struct Curve {
  std::vector<float> x,y,m;
  Curve(const float *xs,const float *ys,int n):x(xs,xs+n),y(ys,ys+n),m(n){
    std::vector<float> d(n-1);for(int i=0;i+1<n;++i)d[i]=(y[i+1]-y[i])/(x[i+1]-x[i]);
    m[0]=d[0];m[n-1]=d[n-2];for(int i=1;i+1<n;++i)m[i]=d[i-1]*d[i]<=0?0:(d[i-1]+d[i])/2;
    for(int i=0;i+1<n;++i){if(d[i]==0){m[i]=m[i+1]=0;continue;}
      const float a=m[i]/d[i],b=m[i+1]/d[i],q=a*a+b*b;if(q>9){const float t=3/std::sqrt(q);m[i]=t*a*d[i];m[i+1]=t*b*d[i];}}
  }
  // y and dy/dx at x
  std::pair<float,float> at(float X) const {
    int i=std::clamp<int>(int(std::upper_bound(x.begin(),x.end(),X)-x.begin())-1,0,int(x.size())-2);
    const float h=x[i+1]-x[i],t=std::clamp((X-x[i])/h,0.0f,1.0f),t2=t*t,t3=t2*t;
    const float v=(2*t3-3*t2+1)*y[i]+(t3-2*t2+t)*h*m[i]+(-2*t3+3*t2)*y[i+1]+(t3-t2)*h*m[i+1];
    const float dv=((6*t2-6*t)*y[i]+(3*t2-4*t+1)*h*m[i]+(-6*t2+6*t)*y[i+1]+(3*t2-2*t)*h*m[i+1])/h;
    return {v,dv};
  }
};
inline float overlap(float a0,float a1,float b0,float b1){return std::max(0.0f,std::min(a1,b1)-std::max(a0,b0));}
inline lv_color_t blend(lv_color_t top,lv_color_t under,float share){return lv_color_mix(top,under,(uint8_t)std::lround(std::clamp(share,0.0f,1.0f)*255));}
// The picture: card, then the area in its even tone, then the line, each pixel by its coverage (four samples a column).
inline void illustrate(std::vector<uint16_t> &px,int w,int h,const Curve &c,float stroke,lv_color_t line,lv_color_t area,lv_color_t card){
  px.assign(size_t(w)*h,lv_color_to_u16(card));
  std::vector<float> lc(h),fc(h);const int SUB=4;const float x0=c.x.front(),x1=c.x.back();
  for(int col=0;col<w;++col){
    std::fill(lc.begin(),lc.end(),0.0f);std::fill(fc.begin(),fc.end(),0.0f);
    for(int k=0;k<SUB;++k){
      const float X=col+(k+0.5f)/SUB;
      // The ends are round: past the first and last point the line is a half disc.
      const float cx=std::clamp(X,x0,x1),dx=X-cx;
      auto [Y,S]=c.at(cx);
      const float r=stroke/2;
      if(dx==0){
        const float half=r*std::sqrt(1+S*S);
        for(int row=std::max(0,int(Y-half)-1);row<h;++row){
          lc[row]+=overlap(row,row+1,Y-half,Y+half)/SUB;fc[row]+=overlap(row,row+1,Y,h)/SUB;
          if(row>Y+half+1&&row>=h)break;
        }
      }else if(std::fabs(dx)<r){
        const float half=std::sqrt(r*r-dx*dx);
        for(int row=std::max(0,int(Y-half)-1);row<=std::min(h-1,int(Y+half)+1);++row)lc[row]+=overlap(row,row+1,Y-half,Y+half)/SUB;
      }
    }
    for(int row=0;row<h;++row){
      lv_color_t v=blend(area,card,fc[row]);v=blend(line,v,lc[row]);px[size_t(row)*w+col]=lv_color_to_u16(v);
    }
  }
}
// The data gentled for an illustration: each average a Gaussian of its neighbours (sigma in samples), ends held.
inline void gentle(const float *in,float *out,float sigma){
  for(int i=0;i<24;++i){float sum=0,wsum=0;
    for(int j=-8;j<=8;++j){const int k=std::clamp(i+j,0,23);const float wt=std::exp(-j*j/(2*sigma*sigma));sum+=wt*in[k];wsum+=wt;}
    out[i]=sum/wsum;}
}
struct Kept {std::vector<uint16_t> px;lv_image_dsc_t dsc{};};
// The picture drawn as an image in the area's own draw event: one blit, no object of its own.
inline void picture_draw(lv_event_t *e){
  auto *o=static_cast<lv_obj_t*>(lv_event_get_current_target(e));auto *k=static_cast<Kept*>(lv_event_get_user_data(e));
  lv_area_t a;lv_obj_get_coords(o,&a);lv_draw_image_dsc_t d;lv_draw_image_dsc_init(&d);d.src=&k->dsc;lv_draw_image(lv_event_get_layer(e),&d,&a);
}
inline std::vector<Kept*> kept_pictures;
inline const float SIGMA[]={0,0,1.0f,0,1.0f,2.0f,0,0};
// G and H: the firmware itself (12-09). G a board with PSRAM: graph_picture::place and draw as render_graph and
// extra_draw call them; H a board without: the same placed points through monotone() and LVGL's line. Both with the
// soft sides of extra_edges over them.
struct Sides {lv_color_t card;int band=0;};
inline void sides_post(lv_event_t *e){
  auto *o=static_cast<lv_obj_t*>(lv_event_get_current_target(e));auto *s=static_cast<Sides*>(lv_event_get_user_data(e));
  lv_area_t a;lv_obj_get_coords(o,&a);auto *layer=lv_event_get_layer(e);
  // One column of the card's colour a pixel, each its own share (a gradient with opacity rounds down on 16 bits and
  // left a dark band, 12-09).
  lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);d.bg_color=s->card;
  for(int i=0;i<s->band;++i){
    const float t=(i+0.5f)/s->band;d.bg_opa=(lv_opa_t)std::lround(255*(1-t));
    lv_area_t l={a.x1+i,a.y1,a.x1+i,a.y2},r={a.x2-i,a.y1,a.x2-i,a.y2};lv_draw_rect(layer,&d,&l);lv_draw_rect(layer,&d,&r);
  }
}
inline std::vector<Sides*> kept_sides;
inline void graph(lv_obj_t *card,int x,int y,int w,int h,int stroke,lv_color_t color,lv_color_t card_color,int variant,const float *raw_samples,Graph *g) {
  auto *area=plain(card,x,y,w,h);
  if(variant>=6){
    auto *sides=new Sides{card_color,std::min(ui::px(ui::large()?24:16)*3/4,w/6)};kept_sides.push_back(sides);
    lv_obj_add_event_cb(area,sides_post,LV_EVENT_DRAW_POST,sides);
    float xs[24],ys[24];const unsigned n=graph_picture::place(raw_samples,24,w,h,stroke,xs,ys);
    const lv_color_t under=lv_color_mix(color,card_color,theme::fill_opacity());
    if(variant==6){
      auto *k=new Kept();kept_pictures.push_back(k);k->px.resize(size_t(w)*h);
      auto hex=[](lv_color_t c){return (uint32_t(c.red)<<16)|(uint32_t(c.green)<<8)|c.blue;};
      graph_picture::draw(k->px.data(),w,h,xs,ys,n,float(stroke),hex(color),hex(under),hex(card_color));
      k->dsc.header.magic=LV_IMAGE_HEADER_MAGIC;k->dsc.header.cf=LV_COLOR_FORMAT_RGB565;k->dsc.header.w=w;k->dsc.header.h=h;k->dsc.header.stride=w*2;
      k->dsc.data=reinterpret_cast<const uint8_t*>(k->px.data());k->dsc.data_size=w*h*2;
      lv_obj_add_event_cb(area,picture_draw,LV_EVENT_DRAW_MAIN,k);
      return;
    }
    const unsigned steps=history_view::curve_steps(xs[1]-xs[0],ui::px(ui::large()?7:5));
    g->pts.resize(23*steps+1);g->pts.resize(history_view::monotone(xs,ys,n,steps,g->pts.data(),g->pts.size()));
    g->base=h;g->width=w;g->color=color;g->card=card_color;g->opaque=true;g->fade=false;g->opa=theme::fill_opacity();
    lv_obj_add_event_cb(area,fill_draw,LV_EVENT_DRAW_MAIN,g);
    auto *line=lv_line_create(area);lv_line_set_points(line,g->pts.data(),g->pts.size());
    lv_obj_set_style_line_width(line,stroke,0);lv_obj_set_style_line_color(line,color,0);lv_obj_set_style_line_rounded(line,true,0);
    return;
  }
  float samples[24];if(SIGMA[variant]>0)gentle(raw_samples,samples,SIGMA[variant]);else std::copy(raw_samples,raw_samples+24,samples);
  float lo=*std::min_element(samples,samples+24),hi=*std::max_element(samples,samples+24);
  float xs[24],ys[24];
  for(int i=0;i<24;++i){float level=(samples[i]-lo)/(hi-lo);
    xs[i]=stroke/2.0f+i*(w-stroke-1)/23.0f;ys[i]=h-stroke/2.0f-1-level*(h-stroke-1-stroke);}
  if(variant>=3){
    auto *k=new Kept();kept_pictures.push_back(k);
    illustrate(k->px,w,h,Curve(xs,ys,24),float(stroke),color,lv_color_mix(color,card_color,theme::fill_opacity()),card_color);
    k->dsc.header.magic=LV_IMAGE_HEADER_MAGIC;k->dsc.header.cf=LV_COLOR_FORMAT_RGB565;k->dsc.header.w=w;k->dsc.header.h=h;k->dsc.header.stride=w*2;
    k->dsc.data=reinterpret_cast<const uint8_t*>(k->px.data());k->dsc.data_size=w*h*2;
    lv_obj_add_event_cb(area,picture_draw,LV_EVENT_DRAW_MAIN,k);
    return;
  }
  if(variant==0){
    std::vector<lv_point_precise_t> raw;
    for(int i=0;i<24;++i){float level=(samples[i]-lo)/(hi-lo);
      raw.push_back({(lv_value_precise_t)(stroke/2+i*(w-stroke-1)/23),(lv_value_precise_t)(h-stroke/2-1-level*(h-stroke-1-stroke))});}
    g->pts=catmull(raw);
    for(auto &p:g->pts){p.x=std::clamp<int32_t>(p.x,0,w-1);p.y=std::clamp<int32_t>(p.y,0,h-1);}
  }else{
    const unsigned steps=history_view::curve_steps(xs[1]-xs[0],ui::px(ui::large()?7:5));
    g->pts.resize(23*steps+1);g->pts.resize(history_view::monotone(xs,ys,24,steps,g->pts.data(),g->pts.size()));
  }
  g->base=h;g->width=w;g->color=color;g->card=card_color;g->opaque=variant>0;g->fade=variant==0;g->opa=variant==0?(theme::dark?38:51):theme::fill_opacity();
  lv_obj_add_event_cb(area,fill_draw,LV_EVENT_DRAW_MAIN,g);
  auto *line=lv_line_create(area);lv_line_set_points(line,g->pts.data(),g->pts.size());
  lv_obj_set_style_line_width(line,stroke,0);lv_obj_set_style_line_color(line,color,0);lv_obj_set_style_line_rounded(line,true,0);
}

inline void save(lv_obj_t *root,const std::string &path) {
  lv_obj_update_layout(root);auto *buf=lv_snapshot_take(root,LV_COLOR_FORMAT_RGB565);assert(buf);
  FILE *fp=fopen(path.c_str(),"wb");assert(fp);fprintf(fp,"P6\n%d %d\n255\n",int(buf->header.w),int(buf->header.h));
  for(int y=0;y<int(buf->header.h);++y)for(int x=0;x<int(buf->header.w);++x){
    const uint8_t *q=buf->data+y*buf->header.stride+2*x;const uint16_t v=q[0]|(q[1]<<8);
    const uint8_t r=(v>>11)&31,g=(v>>5)&63,b=v&31;uint8_t rgb[]={uint8_t(r<<3|r>>2),uint8_t(g<<2|g>>4),uint8_t(b<<3|b>>2)};fwrite(rgb,1,3,fp);}
  fclose(fp);lv_draw_buf_destroy(buf);printf("SAVED %s\n",path.c_str());
}
// Each variant: a tile's graph (the right 55 % of a two-cell card) and an open card's plot, both data sets.
inline void render(const Board &b,const std::string &out,bool dark) {
  ui::configure(b.dpi,b.look);theme::set_dark(dark);
  const bool large=ui::large();const int stroke=ui::px(large?3:2);
  const int tile_w=b.width*3/8,tile_h=b.height/5,plot_w=b.width*3/4,plot_h=b.height/3,m=ui::px(10);
  const lv_color_t card_color=theme::color(theme::CARD),blue=lv_color_hex(theme::ha::BLUE);
  for(int variant=0;variant<8;++variant){
    if(variant>=2&&variant<=5&&variant!=4)continue;
    std::vector<Graph> keep(4);
    auto *root=plain(lv_screen_active(),0,0,plot_w+2*m,2*(tile_h+plot_h)+5*m);
    lv_obj_set_style_bg_color(root,theme::color(theme::PAGE),0);lv_obj_set_style_bg_opa(root,LV_OPA_COVER,0);
    int y=m;
    for(int d=0;d<2;++d){
      const float *s=d?BUMPY:SAMPLES;
      auto *tile=plain(root,m,y,tile_w*2,tile_h);lv_obj_set_style_bg_color(tile,card_color,0);lv_obj_set_style_bg_opa(tile,LV_OPA_COVER,0);
      lv_obj_set_style_radius(tile,ui::px(large?20:14),0);
      const int pad=ui::px(large?14:10);
      graph(tile,tile_w*2-pad-tile_w*55/100,pad,tile_w*55/100,tile_h-2*pad,stroke,blue,card_color,variant,s,&keep[d*2]);
      y+=tile_h+m;
      auto *plot=plain(root,m,y,plot_w,plot_h);lv_obj_set_style_bg_color(plot,card_color,0);lv_obj_set_style_bg_opa(plot,LV_OPA_COVER,0);
      graph(plot,pad,pad,plot_w-2*pad,plot_h-2*pad,stroke,blue,card_color,variant,s,&keep[d*2+1]);
      y+=plot_h+m;
    }
    save(root,out+"/"+b.name+"-"+"ABCDEFGH"[variant]+(dark?"-dark":"")+".ppm");
    lv_obj_delete(root);
    for(auto *k:kept_pictures)delete k;kept_pictures.clear();for(auto *k:kept_sides)delete k;kept_sides.clear();
  }
}
}  // namespace graph_study
