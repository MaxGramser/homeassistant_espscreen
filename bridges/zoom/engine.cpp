// One Zoom meeting for one screen (docs/ZOOM.md): Zoom's Meeting SDK on one side, pipes to bridge.py on the other. It goes
// into the meeting as its host, hands on one picture of who is in it (mosaic.h; a JPEG, at most ten a second, the newest) and the mix
// of the voices (16 kHz), and sends the screen's camera and voice. It keeps nothing and writes no file.
//
// A message on either pipe: one byte of kind, four bytes of length (big end first), the data.
//   in:  S start (lines: SDK token, ZAK, number, passcode), C camera ('1' or '0'), T a tap ("x y", thousandths of the
//        picture), D something to do ("what who", see deed()), Q leave, 1 a JPEG, 2 voice (PCM 16 kHz)
//   out: L in the meeting, N the name of who is shown or speaks, P who is there (see who_is_there()), E over (why), 1 a JPEG, 2 voice (PCM 16 kHz)
// Every call of the SDK is made on the main thread (GLib's loop); the SDK's raw data comes on threads of its own.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include <glib.h>
#include <turbojpeg.h>
#include <unistd.h>
#include "words.h"
#include "zoom_sdk.h"
#include "zoom_sdk_raw_data_def.h"
#include "auth_service_interface.h"
#include "meeting_service_interface.h"
#include "meeting_audio_interface.h"
#include "meeting_video_interface.h"
#include "meeting_recording_interface.h"
#include "meeting_reminder_ctrl_interface.h"
#include "meeting_sharing_interface.h"
#include "meeting_participants_ctrl_interface.h"
#include "meeting_waiting_room_interface.h"
#include "rawdata/zoom_rawdata_api.h"
#include "rawdata/rawdata_renderer_interface.h"
#include "rawdata/rawdata_audio_helper_interface.h"
#include "rawdata/rawdata_video_source_helper_interface.h"
USING_ZOOM_SDK_NAMESPACE
using Clock = std::chrono::steady_clock;
using Bytes = std::vector<uint8_t>;
#define SAY(...) do { fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } while (0)

using mosaic::W, mosaic::H;                 // the picture that goes up too, black beside a camera of another shape
constexpr size_t VOICE_MOST = 50, RUN_UP = 3;  // parts of 20 ms that may wait for the pipe or for Zoom; what a voice starts with
constexpr int PART = 320;                   // samples of 20 ms at 16 kHz

// ---- The pipe to bridge.py: words first, then voice, and only the newest picture ----
static int pipe_out;
static std::mutex out_lock;
static std::condition_variable out_ready;
static std::deque<std::pair<char, Bytes>> words, voices;
static Bytes newest;
static bool newest_there = false;
static std::atomic<bool> stop{false};

static void word(char kind, const std::string &text) {
  { std::lock_guard<std::mutex> hold(out_lock); words.emplace_back(kind, Bytes(text.begin(), text.end())); }
  out_ready.notify_one();
}
static bool put(const uint8_t *data, size_t n) {
  while (n) { ssize_t did = write(pipe_out, data, n); if (did <= 0) return false; data += did; n -= did; }
  return true;
}
static void writer() {
  for (;;) {
    std::pair<char, Bytes> next;
    {
      std::unique_lock<std::mutex> hold(out_lock);
      out_ready.wait(hold, [] { return stop || !words.empty() || !voices.empty() || newest_there; });
      if (!words.empty()) { next = std::move(words.front()); words.pop_front(); }
      else if (stop) return;
      else if (!voices.empty()) { next = std::move(voices.front()); voices.pop_front(); }
      else { next = {'1', std::move(newest)}; newest_there = false; }
    }
    uint32_t n = next.second.size();
    uint8_t head[5] = {(uint8_t) next.first, (uint8_t) (n >> 24), (uint8_t) (n >> 16), (uint8_t) (n >> 8), (uint8_t) n};
    if (!put(head, 5) || !put(next.second.data(), n)) return;
  }
}

static GMainLoop *loop;
static IMeetingService *meeting;
static bool mic_on = true;                  // the screen's own microphone key: Zoom shows the others the same
static bool told_live = false, in_meeting = false, listening = false, unmuted = false, want_camera = false, camera_on = false, over = false;
static std::string jwt, zak, number, passcode;

static void finish(const std::string &why) {
  if (over) return;
  over = true;
  word('E', why);
  g_main_loop_quit(loop);
}

