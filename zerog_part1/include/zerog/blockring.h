// Single-producer / single-consumer ring of fixed-size float blocks, plus a restart handshake. Used by SUMMER's live preview so the
// audio thread never reads files or allocates: a feeder thread reads the stems ahead into this ring, the audio thread only copies blocks out.
// Restart (rewind or loop) without races: the consumer asks (requestRestart), the producer stops writing, rewinds its sources and confirms
// (confirmRestart); the consumer then drops what is queued (its own index) and lets the producer go on (finishRestart).
// Platform-free, header-only, tested on PC (tests/test_stylebook.cpp, BR*).
#pragma once
#include <atomic>
#include <cstddef>
#include <cstring>
#include <vector>

namespace zerog {

class BlockRing {
 public:
  void init(size_t blocks, size_t floatsPerBlock) {
    cap_ = 1; while (cap_ < blocks) cap_ <<= 1; per_ = floatsPerBlock; buf_.assign(cap_ * per_, 0.f);
    head_.store(0); tail_.store(0); req_.store(0); ack_.store(0); conf_.store(0);
  }
  size_t floatsPerBlock() const { return per_; }
  size_t queued() const { return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire); }
  bool full() const { return queued() >= cap_; }
  // Producer: the block to fill next, or nullptr if the ring is full or a restart is pending. Call commit() after filling it.
  float* writeSlot() { if (req_.load(std::memory_order_acquire) != ack_.load(std::memory_order_acquire)) return nullptr; if (full()) return nullptr; return &buf_[(head_.load(std::memory_order_relaxed) & (cap_ - 1)) * per_]; }
  void commit() { head_.store(head_.load(std::memory_order_relaxed) + 1, std::memory_order_release); }
  // Consumer: copies the oldest block into dst; false (dst untouched) if nothing is queued or a restart is under way.
  bool read(float* dst) {
    if (restarting()) return false;
    const size_t t = tail_.load(std::memory_order_relaxed); if (t == head_.load(std::memory_order_acquire)) return false;
    std::memcpy(dst, &buf_[(t & (cap_ - 1)) * per_], per_ * sizeof(float)); tail_.store(t + 1, std::memory_order_release); return true;
  }
  // Restart handshake. Restarts are numbered: the producer confirms the number it saw, so a late or repeated confirmation can never
  // complete a later restart that it did not rewind for.
  void requestRestart() { req_.fetch_add(1, std::memory_order_acq_rel); }                                   // consumer
  // Producer: true if a restart is waiting for it; `gen` is the number to pass to confirmRestart() after rewinding.
  bool restartRequested(unsigned* gen = nullptr) const {
    const unsigned g = req_.load(std::memory_order_acquire);
    if (gen) *gen = g;
    return g != ack_.load(std::memory_order_acquire) && g != conf_.load(std::memory_order_acquire);
  }
  void confirmRestart(unsigned gen) { conf_.store(gen, std::memory_order_release); }                         // producer: rewound, writes nothing until finished
  bool restarting() const { return req_.load(std::memory_order_acquire) != ack_.load(std::memory_order_acquire); }
  // Consumer: once the current restart is confirmed, drop the queued blocks and let the producer continue. True when it completed.
  bool finishRestart() {
    const unsigned g = req_.load(std::memory_order_acquire);
    if (g == ack_.load(std::memory_order_acquire) || conf_.load(std::memory_order_acquire) != g) return false;
    tail_.store(head_.load(std::memory_order_acquire), std::memory_order_release);
    ack_.store(g, std::memory_order_release); return true;
  }
 private:
  std::vector<float> buf_; size_t cap_ = 1, per_ = 0;
  std::atomic<size_t> head_{0}, tail_{0}; std::atomic<unsigned> req_{0}, ack_{0}, conf_{0};
};

}  // namespace zerog
