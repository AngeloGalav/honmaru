#pragma once

// The virtual file system the engine reads assets through: the user's disc (DATA.BIN records) with an
// optional mod directory shadowing records (docs/ARCHITECTURE.md: mods over DATA.BIN). The engine never
// touches the disc except through this.

#include <memory>
#include <string>
#include <vector>

#include "disc/disc.h"

namespace t4r {

class Vfs {
public:
    // mod_dir may be empty (no mods). Files named rec<N>.bin in it shadow record N.
    bool open(const std::string& iso_path, const std::string& mod_dir, std::string& err);

    const Disc& disc() const { return *disc_; }
    const DataBinIndex& index() const { return disc_->index(); }

    // The bytes of a record as the game sees them: decoded, LZ containers decompressed (src/disc/lz.h),
    // or the mod's file if one shadows it.
    Bytes read_record(int rec) const;
    bool record_is_modded(int rec) const;

private:
    std::unique_ptr<Disc> disc_;
    std::string mod_dir_;
};

} // namespace t4r
