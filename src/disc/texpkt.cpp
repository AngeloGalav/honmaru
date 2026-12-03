#include "disc/texpkt.h"

#include "base/bytes.h"

namespace t4r {

namespace {
// GIFtag NLOOP=1 NREG=4 PACKED, REGS = A+D x4 — the fixed header of every upload half.
constexpr u8 kAd4[16] = {0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40,
                         0xee, 0xee, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
constexpr u32 kPsmt4 = 0x14, kPsmt8 = 0x13, kCt32 = 0x00;
} // namespace

bool texpkt_is(ByteSpan d, size_t o, size_t hi) {
    if (o + 0x60 > hi || hi > d.size())
        return false;
    for (size_t i = 0; i < 16; i++)
        if (d[o + i] != kAd4[i])
            return false;
    if (d[o + 0x18] != 0x50 || d[o + 0x28] != 0x51 || d[o + 0x38] != 0x52 || d[o + 0x48] != 0x53)
        return false;
    if (((rd64(d, o + 0x50) >> 58) & 3) != 2) // IMAGE transfer (PATH1)
        return false;
    return o + 0x60 + texpkt_payload(d, o) <= hi;
}

u32 texpkt_payload(ByteSpan d, size_t o) { return u32((rd64(d, o + 0x50) & 0x7FFF) * 16); }

std::vector<Texpkt> texpkt_scan(ByteSpan d, size_t lo, size_t hi) {
    std::vector<Texpkt> out;
    if (hi == 0 || hi > d.size())
        hi = d.size();
    for (size_t j = lo; j + 16 <= hi; j++) {
        if (d[j] != 0x01 || !texpkt_is(d, j, hi))
            continue;
        u64 bb = rd64(d, j + 0x10), tr = rd64(d, j + 0x30);
        Texpkt p;
        p.offset = u32(j);
        p.dbp = u32((bb >> 32) & 0x3FFF);
        p.dbw = u32((bb >> 48) & 0x3F);
        p.psm = u32((bb >> 56) & 0x3F);
        p.width = u32(tr & 0xFFF);
        p.height = u32((tr >> 32) & 0xFFF);
        p.payload = texpkt_payload(d, j);
        out.push_back(p);
    }
    return out;
}

bool texpkt_clut(ByteSpan d, const Texpkt& pkt, std::vector<u32>& clut_out) {
    size_t n = size_t(pkt.width) * pkt.height;
    if (pkt.psm != kCt32 || (n != 16 && n != 256) || pkt.payload < n * 4)
        return false;
    clut_out.clear();
    for (size_t i = 0; i < n; i++)
        clut_out.push_back(rd32(d, pkt.offset + 0x60 + i * 4) | 0xFF000000u); // stored R,G,B,0
    return true;
}

bool texpkt_decode(ByteSpan d, const Texpkt& pkt, const u32* clut, size_t n_clut, Bytes& rgba_out) {
    size_t px = size_t(pkt.width) * pkt.height;
    if ((pkt.psm == kPsmt4 && (n_clut != 16 || pkt.payload < (px + 1) / 2)) ||
        (pkt.psm == kPsmt8 && (n_clut != 256 || pkt.payload < px)) ||
        (pkt.psm != kPsmt4 && pkt.psm != kPsmt8) || px == 0)
        return false;
    size_t o = pkt.offset + 0x60;
    rgba_out.clear();
    rgba_out.reserve(px * 4);
    for (size_t i = 0; i < px; i++) {
        u32 idx;
        if (pkt.psm == kPsmt4) // even pixel in the low nibble (verified)
            idx = (d[o + (i >> 1)] >> (i & 1 ? 4 : 0)) & 0xF;
        else
            idx = d[o + i];
        rgba_out.insert(rgba_out.end(), reinterpret_cast<const u8*>(&clut[idx]),
                        reinterpret_cast<const u8*>(&clut[idx]) + 4);
    }
    return true;
}

namespace {
// Walk d and call fn(k, pkt, clut) for each texture whose matching CLUT follows it.
template <class F> void each_decodable(ByteSpan d, F fn) {
    std::vector<Texpkt> pkts = texpkt_scan(d, 0, d.size());
    for (size_t k = 0; k < pkts.size(); k++) {
        const Texpkt& t = pkts[k];
        if (t.psm != kPsmt4 && t.psm != kPsmt8)
            continue;
        size_t want = size_t(t.psm == kPsmt4 ? 16 : 256);
        std::vector<u32> clut;
        if (k + 1 < pkts.size())
            texpkt_clut(d, pkts[k + 1], clut);
        if (clut.size() != want)
            continue; // CLUT not adjacent at the matching depth (open for large PSMT8 atlases)
        fn(k, t, clut);
    }
}
} // namespace

size_t texpkt_count(ByteSpan d) {
    size_t n = 0;
    each_decodable(d, [&](size_t, const Texpkt&, const std::vector<u32>&) { n++; });
    return n;
}

bool texpkt_decode_nth(ByteSpan d, size_t index, Bytes& rgba_out, u32& w, u32& h) {
    bool found = false, done = false;
    size_t i = 0;
    each_decodable(
        d, [&](size_t, const Texpkt& t, const std::vector<u32>& clut) {
            if (done || i++ != index)
                return;
            found = true;
            done = texpkt_decode(d, t, clut.data(), clut.size(), rgba_out);
            w = t.width;
            h = t.height;
        });
    return found && done;
}

} // namespace t4r
