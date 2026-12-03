#include "fight/fighters.h"

namespace t4r::fight {

u32 fighter_count(ByteSpan ram) { return rd32(ram, 0x3560E0); }

u32 fighter_at(ByteSpan ram, u32 i) { return rd32(ram, 0x2A9420 + (i + 2) * 4); }

} // namespace t4r::fight
