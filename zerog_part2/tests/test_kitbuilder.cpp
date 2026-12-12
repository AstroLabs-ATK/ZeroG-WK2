// Tests for include/zerog/kitbuilder.h (drum kit builder core). No Vita, no disk: files are built in memory.
#include <set>
#include <string>
#include <vector>
#include "harness.h"
#include "zerog/kitbuilder.h"
#include "zerog/wavwrite.h"

using namespace zerog;
using namespace zerog::kit;

namespace {
std::vector<uint8_t> pcm16(uint32_t rate, uint16_t ch, const std::vector<int16_t>& frames /* interleaved */) {
  std::vector<uint8_t> v = wav::makeHeader(wav::Fmt::Pcm16, rate, ch, frames.size() / ch);
  for (int16_t s : frames) { v.push_back(uint8_t(s & 0xff)); v.push_back(uint8_t((s >> 8) & 0xff)); }
  return v;
}
bool hasDir(const SavePlan& p, const std::string& d) { for (const std::string& x : p.dirs) if (x == d) return true; return false; }
Pad mk(Cat c, const char* path) { Pad p; p.cat = c; p.src = path; p.label = stem(baseName(path)); return p; }
}  // namespace

void run_kitbuilder() {
  // KB1 category guessing
  struct G { const char* n; int c; } g[] = {
    {"Kick_Heavy 01.wav", kKick}, {"BD_03.wav", kKick}, {"Bass Drum 2.wav", kKick}, {"808 Kick Long.wav", kKick}, {"DeepKik.wav", kKick},
    {"SNR 3.wav", kSnare}, {"snare_tight.wav", kSnare}, {"Clap_Wide.wav", kClap}, {"clp1.wav", kClap}, {"Rimshot.wav", kRim}, {"Tom Low.wav", kTom},
    {"OpenHat 2.wav", kOpenHat}, {"hat_open_01.wav", kOpenHat}, {"OH_1.wav", kOpenHat}, {"HiHat Closed.wav", kClosedHat}, {"CH 4.wav", -1},
    {"hat_03.wav", kClosedHat}, {"chat.wav", kClosedHat}, {"Crash_1.wav", kCymbal}, {"Ride Bell.wav", kCymbal}, {"Shaker 02.wav", kShaker},
    {"Conga_Hi.wav", kPerc}, {"808_sub_long.wav", kBass808}, {"Riser 8s.wav", kFx}, {"zzz.wav", -1}, {"bottom.wav", -1}, {"That one.wav", -1}, {"substitute.wav", -1}};
  int bad = 0; std::string which;
  for (const G& x : g) if (guessCategory(x.n) != x.c) { ++bad; which += std::string(x.n) + "=" + std::to_string(guessCategory(x.n)) + " "; }
  TRUE_("KB1a", "kitbuilder", "category guess for 28 typical drum file names", bad == 0);
  if (bad) std::printf("   KB1a wrong: %s\n", which.c_str());
  { const auto w = words("OpenHat_02-final.wav"); TRUE_("KB1b", "kitbuilder", "name words split at camel case and punctuation", w.size() >= 4 && w[0] == "open" && w[1] == "hat" && w[2] == "final"); }

  // KB2 names that are safe to write
  TRUE_("KB2a", "kitbuilder", "slashes, colons and quotes become underscores", cleanName("My/Kit: \"v2\"") == "My_Kit_ _v2_");
  TRUE_("KB2b", "kitbuilder", "empty, dots and reserved names become Untitled", cleanName("") == "Untitled" && cleanName("...") == "Untitled" && cleanName("CON") == "Untitled" && cleanName("  . ") == "Untitled");
  TRUE_("KB2c", "kitbuilder", "long names are cut to 48 and trailing dots removed", cleanName(std::string(100, 'a')).size() == 48 && cleanName("abc...") == "abc");
  TRUE_("KB2d", "kitbuilder", "non-ASCII bytes are replaced, letters and digits kept", cleanName("Kick \xC3\xA9 01") == "Kick __ 01");

  // KB3 save plan
  { Kit k; k.pad[0] = mk(kKick, "ux0:data/samples/Kick Heavy.wav"); k.pad[2] = mk(kSnare, "ux0:data/samples/Snare/snr 3.wav"); k.pad[8] = mk(kOpenHat, "ux0:data/samples/Kick Heavy.wav");
    const SavePlan p = planSave(k, "ux0:data/zerog_kits", "My/Kit");
    TRUE_("KB3a", "kitbuilder", "plan is ok and the kit folder name is cleaned", p.ok && p.kitDir == "ux0:data/zerog_kits/My_Kit");
    bool all = true; for (int c = 0; c < kNumCats; ++c) all = all && hasDir(p, p.kitDir + "/" + kCatFolder[c]);
    TRUE_("KB3b", "kitbuilder", "all 12 category folders and _PADS are created even when empty", all && hasDir(p, p.kitDir + "/_PADS") && p.dirs.size() == 2 + kNumCats + 1);
    TRUE_("KB3c", "kitbuilder", "3 pads give 6 copies (category folder + _PADS each)", p.copies.size() == 6);
    std::set<std::string> dst; bool under = true, wavs = true; for (const CopyOp& c : p.copies) { dst.insert(c.dst); under = under && c.dst.compare(0, p.kitDir.size() + 1, p.kitDir + "/") == 0; wavs = wavs && isWavName(c.dst); }
    TRUE_("KB3d", "kitbuilder", "the same source on two pads gives different file names; nothing escapes the kit folder", dst.size() == 6 && under && wavs);
    TRUE_("KB3e", "kitbuilder", "files are named <pad>_<name> in the category folder", p.copies[0].dst == "ux0:data/zerog_kits/My_Kit/Kick/01_Kick Heavy.wav" && p.copies[2].dst == "ux0:data/zerog_kits/My_Kit/Snare/03_snr 3.wav");
    TRUE_("KB3f", "kitbuilder", "the _PADS copy keeps pad order", p.copies[1].dst == "ux0:data/zerog_kits/My_Kit/_PADS/01_Kick Heavy.wav" && p.copies[5].dst.find("/_PADS/09_") != std::string::npos);
    Kit back; std::string nm; TRUE_("KB3g", "kitbuilder", "manifest reads back into the same pads", parseManifest(p.manifest, back, &nm) && nm == "My_Kit" && back.pad[0].src == k.pad[0].src && back.pad[2].cat == kSnare && back.pad[8].cat == kOpenHat && back.count() == 3);
    Kit junk; TRUE_("KB3h", "kitbuilder", "manifest with a wrong header or bad lines is refused or skipped", !parseManifest("hello", junk) && parseManifest("ZEROG-KIT 1\npad 99|Kick|x\npad 1|Nope|x\npad 2|Tom\n", junk) && junk.count() == 0);
    TRUE_("KB3i", "kitbuilder", "an empty kit is refused", !planSave(Kit(), "ux0:data/zerog_kits", "x").ok && !planSave(Kit(), "r", "x").error.empty());
    Kit one; one.pad[5] = mk(kRim, "a.wav"); one.clear(5); TRUE_("KB3j", "kitbuilder", "clearing a pad keeps its category slot", one.count() == 0 && one.pad[5].cat == kDefaultPadCat[5]);
    Kit sw; sw.pad[0] = mk(kKick, "a.wav"); sw.swap(0, 3); TRUE_("KB3k", "kitbuilder", "swapping pads moves the sample and the category", sw.pad[3].src == "a.wav" && sw.pad[3].cat == kKick && sw.pad[0].src.empty() && sw.pad[0].cat == kSnare); }

  // KB4 kit names
  TRUE_("KB4a", "kitbuilder", "first kit name is Kit 001, existing names are skipped (case-insensitive)", nextKitName({}) == "Kit 001" && nextKitName({"Kit 001", "kit 002", "Other"}) == "Kit 003");

  // KB5 browser order
  { std::vector<Entry> v = {{"snare 10.wav", false, 1}, {"readme.txt", false, 1}, {"kit.txt", false, 1}, {"Snare 2.WAV", false, 1}, {"zeta", true, 0}, {"alpha", true, 0}, {"snare 02.wav", false, 1}, {"Kick.mp3", false, 1}};
    sortAndFilter(v);
    TRUE_("KB5a", "kitbuilder", "folders first, only .wav files and kit.txt kept, numbers sort numerically, case ignored", v.size() == 6 && v[0].name == "alpha" && v[1].name == "zeta" && v[2].name == "kit.txt" && (v[3].name == "Snare 2.WAV" || v[3].name == "snare 02.wav") && v[5].name == "snare 10.wav");
    TRUE_("KB5b", "kitbuilder", "natural compare: 2 < 10, a < B, equal names are 0", cmpNatural("a2", "a10") < 0 && cmpNatural("a", "B") < 0 && cmpNatural("X1", "x1") == 0 && cmpNatural("a", "a1") < 0); }
  TRUE_("KB5c", "kitbuilder", "parent and join of device paths", parentOf("ux0:data/a/b") == "ux0:data/a" && parentOf("ux0:data") == "ux0:" && parentOf("ux0:").empty() && joinPath("ux0:", "data") == "ux0:data" && joinPath("ux0:data", "a") == "ux0:data/a");

  // KB6 loading for audition
  { std::vector<int16_t> mono(22050); for (size_t i = 0; i < mono.size(); ++i) mono[i] = int16_t(16384.0 * std::sin(2 * 3.14159265358979 * 1000.0 * double(i) / 44100.0));
    const auto f = pcm16(44100, 1, mono); Loaded L;
    TRUE_("KB6a", "kitbuilder", "mono 44.1 kHz 16-bit loads and becomes 48 kHz stereo", loadForAudition(f.data(), f.size(), L) && L.info.channels == 1 && L.st48.size() % 2 == 0);
    NEAR_("KB6b", "kitbuilder", "0.5 s at 44.1 kHz is about 24000 frames at 48 kHz", double(L.st48.size() / 2), 24000.0, 40.0, "frames");
    double pk = 0; for (size_t i = 4000; i + 4000 < L.st48.size(); i += 2) pk = std::max(pk, double(std::fabs(L.st48[i]))); NEAR_("KB6c", "kitbuilder", "resampled level is kept (0.5 full scale)", pk, 0.5, 0.01, "");
    bool eq = true; for (size_t i = 0; i < L.st48.size(); i += 2) eq = eq && L.st48[i] == L.st48[i + 1]; TRUE_("KB6d", "kitbuilder", "mono is copied to both channels", eq); }
  { std::vector<int16_t> imp(4410, 0); imp[100] = 30000; const auto f = pcm16(44100, 1, imp); Loaded L; loadForAudition(f.data(), f.size(), L);
    size_t at = 0; float best = 0; for (size_t i = 0; i < L.st48.size() / 2; ++i) if (std::fabs(L.st48[2 * i]) > best) { best = std::fabs(L.st48[2 * i]); at = i; }
    NEAR_("KB6e", "kitbuilder", "an impulse at 100 stays at about frame 109 after resampling (no filter delay left)", double(at), 100.0 * 48000.0 / 44100.0, 3.0, "frames"); }
  { std::vector<int16_t> st(2 * 480); for (size_t i = 0; i < 480; ++i) { st[2 * i] = int16_t(i * 10); st[2 * i + 1] = int16_t(-int(i) * 10); } const auto f = pcm16(48000, 2, st); Loaded L;
    const bool ok = loadForAudition(f.data(), f.size(), L); bool exact = ok && L.st48.size() == 960; for (size_t i = 0; exact && i < 480; ++i) exact = L.st48[2 * i] == float(st[2 * i]) / 32768.f && L.st48[2 * i + 1] == float(st[2 * i + 1]) / 32768.f;
    TRUE_("KB6f", "kitbuilder", "48 kHz stereo passes through sample-exact", exact); }
  { std::vector<int16_t> s(48000 * 3, 1000); const auto f = pcm16(48000, 1, s); Loaded L; loadForAudition(f.data(), f.size(), L, 1.0); TRUE_("KB6g", "kitbuilder", "audio longer than the limit is cut and flagged", L.cut && L.st48.size() == 2 * 48000); }
  { std::vector<int16_t> s(1000, 5); auto f = pcm16(48000, 1, s); f.resize(f.size() - 600); Loaded L; TRUE_("KB6h", "kitbuilder", "a truncated file loads what is there and does not read past the end", loadForAudition(f.data(), f.size(), L) && L.st48.size() == 2 * 700); }
  { const std::vector<uint8_t> junk(200, 0x41); Loaded L; TRUE_("KB6i", "kitbuilder", "garbage is refused", !loadForAudition(junk.data(), junk.size(), L));
    const auto h = wav::makeHeader(wav::Fmt::Pcm16, 48000, 1, 0); Loaded L2; TRUE_("KB6j", "kitbuilder", "a WAV with no audio is refused", !loadForAudition(h.data(), h.size(), L2));
    Loaded L3; TRUE_("KB6k", "kitbuilder", "an empty buffer is refused", !loadForAudition(nullptr, 0, L3)); }
  { char b[64]; wav::Info i; i.ok = true; i.sampleRate = 44100; i.bits = 24; i.channels = 2; describe(i, 0.42, b, sizeof b); TRUE_("KB6l", "kitbuilder", "format line: 44.1k 24b stereo 0.42s", std::string(b) == "44.1k 24b stereo 0.42s");
    i.sampleRate = 48000; i.bits = 16; i.channels = 1; describe(i, 1.0, b, sizeof b); TRUE_("KB6m", "kitbuilder", "format line: 48k 16b mono 1.00s", std::string(b) == "48k 16b mono 1.00s"); }

  // KB7 pad mixer
  { std::vector<float> a(2 * 100, 0.25f), b(2 * 40, 0.5f); PadMixer m; m.setSample(0, a.data(), 100); m.setSample(1, b.data(), 40); float out[2 * 64];
    m.render(out, 64); TRUE_("KB7a", "kitbuilder", "nothing is triggered: silence", out[0] == 0 && out[127] == 0 && m.active() == 0);
    m.trigger(0); m.trigger(1); m.render(out, 64);
    TRUE_("KB7b", "kitbuilder", "two pads are summed (0.25 + 0.5) while both play, one afterwards", out[0] == 0.75f && out[2 * 39] == 0.75f && out[2 * 40] == 0.25f && out[2 * 63] == 0.25f);
    TRUE_("KB7c", "kitbuilder", "voices are freed when the sample ends", m.playing(0) && !m.playing(1) && m.active() == 1);
    m.render(out, 64); TRUE_("KB7d", "kitbuilder", "the long sample ends after 100 frames (36 left in this block)", out[2 * 35] == 0.25f && out[2 * 36] == 0.f && m.active() == 0);
    m.trigger(0); m.render(out, 10); m.trigger(0); m.render(out, 64); TRUE_("KB7e", "kitbuilder", "retriggering restarts the sample from the top", out[0] == 0.25f && m.playing(0));
    m.stopAll(); m.render(out, 8); TRUE_("KB7f", "kitbuilder", "stop all silences everything", out[0] == 0 && m.active() == 0);
    m.trigger(-1); m.trigger(99); m.setSample(17, a.data(), 1); m.trigger(17); m.stop(50); TRUE_("KB7g", "kitbuilder", "out-of-range pads are ignored", m.active() == 0);
    m.trigger(5); m.render(out, 4); TRUE_("KB7h", "kitbuilder", "a pad with no sample stays silent", out[0] == 0);
    m.setSample(kAudition, b.data(), 40); m.trigger(0); m.trigger(kAudition); m.render(out, 8); TRUE_("KB7k", "kitbuilder", "the audition voice plays on top of the pads", out[0] == 0.75f && m.active() == 2); }
  { std::vector<float> a(2 * 8, 0.8f); PadMixer m; m.setSample(0, a.data(), 8); m.setSample(1, a.data(), 8); float out[16]; m.trigger(0); m.trigger(1); m.render(out, 8);
    TRUE_("KB7i", "kitbuilder", "a sum above full scale is clamped to 1.0 and reported as a clip", m.clipped() && out[0] == 1.f && m.takePeak() > 1.5f);
    m.clearClip(); TRUE_("KB7j", "kitbuilder", "the clip flag can be cleared", !m.clipped()); }
}
