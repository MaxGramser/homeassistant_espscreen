// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_storage_wire.cpp -o /tmp/test_storage_wire && /tmp/test_storage_wire
// What the screen and the app say to each other about the SD card (storage_wire.h, docs/STORAGE.md "The wire").
#include "../components/smart_display/storage_wire.h"
#include <cassert>
#include <cstring>

using namespace storage_wire;

static std::string sum(const char *text) {
  Crc crc;
  crc.add(reinterpret_cast<const uint8_t *>(text), std::strlen(text));
  return crc.text();
}

int main() {
  // A job as the app writes it.
  Ask a;
  assert(parse(R"({"id":"0a1b","do":"put","path":"/Tessera/photos/a.jpg","size":251904,"crc":"00ff00aa"})", a));
  assert(a.id == "0a1b" && a.what == "put" && a.path == "/Tessera/photos/a.jpg" && a.size == 251904 && a.crc == "00ff00aa");
  Ask b;
  assert(parse(" { \"do\" : \"delete\", \"id\":\"1\",\"path\":\"/\xC3\xA9t\xC3\xA9/a \\\"b\\\" \\u00e9\\ud83d\\ude00.jpg\", \"folder\":false,\"size\":5 , \"time\":4294967295,\"new\":true}\n", b));
  assert(b.path == "/\xC3\xA9t\xC3\xA9/a \"b\" \xC3\xA9\xF0\x9F\x98\x80.jpg" && !b.folder && b.size == 5 && b.time == 4294967295u);
  Ask c;
  assert(parse(R"({"id":"x","do":"list","path":"/","deep":true,"most":5000})", c) && c.deep && c.most == 5000);
  // Anything else is no job, and none of it reads past its end.
  for (const char *bad : {"", "{", "{}", "[]", "null", "{\"id\":\"1\"}", "{\"do\":\"list\"}", "{\"id\":\"a/b\",\"do\":\"list\"}", "{\"id\":\"1\",\"do\":\"list\"",
                          "{\"id\":\"1\",\"do\":\"list\",}", "{\"id\":\"1\",\"do\":\"put\",\"size\":-1}", "{\"id\":\"1\",\"do\":\"put\",\"size\":1.5}",
                          "{\"id\":\"1\",\"do\":\"put\",\"size\":99999999999999999999}", "{\"id\":\"1\",\"do\":\"x\",\"time\":4294967296}", "{\"id\":\"1\",\"do\":{\"a\":1}}",
                          "{\"id\":\"1\",\"do\":\"a\\", "{\"id\":\"1\",\"do\":\"\\u12", "{\"id\":\"1\",\"do\":\"\\ud800x\"}", "{\"id\":\"1\",\"do\":\"\\q\"}"}) {
    Ask none;
    assert(!parse(bad, none));
  }

  // Answers.
  assert(answer("", ",\"time\":7", true, 12902, 4, "0a1b2c3d") == "{\"ok\":true,\"time\":7,\"free_mb\":12902,\"n\":4,\"c\":\"0a1b2c3d\"}");
  assert(answer("gone", "", false, 1, 2, "") == "{\"ok\":false,\"why\":\"gone\"}");
  storage::Info file;
  file.size = 251904;
  file.time = 1535406592;
  assert(entry("IMG \"1\".jpg", file) == "{\"n\":\"IMG \\\"1\\\".jpg\",\"s\":251904,\"t\":1535406592}\n");
  storage::Info folder;
  folder.folder = true;
  assert(entry("Holiday", folder) == "{\"n\":\"Holiday\",\"d\":1,\"t\":0}\n");
  // A name that is no UTF-8 spoils no list.
  assert(quoted("a\xFFz\xC3") == "\"a\\ufffdz\\ufffd\"" && quoted("\xC3\xA9\x01") == "\"\xC3\xA9\\u0001\"");
  assert(std::string(why(storage::Did::OK)).empty() && std::string(why(storage::Did::FAILED)) == "card");

  // The checksum is zlib's.
  assert(sum("") == "00000000" && sum("123456789") == "cbf43926" && sum("a") == "e8b7be43");
  Crc parts;
  parts.add(reinterpret_cast<const uint8_t *>("12345"), 5);
  parts.add(reinterpret_cast<const uint8_t *>("6789"), 4);
  assert(parts.text() == "cbf43926");

  // What no job may write or delete.
  for (const char *path : {"/", "/Tessera", "/tessera", "/TESSERA", "/TESSER~1", "/tesser~2/photos", "/Tessera/.part", "/Tessera/.part/x", "/tessera/.PART", "/Tessera/PART~1"}) assert(kept(path));
  // One folder has one name: what FatFs would read past is no path here.
  for (const char *path : {"/", "/Tessera", "/Tessera/.part/ab", "/a b.jpg", "/a.b/c", "/été/día.jpg", "/ a"}) assert(storage_wire::path_ok(path));
  for (const char *path : {"", "/Tessera/", "/Tessera.", "/Tessera ", "/Tessera./photos", "/a /b", "/a../b", "/a/b. ", "//", "/../a"}) assert(!storage_wire::path_ok(path));
  for (const char *path : {"/Tessera/photos", "/Tessera/photos/a.jpg", "/Tessera/.partial", "/Tessera2", "/DCIM"}) assert(!kept(path));
  assert(join("/", "a") == "/a" && join("/a", "b") == "/a/b" && parent("/a/b") == "/a" && parent("/a") == "/");

  // The pace: half a minute after the start, every ten seconds while a card is in, and an empty slot seldom, unless
  // the app knocked in the last two minutes.
  Pace pace;
  assert(!pace.due(29999, false) && pace.due(30000, false));
  assert(!pace.due(40000, false) && !pace.due(329999, false) && pace.due(330000, false));
  assert(pace.due(340000, true) && !pace.due(349999, true) && pace.due(350000, true));
  pace.knocked(351000);
  assert(!pace.due(359999, false) && pace.due(360000, false) && pace.due(470000, false));
  assert(!pace.due(480000, false) && pace.due(770000, false));
  Pace asked;  // a knock before the first look does not wait for it
  asked.knocked(1000);
  assert(asked.due(10000, false));
  return 0;
}
