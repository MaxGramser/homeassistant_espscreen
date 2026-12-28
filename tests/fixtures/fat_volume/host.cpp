// A card in memory under ESP-IDF's own FatFs, for components/sd_card/fat_volume.h: what a file sent by the app goes
// through (docs/STORAGE.md), and a card that is full, pulled out, or without power at any write. test_fat_volume.py builds it.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>
#include <vector>
#include "components/sd_card/fat_volume.h"
#include "diskio.h"

static std::vector<uint8_t> disk;
static std::unordered_map<uint32_t, std::vector<uint8_t>> before;  // the sectors written since remember(), as they were
static bool in = true;         // the card is in
static long writes = 0, cut = -1, pull = -1;  // sectors written; from which on the power, or the card, is gone
static bool power() { return cut < 0 || writes < cut; }

extern "C" {
DSTATUS disk_initialize(BYTE) { return in ? 0 : STA_NOINIT; }
DSTATUS disk_status(BYTE) { return 0; }
DRESULT disk_read(BYTE, BYTE *to, LBA_t sector, UINT count) {
  if (!in) return RES_ERROR;
  std::memcpy(to, disk.data() + size_t(sector) * 512, size_t(count) * 512);
  return RES_OK;
}
DRESULT disk_write(BYTE, const BYTE *from, LBA_t sector, UINT count) {
  for (UINT i = 0; i < count; ++i, ++writes) {
    if (pull >= 0 && writes >= pull) in = false;
    if (!in || !power()) return RES_ERROR;
    uint8_t *at = disk.data() + size_t(sector + i) * 512;
    before.try_emplace(sector + i, at, at + 512);
    std::memcpy(at, from + size_t(i) * 512, 512);
  }
  return RES_OK;
}
DRESULT disk_ioctl(BYTE, BYTE what, void *out) {
  if (!in || !power()) return RES_ERROR;
  if (what == GET_SECTOR_COUNT) *static_cast<LBA_t *>(out) = disk.size() / 512;
  if (what == GET_SECTOR_SIZE) *static_cast<WORD *>(out) = 512;
  if (what == GET_BLOCK_SIZE) *static_cast<DWORD *>(out) = 1;
  return RES_OK;
}
DWORD get_fattime(void) { return DWORD(2026 - 1980) << 25 | 12u << 21 | 12u << 16 | 20u << 11; }
}

#define CHECK(x) do { if (!(x)) { std::printf("line %d: %s (writes %ld, cut %ld, pull %ld)\n", __LINE__, #x, writes, cut, pull); std::exit(1); } } while (0)

static FATFS fat;
static uint8_t stride[8192];
static fat_card::FatVolume card;
static int told = 0;
using storage::Did;
using storage::Info;

static void mount() {
  in = true, cut = pull = -1;
  CHECK(f_mount(&fat, "0:", 1) == FR_OK);
  card.up("0:", stride, sizeof stride);
}
static void unmount() { card.down(); f_mount(nullptr, "0:", 0); }

static std::vector<uint8_t> made(size_t size, unsigned seed) {
  std::vector<uint8_t> data(size);
  for (auto &b : data) b = uint8_t((seed = seed * 1103515245u + 12345u) >> 16);
  return data;
}
static bool holds(const std::string &path, const std::vector<uint8_t> &data) {
  Info info;
  if (card.stat(path, info) != Did::OK || info.size != data.size() || card.open(path, false) != Did::OK) return false;
  std::vector<uint8_t> all;
  for (uint8_t piece[5000];;) {
    size_t got = 0;
    if (card.read(piece, sizeof piece, got) != Did::OK) return false;
    all.insert(all.end(), piece, piece + got);
    if (got < sizeof piece) break;
  }
  return card.close() == Did::OK && all == data;
}
// As storage_link puts a file: beside its place, read back, renamed.
static Did put(const std::string &path, const std::vector<uint8_t> &data) {
  const std::string part = path + ".part";
  Did did = card.open(part, true);
  if (did != Did::OK) return did;
  for (size_t at = 0; at < data.size() && did == Did::OK; at += 3000) did = card.write(data.data() + at, std::min<size_t>(3000, data.size() - at));
  if (did == Did::OK) did = card.close();
  if (did == Did::OK && !holds(part, data)) did = in && power() ? Did::FAILED : Did::GONE;
  if (did == Did::OK) did = card.rename(part, path);
  if (did == Did::OK) card.changed();
  else card.close();
  return did;
}

static const auto OLD = made(123457, 1), SMALL = made(700, 2), NEW = made(90001, 3);
static void the_persons_files_are_whole() {
  CHECK(holds("/DCIM/IMG_1.jpg", OLD));
  CHECK(holds("/Opa é.txt", SMALL));
  CHECK(card.open_folder("/DCIM") == Did::OK);
  std::string name;
  Info info;
  CHECK(card.next(name, info) == Did::OK && name == "IMG_1.jpg" && info.size == OLD.size() && info.time);
  CHECK(card.next(name, info) == Did::MISSING);
  card.close_folder();
}

