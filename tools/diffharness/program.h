#pragma once

// The user's program for the harness: the boot ELF read straight from the disc image (ISO9660 root, SYSTEM.CNF's
// BOOT2 line), or an ELF given directly. Nothing is written to disk.

#include "base/bytes.h"

#include <string>

namespace t4r::diff {

// Layout of the loaded program, derived from the ELF and its start-up code.
struct ProgramInfo {
    u32 load = 0, entry = 0, text_end = 0, bss_start = 0, bss_end = 0, gp = 0;
    u32 image_size = 0;
    std::string source; // "disc.iso:SLUS_203.28"
};

struct LoadedProgram {
    Bytes image; // file-backed PT_LOAD bytes from `info.load`
    ProgramInfo info;
};

// Throws FormatError when the file is neither an ISO with a bootable ELF nor an ELF.
LoadedProgram load_program_file(const std::string& path);

} // namespace t4r::diff
