#pragma once

// The movement phase tail (J8.1): per player it builds the status mask from the fighter
// record, ORs in the extra slots' masks and records the flagged status kinds. The facts are
// in docs/specs/status_flag_scan.md (the original 0x220D00).

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x220D00 (no arguments, no used return). Every callee is already ported
// (flow_record_fighter_flag_kinds, flow_port_is_player, flow_record_kind_for_players), so
// this runs as pure C++ — no dispatcher hook.
void status_flag_scan(std::span<u8> ram);

} // namespace t4r::fight
