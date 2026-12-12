// ZERO-G PLAYER: plays 16/24/32-bit PCM and 32-bit float .wav files from ux0:data/zerog_player/<folder>/ with an XMB-style browser and a
// retrofuturistic visualizer. A normal app (no background playback). Design: docs/superpowers/specs/2026-12-05-wav-player-design.md
//
// Menu:        left/right = column, up/down = row, Cross = play, Select-less. Hold Circle 1 s = quit.
// Now playing: Cross/Start = pause, L/R = previous/next, d-pad left/right = seek -/+10 s, Triangle = scene, Square = sound check, Circle = back.
//
// Threads: reader (file -> decode -> resample -> dither -> ring), audio (ring -> sceAudioOutOutput), draw (UI, FFT). The audio thread never waits on drawing.
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/rtc.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/zgui.h"
#include "../common/ui_vita2d.h"
#include "playerui.h"
#include "../common/vitanav.h"
#include "zerog/fastscroll.h"
#include "zerog/analyzer.h"
#include "zerog/cover.h"
#include "zerog/dither.h"
#include "zerog/library.h"
#include "zerog/palette.h"
#include "zerog/playq.h"
#include "zerog/pluginstatus.h"
#include "zerog/resample.h"
#include "zerog/dsp.h"
#include "zerog/vis.h"
#include "zerog/wav.h"
#include "zerog/xmb.h"

namespace pal = zerog::pal;
namespace wav = zerog::wav;
namespace play = zerog::play;
namespace vis = zerog::vis;

static const char* kRoot = "ux0:data/zerog_player";
static const char* kRecent = "ux0:data/zerog_player/recent.txt";
static const char* kPluginStatus = "ux0:data/vitacontrol_status.txt";   // written by the VitaControl boot guard (vita/controller)
static const uint32_t kOutRate = 48000;

// ---------- shared state ----------
static zerog::lib::Library gLib;
static std::vector<wav::Info> gInfo;                 // parallel to library entries
static play::Ring gRing, gVizRing;
static play::Transport gTp;
static std::atomic<bool> gQuit{false};

// Requests from the UI to the reader thread (one at a time; the UI waits for the ack before sending another).
enum ReqKind { ReqNone = 0, ReqPlay, ReqNext, ReqPrev, ReqSeek, ReqRepeat, ReqShuffle, ReqEnqueue, ReqClearQueue };
struct Req { ReqKind kind = ReqNone; std::vector<int> list; int start = 0; float seconds = 0.f; int arg = 0; };
static Req gReq;
static std::atomic<unsigned> gReqSeq{0}, gReqAck{0};

// Where each track started in the output stream, so the UI can show the elapsed time. Written by the reader, read by the UI.
struct Start { uint64_t frame; int track; uint64_t offset; };
static Start gStarts[16];
static std::atomic<unsigned> gStartCount{0};
static std::atomic<bool> gStopped{true};             // nothing queued (end of list or nothing chosen yet)
static std::atomic<bool> gWantPlay{false};
static std::atomic<int> gLoadError{0};
static std::atomic<int> gQLen{0};                    // tracks waiting in the play queue ("up next")

