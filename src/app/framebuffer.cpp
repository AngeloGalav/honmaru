#include "app/framebuffer.h"

#include "app/font8x8.h"

namespace t4r {

void Framebuffer::resize(int w, int h) {
    w_ = w;
    h_ = h;
    px_.assign(size_t(w) * h, 0);
}

void Framebuffer::clear(u32 c) {
    std::fill(px_.begin(), px_.end(), c);
}

void Framebuffer::fill_rect(int x, int y, int w, int h, u32 c) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            set(x + i, y + j, c);
}

void Framebuffer::hline(int x0, int x1, int y, u32 c) {
    for (int x = x0; x <= x1; x++)
        set(x, y, c);
}

void Framebuffer::text(int x, int y, const std::string& s, u32 c, int scale) {
    int cx = x;
    for (char ch : s) {
        if (ch == '\n') {
            cx = x;
            y += 8 * scale;
            continue;
        }
        u8 code = static_cast<u8>(ch);
        if (code >= 128)
            code = '?';
        for (int row = 0; row < 8; row++) {
            u8 bits = kFont8x8[code][row];
            for (int col = 0; col < 8; col++)
                if (bits & (1u << col))
                    fill_rect(cx + col * scale, y + row * scale, scale, scale, c);
        }
        cx += 8 * scale;
    }
}

void Framebuffer::blit(int x, int y, int w, int h, const u32* src) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            set(x + i, y + j, src[size_t(j) * w + i]);
}

} // namespace t4r
