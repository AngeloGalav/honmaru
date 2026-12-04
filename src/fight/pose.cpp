#include "fight/pose.h"

namespace t4r::fight {

namespace {

// The original's 0x1E2F80: the i16 at +0x02 of the character table entry (stride 0x1C) at
// 0x30E100.
s32 char_field(ByteSpan ram, s32 a0) {
    return s16(rd16(ram, 0x30E100 + u32(a0) * 0x1C + 2));
}

// The original's 0x1B7308(fighter): the type-1 pose gate. True when the character table says
// 2 or 3 for fighter+0x48 while fighter+0x42 is 0xF, or fighter+0x42 is 0x12.
u32 pose_gate1(ByteSpan ram, u32 fighter) {
    u32 s1 = 0;
    if (s16(rd16(ram, fighter + 0x42)) == 0xF) {
        if (char_field(ram, s16(rd16(ram, fighter + 0x48))) == 2)
            s1 = 1;
        if (char_field(ram, s16(rd16(ram, fighter + 0x48))) == 3)
            s1 = 1;
    }
    if (s16(rd16(ram, fighter + 0x42)) == 0x12)
        s1 = 1;
    return s1;
}

// The original's 0x1B7390(fighter): the type-2 pose gate.
u32 pose_gate2(ByteSpan ram, u32 fighter) {
    if (s16(rd16(ram, fighter + 0x42)) != 0xF)
        return 0;
    u32 s1 = 0;
    if (char_field(ram, s16(rd16(ram, fighter + 0x48))) == 0)
        s1 = 1;
    if (char_field(ram, s16(rd16(ram, fighter + 0x48))) == 1)
        s1 = 1;
    return s1;
}

// The original's 0x19BE58.
bool mode_is2(ByteSpan ram) { return rd32(ram, 0x3577C8) == 2; }

// The original's 0x1AC2D8.
u32 global_2af1f8(ByteSpan ram) { return rd32(ram, 0x2AF1F8); }

// The original's 0x1AC448.
bool mode7_flag(ByteSpan ram) { return rd32(ram, 0x2A8BF8) == 7 && rd32(ram, 0x2AF20C) == 1; }

// The original's 0x1B23B0(id, rec, delta): true when the tbl15c entry (rec+0x15c, 4-byte
// {u16 start, u16 flag} entries) is flagged, or the id appears in the tbl13c list
// (rec+0x13c, u16s terminated by 0) from the entry's start index. The second scan after a
// match is the original's own shape (0x1B2410), kept verbatim.
u32 blend_check(ByteSpan ram, u32 id, u32 rec, s32 delta) {
    const u32 tbl15c = rd32(ram, rec + 0x15C);
    const u32 tbl13c = rd32(ram, rec + 0x13C);
    id &= 0xFFFF;
    const u32 e = tbl15c + u32(delta) * 4;
    u32 a1 = rd16(ram, e);
    const u32 v1 = rd16(ram, e + 2) != 0 ? 1u : 0u;
    for (;;) {
        const u32 x = rd16(ram, tbl13c + a1 * 2);
        if (x == 0)
            return v1;
        if (x == id)
            break;
        a1++;
    }
    for (;;) {
        const u32 x = rd16(ram, tbl13c + a1 * 2);
        if (x == 0)
            return 0;
        if (x == id)
            return 1;
        a1++;
    }
}

} // namespace

// The original's 0x1AAA60(fighter, pose).
void pose_slot_apply(std::span<u8> ram, u32 fighter, u32 pose) {
    // The 0x2AE63C gate is only consulted when the mode is not 7: the mode-7 path branches
    // straight past it (0x1AAAA4).
    if (rd32(ram, 0x2A8BF8) == 7) {
        if (!mode7_flag(ram))
            return;
    } else if (rd32(ram, 0x2AE63C) == 0) {
        return;
    }
    const u32 a2 = u32(rd16(ram, fighter + 0x3E) & 1) << 6;
    constexpr u32 kSlots = 0x2AE944;
    u32 s1 = 0;
    if (rd32(ram, kSlots + a2) == 0) {
        s1 = kSlots + a2;
    } else {
        for (u32 a1 = 1; a1 < 8; a1++)
            if (rd32(ram, kSlots + a1 * 8 + a2) == 0) {
                s1 = kSlots + a1 * 8 + a2;
                break;
            }
    }
    if (s1 == 0)
        return;
    for (u32 a1 = 0; a1 < 8; a1++) {
        const s32 v = s32(rd32(ram, kSlots + a1 * 8 + a2));
        if (v < 0x55)
            continue;
        const s32 t1 = v - 0x54;
        for (u32 k = 0; k < 8; k++) {
            const u32 addr = kSlots + k * 8 + a2;
            const s32 x = s32(rd32(ram, addr));
            if (x == 0)
                continue; // 0x1AAB74: empty slots are skipped, not written
            const s32 d = x - t1;
            wr32(ram, addr, u32(d > -1 ? d : 0)); // floors at 0
        }
    }
    wr32(ram, s1, 0x78);
    wr32(ram, s1 + 4, pose);
}

void pose_eval(std::span<u8> ram, u32 fighter, u32 src) {
    if (rd32(ram, fighter + 0x4C) != 0)
        return;
    const u32 rec = rd32(ram, fighter + 0x54);
    if (rd32(ram, rec + 0x168) == 0)
        return;
    u32 pose = rd32(ram, rec + 0x154);
    const u32 tbl13c = rd32(ram, rec + 0x13C);
    const u32 id = src != 0 ? rd16(ram, src + 0x14) : 0u;
    const u32 u19 = rd16(ram, rec + 0xDA);
    const u32 ring = fighter + 0xD88;

    // Push the id into the ring: with an occupied slot the index advances first, with an empty
    // slot the id lands in the current slot (0x1B24BC enters the write at 0x1B24EC); only an
    // empty slot with no id ends the pass (0x1B2504).
    s32 idx = s32(rd32(ram, fighter + 0xD84));
    const u32 old = rd16(ram, ring + u32(idx) * 2);
    if (old != 0) {
        const s32 n = idx + 1;
        const s32 t = n > -1 ? n : n + 15;
        idx = n - ((t >> 4) << 4);
        wr32(ram, fighter + 0xD84, u32(idx));
    }
    wr16(ram, ring + u32(idx) * 2, u16(id));
    if (old == 0 && id == 0)
        return;
    if (s32(rd32(ram, rec + 0x158)) <= 0)
        return;

    u32 type = rd16(ram, pose + 0x32);
    for (u32 i = 0;; i++) {
        // Per-pose gates (0x1B252C..0x1B25AC): types 5/6/8/9/10 and pose+0x2e == -1 skip;
        // types 1 and 2 consult the character-table gates first.
        bool run = !((type - 5) < 2 || type == 10 || type == 8 || type == 9 ||
                     s16(rd16(ram, pose + 0x2E)) == -1);
        if (run && type == 1) {
            if (pose_gate1(ram, fighter) == 0)
                run = false;
            else
                type = rd16(ram, pose + 0x32);
        }
        if (run && type == 2 && pose_gate2(ram, fighter) == 0)
            run = false;
        const s32 n30 = s16(rd16(ram, pose + 0x30));
        if (run && n30 <= 0)
            run = false;

        if (run) {
            // One pass per frame of the pose window (0x1B25B0..0x1B2A24): the tbl164 index
            // starts at pose+0x2e and walks with the frame counter.
            s32 f4 = 0;
            s32 f0 = s16(rd16(ram, pose + 0x2E));
            bool apply = false;
            for (;;) {
                const u32 tbl164 = rd32(ram, rec + 0x164);
                const u32 tbl15c = rd32(ram, rec + 0x15C);
                const u32 t1 = tbl164 + u32(f0) * 4;
                s32 t0 = s32(rd16(ram, t1)); // entries left in the blend list
                u32 s3 = rd16(ram, t1 + 2);  // index into tbl13c
                const u32 s3_init = s3;
                s32 s2 = s32(rd32(ram, fighter + 0xD84)); // ring index, walked backwards
                u32 s1 = id;
                s32 e0 = 0;
                u32 v1 = rd16(ram, tbl13c + s3 * 2);
                if (v1 == 0) {
                    apply = true;
                }
                while (!apply) {
                    if (v1 == 0xFFFF) {
                        // Blend entry: the next tbl13c halfword names the current id directly
                        // (below u19) or indexes tbl15c through fn_1B23B0 (0x1B261C..0x1B26F8).
                        // On failure the walk steps back one ring slot and retries with that id.
                        const u32 a0 = rd16(ram, tbl13c + s3 * 2 + 2);
                        const bool pass = a0 < u19
                                             ? a0 == s1
                                             : blend_check(ram, s1, rec, s32(a0) - s32(u19)) != 0;
                        if (!pass) {
                            const s32 r = s2 > 0 ? s2 - 1 : s2 + 15;
                            const u32 rv = rd16(ram, ring + u32(r) * 2);
                            if (a0 < u19) {
                                if (a0 != rv)
                                    s3--;
                            } else if (blend_check(ram, rv, rec, s32(a0) - s32(u19)) == 0)
                                s3--;
                            s2 = r;
                            s1 = rv;
                        }
                    } else if (v1 < u19) {
                        // Past-frame entry: keep only when it names the current id (0x1B28B0).
                        if (v1 != s1)
                            break;
                        s2--;
                        if (s2 <= -1)
                            s2 += 16;
                        s1 = rd16(ram, ring + u32(s2) * 2);
                    } else {
                        const u32 e = tbl15c + (v1 - u19) * 4;
                        const u32 ea = rd16(ram, e);
                        if (rd16(ram, e + 2) == 0) {
                            // Scan the tbl13c list at ea for the id; found → ring step back,
                            // not found → next frame (0x1B2874..0x1B28AC).
                            u32 j = ea;
                            bool found = false;
                            for (;;) {
                                const u32 x = rd16(ram, tbl13c + j * 2);
                                if (x == 0)
                                    break;
                                if (x == s1) {
                                    found = true;
                                    break;
                                }
                                j++;
                            }
                            if (!found) {
                                break;
                            }
                            s2--;
                            if (s2 <= -1)
                                s2 += 16;
                            s1 = rd16(ram, ring + u32(s2) * 2);
                        } else {
                            // The id must be absent from the list at ea (0x1B2740..0x1B275C):
                            // a hit ends the frame. On the frame's first entry an empty ring
                            // slot at function entry also ends it (0x1B272C), and the entry
                            // after s3 is never consulted (0x1B2768 jumps to the failure).
                            const bool first = t0 == s32(rd16(ram, t1));
                            if (first && old == 0)
                                break;
                            u32 j = ea;
                            bool found = false;
                            for (;;) {
                                const u32 x = rd16(ram, tbl13c + j * 2);
                                if (x == 0)
                                    break;
                                if (x == s1) {
                                    found = true;
                                    break;
                                }
                                j++;
                            }
                            if (found) {
                                break;
                            }
                            const u32 a0 = rd16(ram, tbl13c + s3 * 2 + 2);
                            // s0 starts 1 (0x1B277C) but the delay-slot movn at 0x1B2788
                            // zeroes it whenever a0 != 0. So: a0 == 0 passes; 0 < a0 < u19
                            // passes only when a0 == s1 (0x1B27C4); a0 >= u19 passes on the
                            // blend_check result (0x1B27AC).
                            const bool pass =
                                !first &&
                                (a0 == 0 ||
                                 (a0 < u19
                                      ? a0 == s1
                                      : blend_check(ram, s1, rec, s32(a0) - s32(u19)) != 0));
                            if (!pass) {
                                // Step back one ring slot and retry with that id; the third
                                // failure gives up unless s3 is back at its start, and
                                // otherwise rescans from the xor'd index (0x1B27D0..0x1B28D8).
                                const s32 r = s2 > 0 ? s2 - 1 : s2 + 15;
                                const u32 rv = rd16(ram, ring + u32(r) * 2);
                                const s32 s3_before = s3;
                                s1 = rv;
                                if (a0 < u19) {
                                    if (a0 != rv)
                                        s3--;
                                } else if (blend_check(ram, rv, rec, s32(a0) - s32(u19)) == 0)
                                    s3--;
                                e0++;
                                if (e0 < 2) {
                                    s2 = r;
                                } else if (s3 == s3_init) {
                                    break;
                                } else {
                                    u32 k = a0 < u19 ? (a0 ^ rv) : u32(s3_before - 1);
                                    bool found2 = false;
                                    for (;;) {
                                        const u32 x = rd16(ram, tbl13c + k * 2);
                                        if (x == 0)
                                            break;
                                        if (x == s1) {
                                            found2 = true;
                                            break;
                                        }
                                        k++;
                                    }
                                    if (!found2 && a0 == 0)
                                        break;
                                    s2 = s2 > 0 ? s2 - 1 : s2 + 15;
                                    s1 = rd16(ram, ring + u32(s2) * 2);
                                    s3++; // 0x1B2870: this path steps s3 twice
                                }
                            }
                        }
                    }
                    s3++;
                    t0--;
                    if (t0 < 0) {
                        break;
                    }
                    v1 = rd16(ram, tbl13c + s3 * 2);
                    if (v1 == 0)
                        apply = true;
                }
                if (apply) {
                    // The pose applies (0x1B290C..0x1B2A00).
                    if (rd8(ram, fighter + 0x19D) == 0) {
                        bool count = !mode_is2(ram);
                        if (!count)
                            count = mode_is2(ram) && rd8(ram, fighter + 0x19D) == 0 &&
                                    rd32(ram, 0x2A8BF8) == 7 && global_2af1f8(ram) == 2;
                        if (count) {
                            const u32 t2 = rd16(ram, pose + 0x32);
                            if (t2 != 7 && t2 != 4) {
                                const u32 counters = rd32(ram, rec + 0x19C);
                                if (rd32(ram, counters + i * 4) != 0xFFFFFFFF) {
                                    const u32 a = counters + u32(rd16(ram, pose + 0x36)) * 4;
                                    wr32(ram, a, rd32(ram, a) + 1);
                                }
                            }
                        }
                    }
                    wr16(ram, fighter + 0x2D4, u16(i));
                    wr32(ram, fighter + 0x140, pose);
                    if (rd16(ram, pose + 0x32) != 7)
                        pose_slot_apply(ram, fighter, pose);
                    break;
                }
                f4++;
                f0++;
                if (!(f4 < n30))
                    break;
            }
        }

        // Next pose (0x1B2A30..0x1B2AE8); the count is re-read on every path.
        pose += 0x38;
        if (s32(i) + 1 >= s32(rd32(ram, rec + 0x158)))
            return;
        type = rd16(ram, pose + 0x32);
    }
}

} // namespace t4r::fight