// ---- From the meeting: a slot for each person in the picture, and who has which place ----
struct Slot : IZoomSDKRendererDelegate {
  std::mutex lock;
  mosaic::Frame frame;
  uint32_t number = 0;                       // counts its frames
  Clock::time_point last{};
  IZoomSDKRenderer *renderer = nullptr;      // these two on the main thread only
  unsigned int user = 0;
  int size = 0;
  bool share = false;                        // a shared screen: every frame of it, the last one may stand for minutes
  void onShareCursorDataReceived(ZoomSDKShareCursorData) override {}  // from SDK 7.2 on
  void onRendererBeDestroyed() override { renderer = nullptr; user = 0; }
  void onRawDataStatusChanged(RawDataStatus) override {}
  void onRawDataFrameReceived(YUVRawDataI420 *d) override {
    auto now = Clock::now();
    std::lock_guard<std::mutex> hold(lock);
    if (!share && now - last < std::chrono::milliseconds(80)) return;
    int w = d->GetStreamWidth(), h = d->GetStreamHeight();
    if (w < 16 || h < 16 || w % 2 || h % 2) return;
    last = now;
    frame.w = w; frame.h = h;
    auto &yuv = frame.yuv;
    yuv.resize(w * h * 3 / 2);
    memcpy(yuv.data(), d->GetYBuffer(), w * h);
    memcpy(yuv.data() + w * h, d->GetUBuffer(), w * h / 4);
    memcpy(yuv.data() + w * h * 5 / 4, d->GetVBuffer(), w * h / 4);
    if (d->IsLimitedI420()) {                // a JPEG has the full range
      for (int i = 0; i < w * h; i++) yuv[i] = std::clamp((yuv[i] - 16) * 255 / 219, 0, 255);
      for (size_t i = w * h; i < yuv.size(); i++) yuv[i] = std::clamp((yuv[i] - 128) * 255 / 224 + 128, 0, 255);
    }
    number++;
  }
  void see(unsigned int who, ZoomSDKResolution large) {  // whose camera, or which share; 0 for none
    if (who == user && (!who || large == size)) return;
    if (user && renderer) renderer->unSubscribe();
    user = 0;
    { std::lock_guard<std::mutex> hold(lock); frame = {}; number++; }
    if (!who || (!renderer && createRenderer(&renderer, this) != SDKERR_SUCCESS)) return;
    renderer->setRawDataResolution(large);
    if (renderer->subscribe(who, share ? RAW_DATA_TYPE_SHARE : RAW_DATA_TYPE_VIDEO) == SDKERR_SUCCESS) { user = who; size = large; }
  }
} slots[mosaic::MOST], shared;

struct Seat { int slot; bool filmed, speaks, pinned; mosaic::Mask name, large; };
static std::mutex seats_lock;
static std::vector<Seat> seats;              // the picture's places, in order
static uint32_t seating = 0;                 // counts its changes
static bool sharing = false;                 // someone's screen is the picture, the seats beside it

static void encoder() {
  tjhandle maker = tjInitCompress();
  mosaic::Canvas canvas;
  mosaic::Frame frames[mosaic::MOST];
  mosaic::Frame screen;
  uint32_t drawn[mosaic::MOST] = {}, screened = 0, sat = 0;
  bool with = false;
  auto next = Clock::now(), sent = next;
  while (!stop) {
    next = std::max(next + std::chrono::milliseconds(with ? 250 : 100), Clock::now());
    std::this_thread::sleep_until(next);
    std::vector<Seat> now;
    uint32_t change;
    { std::lock_guard<std::mutex> hold(seats_lock); now = seats; change = seating; with = sharing; }
    if (now.empty() && !with) continue;
    bool fresh = change != sat;
    if (with) {
      std::lock_guard<std::mutex> hold(shared.lock);
      if (shared.number != screened) { screen = shared.frame; screened = shared.number; fresh = true; }
    }
    std::vector<mosaic::Person> people;
    for (auto &seat : now) {
      auto &slot = slots[seat.slot];
      {
        std::lock_guard<std::mutex> hold(slot.lock);
        if (slot.number != drawn[seat.slot]) { frames[seat.slot] = slot.frame; drawn[seat.slot] = slot.number; fresh = true; }
      }
      people.push_back({seat.filmed ? &frames[seat.slot] : nullptr, &seat.name, &seat.large, seat.speaks, seat.pinned});
    }
    if (!fresh && Clock::now() - sent < std::chrono::seconds(2)) continue;  // a still picture now and then: the screen's stream stays alive
    sat = change;
    sent = Clock::now();
    canvas.draw(people, with ? &screen : nullptr);
    const int W = canvas.W, H = canvas.H;
    const uint8_t *planes[3] = {canvas.y(), canvas.u(), canvas.v()};
    int strides[3] = {W, W / 2, W / 2};
    unsigned char *jpeg = nullptr;
    unsigned long size = 0;
    if (tjCompressFromYUVPlanes(maker, planes, W, strides, H, TJSAMP_420, &jpeg, &size, 80, 0) == 0) {
      { std::lock_guard<std::mutex> hold(out_lock); newest.assign(jpeg, jpeg + size); newest_there = true; }
      out_ready.notify_one();
    }
    tjFree(jpeg);
  }
  tjDestroy(maker);
}

