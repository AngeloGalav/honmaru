#include "scene/menu_letters.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace t4r {

namespace {

constexpr float kLean = 0.3f; // the letters lean: columns a line further up are this much further right
constexpr int kGap = 0;       // between two letters, more than what they are apart upright
constexpr u32 kHub = 0x1E34C20, kGame = 0x1E34C70, kSound = 0x1E34CC0, kPads = 0x1E34D60, kCard = 0x1E34DB0; // the pages' blocks, +4 the layout

// The picture of object `id` on a page.
u32 picture_of(std::span<const u8> ram, u32 page, u32 id) {
    const auto in = [&](u32 a) { return a != 0 && a % 4 == 0 && a < ram.size() - 0x100; };
    const u32 list = rd32(ram, page + 4);
    if (!in(list))
        return 0;
    for (u32 i = 0; i < std::min(rd32(ram, list + 0x28), 200u); i++) {
        const u32 o = rd32(ram, list + 0x30 + 4 * i);
        if (!in(o))
            return 0;
        if (rd32(ram, o + 0x54) == id) {
            const u32 textures = rd32(ram, o + 0x64);
            return in(textures) ? rd32(ram, textures + 0xC) : 0;
        }
    }
    return 0;
}

} // namespace

// Letters are the bright pixels that touch; what is around them, their shadow, goes with the nearest.
void MenuLetters::cut(const RamPicture& from, const std::string& text, Style style) {
    const int w = from.w, h = from.h;
    const auto at = [&](int x, int y) { return &from.rgba[(size_t(y) * size_t(w) + size_t(x)) * 4]; };
    std::vector<int> of(size_t(w) * size_t(h), 0);
    struct Piece {
        int id = 0;
        float low = 1e9f, high = -1e9f; // its sides without the lean
        float middle() const { return (low + high) / 2; }
    };
    std::vector<Piece> pieces;
    const auto bright = [&](int x, int y) { const u8* p = at(x, y); return p[3] >= 0x40 && std::max({p[0], p[1], p[2]}) >= 0x90; };
    std::vector<std::pair<int, int>> todo;
    for (int y0 = 0; y0 < h; y0++)
        for (int x0 = 0; x0 < w; x0++) {
            if (of[size_t(y0) * size_t(w) + size_t(x0)] || !bright(x0, y0))
                continue;
            Piece p{.id = int(pieces.size()) + 1};
            todo = {{x0, y0}};
            of[size_t(y0) * size_t(w) + size_t(x0)] = p.id;
            while (!todo.empty()) {
                const auto [x, y] = todo.back();
                todo.pop_back();
                const float flat = float(x) - kLean * float(h - 1 - y);
                p.low = std::min(p.low, flat), p.high = std::max(p.high, flat);
                for (int ny = std::max(y - 1, 0); ny <= std::min(y + 1, h - 1); ny++)
                    for (int nx = std::max(x - 1, 0); nx <= std::min(x + 1, w - 1); nx++)
                        if (int& o = of[size_t(ny) * size_t(w) + size_t(nx)]; !o && bright(nx, ny))
                            o = p.id, todo.push_back({nx, ny});
            }
            pieces.push_back(p);
        }
    if (pieces.size() != text.size())
        return; // not the picture this was written for
    std::sort(pieces.begin(), pieces.end(), [](const Piece& a, const Piece& b) { return a.middle() < b.middle(); });
    constexpr int kAround = 3;
    for (size_t k = 0; k < text.size(); k++) {
        if (letters_[style].contains(text[k]))
            continue;
        const Piece& p = pieces[k];
        const int pen = int(std::floor(p.low)); // where the letter's foot is on the bottom line
        const int lean = int(std::ceil(kLean * float(h)));
        const int x0 = pen - kAround, x1 = int(std::ceil(p.high)) + lean + kAround;
        Letter l{.w = x1 - x0 + 1, .h = h, .left = -kAround, .step = int(std::ceil(p.high)) - pen + 1 + kGap};
        l.rgba.assign(size_t(l.w) * size_t(h) * 4, 0);
        for (int y = 0; y < h; y++)
            for (int x = std::max(x0, 0); x <= std::min(x1, w - 1); x++) {
                int best = std::numeric_limits<int>::max(), whose = 0;
                for (int ny = std::max(y - kAround, 0); ny <= std::min(y + kAround, h - 1); ny++)
                    for (int nx = std::max(x - kAround, 0); nx <= std::min(x + kAround, w - 1); nx++)
                        if (const int o = of[size_t(ny) * size_t(w) + size_t(nx)]) {
                            const int d = (nx - x) * (nx - x) + (ny - y) * (ny - y);
                            if (d < best)
                                best = d, whose = o;
                        }
                if (whose == p.id)
                    std::copy_n(at(x, y), 4, &l.rgba[(size_t(y) * size_t(l.w) + size_t(x - x0)) * 4]);
            }
        letters_[style][text[k]] = std::move(l);
    }
}

