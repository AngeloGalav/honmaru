#include "fight/sound_frame.h"

namespace t4r::fight {

namespace {

constexpr u32 kBuffer = 0x1CCA040, kAt = 0x357A00, kSaid = 0x357A04, kArgs = 0x1CC9F80;
constexpr u32 kKeyOn = 0x1CCA4A8, kKeyOff = 0x1CCA5C8, kVolume = 0x1CCA628; // the lists: 24, 8 and 12 bytes an entry
constexpr u32 kKeyOns = 0x1CCA8D4, kKeyOffs = 0x1CCA8D8, kVolumes = 0x1CCA8DC;
constexpr u32 kKeyOnAt = 0x1CCA8E0, kKeyOffAt = 0x1CCA8E4, kVolumeAt = 0x1CCA8E8;
constexpr u32 kSends = 0x1CCA8B8, kSendsToo = 0x1CCA8C0, kSendsChanged = 0x1CCA8EC; // the reverb's voices, a word a core

u32 out(std::span<u8> ram, StepCall call, u32 addr, std::initializer_list<u32> a = {}) {
    return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0);
}

void set(std::span<u8> ram, std::initializer_list<std::pair<u32, u32>> words) {
    for (const auto& [at, v] : words)
        wr32(ram, at, v);
}

void empty_buffer(std::span<u8> ram) {
    ram[kBuffer] = 0xF0;
    set(ram, {{kAt, kBuffer}, {kSaid, 0}});
}

void empty_lists(std::span<u8> ram) {
    set(ram, {{kKeyOnAt, kKeyOn}, {kVolumeAt, kVolume}, {kKeyOffAt, kKeyOff}, {kKeyOns, 0}, {kKeyOffs, 0}, {kVolumes, 0}});
}

void wait(std::span<u8> ram, StepCall call) {
    while (out(ram, call, kRpcBusy, {kSoundClient}) != 0) {
    }
}

void send(std::span<u8> ram, StepCall call, u32 function, u32 from, u32 bytes) {
    wait(ram, call);
    out(ram, call, kRpcCall, {kSoundClient, function, 0, from, bytes, kSoundReply, 0x20, 0});
}

// Channels 0 to 11 are core 1's first voices, 12 to 35 core 0's.
struct ChipVoice {
    u32 core, voice;
    explicit ChipVoice(u32 channel) : core(s32(channel) < 12), voice(core ? channel : channel - 12) {}
    u32 id() const { return core | voice << 1; }
    u32 bit() const { return 1u << (voice & 31); }
};

} // namespace

void sound_say_bytes(std::span<u8> ram, std::initializer_list<u32> bytes) {
    u32 at = rd32(ram, kAt);
    for (u32 b : bytes)
        wr8(ram, phys(at++), u8(b));
    set(ram, {{kAt, at}, {kSaid, rd32(ram, kSaid) + u32(bytes.size())}});
}

void voice_set(std::span<u8> ram, u32 voice, u32 pitch, u32 left, u32 right, u32 address) {
    sound_say_bytes(ram, {0xA8, voice, pitch, pitch >> 8, left, left >> 8, right, right >> 8, address, address >> 8, address >> 16});
}

void voice_volume(std::span<u8> ram, u32 voice, u32 left, u32 right) {
    sound_say_bytes(ram, {0xA0, voice, left, left >> 8, right, right >> 8});
}

void voices_key(std::span<u8> ram, u32 command, u32 core, u32 mask) {
    sound_say_bytes(ram, {command | core, mask, mask >> 8, mask >> 16});
}

void voices_reverb(std::span<u8> ram, u32 core0, u32 core1) {
    sound_say_bytes(ram, {0xB8, core0, core0 >> 8, core0 >> 16, core1, core1 >> 8, core1 >> 16});
}

void voice_lists_say(std::span<u8> ram, StepCall call) {
    u32 mask[2] = {};
    for (u32 k = 0; s32(k) < s32(rd32(ram, kKeyOns)); k++) {
        const auto field = [&](u32 n) { return rd32(ram, kKeyOn + 24 * k + 4 * n); };
        const ChipVoice v(field(0));
        const u32 sends = kSends + 4 * v.core, now = rd32(ram, sends);
        wr32(ram, sends, field(4) == 0 ? now & ~v.bit() : now | v.bit());
        out(ram, call, 0x223540, {v.id(), field(1), field(2), field(3), field(5)});
        mask[v.core] |= v.bit();
    }
    for (u32 c = 0; c < 2; c++)
        if (mask[c] != 0)
            out(ram, call, 0x2236A8, {c, mask[c]});
    for (u32 k = 0; s32(k) < s32(rd32(ram, kVolumes)); k++) {
        const u32 e = kVolume + 12 * k;
        out(ram, call, 0x223640, {ChipVoice(rd32(ram, e)).id(), rd32(ram, e + 4), rd32(ram, e + 8)});
    }
    mask[0] = mask[1] = 0;
    for (u32 k = 0; s32(k) < s32(rd32(ram, kKeyOffs)); k++)
        for (u32 c = 0; c < 2; c++)
            mask[c] |= rd32(ram, kKeyOff + 8 * k + 4 * c);
    for (u32 c = 0; c < 2; c++)
        if (mask[c] != 0) {
            out(ram, call, 0x2235F0, {c, mask[c]});
            wr32(ram, kSends + 4 * c, rd32(ram, kSends + 4 * c) & ~mask[c]);
        }
    if (rd32(ram, kSendsChanged) != 0) {
        out(ram, call, 0x2236F8, {rd32(ram, kSends) | rd32(ram, kSendsToo), rd32(ram, kSends + 4) | rd32(ram, kSendsToo + 4)});
        wr32(ram, kSendsChanged, 0);
    }
    empty_lists(ram);
}

