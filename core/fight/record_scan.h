#pragma once

// The per-frame move-record scan (J8.1): fn @ 0x1C2B08 (the pump the spine calls twice per fight
// frame) and its worker fn @ 0x1C27E8. The facts are in docs/specs/record_scan.md.

#include "base/bytes.h"

namespace t4r::fight {

using RecordCall = u32 (*)(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf);

// fn @ 0x1C27E8(f, flag): the per-object record replay — the flag-0 clear of f+0x320, the
// 0x23C178 effect pair, then the two frame-window scans that feed every matching record row to
// 0x1C1240 (req_effect). `sp` is the worker's own frame base (Frame::sp): the effect pair's
// parameter block lives at [sp, sp + 0x18), where the hooked callee reads it back.
void record_scan_worker(std::span<u8> ram, u32 f, u32 flag, u32 sp, RecordCall call);

// fn @ 0x1C2B08(which): the pump — the fill of the two tracked objects when which == 0, then the
// worker on each of them and on each of the fighter_count() fighters at fighter_at(0) +
// k * 0xF20 (the jal's delay slot always zeroes a0). The worker runs through the dispatcher, so
// its frame is claimed as the original's.
void record_scan_pump(std::span<u8> ram, u32 which, RecordCall call);

} // namespace t4r::fight