struct Sound : IZoomSDKAudioRawDataDelegate {
  std::vector<int16_t> spare;
  int16_t before = 0;
  void onMixedAudioRawDataReceived(AudioRawData *d) override {
    if (d->GetSampleRate() != 32000 || d->GetChannelNum() != 1) return;
    auto *s = (const int16_t *) d->GetBuffer();
    size_t n = d->GetBufferLen() / 2;
    for (size_t i = 0; i + 1 < n; i += 2) {  // 32 to 16 kHz: each pair through 1/4, 1/2, 1/4 (as talk_bridge.decimate)
      spare.push_back((before + 2 * s[i] + s[i + 1]) >> 2);
      before = s[i + 1];
    }
    std::lock_guard<std::mutex> hold(out_lock);
    while (spare.size() >= PART) {
      auto *b = (const uint8_t *) spare.data();
      voices.emplace_back('2', Bytes(b, b + PART * 2));
      if (voices.size() > VOICE_MOST) voices.pop_front();
      spare.erase(spare.begin(), spare.begin() + PART);
    }
    out_ready.notify_one();
  }
  void onOneWayAudioRawDataReceived(AudioRawData *, uint32_t) override {}
  void onShareAudioRawDataReceived(AudioRawData *, uint32_t) override {}
  void onOneWayInterpreterAudioRawDataReceived(AudioRawData *, const zchar_t *) override {}
} sound;

// ---- To the meeting ----
static std::mutex up_lock;
static IZoomSDKVideoSender *video_sender;
static IZoomSDKAudioRawDataSender *audio_sender;
static bool film = false, speak = false;
static std::deque<Bytes> spoken;

struct Camera : IZoomSDKVideoSource {
  void onInitialize(IZoomSDKVideoSender *s, IList<VideoSourceCapability> *, VideoSourceCapability &) override {
    std::lock_guard<std::mutex> hold(up_lock); video_sender = s; }
  void onPropertyChange(IList<VideoSourceCapability> *, VideoSourceCapability) override {}
  void onStartSend() override { std::lock_guard<std::mutex> hold(up_lock); film = true; }
  void onStopSend() override { std::lock_guard<std::mutex> hold(up_lock); film = false; }
  void onUninitialized() override { std::lock_guard<std::mutex> hold(up_lock); film = false; video_sender = nullptr; }
} cam;

struct Mic : IZoomSDKVirtualAudioMicEvent {
  void onMicInitialize(IZoomSDKAudioRawDataSender *s) override { std::lock_guard<std::mutex> hold(up_lock); audio_sender = s; }
  void onMicStartSend() override { std::lock_guard<std::mutex> hold(up_lock); speak = true; spoken.clear(); SAY("microphone: send"); }
  void onMicStopSend() override { std::lock_guard<std::mutex> hold(up_lock); speak = false; SAY("microphone: stop"); }
  void onMicUninitialized() override { std::lock_guard<std::mutex> hold(up_lock); speak = false; audio_sender = nullptr; }
} mic;