// ---------- helpers ----------
static std::string readFile(const char* path, size_t maxBytes) {
  std::string s; SceUID f = sceIoOpen(path, SCE_O_RDONLY, 0); if (f < 0) return s;
  char buf[512]; int n; while (s.size() < maxBytes && (n = sceIoRead(f, buf, sizeof buf)) > 0) s.append(buf, size_t(n));
  sceIoClose(f); return s;
}
static void writeFile(const char* path, const std::string& data) {
  SceUID f = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666); if (f < 0) return; sceIoWrite(f, data.data(), data.size()); sceIoClose(f);
}
// ---------- album cover: a .jpg in the track's folder (rules and size limits: include/zerog/cover.h) ----------
static vita2d_texture* gCover = nullptr; static std::string gCoverPath, gCoverNote;
static void updateCover(const std::string& trackPath) {
  const std::string dir = zerog::cover::dirOf(trackPath);
  std::vector<std::string> files; SceUID d = sceIoDopen(dir.c_str());
  if (d >= 0) { SceIoDirent e; memset(&e, 0, sizeof e); while (sceIoDread(d, &e) > 0 && files.size() < 2000) { if (!SCE_S_ISDIR(e.d_stat.st_mode)) files.push_back(e.d_name); memset(&e, 0, sizeof e); } sceIoDclose(d); }
  const std::string pick = zerog::cover::pick(files, trackPath), path = pick.empty() ? std::string() : dir + "/" + pick;
  if (path == gCoverPath) return;   // same picture as the last track (the usual case inside one album): keep the loaded texture
  if (gCover) { vita2d_wait_rendering_done(); vita2d_free_texture(gCover); gCover = nullptr; }
  gCoverPath = path; gCoverNote.clear();
  if (path.empty()) return;
  const std::string head = readFile(path.c_str(), 262144); int w = 0, h = 0;
  if (!zerog::cover::jpegSize(reinterpret_cast<const uint8_t*>(head.data()), head.size(), w, h)) { gCoverNote = "cover.jpg is not a readable JPEG"; return; }
  if (!zerog::cover::sizeOk(w, h)) { gCoverNote = "cover too large: max 2048 px side, 4 megapixels"; return; }
  gCover = vita2d_load_JPEG_file(path.c_str());
  if (!gCover) gCoverNote = "cover could not be decoded (CMYK JPEG?)";
}
static void scanDir(const std::string& dir, int depth, int& count, void (*progress)(int)) {
  SceUID d = sceIoDopen(dir.c_str()); if (d < 0) return;
  SceIoDirent e; memset(&e, 0, sizeof e); std::vector<std::string> subs;
  while (sceIoDread(d, &e) > 0) {
    const std::string name = e.d_name, full = dir + "/" + name;
    if (SCE_S_ISDIR(e.d_stat.st_mode)) { if (depth < 3) subs.push_back(full); }
    else if (zerog::lib::isWav(name)) {
      wav::Info in; in.ok = false;
      SceUID f = sceIoOpen(full.c_str(), SCE_O_RDONLY, 0);
      if (f >= 0) {
        const SceOff sz = sceIoLseek(f, 0, SCE_SEEK_END); sceIoLseek(f, 0, SCE_SEEK_SET);
        static uint8_t head[16384]; const int n = sceIoRead(f, head, sizeof head); sceIoClose(f);
        if (n > 0) in = wav::parse(head, size_t(n), uint64_t(sz));
      }
      const uint32_t secs = (in.ok && in.sampleRate) ? uint32_t(in.frames / in.sampleRate) : 0;
      gLib.add(full, in.ok ? in.title : "", secs); gInfo.push_back(in);
      if ((++count & 7) == 0 && progress) progress(count);
    }
    memset(&e, 0, sizeof e);
  }
  sceIoDclose(d);
  for (const std::string& s : subs) scanDir(s, depth + 1, count, progress);
}

// ---------- audio thread ----------
static int audioMain(SceSize, void*) {
  const int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, int(kOutRate), SCE_AUDIO_OUT_MODE_STEREO);
  if (port < 0) return -1;
  static int16_t buf[256 * 2];
  while (!gQuit.load(std::memory_order_acquire)) { gTp.render(buf, 256); sceAudioOutOutput(port, buf); gVizRing.write(buf, 256); }
  sceAudioOutReleasePort(port); return 0;
}

// ---------- reader thread ----------
static bool flushes(ReqKind k) { return k == ReqPlay || k == ReqNext || k == ReqPrev || k == ReqSeek; }
struct Reader {
  SceUID file = -1; int entry = -1; wav::Info info; zerog::resample::Polyphase rs; zerog::dither::Tpdf dith;
  // Loud masters clip after 44.1 -> 48 kHz resampling: the new samples land between the old ones and overshoot full scale
  // (measured on a limited, bass-heavy test master: +0.95 dBFS, 8 % of samples over). A lookahead limiter with a -0.3 dBFS ceiling
  // catches only those overs; below the ceiling it does nothing. 1.5 ms of delay, runs on this reader thread.
  zerog::Limiter lim{48000.f, -0.3f, 60.f, 1.5f};
  uint64_t written = 0;                       // output frames written to the ring since the last flush
  play::Queue queue; std::vector<int> list;   // list holds library entry indices; queue holds positions in it
  bool eof = true; int skips = 0;
  std::vector<int> userQ;                     // the play queue: library entry indices, played before the rest of the list, in this order
  std::vector<uint8_t> raw; std::vector<float> in, out; std::vector<int16_t> pcm;

