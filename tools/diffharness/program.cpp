#include "program.h"

#include <algorithm>
#include <cctype>
#include <fstream>

namespace t4r::diff {
namespace {

constexpr size_t kSector = 2048;

Bytes read_range(std::ifstream& f, u64 off, size_t n) {
    Bytes b(n);
    f.seekg(std::streamoff(off));
    f.read(reinterpret_cast<char*>(b.data()), std::streamsize(n));
    if (size_t(f.gcount()) != n) throw FormatError("short read");
    return b;
}

// File in the ISO9660 root directory, by name (case-insensitive, ";1" ignored).
bool iso_find_root(std::ifstream& f, const std::string& want, u32& lba, u32& size) {
    Bytes pvd = read_range(f, 16 * kSector, kSector);
    if (std::string(pvd.begin() + 1, pvd.begin() + 6) != "CD001") throw FormatError("not an ISO9660 image");
    const u32 root_lba = rd32(pvd, 156 + 2), root_size = rd32(pvd, 156 + 10);
    Bytes dir = read_range(f, u64(root_lba) * kSector, root_size);
    for (size_t o = 0; o < dir.size();) {
        const u8 len = dir[o];
        if (!len) { o = (o / kSector + 1) * kSector; continue; }
        std::string name(dir.begin() + o + 33, dir.begin() + o + 33 + dir[o + 32]);
        if (auto semi = name.find(';'); semi != std::string::npos) name.resize(semi);
        auto up = [](std::string s) { for (char& c : s) c = char(std::toupper(u8(c))); return s; };
        if (up(name) == up(want)) {
            lba = rd32(dir, o + 2);
            size = rd32(dir, o + 10);
            return true;
        }
        o += len;
    }
    return false;
}

std::string boot_name(const std::string& cnf) {
    size_t p = cnf.find("BOOT2");
    if (p == std::string::npos) throw FormatError("SYSTEM.CNF has no BOOT2 line");
    size_t e = cnf.find_first_of(";\r\n", p);
    std::string v = cnf.substr(p, e - p);
    size_t s = v.find_last_of("\\:");
    return v.substr(s + 1);
}

// $gp and the BSS clear range from the start-up code (lui/addiu/ori into registers, `sq zero` loop, move to $gp).
void startup_info(ByteSpan img, ProgramInfo& p) {
    u32 regs[32] = {};
    for (u32 pc = p.entry; pc < p.entry + 48 * 4 && pc - p.load + 4 <= img.size(); pc += 4) {
        const u32 op = rd32(img, pc - p.load);
        const u32 rs = (op >> 21) & 31, rt = (op >> 16) & 31, rd = (op >> 11) & 31;
        if ((op >> 26) == 0x0F) regs[rt] = (op & 0xFFFF) << 16;                                  // lui
        else if ((op >> 26) == 0x09 || (op >> 26) == 0x08) regs[rt] = regs[rs] + u32(s32(s16(op & 0xFFFF))); // addiu
        else if ((op >> 26) == 0x0D) regs[rt] = regs[rs] | (op & 0xFFFF);                        // ori
        else if ((op >> 26) == 0x1F && !p.bss_start) { p.bss_start = regs[rs]; p.bss_end = regs[3]; } // sq: BSS clear
        else if ((op >> 26) == 0 && rd == 28 && rt == 0 && ((op & 0x3F) == 0x2D || (op & 0x3F) == 0x21 || (op & 0x3F) == 0x25))
            p.gp = regs[rs];                                                                       // move $gp, rs
    }
}

LoadedProgram parse_elf(ByteSpan raw) {
    if (raw.size() < 0x34 || rd32(raw, 0) != 0x464C457F || raw[4] != 1 || raw[5] != 1)
        throw FormatError("not a 32-bit little-endian ELF");
    LoadedProgram out;
    ProgramInfo& p = out.info;
    p.entry = rd32(raw, 0x18);
    const u32 phoff = rd32(raw, 0x1C), shoff = rd32(raw, 0x20);
    const u16 phentsize = rd16(raw, 0x2A), phnum = rd16(raw, 0x2C), shentsize = rd16(raw, 0x2E), shnum = rd16(raw, 0x30),
              shstrndx = rd16(raw, 0x32);
    u32 lo = ~0u, hi = 0;
    for (u16 k = 0; k < phnum; ++k) {
        const size_t h = phoff + size_t(k) * phentsize;
        if (rd32(raw, h) == 1 && rd32(raw, h + 16)) {
            lo = std::min(lo, rd32(raw, h + 8));
            hi = std::max(hi, rd32(raw, h + 8) + rd32(raw, h + 16));
        }
    }
    if (lo >= hi || hi - lo > 0x02000000) throw FormatError("ELF has no usable PT_LOAD segment");
    out.image.assign(hi - lo, 0);
    for (u16 k = 0; k < phnum; ++k) {
        const size_t h = phoff + size_t(k) * phentsize;
        const u32 off = rd32(raw, h + 4), vaddr = rd32(raw, h + 8), filesz = rd32(raw, h + 16);
        if (rd32(raw, h) == 1 && filesz) {
            if (size_t(off) + filesz > raw.size()) throw FormatError("PT_LOAD past the end of the file");
            std::copy_n(raw.begin() + off, filesz, out.image.begin() + (vaddr - lo));
        }
    }
    p.load = lo;
    p.image_size = u32(out.image.size());
    u32 sbss = 0, bss_end = 0;
    if (shoff && shstrndx < shnum) {
        const u32 strtab = rd32(raw, shoff + size_t(shstrndx) * shentsize + 16);
        for (u16 k = 0; k < shnum; ++k) {
            const size_t h = shoff + size_t(k) * shentsize;
            const char* name = reinterpret_cast<const char*>(raw.data() + strtab + rd32(raw, h));
            const u32 addr = rd32(raw, h + 12), size = rd32(raw, h + 20);
            if (std::string(name) == ".text") p.text_end = addr + size;
            if (std::string(name) == ".sbss") sbss = addr;
            if (std::string(name) == ".bss") bss_end = addr + size;
        }
    }
    startup_info(out.image, p);
    if (!p.bss_start && sbss) { p.bss_start = sbss; p.bss_end = bss_end; }
    if (!p.text_end || !p.gp || !p.bss_start || p.bss_end <= p.bss_start)
        throw FormatError("could not find the program layout (.text, $gp, BSS)");
    return out;
}

} // namespace

LoadedProgram load_program_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw FormatError("cannot open " + path);
    Bytes head = read_range(f, 0, 4);
    if (rd32(head, 0) == 0x464C457F) {
        f.seekg(0, std::ios::end);
        Bytes all = read_range(f, 0, size_t(f.tellg()));
        LoadedProgram lp = parse_elf(all);
        lp.info.source = path;
        return lp;
    }
    u32 lba = 0, size = 0;
    if (!iso_find_root(f, "SYSTEM.CNF", lba, size)) throw FormatError("no SYSTEM.CNF in the disc's root");
    Bytes cnf = read_range(f, u64(lba) * kSector, size);
    const std::string elf = boot_name(std::string(cnf.begin(), cnf.end()));
    if (!iso_find_root(f, elf, lba, size)) throw FormatError("boot ELF " + elf + " not in the disc's root");
    LoadedProgram lp = parse_elf(read_range(f, u64(lba) * kSector, size));
    lp.info.source = path + ":" + elf; // full path: diff tests reopen the disc through it
    return lp;
}

} // namespace t4r::diff