static void film_jpeg(tjhandle reader, const Bytes &jpeg) {  // on the reading thread
  int w, h, sub, space;
  if (tjDecompressHeader3(reader, jpeg.data(), jpeg.size(), &w, &h, &sub, &space) || sub != TJSAMP_420 || w > W || h > H || w % 2 || h % 2) {
    static bool told = false;
    if (!told) SAY("a picture of the screen that does not fit: %dx%d, sampling %d", w, h, sub);
    told = true;
    return;
  }
  static Bytes frame(W * H * 3 / 2);
  std::fill(frame.begin(), frame.begin() + W * H, 0);
  std::fill(frame.begin() + W * H, frame.end(), 128);
  // Blocks run past an odd edge, so it is decoded beside the frame and copied in.
  int pw = tjPlaneWidth(0, w, sub), ph = tjPlaneHeight(0, h, sub), cw = tjPlaneWidth(1, w, sub), ch = tjPlaneHeight(1, h, sub);
  static Bytes y, u, v;
  y.resize(pw * ph); u.resize(cw * ch); v.resize(cw * ch);
  unsigned char *planes[3] = {y.data(), u.data(), v.data()};
  int strides[3] = {pw, cw, cw};
  if (tjDecompressToYUVPlanes(reader, jpeg.data(), jpeg.size(), planes, w, strides, h, 0) && tjGetErrorCode(reader) == TJERR_FATAL) return;
  int x0 = (W - w) / 4 * 2, y0 = (H - h) / 4 * 2;
  for (int r = 0; r < h; r++) memcpy(&frame[(y0 + r) * W + x0], &y[r * pw], w);
  for (int r = 0; r < h / 2; r++) {
    size_t at = (y0 / 2 + r) * (W / 2) + x0 / 2;
    memcpy(&frame[W * H + at], &u[r * cw], w / 2);
    memcpy(&frame[W * H * 5 / 4 + at], &v[r * cw], w / 2);
  }
  std::lock_guard<std::mutex> hold(up_lock);
  if (video_sender && film) video_sender->sendVideoFrame((char *) frame.data(), W, H, (int) frame.size(), 0);
}

static void speaker() {  // Zoom gets a part every 20 ms: the screen's, or silence through a pause
  Bytes silence(PART * 2);
  bool running = false;
  auto next = Clock::now();
  while (!stop) {
    next += std::chrono::milliseconds(20);
    std::this_thread::sleep_until(next);
    std::lock_guard<std::mutex> hold(up_lock);
    if (!speak || !audio_sender) continue;
    if (!running && spoken.size() >= RUN_UP) running = true;
    if (spoken.empty()) running = false;
    Bytes part = running ? std::move(spoken.front()) : silence;
    if (running) spoken.pop_front();
    audio_sender->send((char *) part.data(), part.size(), 16000);
  }
}

// ---- Who is shown (main thread): everyone but this screen, up to nine; with more, who speaks takes the last place ----
static unsigned int talking = 0;
// What a finger pinned: one person over all of the picture, or the shared screen without the people beside it. It goes by
// itself when that person or that share does.
static unsigned int pinned_user = 0, pinned_share = 0;
static std::vector<unsigned int> placed;     // who has which place now, and the share before them (0: none)
static unsigned int placed_share = 0;
static std::string named, seated, told_people;
static bool speaker_view = false;            // only who speaks, large, instead of everyone

static unsigned int share_of(IMeetingParticipantsController *people) {  // the share to show, 0 without one
  auto *control = meeting->GetMeetingShareController();
  auto *who = control ? control->GetViewableSharingUserList() : nullptr;
  for (int i = 0; who && i < who->GetCount(); i++) {
    auto *u = people->GetUserByUserID(who->GetItem(i));
    if (u && u->IsMySelf()) continue;
    auto *all = control->GetSharingSourceInfoList(who->GetItem(i));
    for (int k = 0; all && k < all->GetCount(); k++) if (all->GetItem(k).shareSourceID) return all->GetItem(k).shareSourceID;
  }
  return 0;
}

static IUserInfo *user_of(unsigned int id) {
  auto *people = meeting ? meeting->GetMeetingParticipantsController() : nullptr;
  return people && id ? people->GetUserByUserID(id) : nullptr;
}
// Who is there, for the screen's list: a line with whether this screen is a host and the view, then a line a person ("id
// flags name"), who waits outside first. Said when it changed; settle() asks every second, the SDK's events sooner.
enum Flag { MIC = 1, FILMS = 2, HAND = 4, TALKS = 8, HOST = 16, WAITS = 32, PINNED = 64 };
static void who_is_there() {
  auto *all = in_meeting ? meeting->GetMeetingParticipantsController() : nullptr;
  auto *list = all ? all->GetParticipantsList() : nullptr;
  if (!list) return;
  auto *self = all->GetMySelfUser();
  const bool host = self && (self->GetUserRole() == USERROLE_HOST || self->GetUserRole() == USERROLE_COHOST);
  std::string now = std::string(host ? "1" : "0") + (pinned_share ? " share\n" : speaker_view ? " speaker\n" : " all\n");
  auto line = [&](IUserInfo *u, bool waits) {
    int flags = waits ? WAITS : 0;
    if (!waits) {
      if (u->GetAudioJoinType() != AUDIOTYPE_NONE && !u->IsAudioMuted()) flags |= MIC;
      if (u->IsVideoOn()) flags |= FILMS;
      if (u->IsRaiseHand()) flags |= HAND;
      if (u->GetUserID() == talking && (flags & MIC)) flags |= TALKS;
      if (u->GetUserRole() == USERROLE_HOST) flags |= HOST;
      if (u->GetUserID() == pinned_user) flags |= PINNED;
    }
    std::string name = u->GetUserName() ? u->GetUserName() : "";
    for (auto &c : name) if ((unsigned char) c < 32) c = ' ';
    now += std::to_string(u->GetUserID()) + " " + std::to_string(flags) + " " + name + "\n";
  };
  auto *room = meeting->GetMeetingWaitingRoomController();
  auto *outside = host && room ? room->GetWaitingRoomLst() : nullptr;
  for (int i = 0; outside && i < outside->GetCount(); i++) if (auto *u = room->GetWaitingRoomUserInfoByID(outside->GetItem(i))) line(u, true);
  for (int i = 0; i < list->GetCount(); i++) {
    auto *u = all->GetUserByUserID(list->GetItem(i));
    if (u && !u->IsMySelf() && !u->IsInWaitingRoom()) line(u, false);
  }
  if (now != told_people) word('P', told_people = now);
}

