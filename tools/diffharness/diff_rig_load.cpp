// Differential tests for the loader's fighter and stage files (docs/specs/loader.md §8, §9). A capture only has
// files whose hook has already run, so these replay RAM images taken just before each hook: T4R_HOOK_DIR names a
// folder of them, k<kind>_s<slot>.bin, made on the user's machine by the app's own loading. Skipped without it.

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "fight/dispatch.h"
#include "state_run.h"

namespace t4r::diff {

namespace {

// Runs the post-load hook on every image whose kind is in [from, to).
void replay(DiffContext& ctx, u32 from, u32 to) {
    const char* dir = std::getenv("T4R_HOOK_DIR");
    if (!dir) {
        ctx.note("skipped: set T4R_HOOK_DIR to a folder of images taken before each post-load hook");
        return;
    }
    std::vector<std::string> files;
    for (const auto& e : std::filesystem::directory_iterator(dir))
        files.push_back(e.path().filename().string());
    std::sort(files.begin(), files.end());
    const char* old = std::getenv("T4R_FIGHT_STATE");
    const std::string before = old ? old : "";
    for (const std::string& name : files) {
        if (name.size() < 11 || name[0] != 'k')
            continue;
        const u32 kind = u32(std::stoul(name.substr(1, 2), nullptr, 16));
        const u32 slot = u32(std::stoul(name.substr(5, 2), nullptr, 16));
        if (kind < from || kind >= to)
            continue;
        ctx.note(name);
        setenv("T4R_FIGHT_STATE", (std::string(dir) + "/" + name).c_str(), 1);
        run_state(ctx, 0x202D78, 1, [slot](std::span<u8>, Rng&) -> std::vector<u32> {
            return {0x2C1148 + 0x54 * slot};
        });
    }
    setenv("T4R_FIGHT_STATE", before.c_str(), 1);
}

} // namespace

DIFF_TEST(hooks_stage, "0x202D78 on a stage's files, kinds 0-0x11, each just loaded vs t4r::fight") { replay(ctx, 0, 0x12); }
DIFF_TEST(hooks_rig, "0x202D78 on the fighters' files, kinds 0x12-0x20, each just loaded vs t4r::fight") {
    replay(ctx, 0x12, 0x21);
}
DIFF_TEST(hooks_other, "0x202D78 on the 2D's and the effects' files, kinds 0x21 on, each just loaded vs t4r::fight") {
    replay(ctx, 0x21, 0x100);
}

} // namespace t4r::diff