  void closeFile() { if (file >= 0) sceIoClose(file); file = -1; }
  void recordStart(int track, uint64_t offset) { const unsigned n = gStartCount.load(std::memory_order_relaxed); gStarts[n & 15] = Start{written, track, offset}; gStartCount.store(n + 1, std::memory_order_release); gTp.pushBoundary(written, track); }
  bool openEntry(int e, uint64_t startFrame) {
    closeFile(); entry = e; info = gInfo[size_t(e)]; if (!info.ok) return false;
    file = sceIoOpen(gLib.entry(e).path.c_str(), SCE_O_RDONLY, 0); if (file < 0) return false;
    if (startFrame >= info.frames) startFrame = 0;
    sceIoLseek(file, SceOff(info.dataOffset + startFrame * info.blockAlign), SCE_SEEK_SET);
    remaining = info.frames - startFrame; rs.init(info.sampleRate, kOutRate); eof = false;
    recordStart(e, startFrame * kOutRate / info.sampleRate); return true;
  }
  uint64_t remaining = 0;
  // Finds the next playable track starting from queue position p (skipping unsupported files). Returns false at the end of the list.
  bool openCurrent(uint64_t startFrame) {
    for (int tries = 0; tries < int(list.size()) + 1; ++tries) {
      const int pos = queue.current(); if (pos < 0) return false;
      if (openEntry(list[size_t(pos)], startFrame)) return true;
      startFrame = 0; if (queue.next() < 0) return false;
    }
    return false;
  }
  // Plays the next queued track (skipping unreadable ones). The queue is the user's own "up next" list; it is played before the normal order continues.
  bool takeQueued() {
    while (!userQ.empty()) { const int e = userQ.front(); userQ.erase(userQ.begin()); gQLen.store(int(userQ.size())); if (e >= 0 && e < int(gInfo.size()) && openEntry(e, 0)) return true; }
    return false;
  }
  // Moves on after a track ends or Next is pressed: the queue first, then the list. Closes the file and returns false at the end.
  bool advance() {
    if (takeQueued()) return true;
    if (queue.next() < 0 || !openCurrent(0)) { closeFile(); return false; }
    return true;
  }
  void flushAll() {
    lim.reset();   // no delayed samples from the old position leak into the new one
    gTp.stopFade(); for (int i = 0; i < 200 && !gTp.silent(); ++i) sceKernelDelayThread(1000);
    // The audio thread does the flush (it owns the ring's read index and the boundary tail). If it is not running, flush directly.
    gTp.requestFlush(); for (int i = 0; i < 200 && gTp.flushPending(); ++i) sceKernelDelayThread(1000);
    if (gTp.flushPending()) gTp.flush();
    // Boundaries and starts are in absolute played frames, and played frames keep counting across a flush: new audio starts where playback stands now.
    written = gTp.framesPlayed(); gStartCount.store(0, std::memory_order_release);
  }
  void startPlayback(bool play_) { if (play_) gTp.play(); gWantPlay.store(play_); }
  void handle() {
    const unsigned seq = gReqSeq.load(std::memory_order_acquire); if (seq == gReqAck.load()) return;
    const Req r = gReq;   // copy, then ack
    switch (r.kind) {
      case ReqPlay: list = r.list; queue.set(int(list.size()), r.start); flushAll(); gStopped = list.empty() || !openCurrent(0); if (!gStopped) startPlayback(true); break;
      case ReqNext: case ReqPrev: {
        if (list.empty() && userQ.empty()) break;
        const bool wasPlaying = gWantPlay.load();
        if (r.kind == ReqNext) { flushAll(); gStopped = !advance(); if (!gStopped) startPlayback(wasPlaying); break; }
        const bool restart = r.seconds > 3.f;   // like a CD player: past 3 s, previous restarts the track
        const int m = restart ? queue.current() : queue.prev();
        flushAll();
        if (m < 0) { gStopped = true; closeFile(); break; }
        gStopped = restart && file >= 0 && !list.empty() ? !openEntry(entry, 0) : !openCurrent(0);
        if (!gStopped) startPlayback(wasPlaying);
        break; }
      case ReqSeek: {
        if (file < 0 || !info.ok) break;
        const bool wasPlaying = gWantPlay.load(); const unsigned n = gStartCount.load(); uint64_t cur = 0;
        if (n) { const Start& s = gStarts[(n - 1) & 15]; const uint64_t pl = gTp.framesPlayed(); cur = (pl > s.frame ? pl - s.frame : 0) + s.offset; }
        double tgt = double(cur) / kOutRate + double(r.seconds); if (tgt < 0) tgt = 0; const uint64_t fr = uint64_t(tgt * info.sampleRate);
        flushAll(); if (fr >= info.frames) { gStopped = !advance(); } else gStopped = !openEntry(entry, fr);
        if (!gStopped) startPlayback(wasPlaying);
        break; }
      case ReqRepeat: queue.setRepeat(play::Repeat(r.arg)); break;
      case ReqShuffle: queue.setShuffle(r.arg != 0, r.start > 0 ? uint32_t(r.start) : 12345u); break;
      case ReqEnqueue:
        if (r.arg >= 0 && r.arg < int(gInfo.size())) { if (r.start) userQ.insert(userQ.begin(), r.arg); else userQ.push_back(r.arg); if (userQ.size() > 500) userQ.pop_back(); gQLen.store(int(userQ.size())); }
        if (file < 0 && gStopped.load()) { flushAll(); gStopped = !takeQueued(); if (!gStopped) startPlayback(true); }   // nothing is playing: start the queue now
        break;
      case ReqClearQueue: userQ.clear(); gQLen.store(0); break;
      default: break;
    }
    gReqAck.store(seq, std::memory_order_release);
  }
  void pump() {
    if (eof || file < 0) { sceKernelDelayThread(8000); return; }
    if (gRing.writable() < 16384) { sceKernelDelayThread(4000); return; }
    const size_t want = size_t(std::min<uint64_t>(remaining, 4096)); size_t got = 0;
    if (want) { raw.resize(want * info.blockAlign); const int n = sceIoRead(file, raw.data(), SceSize(raw.size())); got = n > 0 ? size_t(n) / info.blockAlign : 0; }
    if (got == 0 || remaining == 0) { finishTrack(); return; }
    remaining -= got; in.resize(got * 2); wav::decode(info, raw.data(), got, in.data());
    out.resize(rs.outCapacityFor(got) * 2 + 16); const size_t no = rs.process(in.data(), got, out.data(), out.size() / 2); emit(no);
  }
  void emit(size_t frames) {
    for (size_t i = 0; i < frames; ++i) lim.process(out[2 * i], out[2 * i + 1]);
    pcm.resize(frames * 2); dith.toInt16(out.data(), pcm.data(), frames * 2);
    size_t done = 0; while (done < frames && !gQuit.load()) { const size_t w = gRing.write(pcm.data() + done * 2, frames - done); done += w; written += w; if (w == 0) sceKernelDelayThread(3000); if (gReqSeq.load() != gReqAck.load() && flushes(gReq.kind)) return; }   // only a request that flushes may drop this audio (repeat/shuffle must not)
  }
  void finishTrack() {
    out.resize(std::max<size_t>(out.size(), 4096)); const size_t n = rs.flush(out.data(), out.size() / 2); emit(n); eof = true;
    if (!advance()) gStopped = true;
  }
};
static int readerMain(SceSize, void*) { static Reader r; while (!gQuit.load(std::memory_order_acquire)) { r.handle(); r.pump(); } r.closeFile(); return 0; }

