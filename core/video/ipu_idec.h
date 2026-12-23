#pragma once

// The PS2 IPU's IDEC command, as the front end's backdrop videos use it (menus.md §9.15): a slice-less run of
// MPEG-2 intra macroblocks decoded to 16x16 RGBA32 blocks. Written from ISO/IEC 13818-2 (VLC tables B-1, B-2,
// B-12 to B-15; inverse quantisation 7.4; mismatch control 7.4.4; the IDCT of annex A) and the IPU's
// command fields. Checked against the IPU's own output in a capture (tools/diffharness, ipu_idec).

#include <string>
#include <vector>

#include "base/bytes.h"

namespace t4r::video {

struct IdecParams {
    int dc_precision = 0;     // IPU_CTRL.IDP: 0..3 = 8..11 bits
    bool alternate_scan = false;
    bool intra_vlc_one = false; // IPU_CTRL.IVF: table B-15 instead of B-14
    bool q_scale_type = false;  // IPU_CTRL.QST: the non-linear quantiser scale
    bool mpeg1 = false;         // IPU_CTRL.MP1
    bool dct_type_bit = false;  // the command's DTD: a dct_type bit per macroblock
    int qsc = 1;                // the command's initial quantiser_scale_code
    u8 intra_matrix[64]{};      // as SETIQ received it: zigzag order
    int th0 = 0, th1 = 0;       // SETTH: the alpha thresholds of the colour conversion
};

// The header byte of a backdrop frame (menus.md §9.15) applied to the IPU_CTRL fields and the DTD bit.
void idec_apply_header(IdecParams& p, u8 header);

// The MPEG-2 default intra matrix in zigzag order (what the game's IPU init loads).
void idec_default_intra_matrix(u8 out[64]);

// Decodes `mbs` macroblocks from `bits` (the frame's data after its header byte) into out: mbs x 256 RGBA32
// pixels, R in the low byte, alpha on the GS scale (0x80 = 1.0). Returns false with err on a bad code.
bool idec_decode(ByteSpan bits, const IdecParams& p, int mbs, std::vector<u32>& out, std::string& err);

} // namespace t4r::video