static void choose() {
  if (!in_meeting || !listening) return;
  auto *people = meeting->GetMeetingParticipantsController();
  auto *list = people ? people->GetParticipantsList() : nullptr;
  if (!list) return;
  struct Who { unsigned int id; std::string name; bool filmed; };
  std::vector<Who> all;
  for (int i = 0; i < list->GetCount(); i++) {
    auto *u = people->GetUserByUserID(list->GetItem(i));
    if (u && !u->IsMySelf() && !u->IsInWaitingRoom()) all.push_back({u->GetUserID(), u->GetUserName() ? u->GetUserName() : "", u->IsVideoOn()});
  }
  unsigned int share = share_of(people);
  if (pinned_share && share != pinned_share) pinned_share = 0;
  auto pin = std::find_if(all.begin(), all.end(), [](const Who &w) { return w.id == pinned_user; });
  if (pinned_user && pin == all.end()) pinned_user = 0;
  if (pinned_user) { all = {Who(*pin)}; share = 0; }
  if (pinned_share) all.clear();
  if (speaker_view && !pinned_user && !pinned_share && all.size() > 1) {  // beside a shared screen too: only who speaks
    auto one = std::find_if(all.begin(), all.end(), [](const Who &w) { return w.id == talking; });
    all = {Who(one == all.end() ? all[0] : *one)};
  }
  auto speaks = std::find_if(all.begin(), all.end(), [](const Who &w) { return w.id == talking; });
  const int most = share ? mosaic::BESIDE : mosaic::MOST;
  if (speaks - all.begin() >= most && speaks != all.end()) std::iter_swap(speaks, all.begin() + most - 1);
  if ((int) all.size() > most) all.resize(most);
  const bool alone = !share && all.size() == 1;
  std::string now = std::to_string(share) + (pinned_user ? "p" : speaker_view ? "v" : "") + "\n";
  for (auto &w : all) now += std::to_string(w.id) + (w.filmed ? "f" : "-") + (w.id == talking ? "s" : "-") + w.name + "\n";
  if (now == seated) return;
  seated = now;
  placed.clear();
  for (auto &w : all) placed.push_back(w.id);
  placed_share = share;

  // Who had a slot keeps it, so a picture does not start again because somebody else came or went.
  std::vector<Seat> made(all.size());
  bool taken[mosaic::MOST] = {};
  for (size_t i = 0; i < all.size(); i++) {
    made[i].slot = -1;
    for (int k = 0; k < mosaic::MOST; k++) if (all[i].filmed && slots[k].user == all[i].id) { made[i].slot = k; taken[k] = true; }
  }
  for (auto &seat : made) for (int k = 0; seat.slot < 0; k++) if (!taken[k]) { seat.slot = k; taken[k] = true; }
  for (int k = 0; k < mosaic::MOST; k++) if (!taken[k]) slots[k].see(0, ZoomSDKResolution_180P);
  shared.share = true;
  shared.see(share, ZoomSDKResolution_1080P);
  if (share && !shared.user) seated.clear();   // Zoom did not give it yet: again in a second
  const int room = share ? mosaic::STRIP : mosaic::places(all.size())[0].w;
  for (size_t i = 0; i < all.size(); i++) {
    slots[made[i].slot].see(all[i].filmed ? all[i].id : 0, alone ? ZoomSDKResolution_360P : ZoomSDKResolution_180P);
    made[i].filmed = all[i].filmed;
    made[i].speaks = all[i].id == talking;
    made[i].pinned = pinned_user != 0 || speaker_view;
    made[i].name = lettering(all[i].name, all.size() > 4 ? 12 : 14, room - 16);
    made[i].large = lettering(all[i].name, alone ? 34 : all.size() > 4 ? 16 : 20, room - 24);
  }
  if (all.empty() && !share) made.push_back({0, false, false, false, {}, lettering("Zoom", 34, W)});  // nobody else yet
  { std::lock_guard<std::mutex> hold(seats_lock); seats = std::move(made); sharing = share != 0; seating++; }
  auto *who = user_of(talking);
  const std::string name = who && who->GetUserName() ? who->GetUserName() : all.empty() ? "Zoom" : all[0].name;
  if (name != named) word('N', named = name);
}