// ---------- UI ----------
static std::string fmtTime(uint32_t s) { char b[16]; snprintf(b, sizeof b, "%u:%02u", s / 60, s % 60); return b; }
static std::string tagFor(const wav::Info& i) {
  if (!i.ok) return "unsupported";
  char b[32];
  if (i.sampleRate % 1000 == 0) snprintf(b, sizeof b, "%uk/%u%s", i.sampleRate / 1000, i.bits, i.isFloat ? "f" : ""); else snprintf(b, sizeof b, "%.1fk/%u%s", i.sampleRate / 1000.0, i.bits, i.isFloat ? "f" : "");
  return b;
}
static void drawPrims(const vis::PrimList& l) {
  for (int i = 0; i < l.size(); ++i) {
    const vis::Prim& p = l.at(i);
    switch (p.kind) {
      case vis::Line: vita2d_draw_line(p.x0, p.y0, p.x1, p.y1, p.col); break;
      case vis::Rect: vita2d_draw_rectangle(p.x0, p.y0, p.x1 - p.x0, p.y1 - p.y0, p.col); break;
      case vis::Disc: vita2d_draw_fill_circle(p.x0, p.y0, p.x1, p.col); break;
      case vis::Ring: {
        const int seg = p.x1 < 120.f ? 24 : 40; const int passes = p.y1 > 2.5f ? 2 : 1; float px = 0, py = 0;
        for (int k = 0; k < passes; ++k) { const float r = p.x1 + float(k); for (int s = 0; s <= seg; ++s) { const float a = 6.2831853f * float(s) / float(seg), x = p.x0 + std::cos(a) * r, y = p.y0 + std::sin(a) * r; if (s) vita2d_draw_line(px, py, x, y, p.col); px = x; py = y; } }
        break; }
    }
  }
}
static void drawRibbons(float t) {
  for (int k = 0; k < 4; ++k) {
    float px = 0, py = 0; const uint32_t c = pal::withAlpha(k & 1 ? pal::amethyst : pal::sapphire, 0.22f);
    for (int s = 0; s <= 32; ++s) { const float x = 960.f * float(s) / 32.f, y = 300.f + float(k) * 34.f + 40.f * std::sin(x * 0.006f + t * (0.25f + 0.07f * float(k)) + float(k)); if (s) vita2d_draw_line(px, py, x, y, c); px = x; py = y; }
  }
}

