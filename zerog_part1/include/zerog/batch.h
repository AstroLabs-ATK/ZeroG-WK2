// ZERO-G texture generator: candidate batches. Several results are made from the vault, each with a name and a seed; the owner keeps or discards them,
// which feeds the learner. A candidate is saved as small text so a pick survives a crash. Platform-free, tested on the PC.
#pragma once
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "names.h"
#include "vault.h"
#include "vibes.h"

namespace zerog {
namespace gen {

struct Candidate { std::string name; uint64_t seed = 0; ParamSet p; };
constexpr int kMaxBatch = 8;

inline std::vector<Candidate> makeBatch(const Vault& v, uint32_t firstStep, int n, const Ranges& r, const Cascade& cas, NameBook& names) {
  std::vector<Candidate> out; n = std::max(0, std::min(kMaxBatch, n));
  for (int k = 0; k < n; ++k) { Candidate c; c.seed = v.stepSeed(firstStep + uint32_t(k)); Rng rng(c.seed); c.p = randomise(r, cas, rng); c.name = names.take(c.seed); out.push_back(c); }
  return out;
}

inline std::string serialize(const Candidate& c) {
  std::string s = "candidate " + c.name + "\nseed " + std::to_string((unsigned long long)c.seed) + "\n"; char b[24];
  for (int i = 0; i < kParams; ++i) { snprintf(b, sizeof b, "%.5f\n", c.p.v[i]); s += b; }
  s += "bypass " + std::to_string(unsigned(c.p.bypass)) + "\n";
  // v2 lines: engines, musical settings, the second bypass byte, every detail of both layers
  s += "engine " + std::to_string(int(c.p.engine[0])) + " " + std::to_string(int(c.p.engine[1])) + "\n";
  char m[96]; snprintf(m, sizeof m, "music %d %d %.2f %d %d\nbypass2 %u\n", int(c.p.mus.key), int(c.p.mus.scale), double(c.p.mus.bpm), c.p.mus.snap ? 1 : 0, c.p.mus.sync ? 1 : 0, unsigned(c.p.bypass2)); s += m;
  for (int l = 0; l < kLayers; ++l) { s += "details " + std::to_string(l); for (int k = 0; k < kDetails; ++k) { snprintf(b, sizeof b, " %.4f", double(c.p.det[l][k])); s += b; } s += "\n"; }
  s += "end\n"; return s;   // a v2 file must end with this line, so a half-written file is refused
}
inline bool parseCandidate(const std::string& t, Candidate& out) {
  Candidate c; const size_t e = t.find('\n'); if (t.compare(0, 10, "candidate ") != 0 || e == std::string::npos) return false;
  c.name = t.substr(10, std::min<size_t>(e - 10, 40)); unsigned long long sd = 0; int n = 0;
  if (sscanf(t.c_str() + e + 1, "seed %llu\n%n", &sd, &n) < 1 || n <= 0) return false;
  c.seed = sd;
  const char* p = t.c_str() + e + 1 + n;
  // Older files hold 28 values (one shared texture rack): the six texture values go to both layers. A "bypass N" line follows in current files.
  float vals[kParams]; int got = 0;
  for (int i = 0; i < kParams; ++i) { float v; int m = 0; if (sscanf(p, "%f\n%n", &v, &m) != 1 || m <= 0) break; if (!(v == v)) return false; vals[i] = clamp01(v); p += m; ++got; }
  if (got == kLayers * kLayerParams + kSlots) { for (int s = 0; s < kSlots; ++s) vals[slotIndex(1, s)] = vals[slotIndex(0, s)]; got = kParams; }
  if (got != kParams) return false;
  for (int i = 0; i < kParams; ++i) c.p.v[i] = vals[i];
  unsigned by = 0; if (sscanf(p, "bypass %u", &by) == 1) c.p.bypass = uint16_t(by & 0xFFFFu);
  if (std::strstr(p, "\nmusic ") && !std::strstr(p, "\nend")) return false;
  // the v2 lines are optional (older files lack them and keep the defaults); each is read on its own, a bad line is skipped
  const char* q = p; int e0 = 0, e1 = 0, ky = 0, sc = 0, sn = 0, sy = 0; float bp = 0; unsigned b2 = 0;
  if ((q = std::strstr(p, "\nengine ")) && sscanf(q + 1, "engine %d %d", &e0, &e1) == 2) { c.p.setEngine(0, e0); c.p.setEngine(1, e1); }
  if ((q = std::strstr(p, "\nmusic ")) && sscanf(q + 1, "music %d %d %f %d %d", &ky, &sc, &bp, &sn, &sy) == 5) { c.p.mus.key = uint8_t(((ky % 12) + 12) % 12); c.p.mus.scale = uint8_t(sc < 0 ? 0 : (sc >= kScales ? kScales - 1 : sc)); c.p.mus.bpm = clampBpm2(bp); c.p.mus.snap = sn != 0; c.p.mus.sync = sy != 0; }
  if ((q = std::strstr(p, "\nbypass2 ")) && sscanf(q + 1, "bypass2 %u", &b2) == 1) c.p.bypass2 = uint8_t(b2 & 0x0Fu);
  for (int l = 0; l < kLayers; ++l) { char key[16]; snprintf(key, sizeof key, "\ndetails %d", l); if ((q = std::strstr(p, key))) { q += std::strlen(key); for (int k = 0; k < kDetails; ++k) { float v; int m = 0; if (sscanf(q, " %f%n", &v, &m) != 1 || m <= 0) break; c.p.setDetail(l, k, v); q += m; } } }
  out = c; return true;
}

}  // namespace gen
}  // namespace zerog