static void tapped(int x, int y) {
  if (pinned_user || pinned_share) pinned_user = pinned_share = 0;
  else {
    const int at = mosaic::hit(placed.size(), placed_share != 0, x, y), person = placed_share ? at - 1 : at;
    if (at < 0) return;
    if (person < 0) pinned_share = placed.empty() ? 0 : placed_share;      // nobody beside it: it has the picture already
    else if (person < (int) placed.size() && (placed_share || placed.size() > 1)) pinned_user = placed[person];
  }
  choose();
  who_is_there();
}

// What a key of the screen asks. Zoom itself refuses what this screen may not do, and the list says what came of it.
static void deed(const std::string &what, unsigned int who) {
  if (what == "mic") mic_on = who != 0;  // before the meeting too: it is entered as the screen's key stands
  if (!in_meeting) return;
  auto *audio = meeting->GetMeetingAudioController();
  auto *room = meeting->GetMeetingWaitingRoomController();
  auto *all = meeting->GetMeetingParticipantsController();
  if (!audio || !all) return;
  int got = 0;
  if (what == "pin") { pinned_share = 0; pinned_user = pinned_user == who ? 0 : who; }
  else if (what == "all" || what == "speaker") { pinned_user = pinned_share = 0; speaker_view = what == "speaker"; }
  else if (what == "share") { pinned_user = 0; pinned_share = share_of(all); }
  else if (what == "mute" && who) got = audio->MuteAudio(who);           // 0 is everyone to the SDK: only by its own name
  else if (what == "unmute" && who) got = audio->UnMuteAudio(who);       // Zoom asks them
  else if (what == "mute_all") got = audio->MuteAudio(0);
  else if (what == "admit" && room) got = who ? room->AdmitToMeeting(who) : room->AdmitAllToMeeting();
  else if (what == "lower" && who) got = all->LowerHand(who);
  else if (what == "mic") {
    if (auto *self = all->GetMySelfUser()) got = mic_on ? audio->UnMuteAudio(self->GetUserID()) : audio->MuteAudio(self->GetUserID());
    unmuted = !mic_on || got == SDKERR_SUCCESS;                          // not yet: settle() tries again
  }
  if (got) SAY("%s was refused: %d", what.c_str(), got);
  choose();
  who_is_there();
}

struct VideoEvents : IMeetingVideoCtrlEvent {
  void onUserVideoStatusChange(unsigned int, VideoStatus) override { choose(); }
  void onSpotlightedUserListChangeNotification(IList<unsigned int> *) override {}
  void onHostRequestStartVideo(IRequestStartVideoHandler *) override {}
  void onActiveSpeakerVideoUserChanged(unsigned int user) override { take(user); }
  void onActiveVideoUserChanged(unsigned int user) override { take(user); }
  void onHostVideoOrderUpdated(IList<unsigned int> *) override {}
  void onLocalVideoOrderUpdated(IList<unsigned int> *) override {}
  void onFollowHostVideoOrderChanged(bool) override {}
  void onUserVideoQualityChanged(VideoConnectionQuality, unsigned int) override {}
  void onVideoAlphaChannelStatusChanged(bool) override {}
  void onCameraControlRequestReceived(unsigned int, CameraControlRequestType, ICameraControlRequestHandler *) override {}
  void onCameraControlRequestResult(unsigned int, CameraControlRequestResult) override {}
  void take(unsigned int user) { auto *u = user_of(user); if (u && !u->IsMySelf()) { talking = user; choose(); who_is_there(); } }
} video_events;

struct Reminders : IMeetingReminderEvent {  // only said: agreeing to anything is the person's
  void onReminderNotify(IMeetingReminderContent *c, IMeetingReminderHandler *) override {
    SAY("notice of Zoom, type %d: %s", (int) c->GetType(), c->GetTitle() ? c->GetTitle() : ""); }
  void onEnableReminderNotify(IMeetingReminderContent *, IMeetingEnableReminderHandler *) override {}
} reminders;

