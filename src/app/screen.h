#pragma once

// A screen on the engine's stack (docs/ARCHITECTURE.md: screen stack). Screens draw into the engine's
// framebuffer and react to pad edges; they never touch SDL directly.

#include <cstdint>

namespace t4r {

class Engine;
class Framebuffer;

class Screen {
public:
    virtual ~Screen() = default;
    virtual void on_pad(Engine&, uint32_t /*pressed edges*/) {}
    virtual void draw(Engine&, Framebuffer&) = 0;
    // Set when the screen wants to be popped (e.g. browser quit).
    bool quit_requested = false;
};

} // namespace t4r
