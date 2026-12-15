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

} // namespace

u32 blend_check(ByteSpan ram, u32 id, u32 rec, s32 delta) {
    const u32 tbl15c = rd32(ram, rec + 0x15C);
    const u32 tbl13c = rd32(ram, rec + 0x13C);
    id &= 0xFFFF;
    const u32 e = tbl15c + u32(delta) * 4;
    u32 a1 = rd16(ram, e);
    const bool flagged = rd16(ram, e + 2) != 0;
    // The original runs two scan loops (0x1B23E4 / 0x1B2410) selected by the flag; both walk
    // the same list and only differ in how the outcome is flipped.
    for (;;) {
        const u32 x = rd16(ram, tbl13c + a1 * 2);
        if (x == 0) {
            return flagged ? 1u : 0u; // list ends without the id
        }
        if (x == id) {
            return flagged ? 0u : 1u; // the id appears
        }
        a1++;
    }
}

// The original's 0x1AC448.
bool mode7_flag(ByteSpan ram) { return rd32(ram, 0x2A8BF8) == 7 && rd32(ram, 0x2AF20C) == 1; }

bool mode7_state_flag(ByteSpan ram) {
    if (rd32(ram, 0x2A8BF8) != 7 || rd32(ram, 0x2AF1F8) != 0) return false;
    const u32 s = rd32(ram, 0x2AF248);
    return s == 5 || s == 10;
}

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