static gboolean settle(gpointer) {  // once a second: what the meeting did not allow yet
  if (!in_meeting) return TRUE;
  auto *people = meeting->GetMeetingParticipantsController();
  auto *list = people ? people->GetParticipantsList() : nullptr;
  unsigned int self = 0;
  for (int i = 0; list && i < list->GetCount(); i++) { auto *u = people->GetUserByUserID(list->GetItem(i)); if (u && u->IsMySelf()) self = u->GetUserID(); }
  if (!self) return TRUE;
  if (!listening) {
    auto *rec = meeting->GetMeetingRecordingController();
    static int said = -1;
    int got = rec ? rec->CanStartRawRecording() : SDKERR_UNINITIALIZE;
    if (got == SDKERR_SUCCESS) got = rec->StartRawRecording();
    if (got == SDKERR_SUCCESS && GetAudioRawdataHelper()->subscribe(&sound) == SDKERR_SUCCESS) { listening = true; if (!told_live) { told_live = true; word('L', ""); } }
    else {
      if (got != said) SAY("the media are not open yet: %d", said = got);
      // The meeting was started elsewhere, so its host is there and has to allow it: Zoom asks them, and the picture says so.
      static int waited = 0;
      if (got != SDKERR_NO_PERMISSION) waited = 0;
      else if (waited++ == 2) {               // a host's own rights may take a moment
        SAY("asking the host: %d", (int) rec->RequestLocalRecordingPrivilege());
        std::vector<Seat> note;
        note.push_back({0, false, false, false, {}, lettering("Allow Home screen in Zoom", 30, W - 40)});
        { std::lock_guard<std::mutex> hold(seats_lock); seats = std::move(note); seating++; }
        if (!told_live) { told_live = true; word('L', ""); }
      }
    }
  }
  if (!unmuted && mic_on) unmuted = meeting->GetMeetingAudioController()->UnMuteAudio(self) == SDKERR_SUCCESS;
  if (want_camera != camera_on) {
    auto *video = meeting->GetMeetingVideoController();
    if ((want_camera ? video->UnmuteVideo() : video->MuteVideo()) == SDKERR_SUCCESS) camera_on = want_camera;
  }
  choose();
  who_is_there();
  return TRUE;
}

struct Meeting : IMeetingServiceEvent {
  void onMeetingStatusChanged(MeetingStatus s, int r) override {
    SAY("meeting status %d, result %d", (int) s, r);
    if (s == MEETING_STATUS_INMEETING && !in_meeting) {
      in_meeting = true;
      GetRawdataVideoSourceHelper()->setExternalVideoSource(&cam, FrameDataFormat_I420_FULL);
      GetAudioRawdataHelper()->setExternalAudioSource(&mic);  // before the sound is joined, or it never sends
      meeting->GetMeetingAudioController()->JoinVoip();
      meeting->GetMeetingVideoController()->SetEvent(&video_events);
    }
    if (s == MEETING_STATUS_FAILED) finish("failed " + std::to_string(r));
    if (s == MEETING_STATUS_ENDED) finish("ended");
  }
  void onMeetingStatisticsWarningNotification(StatisticsWarningType) override {}
  void onMeetingParameterNotification(const MeetingParameter *) override {}
  void onSuspendParticipantsActivities() override {}
  void onAICompanionActiveChangeNotice(bool) override {}
  void onMeetingTopicChanged(const zchar_t *) override {}
  void onMeetingFullToWatchLiveStream(const zchar_t *) override {}
  void onUserNetworkStatusChanged(MeetingComponentType, ConnectionQuality, unsigned int, bool) override {}
} events;

struct Auth : IAuthServiceEvent {
  void onAuthenticationReturn(AuthResult r) override {
    if (r != AUTHRET_SUCCESS) return finish("not signed in " + std::to_string((int) r));
    if (number.empty()) return finish("signed in");   // only asked whether it can (setup.py)
    if (CreateMeetingService(&meeting) != SDKERR_SUCCESS) return finish("no meeting service");
    meeting->SetEvent(&events);
    if (auto *c = meeting->GetMeetingReminderController()) c->SetEvent(&reminders);
    StartParam p;
    p.userType = SDK_UT_WITHOUT_LOGIN;
    auto &j = p.param.withoutloginStart;
    j.meetingNumber = std::stoull(number); j.userName = "Home screen"; j.userZAK = zak.c_str(); j.zoomuserType = ZoomUserType_APIUSER;
    j.isVideoOff = true; j.eAudioRawdataSamplingRate = AudioRawdataSamplingRate_32K;
    int e = meeting->Start(p);
    if (e != SDKERR_SUCCESS) finish("not started " + std::to_string(e));
  }
  void onLoginReturnWithReason(LOGINSTATUS, IAccountInfo *, LoginFailReason) override {}
  void onLogout() override {}
  void onZoomIdentityExpired() override {}
  void onZoomAuthIdentityExpired() override {}
} auth_events;