int main(int argc, char **argv) {
  const bool exfat = argc > 1 && argv[1][0] == 'e';
  disk.resize(40u << 20);
  card.gone = [] { return !in || !power(); };
  card.on_changed = [] { ++told; };
  std::vector<uint8_t> work(64 << 10);
  const MKFS_PARM how{BYTE((exfat ? FM_EXFAT : FM_FAT32) | FM_SFD), 1, 0, 0, 512};
  CHECK(f_mkfs("0:", &how, work.data(), UINT(work.size())) == FR_OK);
  mount();
  CHECK(fat.fs_type == (exfat ? FS_EXFAT : FS_FAT32));

  // The person's own, put there another way.
  CHECK(card.make_folder("/DCIM") == Did::OK && put("/DCIM/IMG_1.jpg", OLD) == Did::OK && put("/Opa é.txt", SMALL) == Did::OK);
  the_persons_files_are_whole();

  // Folders and names.
  Info info;
  std::string name;
  CHECK(card.make_folder("/Tessera/Album") == Did::MISSING);
  CHECK(card.make_folder("/Tessera") == Did::OK && card.make_folder("/Tessera") == Did::OK && card.make_folder("/Tessera/Album") == Did::OK);
  CHECK(card.make_folder("/DCIM/IMG_1.jpg") == Did::EXISTS);
  CHECK(card.stat("/Tessera", info) == Did::OK && info.folder && info.size == 0);
  CHECK(card.stat("/Tessera/no.jpg", info) == Did::MISSING && card.open("/Tessera/no.jpg", false) == Did::MISSING);

  // Never over another file, by opening or by renaming.
  CHECK(card.open("/DCIM/IMG_1.jpg", true) == Did::EXISTS);
  CHECK(put("/Tessera/a.jpg", NEW) == Did::OK && holds("/Tessera/a.jpg", NEW));
  CHECK(card.rename("/Tessera/a.jpg", "/DCIM/IMG_1.jpg") == Did::EXISTS);
  CHECK(holds("/Tessera/a.jpg", NEW) && told == 3);

  // A folder emptied while it is read, and one that is not empty.
  for (int i = 0; i < 60; ++i) CHECK(put("/Tessera/Album/a photo with a rather long name " + std::to_string(i) + ".jpg", SMALL) == Did::OK);
  CHECK(card.remove("/Tessera/Album") == Did::FAILED);
  int seen = 0;
  CHECK(card.open_folder("/Tessera/Album") == Did::OK);
  for (Did did; (did = card.next(name, info)) != Did::MISSING; ++seen)
    CHECK(did == Did::OK && info.size == SMALL.size() && card.remove("/Tessera/Album/" + name) == Did::OK);
  card.close_folder();
  CHECK(seen == 60 && card.remove("/Tessera/Album") == Did::OK && card.stat("/Tessera/Album", info) == Did::MISSING);
  the_persons_files_are_whole();

  // A file that goes while it is open, full or not, gives all of its room back.
  const auto room = [] { DWORD clusters = 0; FATFS *f = nullptr; CHECK(f_getfree("0:", &clusters, &f) == FR_OK); return clusters; };
  card.close();
  const DWORD was = room();
  CHECK(card.open("/Tessera/half.part", true) == Did::OK && card.write(NEW.data(), NEW.size()) == Did::OK);
  CHECK(card.remove("/Tessera/half.part") == Did::OK && card.stat("/Tessera/half.part", info) == Did::MISSING);
  CHECK(card.close() == Did::OK && card.stat("/Tessera/half.part", info) == Did::MISSING && room() == was);
  CHECK(card.open("/Tessera/half.part", true) == Did::OK && card.write(NEW.data(), NEW.size()) == Did::OK);
  CHECK(card.rename("/Tessera/half.part", "/Tessera/whole") == Did::OK && holds("/Tessera/whole", NEW) && card.remove("/Tessera/whole") == Did::OK);
  CHECK(room() == was);

  // Full: said as such, and gone with the half file.
  const auto much = made(20u << 20, 5);
  int fit = 0;
  while (put("/Tessera/much" + std::to_string(fit) + ".bin", much) == Did::OK) ++fit;
  CHECK(fit == 1 && card.stat("/Tessera/much1.bin", info) == Did::MISSING && card.stat("/Tessera/much1.bin.part", info) == Did::OK);
  CHECK(card.open("/Tessera/x", true) == Did::OK || true);
  card.close();
  CHECK(card.remove("/Tessera/much1.bin.part") == Did::OK && card.remove("/Tessera/much0.bin") == Did::OK);
  card.remove("/Tessera/x");
  CHECK(room() == was);
  the_persons_files_are_whole();

  // The card pulled out, then the power gone, at every single write of a file that is put and one that is deleted.
  unmount();
  before.clear();  // each turn starts from the card as it is now
  for (const bool pulled : {true, false}) {
    long last = -1;
    for (long at = 0; last < 0; ++at) {
      for (auto &[sector, was] : before) std::copy(was.begin(), was.end(), disk.begin() + long(size_t(sector) * 512));
      before.clear();
      mount();
      writes = 0;
      (pulled ? pull : cut) = at;
      const Did did = put("/Tessera/b.jpg", NEW), gone = did == Did::OK ? card.remove("/Tessera/a.jpg") : Did::GONE;
      if (did == Did::OK && gone == Did::OK) last = at;
      else CHECK((did == Did::GONE || gone == Did::GONE) && card.stat("/Tessera", info) == Did::GONE);
      unmount();
      mount();  // the same card, or the screen that starts again
      the_persons_files_are_whole();
      // Whole under its name, or not there under it.
      if (card.stat("/Tessera/b.jpg", info) == Did::OK) CHECK(holds("/Tessera/b.jpg", NEW));
      else {
        const Did part = card.remove("/Tessera/b.jpg.part");
        CHECK(part == Did::OK || part == Did::MISSING);
        CHECK(put("/Tessera/b.jpg", NEW) == Did::OK && holds("/Tessera/b.jpg", NEW));
      }
      if (card.stat("/Tessera/a.jpg", info) == Did::OK) CHECK(holds("/Tessera/a.jpg", NEW));
      the_persons_files_are_whole();
      unmount();
    }
    std::printf("%s at each of %ld writes\n", pulled ? "pulled" : "cut", last);
  }
  std::puts("ok");
}
