#pragma once

// The path a display list takes to the GS: a DMA chain in the game's RAM, VIF1's unpacker and VU1's data
// memory (docs/specs/gs_core.md §3). What a VU1 program does is the owner's: MSCAL calls run().

#include <vector>

#include "base/bytes.h"

namespace t4r::gs {

class Gs;

class Vif1 {
  public:
    explicit Vif1(Gs& gs) : gs_(gs) {}
    virtual ~Vif1() = default;

    // Walk the chain whose first tag is at `tag`; stops at END, REFE or an unbalanced RET. `scratch` is
    // the scratchpad (addresses with bit 31). Returns the number of tags, 0 if the chain is broken.
    size_t chain(std::span<const u8> ram, std::span<const u8> scratch, u32 tag);
    // Part of the RAM as it was when the list was made; chain() reads it there.
    struct Copy {
        u32 at = 0;
        ByteSpan bytes;
    } copy_of;
    void feed(const u8* data, size_t bytes); // VIF codes, whole words; a code's data may span calls

    alignas(16) u8 mem[16384]{}; // VU1's data memory
    u32 top = 0, itop = 0;       // what XTOP and XITOP read

  protected:
    virtual void run(u32 pc) = 0;             // MSCAL, in instruction pairs
    virtual void micro(u32, const u8*, u32) {} // MPG: address, code, instruction pairs
    virtual bool block(u32 at, ByteSpan data) { return (void)at, (void)data, false; } // a block the list refers to, whole: true: done, `turns` has been told
    virtual void marked(u32 number) { (void)number; } // ours: a model of the scene (gs/scene.h) is drawn here
    void turns(u32 calls) { // as so many programs' calls leave the double buffer
        if (calls & 1)
            dbf_ = !dbf_;
        tops_ = base_ + (dbf_ ? ofst_ : 0);
    }
    u32 buffer_base() const { return base_; }
    u32 buffer_offset() const { return ofst_; }
    virtual void xgkick(u32 qword);           // PATH1 from VU1's memory
    Gs& gs_;
    u32 next_pc_ = 0; // where MSCNT continues

  private:
    void unpack(u32 code, const u8* d);
    void call(u32 pc);
    std::vector<u8> pending_;
    u32 cl_ = 4, wl_ = 4, base_ = 0, ofst_ = 0, tops_ = 0, itops_ = 0, mode_ = 0;
    u32 mask_ = 0, row_[4]{}, col_[4]{};
    bool dbf_ = false;
};

} // namespace t4r::gs