void sound_frame(std::span<u8> ram, StepCall call) {
    out(ram, call, 0x223820);
    if (rd32(ram, kSaid) > 0x7C) // too much for one frame: all of it is dropped
        empty_buffer(ram);
    wr8(ram, phys(rd32(ram, kAt)), 0xF0);
    out(ram, call, 0x280620, {0});
    send(ram, call, 0x100, kBuffer, 0x80);
    wait(ram, call);
    const auto reply = [&](u32 at) { return rd32(ram, kSoundReply + at); };
    out(ram, call, 0x223EA0, {reply(4), reply(8)});
    set(ram, {{0x357A08, reply(0x10)}, {0x357A0C, reply(0x14)}});
    out(ram, call, 0x2153F8, {reply(0x18), reply(0x1C)});
    const u32 state = reply(0xC);
    if (state & 0x100)
        out(ram, call, 0x2286D0);
    if (state & 0x200)
        out(ram, call, 0x2286E0);
    set(ram, {{0x356EF4, state >> 10 & 1}, {0x356EF8, state >> 11 & 1}});
    out(ram, call, 0x225198, {state});
    empty_buffer(ram);
}

void sound_driver_start(std::span<u8> ram, StepCall call) {
    out(ram, call, 0x222788);
    set(ram, {{kArgs + 0xC, 0}, {kArgs, 0}, {kArgs + 4, 0}, {kArgs + 8, 0}});
    send(ram, call, 0x8000, kArgs, 0x10);
    empty_buffer(ram);
    for (u32 k = 0; k < 4; k++)
        out(ram, call, 0x222E08, {k, out(ram, call, 0x224FD0, {k})});
    out(ram, call, 0x222C60, {out(ram, call, 0x1E20C0) == 0});
    for (u32 channel : {0u, 9u, 10u, 11u}) // the music and the voice streams start faded out
        out(ram, call, 0x222E50, {channel, 0, 1});
    set(ram, {{0x356EF4, 0}, {0x356EF8, 0}, {0x356EFC, 0}});
    ram[0x357A08] = 0xFF; // the first byte of the clock: not read yet
}

void sound_start(std::span<u8> ram, StepCall call) {
    for (u32 k = 0; k < 5; k++) // the loaded banks
        set(ram, {{0x1CCA874 + 16 * k, 1}, {0x1CCA86C + 16 * k, ~0u}, {0x1CCA870 + 16 * k, 0}});
    for (u32 k = 0; k < 4; k++) // the loaded voice files
        set(ram, {{0x1CCA46C + 16 * k, 0}, {0x1CCA474 + 16 * k, 1}});
    out(ram, call, 0x222AD0);
    empty_lists(ram);
    set(ram, {{kSendsChanged, 0}, {kSends, 0}, {kSends + 4, 0}, {kSendsToo, 0}, {kSendsToo + 4, 0}, {0x1CCA8C8, ~0u}, {0x1CCA8CC, ~0u}, {0x1CCA8F4, 0}});
    out(ram, call, 0x225188);
    for (u32 k = 0; k < 36; k++) // the channels
        for (u32 w = 0; w < 12; w += 2)
            wr16(ram, 0x1CCA6B8 + 12 * k + w, 0);
}

namespace {

constexpr u32 kCrowd = 0x1CC9CB0; // +4 the round's end was heard, +8 a blow, +0x10 the two fighters

void crowd_say(std::span<u8> ram, StepCall call, u32 sound) {
    const u32 a[2] = {rd16(ram, sound + 4), 5}, loud = 0x3F800000;
    call(ram, 0x221650, a, 2, &loud, 1);
}

} // namespace

void crowd_on_blow(std::span<u8> ram, StepCall call, u32 sound) {
    const u32 one = rd32(ram, kCrowd + 0x10), two = rd32(ram, kCrowd + 0x14);
    if (rd32(ram, kCrowd + 4) != 0 || rd32(ram, out(ram, call, 0x2155C0)) == 1 || rd32(ram, sound + 0x30) != 0)
        return;
    const auto far_in = [&](u32 f) { return rd16(ram, f + 0x164) >= 22; }; // its move
    const auto walls = [&] { return out(ram, call, 0x1C2D00, {one, two}) != 0; };
    if (!(ram[one + 0x258] != 0 && far_in(one)) && !(ram[two + 0x258] != 0 && far_in(two)) && !(walls() && (far_in(one) || far_in(two))))
        return;
    wr32(ram, sound + 0x30, 30);
    crowd_say(ram, call, sound);
    wr32(ram, kCrowd + 8, 1);
}

void crowd_on_end(std::span<u8> ram, StepCall call, u32 sound) {
    if (rd32(ram, kCrowd + 4) != 0 || out(ram, call, 0x1BE498) == 0 || rd32(ram, out(ram, call, 0x2155C0)) == 1)
        return;
    crowd_say(ram, call, sound);
    wr32(ram, kCrowd + 4, 1);
}

} // namespace t4r::fight
