#include "save/cardfile.h"

#include <cstring>

#include "base/bytes.h"

namespace t4r {

namespace {
struct Card {
    const std::vector<uint8_t>& d;
    int raw = 512; // bytes per page on disk (528 with ECC)
    int plen = 0, ppc = 0;
    u32 alloc = 0, root = 0;
    u32 ifc[32] = {};

    bool open(std::string& err) {
        if (d.size() % 528 == 0)
            raw = 528;
        else if (d.size() % 512 == 0)
            raw = 512;
        else {
            err = "card: size is not a whole number of pages";
            return false;
        }
        if (d.size() < size_t(2 * raw) ||
            std::memcmp(d.data(), "Sony PS2 Memory Card Format", 25) != 0) {
            err = "card: not a PS2 memory-card image";
            return false;
        }
        auto rd16le = [&](int a) -> int { return int(d[a]) | int(d[a + 1]) << 8; };
        auto rd32le = [&](int a) -> u32 {
            return u32(d[a]) | u32(d[a + 1]) << 8 | u32(d[a + 2]) << 16 | u32(d[a + 3]) << 24;
        };
        plen = rd16le(0x28);
        ppc = rd16le(0x28 + 2);
        alloc = rd32le(0x34);
        root = rd32le(0x3C);
        for (int i = 0; i < 32; i++)
            ifc[i] = rd32le(0x50 + 4 * i);
        if (plen <= 0 || ppc <= 0) {
            err = "card: bad superblock";
            return false;
        }
        return true;
    }
    // One page, ECC bytes stripped.
    void page(int n, std::vector<uint8_t>& out) const {
        const uint8_t* p = d.data() + size_t(n) * raw;
        out.insert(out.end(), p, p + 512);
    }
    // One cluster: ppc pages concatenated.
    std::vector<uint8_t> clus(u32 c) const {
        std::vector<uint8_t> out;
        out.reserve(size_t(ppc) * 512);
        for (int i = 0; i < ppc; i++)
            page(int(c) * ppc + i, out);
        return out;
    }
    u32 fat(u32 n) const {
        int per = plen * ppc / 4; // FAT entries per cluster
        u32 ind = rd(clus(ifc[n / per / per]), 4 * int((n / per) % per));
        return rd(clus(ind), 4 * int(n % per));
    }
    static u32 rd(const std::vector<uint8_t>& v, size_t a) {
        if (a + 4 > v.size())
            return 0;
        return u32(v[a]) | u32(v[a + 1]) << 8 | u32(v[a + 2]) << 16 | u32(v[a + 3]) << 24;
    }
    // A cluster chain starting at c, length bytes long.
    std::vector<uint8_t> read(u32 c, u32 length) const {
        std::vector<uint8_t> out;
        while (out.size() < length) {
            std::vector<uint8_t> cl = clus(alloc + c);
            out.insert(out.end(), cl.begin(), cl.end());
            u32 v = fat(c);
            if (v == 0xFFFFFFFFu || !(v & 0x80000000u))
                break;
            c = v & 0x7FFFFFFFu;
        }
        if (out.size() > length)
            out.resize(length);
        return out;
    }
};

bool walk(Card& card, u32 clus, u32 n_dirents, const std::string& prefix, const std::string& want,
          std::vector<uint8_t>& out, std::string& err) {
    std::vector<uint8_t> data = card.read(clus, n_dirents * 512);
    for (u32 i = 0; i < n_dirents; i++) {
        const uint8_t* e = data.data() + size_t(i) * 512;
        if (size_t(i) * 512 + 0x60 > data.size())
            break;
        u16 mode = u16(e[0]) | u16(e[1]) << 8;
        auto rd_at = [&](int a) -> u32 {
            return u32(e[a]) | u32(e[a + 1]) << 8 | u32(e[a + 2]) << 16 | u32(e[a + 3]) << 24;
        };
        u32 length = rd_at(4);
        u32 cl = rd_at(0x10);
        std::string name;
        for (int k = 0; k < 32 && e[0x40 + k]; k++)
            name += char(e[0x40 + k]);
        if (!(mode & 0x8000) || name == "." || name == "..")
            continue;
        if (mode & 0x20) { // subdirectory
            if (walk(card, cl, length, prefix + name + "/", want, out, err))
                return true;
        } else if (prefix + name == want) {
            out = card.read(cl, length);
            return true;
        }
    }
    return false;
}
} // namespace

bool card_is_card(const std::vector<uint8_t>& img) {
    return img.size() >= 25 && std::memcmp(img.data(), "Sony PS2 Memory Card Format", 25) == 0;
}

bool card_read_file(const std::vector<uint8_t>& img, const std::string& want,
                    std::vector<uint8_t>& out, std::string& err) {
    Card card{img};
    if (!card.open(err))
        return false;
    u32 root_n = Card::rd(card.read(card.root, 512), 4); // root dirents, from the first block
    if (walk(card, card.root, root_n, "", want, out, err))
        return true;
    err = "card: " + want + " not found";
    return false;
}

} // namespace t4r
