// Vita glue for the ZERO-G USB bridge: the upstream psvita-usb-audio-midi client API behind the portable Bridge (zgusb_bridge.h),
// plus the worker thread. Compiled into zgfx_audio.suprx only when the upstream build is available (see vita/fx/CMakeLists.txt,
// -DZGUSB_UPSTREAM_BUILD=...). NEVER BUILT OR RUN YET.
//
// Things that can only be learned on hardware:
//  * whether sceKernelLoadStartModule() of the client .suprx is allowed from inside a retail game's process;
//  * whether the plugin's weak-linked client imports resolve after that late load;
//  * how a game reacts to losing/regaining MTP (the lease replaces MTP only while this bridge is Active).
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <stdio.h>
#include <new>
#include <string.h>
#include "psvita_usb_audio_midi.h"
#include "zgusb_bridge.h"

namespace {
using zerog::usb::Backend;
using zerog::usb::Bridge;

constexpr const char* kClientPath = "ur0:tai/psvita_usb_audio_midi_client.suprx";

struct VitaBackend : Backend {
  int load() override { return psvitaUsbAudioMidiClientLoad(kClientPath); }
  int apiVersion() override { return psvitaUsbAudioMidiGetApiVersion(); }
  int acquire() override { return psvitaUsbAudioMidiAcquire(PSVITA_USB_AUDIO_MIDI_ACQUIRE_REPLACE_MTP); }
  int release() override { return psvitaUsbAudioMidiRelease(); }
  int setOutput(bool on) override { return psvitaUsbAudioSetOutputEnabled(on ? 1 : 0); }
  int setInput(bool on) override { return psvitaUsbAudioSetInputEnabled(on ? 1 : 0); }
  int write10(const int16_t* d, uint32_t frames, uint32_t rate) override { return psvitaUsbAudioWriteMulti(d, frames, rate, 10); }
  int inputRead(int16_t* s, uint32_t cap) override { return psvitaUsbAudioInputRead(s, cap); }
  uint64_t nowUs() override { return sceKernelGetProcessTimeWide(); }
  // The kernel module's own counters: the ones that show whether SceUdcd and the host accept the packet pattern.
  int extraStatus(char* buf, size_t cap) override {
    PsvitaUsbAudioStatus st; memset(&st, 0, sizeof st); st.size = sizeof st;
    if (psvitaUsbAudioGetStatus(&st) < 0) return 0;
    int n = snprintf(buf, cap,
      "kernel: sampleRate=%u state=%u packetsSubmitted=%u packetsCompleted=%u underruns=%u overruns=%u submitFailures=%u completionErrors=%u disconnects=%u\n"
      "kernel: lastPacketFrames=%u shortCompletions=%u lateCompletions=%u maxCompletionGapUs=%u maxRearmDelayUs=%u stalledRequests=%u rebuffers=%u concealEvents=%u buffered=%u (min %u max %u)\n",
      st.sample_rate, st.state, st.packets_submitted, st.packets_completed, st.output_underruns, st.output_overruns, st.submit_failures, st.completion_errors, st.disconnects,
      st.last_packet_frames, st.short_completions, st.late_completions, st.maximum_completion_gap_us, st.maximum_rearm_delay_us, st.stalled_requests, st.rebuffer_events, st.conceal_events,
      st.buffered_frames, st.minimum_buffered_frames, st.maximum_buffered_frames);
    return n < 0 ? 0 : (size_t(n) >= cap ? int(cap) - 1 : n);
  }
};

alignas(16) unsigned char g_bridgeMem[sizeof(Bridge)];
alignas(8) unsigned char g_backendMem[sizeof(VitaBackend)];
Bridge* g_bridge = nullptr;
SceUID g_thread = -1;
volatile int g_stop = 0;

int workerMain(SceSize, void*) {
  unsigned tick = 0;
  while (!g_stop) {
    g_bridge->service();
    sceKernelDelayThread(3000);   // 3 ms: well inside the 128 ms prime and the 5.3 ms game block
    if (++tick >= 700 && g_bridge->state() != zerog::usb::State::Off) {   // about every 2 s while the bridge is doing anything
      tick = 0; char txt[1400]; const int n = g_bridge->statusText(txt, sizeof txt);
      if (n > 0) { sceIoMkdir("ux0:data", 0777); sceIoMkdir("ux0:data/zerog", 0777);
        SceUID f = sceIoOpen("ux0:data/zerog/usb_status.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666); if (f >= 0) { sceIoWrite(f, txt, size_t(n)); sceIoClose(f); } }
    }
  }
  g_bridge->shutdown();
  return 0;
}
}  // namespace

// Called from zgfx_audio's module_start. Allocates, then starts the idle worker (it touches nothing until the game plays audio).
extern "C" int zgusbStart(void) {
  VitaBackend* be = new (g_backendMem) VitaBackend();
  g_bridge = new (g_bridgeMem) Bridge();
  // PSVITA_USB_AUDIO_SAMPLE_RATE comes from the (patched) upstream header, so this always matches the kernel module build.
  g_bridge->prepare(be, PSVITA_USB_AUDIO_SAMPLE_RATE == 44100u ? zerog::usb::Rate441 : zerog::usb::Rate48);
  g_stop = 0;
  return 0;   // the worker thread starts on first use (startWorker), so processes that never switch the bridge on carry no extra thread
}
// Starts the worker the first time a game's audio is actually sent to USB (called from the output path, once).
static volatile int g_started = 0;
static void startWorker() {
  if (__sync_lock_test_and_set(&g_started, 1)) return;
  g_thread = sceKernelCreateThread("zgusb", workerMain, 0x10000100, 0x4000, 0, 0, nullptr);
  if (g_thread >= 0 && sceKernelStartThread(g_thread, 0, nullptr) < 0) { sceKernelDeleteThread(g_thread); g_thread = -1; }
}
extern "C" void zgusbStop(void) {
  if (g_thread < 0) return;
  g_stop = 1;
  sceKernelWaitThreadEnd(g_thread, nullptr, nullptr);   // worker calls shutdown(): releases USB, restores MTP
  sceKernelDeleteThread(g_thread);
  g_thread = -1;
}
// Audio thread hooks (see zgfx::Env::usbTee/usbMix): lock-free, never block.
extern "C" void zgusbTee(const int16_t* stereo, int frames) { if (!g_bridge) return; if (!g_started) startWorker(); g_bridge->tee.push(stereo, size_t(frames)); }
extern "C" void zgusbMix(int16_t* stereo, int frames) { if (g_bridge) g_bridge->inj.mixInto(stereo, size_t(frames)); }
