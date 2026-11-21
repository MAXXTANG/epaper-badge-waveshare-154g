#pragma once
#include <stdint.h>

namespace clock_refresh {
constexpr uint32_t RegularGapMs = 180000;
constexpr uint32_t RotationGapMs = 5000;
inline bool rotationPending(bool drawn, bool desired180, bool applied180) {
  return drawn && desired180 != applied180;
}
inline uint32_t waitMs(uint32_t now, uint32_t finished, bool drawn, bool rotating) {
  if (!drawn) return 0;
  const uint32_t gap = rotating ? RotationGapMs : RegularGapMs;
  const uint32_t elapsed = now - finished;
  return elapsed >= gap ? 0 : gap - elapsed;
}
}
