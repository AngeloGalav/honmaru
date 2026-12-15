#pragma once

// Motion banks (docs/formats/skeleton.md §5.1–5.3). A per-character bank is block 0 of the
// character's 5-block record (rec 320 for rec 321); the shared bank is rec 18, which starts
// directly with a bank. The header lists motion offsets; each motion is a u16 frame count, an
// s16 of unknown meaning, then a packed 16-bit payload (codec open, §5.5). Movesets refer to
// motions as bank<<14|index (§5.3); the loader replaces that word with the motion's EE address.

#include <array>
#include <vector>

#include "base/bytes.h"

namespace t4r {

constexpr int kMotionChannels = 23; // body banks; hand (15) and face (38) banks differ (§5.5)

// Moveset motion reference (§5.3): bank 1 = the character's own bank, bank 2 = the shared bank.
inline u32 motion_ref_bank(u32 ref) { return ref >> 14; }
inline u32 motion_ref_index(u32 ref) { return ref & 0x3FFF; }
inline u32 make_motion_ref(u32 bank, u32 index) { return (bank << 14) | index; }

// Body channel -> skeleton bone: the runtime table at EE 0x2DBA00 (skeleton.md §5.8, verified).
// Channels 0, 1 (root travel, pelvis height) and 6 (constant) are translations, 2 is a whole-body
// yaw of unknown use — all return -1 here; the rest give the bone the channel's quaternion drives.
inline int motion_channel_bone(int c) {
    static const s8 map[23] = {-1, -1, -1, 0,  1, 13, -1, 3,  4,  5,  6,
                               7,  8,  9, 10, 11, 12, 14, 15, 16, 18, 19, 20};
    return c >= 0 && c < 23 ? map[c] : -1;
}

struct MotionBank {
    // Header {u16 1, u16 n, u16 23, u16 23}, then n u32 motion offsets (from the bank start,
    // entries may alias), then 23 u16 channel type codes (12 = translation, 8 = quaternion) and
    // 23 u16 channel→bone map. Fails on any other header.
    bool parse(ByteSpan bank);

    u32 entries() const { return u32(offsets.size()); }
    u32 distinct() const; // number of distinct motion offsets
    u32 motion_offset(u32 entry) const { return offsets[entry]; }
    u32 frame_count(u32 entry) const;  // u16 at the motion start
    s16 second_field(u32 entry) const; // s16 after it, meaning unknown (§5.2)
    // The bytes after the 4-byte motion header, up to the next distinct motion offset (the bank
    // end for the last one). The codec is open (§5.5); the decoder at 0x1856B8 consumes it.
    ByteSpan payload(u32 entry) const;

    u16 channel_type(int c) const { return types[c]; }
    u16 channel_bone(int c) const { return bones[c]; }
    // 12/8 type codes throughout and an identity bone map: the standard 23-channel body bank.
    bool is_body_bank() const;

    ByteSpan bank; // borrowed: the caller keeps the bytes alive as long as the bank is used
    std::vector<u32> offsets;
    std::array<u16, kMotionChannels> types{}, bones{};
};

} // namespace t4r