void MenuLetters::make(Style style) {
    auto& all = letters_[style];
    if (all.empty())
        return;
    const int h = all.begin()->second.h, foot = h * 19 / 24, head = h * 5 / 24;
    // Blocks of a plain colour, leaning as the letters do.
    struct Block {
        float x0, x1;
        int y0, y1;
    };
    const auto blocks = [&](char c, int step, std::vector<Block> what) {
        if (all.contains(c))
            return;
        Letter l{.w = step + h, .h = h, .left = 0, .step = step + kGap};
        l.rgba.assign(size_t(l.w) * size_t(h) * 4, 0);
        for (const Block& b : what)
            for (int y = b.y0; y < b.y1; y++)
                for (int x = 0; x < l.w; x++)
                    if (const float flat = float(x) - kLean * float(h - 1 - y); flat >= b.x0 && flat < b.x1) {
                        u8* p = &l.rgba[(size_t(y) * size_t(l.w) + size_t(x)) * 4];
                        p[0] = p[1] = p[2] = 0xE8, p[3] = 0x80;
                    }
        all[c] = std::move(l);
    };
    const int middle = (foot + head) / 2;
    blocks('.', 3, {{0, 3, foot - 3, foot}});
    blocks(':', 5, {{1, 4.5f, foot - 5, foot - 1}, {1, 4.5f, middle - 4, middle}});
    blocks('-', 7, {{0, 7, middle - 1, middle + 2}});
    blocks('\'', 3, {{0, 3, head, head + 4}});
    if (const auto m = all.find('M'); m != all.end() && !all.contains('W')) { // an M the other way up; it leans the same
        Letter l = m->second;
        const auto row_empty = [&](int y) {
            for (int x = 0; x < l.w; x++)
                if (const u8* p = &m->second.rgba[(size_t(y) * size_t(l.w) + size_t(x)) * 4]; p[3] >= 0x40 && std::max({p[0], p[1], p[2]}) >= 0x90)
                    return false;
            return true;
        };
        int top = 0, bottom = h - 1;
        while (top < h && row_empty(top)) top++;
        while (bottom > top && row_empty(bottom)) bottom--;
        std::fill(l.rgba.begin(), l.rgba.end(), u8(0));
        const int across = int(std::lround(double(l.step - kGap - 1) + kLean * double(2 * (h - 1) - top - bottom))) + 2 * -l.left;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < l.w; x++)
                if (const int sx = across - x, sy = top + bottom - y; sx >= 0 && sx < l.w && sy >= 0 && sy < h)
                    std::copy_n(&m->second.rgba[(size_t(sy) * size_t(l.w) + size_t(sx)) * 4], 4, &l.rgba[(size_t(y) * size_t(l.w) + size_t(x)) * 4]);
        all['W'] = std::move(l);
    }
}

