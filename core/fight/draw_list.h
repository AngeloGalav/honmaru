#pragma once

// The frame's display list (J8.6, docs/specs/draw_pass.md §1): the ring of DMA packets at 0x100000 every drawing routine
// adds to. The original builds each piece in the scratchpad and copies it out; the ports write their pieces in host memory.

#include <array>
#include <cstring>

#include "base/bytes.h"
#include "fight/vec4.h"

namespace t4r::fight {

constexpr u32 kDrawList = 0x100000, kDrawListEnd = 0x180000;

// Where the next packet goes: the scratchpad channel's own address register in the original. One per thread.
u32 draw_list_at();
u32 draw_list_most(); // the end of what has been written since draw_list_open(true)
void draw_list_set(u32 at);
// Whether the 2D goes to the list (or to layout2d.h's sink).
bool draw_list_open();
void draw_list_open(bool open);

// fn @ 0x1803B0: `qwords` more at the end of the list.
void draw_send(std::span<u8> ram, const void* from, u32 qwords);
// The same from the game's RAM (0x180368, then 0x1803B0).
void draw_send_ram(std::span<u8> ram, u32 from, u32 qwords);
// fn @ 0x180320 and what always follows it: the data of the DMA tag at `tag`.
void draw_send_tag(std::span<u8> ram, u32 tag);

// A piece being written.
class Packet {
  public:
    Packet() {} // written out, or Packet() would clear its 16 KB first
    Packet& w(u32 a, u32 b, u32 c, u32 d) { // four words
        const u32 v[4] = {a, b, c, d};
        std::memcpy(&w_[n_], v, 16);
        n_ += 4;
        return *this;
    }
    Packet& d(u64 a, u64 b) { return w(u32(a), u32(a >> 32), u32(b), u32(b >> 32)); }
    Packet& v(const vec::V4& a) { return w(a.v[0], a.v[1], a.v[2], a.v[3]); }
    Packet& m(const vec::Mat& a) { return v(a[0]).v(a[1]).v(a[2]).v(a[3]); }
    Packet& ram(ByteSpan from, u32 at, u32 qwords) {
        std::memcpy(&w_[n_], from.data() + at, 16 * qwords);
        n_ += 4 * qwords;
        return *this;
    }
    // A tag that has the DMAC fetch `qwords` at `at`, with two VIF codes in it.
    Packet& ref(u32 at, u32 qwords, u32 vif0, u32 vif1) { return w(0x30000000 | qwords, at & 0x9FFFFFFF, vif0, vif1); }
    u32& operator[](u32 word) { return w_[word]; }
    u32 qwords() const { return n_ / 4; }
    void send(std::span<u8> to) const { draw_send(to, w_.data(), qwords()); }

  private:
    std::array<u32, 4096> w_; // no more than the scratchpad
    u32 n_ = 0;
};

// fn @ 0x1D7060(register, value) and its short forms 0x1D6E50 (TEX0), 0x1D6EB0 (CLAMP), 0x1D6F10 (ALPHA), 0x1D6F80 (TEST).
void draw_register(std::span<u8> ram, u32 reg, u64 value);
// fn @ 0x1D6DF8: the end of a group.
void draw_flush(std::span<u8> ram);
// fn @ 0x1DA3E8(n, places, colours, sts): a strip on the screen.
void draw_strip(std::span<u8> ram, u32 n, const vec::V4* places, const vec::V4* colours, const vec::V4* sts);
// fn @ 0x1D8ED8(places, colours, sts): four corners in a strip; nothing when one of the middle two is off the GS's plane.
void draw_quad(std::span<u8> ram, const vec::V4* places, const vec::V4* colours, const vec::V4* sts);
// The same for three or four corners, with one colour (`smooth` false) or one each, with a picture or without (`sts` null):
// 0x1D7770, 0x1D7DA0, 0x1D7A70, 0x1D80C0, 0x1D8410, 0x1D8B28, 0x1D8778, 0x1D8ED8. A triangle needs all its corners.
void draw_polygon(std::span<u8> ram, u32 n, bool smooth, const vec::V4* places, const vec::V4* colours, const vec::V4* sts);

} // namespace t4r::fight