// Flight recorder. If the app ever hangs the Vita, the last line of player_trace.txt shows what it was doing in the last second
// (the previous run's file is kept as player_trace_prev.txt). One short line a second, written and closed each time so it survives a power-off.
static const char* kTrace = "ux0:data/zerog_player/player_trace.txt";
static void traceLine(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void traceLine(const char* fmt, ...) {
  char b[256]; va_list ap; va_start(ap, fmt); const int n = vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
  if (n <= 0) return;
  SceUID f = sceIoOpen(kTrace, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666); if (f < 0) return;
  sceIoWrite(f, b, size_t(n < int(sizeof b) ? n : int(sizeof b) - 1)); sceIoClose(f);
}

int main(int, char**) {
  sceIoMkdir("ux0:data", 0777); sceIoMkdir(kRoot, 0777);
  sceIoRemove("ux0:data/zerog_player/player_trace_prev.txt"); sceIoRename(kTrace, "ux0:data/zerog_player/player_trace_prev.txt");
  vita2d_init_advanced(4 * 1024 * 1024); vita2d_set_clear_color(pal::graphite); vita2d_pgf* font = vita2d_load_default_pgf(); zgui::loadTheme();   // 4 MB draw pool (default 1 MB): the visualizer issues thousands of draws a frame
  zgnav::init();
  gLib.setRoot(kRoot);
  { static vita2d_pgf* f = font; static void (*prog)(int) = [](int n) { (void)n; vita2d_start_drawing(); vita2d_clear_screen(); vita2d_pgf_draw_textf(f, 340, 272, pal::text, 1.1f, "Reading library... %d files", n); vita2d_end_drawing(); vita2d_wait_rendering_done(); vita2d_swap_buffers(); };
    int count = 0; scanDir(kRoot, 0, count, prog); }
  gLib.finalize(); gLib.loadRecent(readFile(kRecent, 1 << 16));
  traceLine("start entries=%d heap_used=%d\n", int(gInfo.size()), mallinfo().uordblks);
  gRing.init(1 << 15); gVizRing.init(1 << 13); gTp.attach(&gRing);
  SceUID audioThread = sceKernelCreateThread("zerog_player_audio", audioMain, 0x10000100, 0x4000, 0, 0, nullptr); if (audioThread >= 0) sceKernelStartThread(audioThread, 0, nullptr);
  SceUID readerThread = sceKernelCreateThread("zerog_player_read", readerMain, 0x10000100, 0x10000, 0, 0, nullptr); if (readerThread >= 0) sceKernelStartThread(readerThread, 0, nullptr);

  zerog::xmb::Menu menu; const int libCols = gLib.categoryCount(), settingsCol = libCols;
  auto counts = [&] { std::vector<int> c; for (int i = 0; i < libCols; ++i) c.push_back(int(gLib.items(i).size())); c.push_back(6); return c; };
  menu.setColumns(counts()); menu.select(gLib.items(0).empty() ? 1 : 0, 0);
  static zerog::analyze::Analyzer an; an.init(float(kOutRate)); vis::Synthwave sw; vis::Tunnel tu; vis::Console cn; vis::LedFade leds; static vis::PrimList prims;   // ~85 KB: static, not on the main stack
  std::string toast; float toastT = 0.f; if (audioThread < 0 || readerThread < 0) { char eb[96]; snprintf(eb, sizeof eb, "thread start failed (audio 0x%08X, reader 0x%08X)", (unsigned)audioThread, (unsigned)readerThread); toast = eb; toastT = 30.f; } bool nowPlaying = false, overlay = false; int scene = 2, repeat = 0; bool shuffle = false, paused = false; float t = 0.f, quitHold = 0.f, pluginTimer = 0.f; std::string pluginLine;
  zerog::FastScroll fastNav; unsigned prevButtons = 0; float holdTimer[4] = {0, 0, 0, 0}; int shownTrack = -2; uint64_t lastTick = sceKernelGetProcessTimeWide();
  uint64_t traceAt = 0, traceFrames = 0; float traceMaxDt = 0.f;
  while (!gQuit.load()) {
    const uint64_t now = sceKernelGetProcessTimeWide(); float dt = float(now - lastTick) / 1e6f; lastTick = now; if (dt > traceMaxDt) traceMaxDt = dt; if (dt > 0.1f) dt = 0.1f; t += dt;
    ++traceFrames;
    if (now - traceAt >= 1000000) {   // before this frame's work, so the last line names the state the hang started in
      traceAt = now;
      traceLine("t=%.0f frames=%llu max_dt_ms=%.0f scene=%d playing=%d paused=%d col=%d row=%d track=%d ring_free=%u stopped=%d req=%u/%u heap_used=%d\n", double(now) / 1e6, (unsigned long long)traceFrames, traceMaxDt * 1e3f, scene, nowPlaying ? 1 : 0, paused ? 1 : 0, menu.col(), menu.row(), gTp.currentTrack(), unsigned(gRing.writable()), gStopped.load() ? 1 : 0, gReqSeq.load(), gReqAck.load(), mallinfo().uordblks);
      traceFrames = 0; traceMaxDt = 0.f;
    }
    pluginTimer -= dt; if (pluginTimer <= 0.f) { pluginTimer = 5.f; SceRtcTick rt; const unsigned long long nowUs = sceRtcGetCurrentTick(&rt) >= 0 ? rt.tick : 0ull; pluginLine = zerog::plugin::describe(zerog::plugin::classify(readFile(kPluginStatus, 400), nowUs, double(sceKernelGetSystemTimeWide()) / 1e6)); }
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1);
    const unsigned down = pad.buttons & ~prevButtons; prevButtons = pad.buttons;
    static zgnav::Glue gnav; zerog::nav::Opts navOpts; navOpts.quitCombo = false; const zerog::nav::Out nv = gnav.update(pad, dt, navOpts);   // L/R and taps on a pad's edge: previous/next; sticks scroll; tap the middle: play/pause
    auto rep = [&](unsigned mask, int idx) { if (!(pad.buttons & mask)) { holdTimer[idx] = 0; return false; } if (down & mask) { holdTimer[idx] = -0.35f; return true; } holdTimer[idx] += dt; if (holdTimer[idx] >= 0.07f) { holdTimer[idx] = 0; return true; } return false; };
    const bool ready = gReqSeq.load() == gReqAck.load();
    // One request per frame, and only once the reader has copied the previous one: gReq holds a vector, so writing it while the reader copies corrupts the heap.
    bool sentThisFrame = false;
    auto send = [&](Req r) { if (sentThisFrame || gReqSeq.load(std::memory_order_acquire) != gReqAck.load(std::memory_order_acquire)) return; gReq = r; gReqSeq.fetch_add(1, std::memory_order_release); sentThisFrame = true; };

    // transport state for display
    const int curEntry = gStopped.load() ? -1 : gTp.currentTrack(); float elapsed = 0.f;
    { const unsigned n = gStartCount.load(std::memory_order_acquire); const uint64_t pl = gTp.framesPlayed(); for (unsigned i = n > 16 ? n - 16 : 0; i < n; ++i) { const Start& s = gStarts[i & 15]; if (s.frame <= pl) elapsed = float(double(pl - s.frame + s.offset) / kOutRate); } }
    if (curEntry != shownTrack && curEntry >= 0) updateCover(gLib.entry(curEntry).path);
    if (curEntry != shownTrack) { shownTrack = curEntry; if (curEntry >= 0) leds.set(wav::ledFor(gInfo[size_t(curEntry)])); else leds.set(wav::LedPair()); }
    if (gStopped.load() && nowPlaying && ready && gTp.silent()) nowPlaying = false;

    if (!nowPlaying) {
      int dx = 0, dy = 0; if (rep(SCE_CTRL_RIGHT, 0)) dx = 1; if (rep(SCE_CTRL_LEFT, 2)) dx = -1; if (nv.page) dx = nv.page;   // separate repeat timers for Left and Right (a shared one let Left repeat after 70 ms); L/R and taps move between the lists
      const int dm = nv.scroll;   // d-pad accelerates while held; the sticks scroll too
      menu.step(dt, dx, 0); for (int k = dm < 0 ? -dm : dm; k > 0; --k) menu.step(0.f, 0, dm < 0 ? -1 : 1); (void)dy;
      if ((down & SCE_CTRL_CROSS) && menu.row() >= 0) {
        if (menu.col() == settingsCol) {
          switch (menu.row()) { case 0: repeat = (repeat + 1) % 3; { Req r; r.kind = ReqRepeat; r.arg = repeat; send(r); } break;
            case 1: shuffle = !shuffle; { Req r; r.kind = ReqShuffle; r.arg = shuffle; r.start = int((sceKernelGetProcessTimeWide() & 0x7fffffffu) | 1u); send(r); } break;
            case 2: break;   // rescan needs a restart in this version
            case 3: pluginTimer = 0.f; break;   // check the controller plugin again
            case 5: { Req r; r.kind = ReqClearQueue; send(r); toast = "Queue cleared"; toastT = 2.5f; } break;
            default: break; }
        } else { Req r; r.kind = ReqPlay; r.list = gLib.items(menu.col()); r.start = menu.row(); if (!r.list.empty()) { const int e = r.list[size_t(r.start)]; gLib.touchRecent(e); writeFile(kRecent, gLib.recentText()); menu.setCount(0, int(gLib.items(0).size())); send(r); nowPlaying = true; paused = false; } }
      }
      if (menu.col() != settingsCol && menu.row() >= 0 && ready && (down & (SCE_CTRL_SQUARE | SCE_CTRL_TRIANGLE))) {   // square: play next, triangle: add to the end of the queue
        const std::vector<int>& its = gLib.items(menu.col());
        if (menu.row() < int(its.size())) { Req r; r.kind = ReqEnqueue; r.arg = its[size_t(menu.row())]; r.start = (down & SCE_CTRL_SQUARE) ? 1 : 0; send(r);
          toast = std::string((down & SCE_CTRL_SQUARE) ? "Plays next: " : "Queued: ") + gLib.entry(r.arg).title; toastT = 2.5f; }
      }
      if (((down & SCE_CTRL_START) || nv.tapMid) && !gStopped.load()) nowPlaying = true;
      if (pad.buttons & SCE_CTRL_CIRCLE) { quitHold += dt; if (quitHold >= 1.f) gQuit = true; } else quitHold = 0.f;
    } else {
      if ((down & (SCE_CTRL_CROSS | SCE_CTRL_START)) || nv.tapMid) { paused = !paused; if (paused) { gTp.pause(); gWantPlay = false; } else { gTp.play(); gWantPlay = true; } }
      if (nv.page > 0) { Req r; r.kind = ReqNext; send(r); paused = false; }
      if (nv.page < 0) { Req r; r.kind = ReqPrev; r.seconds = elapsed; send(r); paused = false; }
      if (down & SCE_CTRL_RIGHT) { Req r; r.kind = ReqSeek; r.seconds = 10.f; send(r); }
      if (down & SCE_CTRL_LEFT) { Req r; r.kind = ReqSeek; r.seconds = -10.f; send(r); }
      if (down & SCE_CTRL_TRIANGLE) scene = (scene + 1) % 3;
      if (down & SCE_CTRL_SQUARE) overlay = !overlay;
      if (down & SCE_CTRL_CIRCLE) nowPlaying = false;
    }
    // analysis
    { static int16_t tmp[2048 * 2]; static float ftmp[2048 * 2]; size_t got; int guard = 0;
      // guard first, then read (the old order read one block and threw it away); the FFT only runs while the player screen shows it
      while (guard < 4 && (got = gVizRing.read(tmp, 2048)) > 0) { ++guard; if (!nowPlaying) continue; for (size_t i = 0; i < got * 2; ++i) ftmp[i] = float(tmp[i]) / 32768.f; an.push(ftmp, got); }
      an.update(dt); leds.update(dt); }

    static zerog::ui::Canvas canvas;
    vis::hotColour() = zerog::ui::T().accent[4];
    if (toastT > 0.f) toastT -= dt;
    vita2d_start_drawing(); vita2d_clear_screen();
    if (!nowPlaying) {   // browser: playerui.h
      static std::vector<const char*> colNames; static std::vector<playerui::Track> tracks; static std::vector<std::string> lens, tags;
      colNames.clear(); for (int c = 0; c <= settingsCol; ++c) colNames.push_back(c == settingsCol ? "Settings" : gLib.categoryName(c).c_str());
      playerui::BrowserView v; v.cols = colNames.data(); v.nCols = int(colNames.size()); v.col = menu.col(); v.colPos = menu.colPos(); v.row = menu.row(); v.rowPos = menu.rowPos();
      static const char* setLabels[6] = {"Repeat", "Shuffle", "Rescan (restart the app)", "Controller plugin", "ZERO-G PLAYER", "Clear queue"};
      static char setVal[6][96]; const char* setValues[6]; const char* rv[3] = {"off", "one", "all"};
      if (menu.col() == settingsCol) {
        snprintf(setVal[0], sizeof setVal[0], "%s", rv[repeat]); snprintf(setVal[1], sizeof setVal[1], "%s", shuffle ? "on" : "off"); setVal[2][0] = 0;
        snprintf(setVal[3], sizeof setVal[3], "%.60s", pluginLine.empty() ? "checking..." : pluginLine.c_str()); snprintf(setVal[4], sizeof setVal[4], "1.1"); snprintf(setVal[5], sizeof setVal[5], "%d waiting", gQLen.load());
        for (int i = 0; i < 6; ++i) setValues[i] = setVal[i];
        v.settings = true; v.settingLabels = setLabels; v.settingValues = setValues; v.nSettings = 6;
      } else {
        const std::vector<int>& items = gLib.items(menu.col()); tracks.resize(items.size()); lens.resize(items.size()); tags.resize(items.size());
        for (size_t i = 0; i < items.size(); ++i) { const auto& e = gLib.entry(items[i]); const wav::Info& inf = gInfo[size_t(items[i])];
          lens[i] = inf.ok ? fmtTime(e.seconds) : std::string(); tags[i] = tagFor(inf); tracks[i].title = e.title.c_str(); tracks[i].length = lens[i].c_str(); tracks[i].tag = tags[i].c_str(); tracks[i].bad = !inf.ok; }
        v.rows = tracks.data(); v.nRows = int(tracks.size()); v.emptyText = menu.col() == 0 ? "Nothing played yet." : "No .wav files here. Put them in ux0:data/zerog_player/<folder>/";
      }
      static std::string nowTitle, nowTime;
      if (curEntry >= 0) { const wav::Info& inf = gInfo[size_t(curEntry)]; const uint32_t total = inf.sampleRate ? uint32_t(inf.frames / inf.sampleRate) : 0; const uint32_t el = uint32_t(elapsed);
        nowTitle = gLib.entry(curEntry).title; nowTime = fmtTime(el > total ? total : el) + " / " + fmtTime(total); v.nowTitle = nowTitle.c_str(); v.nowTime = nowTime.c_str(); v.nowProgress = total ? elapsed / float(total) : 0.f; }
      v.queueLen = gQLen.load(); v.toast = toastT > 0.f ? toast.c_str() : nullptr; v.toastAge = toastT > 0.f ? std::max(0.f, 2.5f - toastT) : 99.f; v.quitHold = quitHold;
      playerui::drawBrowser(canvas, v); zgui::drawCanvas(font, canvas);
    } else {   // now playing: the scene, then the playerui.h overlay, then the cover and the format LEDs
      prims.clear(); const zerog::analyze::Readout& r = an.read();
      if (scene == 0) sw.frame(r, dt, prims); else if (scene == 1) tu.frame(r, dt, prims); else cn.frame(r, dt, prims);
      drawPrims(prims);
      playerui::PlayerView v; static std::string title, tm, tag;
      title = curEntry >= 0 ? gLib.entry(curEntry).title : std::string(""); v.title = title.c_str();
      if (curEntry >= 0) { const wav::Info& inf = gInfo[size_t(curEntry)]; const uint32_t total = inf.sampleRate ? uint32_t(inf.frames / inf.sampleRate) : 0; const uint32_t el = uint32_t(elapsed);
        tm = fmtTime(el > total ? total : el) + " / " + fmtTime(total); tag = tagFor(inf); v.time = tm.c_str(); v.tag = tag.c_str(); v.progress = total ? elapsed / float(total) : 0.f; }
      v.queueLen = gQLen.load(); v.paused = paused; v.coverSpace = gCover != nullptr; v.coverNote = gCoverNote.empty() ? nullptr : gCoverNote.c_str(); v.scene = scene;
      v.overlay = overlay; v.peakDb = r.peakDb; v.rmsDb = r.rmsDb; v.corr = r.correlation; v.width = r.width; v.mono = vis::monoWarn(r);
      playerui::drawPlayerOverlay(canvas, v); zgui::drawCanvas(font, canvas);
      if (gCover) {   // inside the frame the overlay drew, fitted keeping its shape
        const float cw = float(vita2d_texture_get_width(gCover)), ch = float(vita2d_texture_get_height(gCover)), k = playerui::kCoverS / (cw > ch ? cw : ch);
        vita2d_draw_texture_scale(gCover, playerui::kCoverX + (playerui::kCoverS - cw * k) * 0.5f, playerui::kCoverY + (playerui::kCoverS - ch * k) * 0.5f, k, k);
      }
      if (curEntry >= 0) { prims.clear(); leds.draw(prims, 40.f + float(vita2d_pgf_text_width(font, 1.0f, tm.c_str())) + 24.f, 544.f - 34.f - 42.f); drawPrims(prims); }
    }
    vita2d_end_drawing(); vita2d_wait_rendering_done(); vita2d_swap_buffers();
  }
  gQuit = true; gTp.stopFade();
  if (readerThread >= 0) sceKernelWaitThreadEnd(readerThread, nullptr, nullptr);
  if (audioThread >= 0) sceKernelWaitThreadEnd(audioThread, nullptr, nullptr);
  if (gCover) { vita2d_wait_rendering_done(); vita2d_free_texture(gCover); }
  vita2d_free_pgf(font); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
