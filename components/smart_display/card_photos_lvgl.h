// The screensaver's photos from the SD card on the glass: the album's walk (card_album.h) bound to the store of
// pictures and the full view, which a photo of the app takes too.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: which photo comes when (card_album.h), FAT and JPEG (components/sd_card).
// What proves it: tests/test_card_album.cpp, tests/test_screen_saver.py (the message).
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
#if defined(USE_SD_CARD) && defined(SCREEN_PICTURES) && LV_USE_IMAGE
// How long one photo takes to turn into the next, where the screen can mix two pictures (dissolve.h).
constexpr uint32_t CARD_PHOTO_DISSOLVE_MS = 1200;
inline void view_done(picture_loader::Outcome outcome);
class CardPhotoGlass : public card_album::Glass {
 public:
  bool has(const std::string &key) override { return picture_of(key) != nullptr; }
  bool keep(const std::string &key, sd_files::Job &job) override {
    lv_image_dsc_t photo{};
    photo.header.magic = LV_IMAGE_HEADER_MAGIC;
    photo.header.cf = LV_COLOR_FORMAT_RGB565;
    photo.header.w = job.box.width;
    photo.header.h = job.box.height;
    photo.header.stride = job.box.width * 2;
    photo.data_size = job.size;
    photo.data = job.data;
    if (!pictures_kept() || !pictures.adopt(key, photo, esphome::millis())) return false;
    job.data = nullptr;  // the store's now
    return true;
  }
  void lay(const std::string &key) override {
    (void) key;  // the view asks for it by name (camera_key, card_photos_key)
    const auto change = [] { view_done(picture_loader::Outcome::LOADED); };
    // Under a plugin's face the change is made at once: the face lies over the photo and is no part of the mix.
    if (camera_picture && !saver_bare) dissolve::run(camera_picture, camera_root, CARD_PHOTO_DISSOLVE_MS, change);
    else change();
  }
  void retire(const std::string &key) override { picture_retire(key); }
  uint32_t random() override { return esphome::random_uint32(); }
};

SD_GLOBAL CardPhotoGlass card_photo_glass;
SD_GLOBAL card_album::Album card_photos;
// The photo on the glass, as the store names it.
inline const std::string &card_photos_key() { return card_photos.standing(); }
inline void card_photos_end() {
  if (!card_photos.empty()) card_photos.end(card_photo_glass);
}

// The view's turn in a round of the pictures (camera_want): true when the photos come from the card, so the app is
// asked for none.
inline bool card_photos_want() {
  if (!saver_camera || !saver_now.card.on()) {
    card_photos_end();
    return false;
  }
  const int width = overlay_card::screen_width(), height = overlay_card::screen_height();
  const int scale = picture_store::fit_scale(width, height, picture_cap());
  card_photos.round(saver_now.card, std::max(1, picture_store::scaled(width, scale)),
                    std::max(1, picture_store::scaled(height, scale)), theme::hex(theme::CAMERA_PAGE),
                    esphome::millis(), card_photo_glass);
  return true;
}
#else
inline void card_photos_end() {}
inline bool card_photos_want() { return false; }
inline std::string card_photos_key() { return {}; }
#endif
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