static gboolean begin(gpointer) {
  InitParam init;
  init.strWebDomain = "https://zoom.us"; init.emLanguageID = LANGUAGE_English;
  init.rawdataOpts.audioRawdataMemoryMode = init.rawdataOpts.videoRawdataMemoryMode = ZoomSDKRawDataMemoryModeHeap;
  IAuthService *auth = nullptr;
  if (InitSDK(init) != SDKERR_SUCCESS || CreateAuthService(&auth) != SDKERR_SUCCESS) { finish("the SDK does not start"); return FALSE; }
  auth->SetEvent(&auth_events);
  AuthContext context;
  context.jwt_token = jwt.c_str();
  if (auth->SDKAuth(context) != SDKERR_SUCCESS) finish("not signed in");
  g_timeout_add_seconds(1, settle, nullptr);
  return FALSE;
}
static gboolean leave(gpointer) {
  if (!meeting || !in_meeting) { finish("left"); return FALSE; }
  meeting->Leave(LEAVE_MEETING);
  g_timeout_add_seconds(5, [](gpointer) -> gboolean { finish("left"); return FALSE; }, nullptr);
  return FALSE;
}

static bool get(uint8_t *data, size_t n) {
  while (n) { ssize_t did = read(0, data, n); if (did <= 0) return false; data += did; n -= did; }
  return true;
}
static void reader() {
  tjhandle opener = tjInitDecompress();
  uint8_t head[5];
  while (get(head, 5)) {
    uint32_t n = (uint32_t) head[1] << 24 | head[2] << 16 | head[3] << 8 | head[4];
    if (n > 1024 * 1024) break;
    Bytes data(n);
    if (!get(data.data(), n)) break;
    if (head[0] == 'S') {
      std::istringstream lines(std::string(data.begin(), data.end()));
      std::getline(lines, jwt); std::getline(lines, zak); std::getline(lines, number); std::getline(lines, passcode);
      if (number.size() > 12 || number.find_first_not_of("0123456789") != std::string::npos) break;
      g_idle_add(begin, nullptr);
    } else if (head[0] == 'C') {
      g_idle_add([](gpointer on) -> gboolean { want_camera = on != nullptr; settle(nullptr); return FALSE; }, n && data[0] == '1' ? GINT_TO_POINTER(1) : nullptr);
    } else if (head[0] == 'T') {
      int x = 0, y = 0;
      if (sscanf(std::string(data.begin(), data.end()).c_str(), "%d %d", &x, &y) == 2 && x >= 0 && y >= 0 && x < 1000 && y < 1000)
        g_idle_add([](gpointer at) -> gboolean { const int n = GPOINTER_TO_INT(at); tapped(n / 1000, n % 1000); return FALSE; }, GINT_TO_POINTER(x * 1000 + y));
    } else if (head[0] == 'D') {
      struct Deed { std::string what; unsigned int who = 0; };
      auto *asked = new Deed;
      std::istringstream(std::string(data.begin(), data.end())) >> asked->what >> asked->who;
      g_idle_add([](gpointer d) -> gboolean { auto *it = (Deed *) d; deed(it->what, it->who); delete it; return FALSE; }, asked);
    } else if (head[0] == 'Q') {
      break;
    } else if (head[0] == '1') {
      film_jpeg(opener, data);
    } else if (head[0] == '2' && n == PART * 2) {
      std::lock_guard<std::mutex> hold(up_lock);
      spoken.push_back(std::move(data));
      if (spoken.size() > VOICE_MOST / 2) spoken.pop_front();
    }
  }
  g_idle_add(leave, nullptr);  // told to, or bridge.py is gone
}

int main() {
  pipe_out = dup(1);
  dup2(2, 1);                  // the SDK prints on stdout: that goes to the log, never between the messages
  loop = g_main_loop_new(nullptr, FALSE);
  std::thread w(writer), e(encoder), s(speaker);
  std::thread(reader).detach();
  g_main_loop_run(loop);
  stop = true;
  out_ready.notify_all();
  w.join(); e.join(); s.join();
  _exit(0);                    // the SDK's own way down hangs without a desktop
}
