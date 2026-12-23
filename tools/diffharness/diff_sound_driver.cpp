// Differential tests for the sound driver (docs/specs/sound.md §9, core/audio/sound_driver.cpp). The original driver is an I/O
// processor program inside the boot program: its own code runs here in the interpreter, with the sound library's calls going to
// one copy of the chip (core/audio/spu2.cpp) and its reads answered at once. Ours runs next to it on another copy, from the
// same random commands and the same data, and every output sample and every reply is compared.

#include "harness.h"

#include <cstring>

#include "audio/sound_driver.h"
#include "common/files.h"
#include "disc/disc.h"
#include "disc/elf.h"
#include "disc/lz.h"

namespace t4r::diff {

namespace {

constexpr u32 kPool = 0x800000, kArgs = 0x700000;  // where the driver's memory and the call's arguments go
constexpr u32 kRing = 101, kLock = 102;            // semaphore numbers

struct Done {};

struct OtherText { // the module's own .text while a test runs
    Ee& ee;
    std::pair<u32, u32> old;
    OtherText(Ee& e, u32 size) : ee(e), old(e.set_text(0, size)) {}
    ~OtherText() { ee.set_text(old.first, old.second); }
};

bool boot_program(DiffContext& ctx, Bytes& boot, Bytes& image) {
    const char* path = std::getenv("T4R_DISC");
    static Disc disc;
    std::string err;
    if (!path || !open_disc(disc, path, err)) {
        ctx.note("skipped: set T4R_DISC to the disc image");
        return false;
    }
    boot = disc.boot_elf();
    ElfImage elf;
    if (!elf.load(boot, err))
        return false;
    namco_lz_decompress(elf.at(0x2E3B00, 0x1C680), 0, image);
    for (u8& b : image)
        b = u8(~b);
    return true;
}

// Any sector's bytes: noise with sane block headers, the same for both sides.
Bytes sectors(u32 seed, u32 sector, u32 bytes) {
    Bytes out(bytes);
    for (u32 at = 0; at < bytes; at += 4) {
        u32 h = (seed ^ (sector + (at >> 11))) * 0x9E3779B1 + at / 4 % 512 * 0x85EBCA6B;
        h = (h ^ h >> 15) * 0x2C1B3C6D;
        h ^= h >> 13;
        if (at % 16 == 0)
            h = (h & 0xFFFF0000) | 0x200 | (h >> 5) % 5 << 4 | (4 + (h >> 9) % 9);
        std::memcpy(out.data() + at, &h, 4);
    }
    return out;
}

} // namespace

DIFF_TEST(sound_driver_run, "the I/O processor's sound driver, its own code, vs t4r::audio::SoundDriver: samples and replies") {
    Bytes boot, image;
    if (!boot_program(ctx, boot, image))
        return;
    Ee& ee = ctx.ee;
    const OtherText text(ee, 0x73D0);
    Rng& r = ctx.rng;
    u32 music_on = 0, voice_on = 0, chunks = 0;
    s32 loudest = 0;
    const int runs = std::min(std::max(ctx.iterations / 80, 1), 12);
    for (int run = 0; run < runs; run++) {
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        std::fill_n(ram.begin(), 0xB000, u8(0));
        std::copy_n(image.begin() + 0x2AC40 + 0xA0, 0x99C0, ram.begin());
        wr32(ram, 0x99D8, kRing);
        wr32(ram, 0x99DC, kLock);
        const u32 seed = r.u32_();
        audio::Spu2 chip;
        int signals = 0, half = -1;
        for (u32 at = 0x70B4; at < 0x73D0; at += 8) // every imported call
            if (at + 8 <= 0x73C8)
                ee.hle(at, [](Ee& e) { e.set_v0(0); }, "iop_import");
        for (u32 at = 0x71B8; at < 0x73C8; at += 4)
            if (rd32(ram, at) == 0x03E00008)
                ee.hle(at, [](Ee& e) { e.set_v0(0); }, "iop_import");
        const auto on = [&](u32 at, std::function<void(Ee&)> fn) { ee.hle(at, std::move(fn), "iop"); };
        on(0x104, [](Ee& e) { e.set_v0(0); });                                 // the disc's start
        on(0x7194, [](Ee& e) { e.set_v0(kPool); });                            // memory
        on(0x724C, [](Ee& e) { e.set_v0(1); });                                // the link to the EE is up
        on(0x70BC, [&](Ee& e) {                                                // one voice's register
            const u32 reg = e.g32(4), v = e.g32(5) & 0xFFFF;
            const int core = int(reg & 1), voice = int(reg >> 1 & 0x3F);
            if (voice < 24 && reg >> 8 < 2)
                chip.volume(core, voice, int(reg >> 8), u16(v));
            else if (voice < 24 && reg >> 8 == 2)
                chip.pitch(core, voice, u16(v));
        });
        on(0x70C4, [&](Ee& e) { // a voice mask
            const u32 reg = e.g32(4), v = e.g32(5);
            switch (reg & ~1u) {
            case 0x1500: chip.key_on(int(reg & 1), v); break;
            case 0x1600: chip.key_off(int(reg & 1), v); break;
            case 0x1900: chip.reverb_sends(int(reg & 1), v); break;
            default: break;
            }
        });
        on(0x70CC, [&](Ee& e) { e.set_v0(chip.ended(int(e.g32(4) & 1))); });
        on(0x70D4, [&](Ee& e) { // an address
            const u32 reg = e.g32(4);
            if (reg >> 8 == 0x20)
                chip.start_address(int(reg & 1), int(reg >> 1 & 0x1F), e.g32(5));
            else if (reg == 0x1F01)
                chip.watch(e.g32(5));
        });
        on(0x70E4, [&](Ee& e) { // a transfer to the sound RAM: over at once (its fifth argument is on the stack)
            const u32 size = e.r32(e.g32(29) + 0x10);
            std::copy_n(ram.begin() + e.g32(6), size, chip.ram().begin() + e.g32(7));
            wr32(ram, 0x9E94, ~0u);
            signals++;
            e.set_v0(size);
        });
        on(0x70EC, [](Ee& e) { e.set_v0(1); });
        on(0x7384, [&](Ee& e) { // a semaphore's wait
            if (e.g32(4) == kRing) {
                if (half >= 0) // the thread starts over at each call here: its one start-up store is undone
                    wr32(ram, 0x9E64, u32(half));
                half = -1;
                if (signals-- <= 0) {
                    signals = 0;
                    throw Done{};
                }
            }
            e.set_v0(0);
        });
        const auto rings = [&] { // the ring thread, until it has nothing to wait for
            ee.call_stack.clear();
            half = int(rd32(ram, 0x9E64));
            try {
                ee.call(0x2FA8, {}, 50'000'000);
            } catch (const Done&) {
            }
            ee.call_stack.clear();
        };
        const auto rpc = [&](u32 function, u32 bytes) { ee.call(0x3F80, {Arg::integer(function), Arg::integer(kArgs), Arg::integer(bytes)}); };

        audio::SoundDriver ours;
        std::string err;
        if (!ours.load(boot, err)) {
            ctx.expect_eq(1, 0, [&] { return err; });
            return;
        }
        rpc(0x8000, 0x10);
        ours.start();
        signals = 1;
        const Bytes noise = sectors(seed, 0x500000, 0x1B8000); // the banks
        std::copy(noise.begin() + 0x5010, noise.end(), chip.ram().begin() + 0x5010);
        std::copy(noise.begin() + 0x5010, noise.end(), ours.chip().ram().begin() + 0x5010);
        rings();
        for (u32 which = 0; which < 3; which++) {
            const u32 at = 0x1000 * (which + 1);
            wr32(ram, kArgs, which);
            wr32(ram, kArgs + 4, at);
            rpc(0x2100, 0x10);
            ours.music_file(which, at);
        }
        const auto serve = [&] {
            for (u32 queue : {0x9B18u, 0x9BD0u}) {
                const bool disc = queue == 0x9B18;
                const u32 list = disc ? 0x9AB4 : 0x9ADC, count = disc ? 0x9AAC : 0x9AD4;
                while (const u32 q = rd32(ram, list)) {
                    const u32 n = rd32(ram, q + 0x10);
                    const Bytes data = sectors(seed ^ (disc ? 0 : rd32(ram, q + 8)), rd32(ram, q + 0x18), n << 11);
                    std::copy(data.begin(), data.end(), ram.begin() + rd32(ram, q + 0x14));
                    wr32(ram, q + 0x1C, n);
                    wr32(ram, q + 4, 4);
                    for (u32 k = 0; k < 4; k++)
                        wr32(ram, list + 4 * k, rd32(ram, list + 4 * k + 4));
                    wr32(ram, count, rd32(ram, count) - 1);
                }
            }
            for (bool memory : {false, true})
                while (const auto q = ours.take_read(memory))
                    ours.read_done(*q, sectors(seed ^ (memory ? 0x12 + u32(q->memory) : 0), q->sector, q->size));
        };
        int until_tick = 400;
        s16 got[2 * 100], want[2 * 100];
        for (int frame = 0; frame < 900; frame++) {
            // One frame's commands.
            Bytes b;
            const auto say = [&](std::initializer_list<u32> v) { for (u32 x : v) b.push_back(u8(x)); };
            const auto voice_bank = [&] { return u32(r.range(1, 5)); };
            if (frame == 0)
                for (u32 k = 0; k < 4; k++)
                    say({0x20 | k, u32(r.range(0x20, 0x80))});
            if (r.chance(0.02))
                say({r.chance(0.5) ? 0x10u : 0x11u});
            if (r.chance(0.02))
                say({0x20u | u32(r.range(0, 4)), u32(r.range(0, 0x80))});
            if (r.chance(0.015)) { // music, sometimes held first
                const u32 bank = u32(r.range(0x2F, 0x31)), track = u32(r.range(0, bank == 0x2F ? 0x2E : bank == 0x30 ? 0x17 : 8));
                say({r.chance(0.3) ? 0x30u : 0x40u, bank, track, 4});
            }
            if (r.chance(0.02))
                say({0x50, r.chance(0.4) ? 0u : 0x2Fu, r.chance(0.2) ? 0xFFu : u32(r.range(0, 0x2E)), r.chance(0.5) ? 0xFFu : u32(r.range(0, 8))}); // a way back that is a track in each music bank
            if (r.chance(0.01))
                say({0x60});
            if (r.chance(0.03)) {
                const s32 to = r.chance(0.2) ? -1 : s32(r.range(0, 0x80)), frames = s32(r.range(-1, 60));
                say({0x70, u32(to), u32(to) >> 8, u32(frames), u32(frames) >> 8});
            }
            if (r.chance(0.02))
                say({0x90, r.chance(0.2) ? 0xFFu : 0u, 0, 0, r.chance(0.2) ? 0xFFu : 0u});
            if (r.chance(0.08)) {
                const u32 n = u32(r.range(0, 3)), to = r.chance(0.8) ? 0x80u : u32(r.range(0, 0x80));
                say({(r.chance(0.2) ? 0x38u : 0x48u) | n, voice_bank(), u32(r.range(0, 3)), u32(r.range(0, 3))});
                say({0x78 | n, to, 0, u32(r.range(0, 20)), 0});
            }
            if (r.chance(0.02))
                say({0x68u | u32(r.range(0, 3))});
            if (r.chance(0.1)) { // a sample
                const u32 core = u32(r.range(0, 1)), v = u32(r.range(0, 11)), pitch = u32(r.range(0x400, 0x2000)), vol = u32(r.range(0, 0x1FFF)), at = u32(r.range(0x501, 0x1B000)) * 16;
                say({0xA8, core | v << 1, pitch, pitch >> 8, vol, vol >> 8, vol / 2, vol >> 9, at, at >> 8, at >> 16});
                say({0xC0 | core, 1u << v, (1u << v) >> 8, 0});
                if (r.chance(0.3))
                    say({0xA0, core | v << 1, vol, vol >> 8, vol, vol >> 8});
            }
            if (r.chance(0.03))
                say({0xB0u | u32(r.range(0, 1)), u32(r.range(0, 255)), u32(r.range(0, 15)), 0});
            say({0xF0});
            b.resize(0x80, 0);
            std::copy(b.begin(), b.end(), ram.begin() + kArgs);
            rpc(0x100, 0x80);
            u8 reply[0x20];
            ours.commands(b, reply);
            ctx.sample();
            for (u32 at : {4u, 8u, 0xCu})
                ctx.expect_eq(rd32(ram, 0xA6E0 + at), rd32(ByteSpan(reply), at), [&] { return "run " + std::to_string(run) + " frame " + std::to_string(frame) + " reply +" + hex32(at); });
            const u32 state = rd32(ram, 0xA6EC);
            music_on += state >> 11 & 1;
            voice_on += rd32(ram, 0x9F40) | rd32(ram, 0x9F40 + 0x9C);
            for (int part = 0; part < 8; part++) {
                for (int k = 0; k < 100; k++) {
                    if (--until_tick == 0) {
                        until_tick = 400;
                        ee.call(0x6FE0);
                        ee.call(0x57AC);
                    }
                    chip.step(want + 2 * k);
                    if (chip.reached()) {
                        signals++;
                        rings();
                    }
                    loudest = std::max<s32>(loudest, std::abs(want[2 * k]));
                }
                ours.render(got, 100);
                serve();
                chunks++;
                if (std::memcmp(got, want, sizeof got) != 0) {
                    ctx.expect_eq(1, 0, [&] { return "run " + std::to_string(run) + " frame " + std::to_string(frame) + ": the samples differ"; });
                    for (u32 n = 0; n < 5; n++) { // where each stream is, on both sides
                        const u32 s = n < 4 ? 0x9EE0 + 0x9C * n : 0xA150;
                        const auto p = n < 4 ? ours.voice(int(n)) : ours.music();
                        ctx.note("stream " + std::to_string(n) + ": original bank " + std::to_string(rd32(ram, s + 0x30)) + " track " + std::to_string(rd32(ram, s + 0x34)) + " on " +
                                 std::to_string(rd32(ram, s + 0x60)) + " fade " + std::to_string(s32(rd32(ram, s + 0x84))) + " left " + std::to_string(s32(rd32(ram, s + 0x98))) + " level " + std::to_string(rd32(ram, s + 0x24)) +
                                 "; ours " + std::to_string(p.bank) + " " + std::to_string(p.track) + " " + std::to_string(p.on) + " at " + std::to_string(p.position));
                    }
                    for (u32 at = 0x1B8000; at < 0x1BC800; at++)
                        if (chip.ram()[at] != ours.chip().ram()[at]) {
                            std::string line = "the rings differ from " + hex32(at) + ":";
                            for (u32 k = at & ~15u; k < (at & ~15u) + 16; k++)
                                line += " " + hex32(chip.ram()[k]).substr(8) + "/" + hex32(ours.chip().ram()[k]).substr(8);
                            ctx.note(line);
                            break;
                        }
                    for (int k = 0; k < 100; k++)
                        if (want[2 * k] != got[2 * k] || want[2 * k + 1] != got[2 * k + 1]) {
                            ctx.note("sample " + std::to_string(k) + ": " + std::to_string(want[2 * k]) + " " + std::to_string(want[2 * k + 1]) + " / " + std::to_string(got[2 * k]) + " " + std::to_string(got[2 * k + 1]));
                            break;
                        }
                    frame = 900;
                    break;
                }
            }
        }
    }
    ctx.note(std::to_string(chunks) + " blocks of 100 samples; the music on in " + std::to_string(music_on) + " frames, voices in " + std::to_string(voice_on) + "; loudest " + std::to_string(loudest));
    ee.clear_hle();
}

DIFF_TEST(sound_reverb_set, "the sound library's reverb set-up (sceSdSetEffectAttr), its own code, vs t4r::audio::SoundDriver") {
    Bytes boot, image;
    if (!boot_program(ctx, boot, image))
        return;
    Ee& ee = ctx.ee;
    const OtherText text(ee, 0x3F50);
    constexpr u32 kChip = 0x1900000; // the chip's registers, moved into RAM
    audio::SoundDriver ours;
    std::string err;
    if (!ours.load(boot, err)) {
        ctx.expect_eq(1, 0, [&] { return err; });
        return;
    }
    ours.start();
    ee.reset();
    ee.clear_hle();
    ee.clear_probes();
    std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
    std::fill_n(ram.begin(), 0xB000, u8(0));
    std::copy_n(image.begin() + 0x24900 + 0xB0, 0x4A00, ram.begin());
    for (u32 at = 0; at < 0x3F50; at += 4)
        if (const u32 w = rd32(ram, at); (w & 0xFFE0FFFF) == 0x3C00BF90)
            wr32(ram, at, (w & 0xFFFF0000) | kChip >> 16);
    wr32(ram, 0x4840, kChip);
    for (u32 at = 0x3E34; at < 0x3F50; at += 4)
        if (rd32(ram, at) == 0x03E00008)
            ee.hle(at, [](Ee& e) { e.set_v0(0); }, "iop_import");
    for (int it = 0; it < std::min(ctx.iterations, 400); it++) {
        Rng& r = ctx.rng;
        const u32 mode = u32(it % 10), depth = r.u32_() & 0x7FFF, delay = u32(r.range(0, 0x7F)), feedback = u32(r.range(0, 0x7F));
        const Bytes b{0xD0, u8(mode), u8(depth), u8(depth >> 8), u8(delay), u8(feedback), 0xF0};
        ours.commands(b, {});
        for (u32 core = 0; core < 2; core++) {
            wr16(ram, kChip + 0x400 * core + 0x33C, u16(0xE + core)); // the work areas' ends, as at the driver's start
            wr32(ram, kArgs, core);
            wr32(ram, kArgs + 4, mode);
            wr16(ram, kArgs + 8, u16(depth));
            wr16(ram, kArgs + 10, u16(depth));
            wr32(ram, kArgs + 12, delay);
            wr32(ram, kArgs + 16, feedback);
            ee.call(0x91C, {Arg::integer(core), Arg::integer(kArgs)});
            ctx.sample();
            const auto st = ours.chip().reverb_state(int(core));
            const audio::Spu2::Reverb& v = st.set;
            const auto check = [&](const char* what, u32 orig, u32 mine) {
                ctx.expect_eq(orig, mine, [&] { return std::string(what) + ", mode " + std::to_string(mode) + " core " + std::to_string(core); });
            };
            const auto gain = [&](u32 k) { return u32(rd16(ram, kChip + 0x28 * core + 0x774 + 2 * k)); };
            const auto word = [&](u32 k) { return (u32(rd16(ram, kChip + 0x400 * core + 0x2E4 + 4 * k)) << 16 | rd16(ram, kChip + 0x400 * core + 0x2E6 + 4 * k)) >> 2; };
            const u16 gains[10] = {u16(v.iir), u16(v.comb[0]), u16(v.comb[1]), u16(v.comb[2]), u16(v.comb[3]), u16(v.wall), u16(v.apf_gain1), u16(v.apf_gain2), u16(v.in[0]), u16(v.in[1])};
            for (u32 k = 0; k < 10; k++)
                check("gain", gain(k), gains[k]);
            const u16 sizes[22] = {u16(v.apf1), u16(v.apf2), v.same[0], v.same[1], v.comb1[0], v.comb1[1], v.comb2[0], v.comb2[1], v.same_src[0], v.same_src[1], v.diff[0],
                                   v.diff[1], v.comb3[0], v.comb3[1], v.comb4[0], v.comb4[1], v.diff_src[0], v.diff_src[1], v.all1[0], v.all1[1], v.all2[0], v.all2[1]};
            for (u32 k = 0; k < 22; k++)
                check("offset", word(k) & 0xFFFF, sizes[k]);
            check("depth", rd16(ram, kChip + 0x28 * core + 0x764), u16(st.depth[0]));
            check("depth", rd16(ram, kChip + 0x28 * core + 0x766), u16(st.depth[1]));
            check("work area", (u32(rd16(ram, kChip + 0x400 * core + 0x2E0)) << 16 | rd16(ram, kChip + 0x400 * core + 0x2E2)) << 1, st.start);
        }
    }
    ee.clear_hle();
}

} // namespace t4r::diff
