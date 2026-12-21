// Generated firmware profile dispatch.
#include "font.h"
// A glyph's or a picture's place in its profile's font pack, until take_fonts() makes it an address.
#define PACKED(place) (reinterpret_cast<const uint8_t *>(uintptr_t(place)))
struct FirmwareUi { lv_obj_t *room, *time, *prev, *next, *number; void (*bind)(); void (*cells)(); };
struct FirmwareProfile { const char *key; const char *look; int dpi; size_t fonts; void (*take_fonts)(const uint8_t *); FirmwareUi (*setup)(lv_obj_t *); const lv_font_t **(*text_font)(const char *); };
namespace profile_crowpanel101 {
#include "crowpanel101/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_reterminale1001 {
#include "reterminale1001/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_waveshare7 {
#include "waveshare7/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_cyd {
#include "cyd/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_freenovefnk0104s {
#include "freenovefnk0104s/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_hosyond40 {
#include "hosyond40/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_jc8012p4a1v3 {
#include "jc8012p4a1v3/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_jc3248w535 {
#include "jc3248w535/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_guition {
#include "guition/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_jc1060p470v2 {
#include "jc1060p470v2/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_waveshare7b {
#include "waveshare7b/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_sensecapd1 {
#include "sensecapd1/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_waveshare5 {
#include "waveshare5/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_reterminald1001 {
#include "reterminald1001/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_wavesharep47 {
#include "wavesharep47/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_waveshare43 {
#include "waveshare43/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_jc4880p443 {
#include "jc4880p443/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_waveshare43c {
#include "waveshare43c/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_reterminalsticky {
#include "reterminalsticky/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_design_254 {
#include "design_254/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_wavesharep4 {
#include "wavesharep4/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
namespace profile_tab5 {
#include "tab5/ui.h"
static FirmwareUi setup(lv_obj_t *root) { setup_firmware_ui(root); return {lbl_room, lbl_time, page_prev, page_next, page_number, bind_firmware_ui, setup_firmware_cells}; }
}
static const FirmwareProfile firmware_profiles[] = {
{"crowpanel101", "standard", 118, profile_crowpanel101::font_pack_size, profile_crowpanel101::take_fonts, profile_crowpanel101::setup, profile_crowpanel101::text_font},
{"reterminale1001", "standard", 124, profile_reterminale1001::font_pack_size, profile_reterminale1001::take_fonts, profile_reterminale1001::setup, profile_reterminale1001::text_font},
{"waveshare7", "standard", 133, profile_waveshare7::font_pack_size, profile_waveshare7::take_fonts, profile_waveshare7::setup, profile_waveshare7::text_font},
{"cyd", "compact", 143, profile_cyd::font_pack_size, profile_cyd::take_fonts, profile_cyd::setup, profile_cyd::text_font},
{"freenovefnk0104s", "standard", 144, profile_freenovefnk0104s::font_pack_size, profile_freenovefnk0104s::take_fonts, profile_freenovefnk0104s::setup, profile_freenovefnk0104s::text_font},
{"hosyond40", "compact", 146, profile_hosyond40::font_pack_size, profile_hosyond40::take_fonts, profile_hosyond40::setup, profile_hosyond40::text_font},
{"jc8012p4a1v3", "standard", 149, profile_jc8012p4a1v3::font_pack_size, profile_jc8012p4a1v3::take_fonts, profile_jc8012p4a1v3::setup, profile_jc8012p4a1v3::text_font},
{"jc3248w535", "standard", 165, profile_jc3248w535::font_pack_size, profile_jc3248w535::take_fonts, profile_jc3248w535::setup, profile_jc3248w535::text_font},
{"guition", "standard", 170, profile_guition::font_pack_size, profile_guition::take_fonts, profile_guition::setup, profile_guition::text_font},
{"jc1060p470v2", "standard", 170, profile_jc1060p470v2::font_pack_size, profile_jc1060p470v2::take_fonts, profile_jc1060p470v2::setup, profile_jc1060p470v2::text_font},
{"waveshare7b", "standard", 170, profile_waveshare7b::font_pack_size, profile_waveshare7b::take_fonts, profile_waveshare7b::setup, profile_waveshare7b::text_font},
{"sensecapd1", "standard", 172, profile_sensecapd1::font_pack_size, profile_sensecapd1::take_fonts, profile_sensecapd1::setup, profile_sensecapd1::text_font},
{"waveshare5", "standard", 187, profile_waveshare5::font_pack_size, profile_waveshare5::take_fonts, profile_waveshare5::setup, profile_waveshare5::text_font},
{"reterminald1001", "standard", 189, profile_reterminald1001::font_pack_size, profile_reterminald1001::take_fonts, profile_reterminald1001::setup, profile_reterminald1001::text_font},
{"wavesharep47", "standard", 210, profile_wavesharep47::font_pack_size, profile_wavesharep47::take_fonts, profile_wavesharep47::setup, profile_wavesharep47::text_font},
{"waveshare43", "standard", 217, profile_waveshare43::font_pack_size, profile_waveshare43::take_fonts, profile_waveshare43::setup, profile_waveshare43::text_font},
{"jc4880p443", "standard", 217, profile_jc4880p443::font_pack_size, profile_jc4880p443::take_fonts, profile_jc4880p443::setup, profile_jc4880p443::text_font},
{"waveshare43c", "standard", 217, profile_waveshare43c::font_pack_size, profile_waveshare43c::take_fonts, profile_waveshare43c::setup, profile_waveshare43c::text_font},
{"reterminalsticky", "standard", 235, profile_reterminalsticky::font_pack_size, profile_reterminalsticky::take_fonts, profile_reterminalsticky::setup, profile_reterminalsticky::text_font},
{"design_254", "standard", 254, profile_design_254::font_pack_size, profile_design_254::take_fonts, profile_design_254::setup, profile_design_254::text_font},
{"wavesharep4", "standard", 255, profile_wavesharep4::font_pack_size, profile_wavesharep4::take_fonts, profile_wavesharep4::setup, profile_wavesharep4::text_font},
{"tab5", "standard", 294, profile_tab5::font_pack_size, profile_tab5::take_fonts, profile_tab5::setup, profile_tab5::text_font},
};
