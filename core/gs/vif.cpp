#include "gs/vif.h"

#include <algorithm>
#include <cstring>

#include "base/probe.h"
#include "gs/gs.h"

namespace t4r::gs {

namespace {
inline u32 w32(const u8* p) {
    u32 v;
    std::memcpy(&v, p, 4);
    return v;
}
size_t unpack_bytes(u32 code) {
    const u32 vn = code >> 26 & 3, vl = code >> 24 & 3, num = (code >> 16 & 255) ? code >> 16 & 255 : 256;
    const size_t bits = vl == 3 ? 16 : size_t(32 >> vl) * (vn + 1);
    return (bits * num + 31) / 32 * 4;
}
// Bytes of data after a VIF code.
size_t payload(u32 c) {
    const u32 cmd = c >> 24 & 0x7F;
    switch (cmd) {
    case 0x20: return 4;
    case 0x30: case 0x31: return 16;
    case 0x4A: return ((c >> 16 & 255) ? c >> 16 & 255 : 256) * 8;
    case 0x50: case 0x51: return ((c & 0xFFFF) ? size_t(c & 0xFFFF) : 65536) * 16;
    default: return (cmd & 0x60) == 0x60 ? unpack_bytes(c) : 0;
    }
}
} // namespace

void Vif1::call(u32 pc) {
    top = tops_, itop = itops_;
    {
        T4R_PROBE(kProgram);
        run(pc);
    }
    dbf_ = !dbf_;
    tops_ = base_ + (dbf_ ? ofst_ : 0);
}

void Vif1::xgkick(u32 q) {
    T4R_PROBE(kKick);
    // The packet may wrap round the memory's end; it stops at the tag with EOP.
    q &= 1023;
    for (int guard = 0; guard < 1024; guard++) {
        const u8* t = mem + q * 16;
        u64 lo;
        std::memcpy(&lo, t, 8);
        const u32 nloop = u32(lo & 0x7FFF), flg = u32(lo >> 58 & 3), nreg = u32(lo >> 60) ? u32(lo >> 60) : 16;
        const u32 n = 1 + (flg == 0 ? nloop * nreg : flg == 1 ? (nloop * nreg + 1) / 2 : nloop);
        const u32 first = std::min(n, 1024 - q);
        gs_.gif(t, first, 1);
        if (first < n)
            gs_.gif(mem, std::min(n - first, 1024u), 1);
        q = (q + n) & 1023;
        if (lo & 0x8000)
            break;
    }
}

void Vif1::unpack(u32 c, const u8* d) {
    T4R_PROBE(kUnpack);
    const u32 vn = c >> 26 & 3, vl = c >> 24 & 3, num = (c >> 16 & 255) ? c >> 16 & 255 : 256;
    const bool usn = c >> 14 & 1, masked = c >> 28 & 1;
    u32 a = (c & 0x3FF) + ((c >> 15 & 1) ? tops_ : 0);
    const u32 comps = vn + 1;
    if (!masked && mode_ == 0 && (vl != 3 || comps == 4)) { // nearly all of them: no arithmetic on the way
        const u32 skip = cl_ > wl_ && wl_ ? cl_ - wl_ : 0, run = skip ? wl_ : num;
        const auto spread = [&](auto quad) {
            for (u32 e = 0, k = 0; e < num; e++, a++) {
                if (k == run)
                    k = 0, a += skip;
                k++;
                quad(mem + (a & 1023) * 16, e);
            }
        };
        const auto small = [&]<class T, u32 kComps>() {
            spread([&](u8* q, u32 e) {
                T v[4];
                std::memcpy(v, d + size_t(e) * kComps * sizeof(T), kComps * sizeof(T));
                u32 x[4];
                for (u32 k = 0; k < kComps; k++)
                    x[k] = u32(s32(v[k]));
                if (kComps == 1)
                    x[1] = x[2] = x[3] = x[0];
                else if (kComps == 2)
                    x[2] = x[0], x[3] = x[1];
                std::memcpy(q, x, kComps == 3 ? 12 : 16);
            });
        };
        const auto by_comps = [&]<class T>() {
            switch (comps) {
            case 1: small.template operator()<T, 1>(); break;
            case 2: small.template operator()<T, 2>(); break;
            case 3: small.template operator()<T, 3>(); break;
            default: small.template operator()<T, 4>(); break;
            }
        };
        if (vl == 0 && comps == 4 && !skip && (a & 1023) + num <= 1024)
            std::memcpy(mem + (a & 1023) * 16, d, size_t(num) * 16);
        else if (vl == 0)
            by_comps.template operator()<u32>();
        else if (vl == 1)
            usn ? by_comps.template operator()<u16>() : by_comps.template operator()<s16>();
        else if (vl == 2)
            usn ? by_comps.template operator()<u8>() : by_comps.template operator()<s8>();
        else
            spread([&](u8* q, u32 e) {
                u16 h;
                std::memcpy(&h, d + 2 * e, 2);
                const u32 x[4] = {(h & 0x1Fu) << 3, (h >> 5 & 0x1Fu) << 3, (h >> 10 & 0x1Fu) << 3, (h >> 15 & 1u) << 7};
                std::memcpy(q, x, 16);
            });
        return;
    }
    u32 turn = 0; // which of a cycle's writes this is: counted, as a division is dear
    const u32 turns = std::max(wl_, 1u);
    for (u32 e = 0; e < num; e++) {
        u32 v[4];
        if (vl == 3) {
            u16 h;
            std::memcpy(&h, d + 2 * e, 2);
            v[0] = (h & 0x1Fu) << 3, v[1] = (h >> 5 & 0x1Fu) << 3, v[2] = (h >> 10 & 0x1Fu) << 3, v[3] = (h >> 15 & 1u) << 7;
        } else {
            for (u32 k = 0; k < comps; k++) {
                const size_t i = size_t(e) * comps + k;
                if (vl == 0)
                    v[k] = w32(d + 4 * i);
                else if (vl == 1) {
                    u16 h;
                    std::memcpy(&h, d + 2 * i, 2);
                    v[k] = usn ? h : u32(s32(s16(h)));
                } else
                    v[k] = usn ? d[i] : u32(s32(s8(d[i])));
            }
            if (comps == 1)
                v[1] = v[2] = v[3] = v[0];
            else if (comps == 2)
                v[2] = v[0], v[3] = v[1]; // undefined on the hardware; what it reads in practice
            else if (comps == 3)
                v[3] = 0;
        }
        u8* q = mem + (a & 1023) * 16;
        for (u32 k = 0; k < 4; k++) {
            u32 x = v[k];
            if (masked) {
                const u32 m = mask_ >> (std::min(turn, 3u) * 8 + 2 * k) & 3;
                if (m == 3)
                    continue;
                if (m == 1)
                    x = row_[k];
                else if (m == 2)
                    x = col_[std::min(turn, 3u)];
            } else if (comps == 3 && k == 3) {
                continue; // V3 leaves w alone
            } else if (mode_ == 1) {
                x += row_[k];
            } else if (mode_ == 2) {
                x = row_[k] += x;
            }
            std::memcpy(q + 4 * k, &x, 4);
        }
        if (++turn == turns)
            turn = 0;
        a += (cl_ >= wl_ && wl_ && turn == 0) ? cl_ - wl_ + 1 : 1;
    }
}

void Vif1::feed(const u8* data, size_t bytes) {
    const u8* p = data;
    size_t n = bytes;
    if (!pending_.empty()) { // finish the code the last call broke off
        const size_t want = 4 + payload(w32(pending_.data())), take = std::min(want - pending_.size(), n);
        pending_.insert(pending_.end(), p, p + take);
        p += take, n -= take;
        if (pending_.size() < want)
            return;
        std::vector<u8> whole;
        whole.swap(pending_);
        feed(whole.data(), whole.size());
    }
    while (n >= 4) {
        const u32 c = w32(p);
        const size_t len = payload(c);
        if (n < 4 + len) {
            pending_.assign(p, p + n);
            return;
        }
        const u8* d = p + 4;
        const u32 imm = c & 0xFFFF;
        switch (c >> 24 & 0x7F) {
        case 0x01: cl_ = imm & 255, wl_ = imm >> 8; break;
        case 0x02: ofst_ = imm & 1023, dbf_ = false, tops_ = base_; break;
        case 0x03: base_ = imm & 1023; break;
        case 0x04: itops_ = imm & 1023; break;
        case 0x05: mode_ = imm & 3; break;
        case 0x0A: marked(imm); break;
        case 0x14: case 0x15: call(imm); break;
        case 0x17: call(next_pc_); break;
        case 0x20: mask_ = w32(d); break;
        case 0x30: std::memcpy(row_, d, 16); break;
        case 0x31: std::memcpy(col_, d, 16); break;
        case 0x4A: micro(imm, d, u32(len / 8)); break;
        case 0x50: case 0x51: {
            T4R_PROBE(kDirect);
            gs_.gif(d, len / 16, 2);
            break;
        }
        default:
            if ((c >> 24 & 0x60) == 0x60)
                unpack(c, d);
            break; // NOP, the flushes and MARK
        }
        p += 4 + len, n -= 4 + len;
    }
}

size_t Vif1::chain(std::span<const u8> ram, std::span<const u8> scratch, u32 tag) {
    u32 stack[2];
    int depth = 0;
    pending_.clear();
    auto at = [&](u32 a, size_t n) -> const u8* {
        if (a & 0x80000000) {
            a &= 0x3FFF;
            return a + n <= scratch.size() ? scratch.data() + a : nullptr;
        }
        a &= 0x1FFFFFFF;
        if (a - copy_of.at < copy_of.bytes.size())
            return a - copy_of.at + n <= copy_of.bytes.size() ? copy_of.bytes.data() + (a - copy_of.at) : nullptr;
        return a + n <= ram.size() ? ram.data() + a : nullptr;
    };
    for (size_t count = 1; count < 200000; count++) {
        const u8* t = at(tag, 16);
        if (!t)
            return 0;
        const u32 w0 = w32(t), addr = w32(t + 4) & ~15u, qwc = w0 & 0xFFFF, id = w0 >> 28 & 7;
        feed(t + 8, 8); // the tag's own two VIF codes (TTE)
        u32 from = tag + 16, next = tag + 16 + qwc * 16;
        bool end = false;
        switch (id) {
        case 0: from = addr, end = true; break;
        case 1: break;
        case 2: next = addr; break;
        case 3: case 4: from = addr, next = tag + 16; break;
        case 5:
            if (depth == 2)
                return 0;
            stack[depth++] = next, next = addr;
            break;
        case 6:
            if (depth == 0)
                end = true;
            else
                next = stack[--depth];
            break;
        default: end = true; break;
        }
        if (qwc) {
            const u8* d = at(from, size_t(qwc) * 16);
            if (!d)
                return 0;
            if ((id != 3 && id != 4 && id != 0) || !pending_.empty() || !block(from, {d, size_t(qwc) * 16}))
                feed(d, size_t(qwc) * 16);
        }
        if (end)
            return count;
        tag = next;
    }
    return 0;
}

} // namespace t4r::gs
