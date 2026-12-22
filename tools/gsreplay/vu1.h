#pragma once

// A VU interpreter (VU1's programs, and VU0's for the harness) for the developer tools: the reference the engine's own versions of the VU1 programs
// are compared with. The C++ counterpart of tools/vu/vu1.py (same model of rounding, flags and latencies);
// never linked into the engine.

#include <vector>

#include "gs/vif.h"

namespace t4r {

class Vu1Interp : public gs::Vif1 {
  public:
    using Vif1::Vif1;
    void load(std::span<const u8> code, std::span<const u8> data, const u8* regs); // regs: 32 x VF, 16 x 16-byte VI slots, ...
    std::vector<size_t> calls = std::vector<size_t>(2048);
    void run(u32 pc) override;
    void micro(u32 addr, const u8* code, u32 pairs) override;

    u32 vf[32][4]{};
    u16 vi[16]{};
    u32 acc[4]{}, i = 0, q = 0, p = 0;

    bool exact = false; // the PS2's own last places (base/ee_float.h), slower
    u32 clip = 0; // the clipping flags, between programs

  private:
    u8 code_[16384]{};
};

} // namespace t4r
