#pragma once

// The body pose writer (J8.1): the original's 0x182D28, the first step of the per-character pose
// update 0x183170. It writes the 20 body channels of the decoded motion into the skeleton's node
// locals, then solves the spine (nodes 1 and 2) from channel 6 and resets the toes (nodes 17, 21) to
// their rest rotation. Facts in docs/formats/skeleton.md §5.8 ("The body writer"). Works on a byte
// image of EE RAM indexed by EE address; float values are PS2 float bits.

#include "base/bytes.h"
#include "fight/vec4.h"

namespace t4r::fight {

// fn @ 0x18D9E0(dst, e): rows 0..2 of the rotation Rx(e[0]) Ry(e[1]) Rz(e[2]) (row vectors) and
// dst+0x3C = 1.0; row 3's x, y, z are left as they were. The sines and cosines come from the VU0
// polynomial 0x18D968. vf9 is the VU0 register the routine's y step reads before writing it (only
// the sign of a zero lane depends on it); it holds the z step's first row on return.
void euler_matrix(std::span<u8> ram, u32 dst, u32 e, u32 vf9[4]);
void euler_rows(vec::V4 r[3], u32 x, u32 y, u32 z, u32 vf9[4]); // the three rows, of the three angles

// The VU0 register vf9 as the ported routines leave it, for euler_matrix's stale read (above). Only
// 0x18D9E0 (the z step's first row) and 0x1D57C0 (row 1 of its first matrix) write vf9 among the
// routines the pose step runs (docs/specs/skeleton_steps.md §1); their table entries and body_write
// keep this copy up to date.
u32* vu0_vf9();
// While one lives, what its thread calls has a vf9 of its own (known by the place on the native stack: a thread's own variable costs too much on
// some machines). One at a time. join() makes that one the game's.
class Vf9Lane {
public:
    Vf9Lane();
    ~Vf9Lane();
    static void join();
};

// fn @ 0x18DB50(dst, e): rows 0..2 of Rz(e[2]) Ry(e[1]) Rx(e[0]) (row vectors), the same VU0
// sincos as euler_matrix. Row 2 is never built from the z step — the y step's third row carries
// it through — and the x step's first row is the implicit (1,0,0,0) that the vmaddaw.x adds to
// lane x only. Row 3 is not written.
void euler_matrix_zyx(std::span<u8> ram, u32 dst, u32 e);

// fn @ 0x182D28(id, f, recs, nodes): f is the fighter, recs the 23-record decoded motion (0x2DBA50
// in the game), nodes the skeleton's node array (rig+0x18C, 0x90 bytes each, local 4x4 first).
// The first argument (the character id) is unused. The VU0 state at entry only reaches node 2's
// first euler_matrix result, which the spine solve overwrites.
void body_write(std::span<u8> ram, u32 f, u32 recs, u32 nodes);

} // namespace t4r::fight
