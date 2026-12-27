// SPDX-License-Identifier: GPL-3.0-or-later
// The surface blocks no process holds, kept for a while with the device's copy of their pixels
// (reims-vgpu's kext calls these dormant). A release writes a drawn picture back to iOS's pages,
// a whole screen's bytes each time; most of those surfaces are asked for again at once, or are
// gone from iOS for good a moment later, and neither needs the copy.
#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <list>
#include <optional>
#include <unordered_map>

namespace idroid {

// Which kept block goes, and when. All operations run under surface_lock_.
class IdleSurfaces {
 public:
  static constexpr uint64_t kAgeMs = 10000;          // the kext's kRgfxDormantAgeMs
  static constexpr uint64_t kMostBytes = 256u << 20;  // some twenty full screens at 3x
  static constexpr size_t kMost = 256;

  // The last holder let go of `surface`'s block, `bytes` of pixels.
  void keep(uint32_t surface, uint64_t bytes, uint64_t now_ms) {
    forget(surface);
    kept_.push_back({surface, bytes, now_ms});
    at_[surface] = std::prev(kept_.end());
    bytes_ += bytes;
  }

  // Held again, or its release is another's to ask. Whether it was kept.
  bool forget(uint32_t surface) {
    auto it = at_.find(surface);
    if (it == at_.end()) return false;
    bytes_ -= it->second->bytes;
    if (it->second->dead) --dead_;
    kept_.erase(it->second);
    at_.erase(it);
    return true;
  }

  // iOS has no reference to the surface left: it goes first. Whether it was kept.
  bool gone(uint32_t surface) {
    auto it = at_.find(surface);
    if (it == at_.end()) return false;
    if (!it->second->dead) {
      it->second->dead = true;
      ++dead_;
      kept_.splice(kept_.begin(), kept_, it->second);
    }
    return true;
  }

  // The next block to release, no longer kept: one iOS is done with, then the oldest where they
  // pass the count, the bytes or the age.
  std::optional<uint32_t> take(uint64_t now_ms) {
    if (kept_.empty()) return std::nullopt;
    const Kept& first = kept_.front();
    if (!first.dead && kept_.size() <= kMost && bytes_ <= kMostBytes && now_ms - first.since < kAgeMs)
      return std::nullopt;
    const uint32_t surface = first.surface;
    forget(surface);
    return surface;
  }

  bool any_gone() const { return dead_ != 0; }
  // How long until take() has one; nothing while none is kept.
  std::optional<uint64_t> due_in(uint64_t now_ms) const {
    if (kept_.empty()) return std::nullopt;
    const Kept& first = kept_.front();
    if (first.dead || kept_.size() > kMost || bytes_ > kMostBytes || now_ms - first.since >= kAgeMs) return 0;
    return kAgeMs - (now_ms - first.since);
  }

  size_t size() const { return kept_.size(); }
  uint64_t bytes() const { return bytes_; }

 private:
  struct Kept {
    uint32_t surface;
    uint64_t bytes, since;
    bool dead = false;
  };
  std::list<Kept> kept_;  // the dead, then the others, the oldest first
  std::unordered_map<uint32_t, std::list<Kept>::iterator> at_;
  uint64_t bytes_ = 0;
  size_t dead_ = 0;
};

}  // namespace idroid