bool MenuLetters::learn(std::span<const u8> ram) {
    if (ready_)
        return true;
    struct Source {
        u32 page, id;
        const char* text;
        Style style;
    };
    static constexpr Source kFrom[] = {
        {kHub, 206, "EXIT", kName}, {kHub, 203, "RECORDS", kName}, {kHub, 202, "CONTROLLERSETUP", kName}, {kHub, 200, "GAMEOPTIONS", kName},
        {kHub, 201, "SOUNDOPTIONS", kName}, {kHub, 204, "ADJUSTDISPLAY", kName}, {kHub, 205, "MEMORYCARD(PS2)", kName}, {kGame, 200, "DIFFICULTYLEVEL", kName},
        {kGame, 203, "GUARDDAMAGE", kName}, {kGame, 204, "CHARACTERSELECTCURSOR", kName}, {kGame, 205, "QUICKSELECT", kName}, {kSound, 201, "BGMVOLUME", kName},
        {kPads, 1201, "VIBRATION", kName},
        {kGame, 600, "EASY", kValue}, {kGame, 500, "MEDIUM", kValue}, {kGame, 601, "HARD", kValue}, {kGame, 602, "VERYHARD", kValue},
        {kGame, 640, "HOLD", kValue}, {kGame, 630, "ON", kValue}, {kGame, 530, "OFF", kValue}, {kGame, 540, "DEFAULT", kValue},
        {kSound, 700, "STEREO", kValue}, {kSound, 701, "MONO", kValue},
        {kGame, 5, "GAMEOPTIONS", kTitle}, {kSound, 5, "SOUNDOPTIONS", kTitle}, {kCard, 5, "MEMORYCARD(PS2)", kTitle}};
    std::vector<RamPicture> pictures;
    for (const Source& s : kFrom) {
        pictures.emplace_back();
        if (!decode_ram_picture(ram, picture_of(ram, s.page, s.id), pictures.back()))
            return false;
    }
    for (size_t k = 0; k < pictures.size(); k++)
        cut(pictures[k], kFrom[k].text, kFrom[k].style);
    // The digits are pictures of 16 by 16, on the lines 4 to 19 of a value.
    static constexpr u32 kDigits[10] = {700, 701, 702, 703, 704, 705, 706, 707, 708, 709};
    for (int d = 0; d < 10; d++) {
        RamPicture p, high;
        if (!decode_ram_picture(ram, picture_of(ram, kGame, kDigits[d]), p) || p.w != 16 || p.h != 16)
            return false;
        high.w = 16, high.h = 24;
        high.rgba.assign(16 * 24 * 4, 0);
        std::copy(p.rgba.begin(), p.rgba.end(), high.rgba.begin() + 16 * 4 * 4);
        cut(high, std::string(1, char('0' + d)), kValue);
    }
    for (Style s : {kName, kValue, kTitle})
        make(s);
    return ready_ = true;
}

const MenuLetters::Letter* MenuLetters::letter(char c, Style style) const {
    const auto i = letters_[style].find(c);
    return i == letters_[style].end() ? nullptr : &i->second;
}

// The lines between which a style's capitals stand.
std::pair<int, int> MenuLetters::capitals(Style style) const {
    const Letter* e = letter('E', style);
    if (!e)
        return {0, 1};
    int top = e->h, bottom = 0;
    for (int y = 0; y < e->h; y++)
        for (int x = 0; x < e->w; x++)
            if (const u8* p = &e->rgba[(size_t(y) * size_t(e->w) + size_t(x)) * 4]; p[3] >= 0x40 && p[0] >= 0x90)
                top = std::min(top, y), bottom = std::max(bottom, y + 1);
    return {top, std::max(bottom, top + 1)};
}