void pose_slot_timers_clear(std::span<u8> ram) {
    for (u32 bank = 0; bank < 2; bank++)
        for (u32 slot = 0; slot < 8; slot++)
            wr32(ram, 0x2AE944 + bank * 64 + slot * 8, 0);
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
                const s32 t0_init = t0;      // the frame's first entry is t0 == t0_init
                u32 s3 = rd16(ram, t1 + 2);  // index into tbl13c
                const u32 s3_init = s3;
                s32 s2 = s32(rd32(ram, fighter + 0xD84)); // ring index, walked backwards
                u32 s1 = id;
                s32 e0 = 0;                // consecutive blend retries (0x1B25DC)
                u32 s5 = s3 * 2;           // fixed until the frame tail (0x1B25F4)
                bool applyFlag = false;    // the original's 0(sp)+0x1C
                u32 v1 = rd16(ram, tbl13c + s5);

                // The blend walk (0x1B25F4..0x1B290C). Each halfword of the tbl13c list at
                // s3 gates one entry of the frame: 0 applies the pose; 0xFFFF is a blend
                // entry whose next halfword names an id (below u19) or a tbl15c index
                // (checked by blend_check); any other value below u19 must name the current
                // id; a value at or above u19 indexes tbl15c and consults its list. A
                // failed blend steps the ring back one slot and retries with that id.
                enum Step { kLoop, kTail, kEnd };
                Step step = kLoop;
                if (v1 == 0) { // the terminator applies the pose (0x1B2600..0x1B2610)
                    applyFlag = true;
                    step = kEnd;
                }
                // The failed-blend retry (0x1B27D0..0x1B2870): the id becomes the ring slot
                // one back; exactly one condition steps s3 back (the blend result when the
                // next halfword indexes tbl15c, the id mismatch when it does not); the
                // second consecutive failure gives up unless s3 is back at the frame's
                // start.
                auto retry824 = [&]() {
                    const s32 r = s2 > 0 ? s2 - 1 : s2 + 15;
                    const u32 rv = rd16(ram, ring + u32(r) * 2);
                    const u32 h = rd16(ram, tbl13c + s5 + 2);
                    s1 = rv;
                    if (h >= u19) {
                        if (blend_check(ram, rv, rec, s32(h) - s32(u19)) == 0)
                            s3--;
                    } else if (h != rv) {
                        s3--;
                    }
                    e0++;
                    s2 = r; // 0x1B285C delay slot, runs on every path
                    if (e0 < 2) {
                        s3++; // 0x1B28DC
                        step = kTail;
                    } else if (s3 == s3_init) {
                        step = kEnd; // 0x1B2864
                    } else {
                        s3++; // 0x1B2870
                        step = kTail;
                    }
                };
                while (step == kLoop) {
                    if (v1 == 0xFFFF) {
                        // Blend entry (0x1B2620..0x1B26F8): a pass moves to the next entry
                        // (the s3++ at 0x1B2678 is a likely-branch delay slot, so it runs
                        // only when the test passes); a failure retries through the ring
                        // (without the retry counter).
                        const u32 h = rd16(ram, tbl13c + s5 + 2);
                        const bool pass =
                            h < u19 ? h == s1
                                    : blend_check(ram, s1, rec, s32(h) - s32(u19)) != 0;
                        if (pass) {
                            s3++; // 0x1B2678
                        } else {
                            const s32 r = s2 > 0 ? s2 - 1 : s2 + 15;
                            const u32 rv = rd16(ram, ring + u32(r) * 2);
                            if (h >= u19) {
                                if (blend_check(ram, rv, rec, s32(h) - s32(u19)) == 0)
                                    s3--;
                            } else if (h != rv) {
                                s3--;
                            }
                            s2 = r;
                            s1 = rv;
                            s3++; // 0x1B28DC
                        }
                        step = kTail;
                    } else if (v1 < u19) {
                        // A plain id gate (0x1B28B0): it must name the current id, else the
                        // frame is over; a match steps the ring back and moves on.
                        if (v1 != s1) {
                            step = kEnd;
                        } else {
                            s2 = s2 > 0 ? s2 - 1 : s2 + 15;
                            s1 = rd16(ram, ring + u32(s2) * 2);
                            s3++; // 0x1B28DC
                            step = kTail;
                        }
                    } else {
                        const u32 e = tbl15c + (v1 - u19) * 4;
                        const u32 ea = rd16(ram, e);
                        const u32 flag = rd16(ram, e + 2);
                        if (flag == 0) {
                            // Scan the list at ea for the id (0x1B2874..0x1B28D8): the
                            // terminator ends the frame; a hit steps the ring back one
                            // slot (0x1B28AC, wrapped at 0x1B28BC) and moves on.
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
                                step = kEnd;
                            } else {
                                s2 = s2 > 0 ? s2 - 1 : s2 + 15;
                                s1 = rd16(ram, ring + u32(s2) * 2);
                                s3++; // 0x1B28DC
                                step = kTail;
                            }
                        } else {
                            // Flagged blend (0x1B2704..0x1B27C8): scan the list at ea; the
                            // id ends the frame; the terminator hands over to the next
                            // halfword check, or on the frame's first entry to the ring
                            // retry (the delay slot at 0x1B276C clears the pass flag, so
                            // the first entry always retries through the ring).
                            if (t0 == t0_init && old == 0) {
                                step = kEnd; // empty ring slot at function entry (0x1B272C)
                            } else {
                                u32 j = ea;
                                bool term = false;
                                for (;;) {
                                    const u32 x = rd16(ram, tbl13c + j * 2);
                                    if (x == 0) {
                                        term = true;
                                        break;
                                    }
                                    if (x == s1)
                                        break;
                                    j++;
                                }
                                if (!term) {
                                    step = kEnd; // the id appears (0x1B275C)
                                } else if (t0 == t0_init) {
                                    // The pass flag is cleared at 0x1B276C, so the frame's
                                    // first entry always retries through the ring.
                                    retry824();
                                } else {
                                    // The next-halfword check (0x1B2770..0x1B27C8): it
                                    // passes when the halfword is 0, names the id, or
                                    // (as a tbl15c index) blend_check passes; the s3++ at
                                    // 0x1B27CC is a likely-branch delay slot, so it runs
                                    // only when the test passes.
                                    const u32 h = rd16(ram, tbl13c + s5 + 2);
                                    bool pass;
                                    if (h < u19)
                                        pass = h == 0 || h == s1;
                                    else
                                        pass = blend_check(ram, s1, rec, s32(h) - s32(u19)) != 0;
                                    if (pass) {
                                        s3++; // 0x1B27CC
                                        step = kTail;
                                    } else {
                                        retry824();
                                    }
                                }
                            }
                        }
                    }
                    if (step == kTail) { // 0x1B28E0
                        t0--;
                        if (t0 < 0) {
                            step = kEnd;
                        } else {
                            s5 = s3 * 2;
                            v1 = rd16(ram, tbl13c + s5);
                            if (v1 == 0) {
                                applyFlag = true; // 0x1B2900..0x1B2904
                                step = kEnd;
                            } else {
                                step = kLoop; // next entry (0x1B28F8 → 0x1B2618)
                            }
                        }
                    }
                }
                apply = applyFlag; // 0x1B290C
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
