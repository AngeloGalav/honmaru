// Which helper does which work (core/platform/side.h).

#include "harness.h"

#include <functional>
#include <string>
#include <utility>

#include "platform/side.h"

namespace t4r::diff {
namespace {

struct Hand final : Reader { // begins when it is told to
    std::function<void()> job;
    void start(std::function<void()> j) override { job = std::move(j); }
    bool done() override { return !job; }
    void wait() override { go(); }
    void go() {
        if (job)
            job(), job = nullptr;
    }
};

} // namespace

SELF_TEST(side_second_takes, "the works kept from the second helper, and when it may take them after all") {
    const auto check = [&](const std::string& got, const char* want, const char* what) { ctx.expect_eq(1, got == want, [&] { return std::string(what) + ": " + got; }); };
    std::string did;
    char who = 'g';
    const auto run = [&](u32 takes, bool cloth_first, auto body) {
        Hand first, second;
        Side side;
        did.clear();
        side.helpers(&first, &second, takes, cloth_first);
        const auto start = [&](Side::Work which, u32 n, char name) { side.start(which, n, [&, name](u32) { did += name, did += who; }); };
        const auto go = [&](Hand& h) { who = &h == &first ? '1' : '2', h.go(), who = 'g'; };
        body(side, start, go, first, second);
        first.go(), second.go();
    };
    constexpr u32 kNoCloth = ~(1u << Side::kCloth);
    run(~0u, false, [&](Side& side, auto start, auto go, Hand& first, Hand& second) {
        start(Side::kCloth, 2, 'c'), start(Side::kStage, 2, 's');
        go(second), go(first), side.over(Side::kCloth), side.over(Side::kStage);
        check(did, "c2c2s2s2", "all of it, the oldest first");
    });
    run(kNoCloth, false, [&](Side& side, auto start, auto go, Hand& first, Hand& second) {
        start(Side::kCloth, 2, 'c');
        ctx.expect_eq(1, second.done() && !first.done(), [] { return std::string("the second began for the cloth"); });
        start(Side::kStage, 2, 's');
        go(second), check(did, "s2s2", "the stage alone");
        start(Side::kStage, 1, 's');
        go(first), check(did, "s2s2s1c1c1", "the cloth last");
        go(second), check(did, "s2s2s1c1c1", "nothing is left");
        side.hurry(Side::kCloth);
        ctx.expect_eq(1, second.done(), [] { return std::string("hurried for nothing"); });
    });
    run(kNoCloth, true, [&](Side&, auto start, auto go, Hand& first, Hand& second) {
        start(Side::kCloth, 2, 'c'), start(Side::kPose, 1, 'p'), start(Side::kStage, 2, 's');
        go(first), check(did, "p1c1c1s1s1", "the cloth before the picture's works");
        start(Side::kCloth, 2, 'c'), start(Side::kStage, 2, 's');
        go(second), go(first), check(did, "p1c1c1s1s1s2s2c1c1", "the second leaves it alone");
    });
    run(kNoCloth, true, [&](Side& side, auto start, auto go, Hand&, Hand& second) {
        start(Side::kCloth, 2, 'c');
        side.hurry(Side::kCloth);
        go(second), check(did, "c2c2", "when it is wanted soon");
        start(Side::kCloth, 1, 'c'), go(second), check(did, "c2c2", "not the next one");
        side.over(Side::kCloth), check(did, "c2c2cg", "the game's thread");
    });
}

} // namespace t4r::diff