const MenuLetters::Line& MenuLetters::line(const std::string& text, Style style) {
    const auto [i, fresh] = lines_.try_emplace({int(style), text});
    Line& l = i->second;
    if (!fresh)
        return l;
    const int h = style == kTitle ? 32 : 24;
    struct Put {
        const Letter* from;
        int x;
        double scale;
        int down;
        bool lent; // by another style: only its shape is taken
    };
    // This style's plain colour, for the letters it is lent.
    int plain = 0, thick = 0, most[256] = {};
    for (const auto& [c, its] : letters_[style])
        for (size_t k = 0; k < its.rgba.size(); k += 4)
            plain = std::max(plain, int(its.rgba[k])), most[its.rgba[k + 3]] += its.rgba[k] >= 0x90;
    for (int a = 1; a < 256; a++) // the alpha that most of the letters have
        thick = most[a] > most[thick] || thick == 0 ? a : thick;
    std::vector<Put> puts;
    int pen = 0;
    l.left = -8;
    for (char c : text) {
        const Letter* from = letter(c, style);
        const bool lent = !from;
        Style whose = style;
        for (Style other : {style == kTitle ? kName : kValue, style == kTitle ? kValue : kName}) // what a style has no picture of
            if (!from)
                from = letter(c, other), whose = other;
        if (!from) {
            pen += h / 3; // a space
            continue;
        }
        const auto [top, bottom] = capitals(style);
        const auto [their_top, their_bottom] = capitals(whose);
        const double scale = lent ? double(bottom - top) / (their_bottom - their_top) : 1;
        puts.push_back({from, pen, scale, lent ? int(std::lround(bottom - their_bottom * scale)) : 0, lent});
        pen += int(std::lround(from->step * scale));
    }
    l.step = pen;
    l.picture.w = pen + h + 16, l.picture.h = h;
    l.picture.rgba.assign(size_t(l.picture.w) * size_t(h) * 4, 0);
    for (const Put& p : puts) {
        const int w = int(std::ceil(p.from->w * p.scale)), x0 = p.x - l.left + int(std::lround(p.from->left * p.scale));
        const auto texel = [&](int x, int y, int k) -> int {
            return x < 0 || y < 0 || x >= p.from->w || y >= p.from->h ? 0 : p.from->rgba[(size_t(y) * size_t(p.from->w) + size_t(x)) * 4 + size_t(k)];
        };
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                if (x0 + x < 0 || x0 + x >= l.picture.w || y - p.down < 0)
                    continue;
                int c[4];
                if (p.scale == 1) {
                    for (int k = 0; k < 4; k++)
                        c[k] = texel(x, y - p.down, k);
                } else { // between its four texels
                    const double fx = (x + 0.5) / p.scale - 0.5, fy = (y - p.down + 0.5) / p.scale - 0.5;
                    const int ix = int(std::floor(fx)), iy = int(std::floor(fy));
                    const double a = fx - ix, b = fy - iy;
                    double sum[4] = {}, alpha = 0;
                    for (int n = 0; n < 4; n++) {
                        const double part = (n & 1 ? a : 1 - a) * (n & 2 ? b : 1 - b);
                        const double t = part * texel(ix + (n & 1), iy + (n >> 1), 3);
                        alpha += t;
                        for (int k = 0; k < 3; k++)
                            sum[k] += t * texel(ix + (n & 1), iy + (n >> 1), k);
                    }
                    for (int k = 0; k < 3; k++)
                        c[k] = alpha > 0 ? int(sum[k] / alpha) : 0;
                    c[3] = int(alpha);
                }
                if (p.lent) {
                    const int light = std::max({c[0], c[1], c[2]});
                    c[3] = std::clamp((light - 0x50) * 0x100 / 0x40, 0, 0x100) * c[3] * thick >> 15;
                    c[0] = c[1] = c[2] = plain;
                }
                u8* to = &l.picture.rgba[(size_t(y) * size_t(l.picture.w) + size_t(x0 + x)) * 4];
                if (c[3] <= to[3] && to[3] != 0) // a shadow does not cover the letter before it
                    continue;
                for (int k = 0; k < 4; k++)
                    to[k] = u8(c[k]);
            }
    }
    return l;
}

int MenuLetters::width(const std::string& text, Style style) { return line(text, style).step; }

void MenuLetters::draw(const Canvas& cv, int x, int y, const std::string& text, Style style, const std::array<int, 4>& rgba) {
    if (text.empty() || !ready_)
        return;
    const Line& l = line(text, style);
    const RamPicture& p = l.picture;
    x += l.left;
    if (cv.painter()) {
        Canvas::Rule rule = Canvas::Rule::blended(0x44);
        gs::DrawState d = cv.state(p.texture(), rule);
        d.tcc = true;
        cv.sprite(d, {.x = x * 16, .y = y * 16}, {.x = (x + p.w) * 16, .y = (y + p.h) * 16, .u = double(p.w * 16), .v = double(p.h * 16), .rgba = {rgba[0], rgba[1], rgba[2], rgba[3]}});
        return;
    }
    for (int v = std::max(0, cv.top - y); v < p.h && y + v < cv.h; v++)
        for (int u = std::max(0, -x); u < p.w && x + u < cv.w; u++) {
            const u8* t = &p.rgba[(size_t(v) * size_t(p.w) + size_t(u)) * 4];
            const int a = std::min(t[3] * rgba[3] >> 7, 255);
            if (a == 0)
                continue;
            u32& to = cv.px[size_t(y + v) * size_t(cv.w) + size_t(x + u)];
            u32 out = 0xFF000000;
            for (int k = 0; k < 3; k++) {
                const int s = std::min(t[k] * rgba[size_t(k)] >> 7, 255), d = int(to >> (8 * k) & 0xFF);
                out |= u32(std::clamp(((s - d) * a >> 7) + d, 0, 255)) << (8 * k);
            }
            to = out;
        }
}

} // namespace t4r
