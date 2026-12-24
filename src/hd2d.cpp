#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <utility>
#include <vector>

#include "game.h"
#include "hd_gpu_renderer.h"
#include "plants.h"

// HD-2D mode. The game keeps ground (BG3), standing objects (BG2) and canopies and roofs
// (BG1) apart, which gives the height of every map pixel without new art.
namespace mfomt::hd2d {
namespace {
constexpr int kTallest = 136, kReach = 176, kOverhang = 80, kLowest = 6, kWindowArea = 1400, kSettleStep = 15, kShapeSteps = 4;
constexpr unsigned kFirstInterior = 18;
constexpr int kFocus = 88;      // native row that stays sharp
constexpr unsigned kPeak = 16;  // the mountain top is a painting with its own sky
struct Area { unsigned map; int x0, y0, x1, y1; };
constexpr Area kField{0, 264, 168, 968, 584};  // crops and weeds come and go here

struct Flat { unsigned map; int x0, y0, x1, y1; };
// Flat drawings that the game keeps in the object layer (map pixels).
constexpr Flat kFlats[] = {
    {0, 240, 636, 288, 704},                                   // bridge
    {0, 0, 368, 128, 704}, {0, 104, 640, 1024, 704},           // river bank
    {0, 200, 296, 256, 360},                                   // pond rim
    {4, 136, 112, 168, 168}, {4, 880, 296, 1184, 464},         // flower beds
};
constexpr Flat kRaised[] = {{0, 72, 448, 112, 512}, {0, 96, 312, 152, 376}};  // mill and tree on the bank

int mode = 0;
std::vector<std::uint8_t> heights, plants, feet;
struct Flowers { unsigned map; int x0, y0, x1, y1; };  // window boxes: the box stays, the flowers bend
constexpr Flowers kFlowers[] = {{4, 224, 144, 256, 168}, {4, 328, 144, 360, 168}, {4, 424, 144, 440, 168},
                                {4, 448, 144, 464, 168}, {4, 616, 144, 648, 168}, {4, 648, 472, 696, 496}};

std::vector<std::uint16_t> stage_tiles;  // floor, objects, canopies
// What the search for standing objects reads. It runs on a copy, away from the game thread.
struct Drawing {
    unsigned id = ~0u;
    int w = 0, h = 0;                  // pixels
    std::vector<std::uint16_t> tiles[2];
    std::uint64_t solid[2][1024];      // one bit per pixel of each tile
};
struct Shape { std::vector<std::uint8_t> heights, feet; };
Drawing drawing;
auto &map_id = drawing.id;
auto &map_w = drawing.w, &map_h = drawing.h;
auto& tiles = drawing.tiles;
auto& solid = drawing.solid;
const std::uint8_t *video = nullptr, *colors = nullptr;  // of the frame being drawn
unsigned version = 0;
int bases[3]{}, object_art = 0;

bool inside(const Flat* list, std::size_t n, unsigned map, int x, int y) {
    for (std::size_t i = 0; i < n; ++i)
        if (list[i].map == map && x >= list[i].x0 && x < list[i].x1 && y >= list[i].y0 && y < list[i].y1) return true;
    return false;
}

// Windows and walls with holes show the layer below but belong to the house.
void fill_windows(std::vector<std::uint8_t>& mask, int w, int h) {
    std::vector<int> open;
    for (int start = 0; start < w * h; ++start) {
        if (mask[start]) continue;
        open.assign(1, start);
        mask[start] = 2;
        bool edge = false;
        for (std::size_t i = 0; i < open.size(); ++i) {
            const int p = open[i], x = p % w, y = p / w;
            edge |= x == 0 || y == 0 || x == w - 1 || y == h - 1;
            const int next[4] = {x ? p - 1 : p, x < w - 1 ? p + 1 : p, y ? p - w : p, y < h - 1 ? p + w : p};
            for (int q : next)
                if (!mask[q]) mask[q] = 2, open.push_back(q);
        }
        if (!edge && int(open.size()) <= kWindowArea)
            for (int p : open) mask[p] = 1;
    }
    for (auto& m : mask) m &= 1;
}

// Which cells bend in the wind: 1 trees and hedges, 2 crops and weeds.
void find_plants() {
    const int columns = map_w / 8, rows = map_h / 8;
    plants.assign(std::size_t(columns) * rows, 0);
    for (const auto& b : kPlants)
        if (b.map == (map_id & ~1u))
            for (int y = b.y0; y < std::min<int>(b.y1, rows); ++y)
                for (int x = b.x0; x < std::min<int>(b.x1, columns); ++x) plants[y * columns + x] = 1;
    for (const auto& b : kFlowers)
        if (b.map == (map_id & ~1u))
            for (int y = b.y0 / 8; y < std::min(b.y1 / 8, rows); ++y)
                for (int x = b.x0 / 8; x < std::min(b.x1 / 8, columns); ++x) plants[y * columns + x] = 3;
    if ((map_id & ~1u) == kField.map) {
        std::vector<signed char> known(0x10000, -1);
        const auto leafy = [&](unsigned e) {
            int green = 0, all = 0;
            for (int i = 0; i < 64; ++i) {
                const auto b = video[std::min<unsigned>(object_art + (e & 1023) * 32 + i / 2, 0xFFFF)];
                const int v = i & 1 ? b >> 4 : b & 15;
                if (!v) continue;
                const int c = colors[((e >> 12) * 16 + v) * 2] | colors[((e >> 12) * 16 + v) * 2 + 1] << 8;
                const int red = c & 31, leaf = c >> 5 & 31, blue = c >> 10 & 31;
                ++all;
                green += leaf > red + 1 && leaf * 10 > blue * 13;
            }
            return all >= 4 && green * 5 >= all * 2;
        };
        for (int y = kField.y0 / 8; y < std::min(kField.y1 / 8, rows); ++y)
            for (int x = kField.x0 / 8; x < std::min(kField.x1 / 8, columns); ++x) {
                const auto e = tiles[0][y * columns + x];
                if (known[e] < 0) known[e] = leafy(e);
                if (known[e]) plants[y * columns + x] = 2;
            }
    }
    // Empty cells around a plant let its edge swing out.
    const auto was = plants;
    for (int y = 0; y < rows; ++y)
        for (int x = 0; x < columns; ++x) {
            if (was[y * columns + x]) continue;
            bool empty = true;
            for (int layer = 0; layer < 2; ++layer) empty &= !solid[layer][tiles[layer][y * columns + x] & 1023];
            if (!empty) continue;
            std::uint8_t kind = 0;
            for (int d = -1; d <= 1; d += 2)
                if (x + d >= 0 && x + d < columns) kind = std::max(kind, was[y * columns + x + d]);
            plants[y * columns + x] = kind;
        }
}

// Each standing pixel column rests on the lowest line of the neighbor that touches it:
// a canopy inherits the foot of its trunk. Columns too tall are fences seen from above.
Shape find_shape(const Drawing& d) {
    const int w = d.w, h = d.h, columns = d.w / 8;
    Shape out;
    auto &heights = out.heights, &feet = out.feet;
    std::vector<std::uint8_t> mask(std::size_t(w) * h);
    for (int layer = 0; layer < 2; ++layer)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const auto e = d.tiles[layer][y / 8 * columns + x / 8];
                const int px = x & 7, py = y & 7;
                const int bit = (e & 2048 ? 7 - py : py) * 8 + (e & 1024 ? 7 - px : px);
                mask[y * w + x] |= d.solid[layer][e & 1023] >> bit & 1;
            }
    fill_windows(mask, w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (inside(kFlats, std::size(kFlats), d.id & ~1u, x, y) &&
                !inside(kRaised, std::size(kRaised), d.id & ~1u, x, y)) mask[y * w + x] = 0;
    struct Run { int top, bottom, foot; };
    // A fence that runs into a roof from behind makes a column too tall. Cut it where the
    // roof beside it starts.
    std::vector<std::uint8_t> cut(mask.size());
    const auto top_of = [&](int x, int y) {
        while (y > 0 && mask[(y - 1) * w + x] && !cut[y * w + x]) --y;
        return y;
    };
    for (int way = 1; way >= -1; way -= 2)
        for (int x = way > 0 ? 1 : w - 2; x > 0 && x < w - 1; x += way)
            for (int y = 1; y <= h; ++y) {
                if (!mask[(y - 1) * w + x] || (y < h && mask[y * w + x])) continue;
                const int top = top_of(x, y - 1);
                if (y - top <= kTallest) continue;
                for (int b = std::min(h, y + 2); b >= y - 2; --b) {
                    if (!mask[(b - 1) * w + x - way] || (b < h && mask[b * w + x - way])) continue;
                    const int near = top_of(x - way, b - 1);
                    if (b - near >= 24 && b - near <= kTallest && near > top) cut[near * w + x] = 1;
                    break;
                }
            }
    std::vector<Run> runs;
    std::vector<int> first(w + 1);
    for (int x = 0; x < w; ++x) {
        first[x] = int(runs.size());
        for (int y = 0; y < h;) {
            while (y < h && !mask[y * w + x]) ++y;
            const int top = y;
            while (y < h && mask[y * w + x] && (y == top || !cut[y * w + x])) ++y;
            if (y > top) runs.push_back({top, y, y});
        }
    }
    first[w] = int(runs.size());
    const auto usable = [](const Run& r) { return r.bottom - r.top <= kTallest; };
    bool moved = true;
    int overhang = kOverhang;
    const auto settle = [&](int x) {
        for (int a = first[x], b = first[x + 1]; a < first[x + 1] && b < first[x + 2];) {
            auto &l = runs[a], &r = runs[b];
            if (l.top <= r.bottom && r.top <= l.bottom && usable(l) && usable(r) && l.foot != r.foot) {
                auto &low = l.foot > r.foot ? l : r, &high = l.foot > r.foot ? r : l;
                if (low.foot - high.top <= kReach && low.foot - high.bottom <= overhang) high.foot = low.foot, moved = true;
            }
            l.bottom < r.bottom ? ++a : ++b;
        }
    };
    const auto settle_all = [&] {
        for (moved = true; moved;) {
            moved = false;
            for (int x = 0; x + 1 < w; ++x) settle(x);
            for (int x = w - 2; x >= 0; --x) settle(x);
        }
    };
    settle_all();
    // A canopy hangs near its trunk. A low and long row that hangs is a fence beside a house,
    // and it stands on its own line.
    std::vector<std::uint8_t> seen(runs.size());
    const auto hangs = [&](const Run& r) { return usable(r) && r.foot - r.bottom > 12 && r.bottom - r.top <= 32; };
    bool freed = false;
    for (int x = 0; x < w; ++x)
        for (int i = first[x]; i < first[x + 1]; ++i) {
            if (seen[i] || !hangs(runs[i])) continue;
            std::vector<int> row(1, i);
            seen[i] = 1;
            int at = x;
            for (bool more = true; more && at + 1 < w;) {
                more = false;
                const auto& l = runs[row.back()];
                for (int j = first[at + 1]; j < first[at + 2]; ++j)
                    if (!seen[j] && hangs(runs[j]) && runs[j].foot == l.foot && runs[j].top < l.bottom && l.top < runs[j].bottom) {
                        row.push_back(j), seen[j] = 1, ++at, more = true;
                        break;
                    }
            }
            if (row.size() <= 56) continue;
            for (int j : row) runs[j].foot = runs[j].bottom;
            freed = true;
        }
    if (freed) overhang = 10, settle_all();
    // A loose tuft just above a crown belongs to it.
    for (int x = 0; x < w; ++x)
        for (int i = first[x + 1] - 2; i >= first[x]; --i) {
            auto &tuft = runs[i], &below = runs[i + 1];
            if (tuft.bottom - tuft.top <= 16 && below.top - tuft.bottom <= 8 && below.foot - below.top >= 48 && usable(below) &&
                below.foot - tuft.top <= kReach) tuft.foot = std::max(tuft.foot, below.foot);
        }
    heights.assign(std::size_t(w) * h, 0);
    for (int x = 0; x < w; ++x)
        for (int i = first[x]; i < first[x + 1]; ++i) {
            const auto& r = runs[i];
            if (!usable(r) || r.foot - r.top <= kLowest) continue;
            for (int y = r.top; y < r.bottom; ++y) heights[y * w + x] = std::uint8_t(r.foot - y);
        }
    // Rows where something stands, 16 px wide and one block of slack to each side.
    const int across = (w + 15) / 16;
    feet.assign(std::size_t(across) * ((h + 7) / 8 + 1), 0);
    for (int x = 0; x < w; ++x)
        for (int i = first[x]; i < first[x + 1]; ++i) {
            const auto& r = runs[i];
            if (!usable(r) || r.foot - r.top <= kLowest) continue;
            for (int c = std::max(0, x / 16 - 1); c <= std::min(across - 1, x / 16 + 1); ++c)
                feet[r.foot / 8 * across + c] |= std::uint8_t(1 << (r.foot & 7));
        }
    return out;
}

void adopt(Shape s) {
    heights = std::move(s.heights);
    feet = std::move(s.feet);
    find_plants();
    ++version;
}

bool update(const World& w, const std::uint8_t* vram, const std::uint8_t* io) {
    // Graphics arrive a few frames after the map. Later they only change by animation.
    static int settling = 0;
    static bool changed = false;
    const std::size_t count = std::size_t(w.width) * w.height;
    if (map_id != w.data_id || heights.empty()) {
        map_id = w.data_id;
        settling = 90;
        map_w = w.width * 8;
        map_h = w.height * 8;
        heights.assign(count * 64, 0);
        for (auto& t : tiles) t.assign(count, 0xFFFF);
        stage_tiles.assign(count * 3, 0xFFFF);
    }
    static std::vector<std::uint16_t> now;
    for (int layer = 0; layer < 2; ++layer) {
        const int cnt = io[8 + (2 - layer) * 2];
        if (cnt & 128) return false;
        const auto* art = vram + (cnt >> 2 & 3) * 0x4000;
        bases[1 + layer] = (cnt >> 2 & 3) * 0x4000;
        if (!layer) object_art = bases[1];
        std::uint64_t fresh[1024];
        for (int t = 0; t < 1024; ++t) {
            std::uint64_t bits = 0;
            if (art + t * 32 + 32 <= vram + 0x10000)
                for (int i = 0; i < 32; ++i) {
                    const auto b = art[t * 32 + i];
                    bits |= std::uint64_t((b & 15) != 0) << i * 2 | std::uint64_t(b >> 4 != 0) << (i * 2 + 1);
                }
            fresh[t] = bits;
        }
        now.resize(count);
        const auto from = r32(w.map + 16 + (1 + layer) * 4);
        if (from) read(from, now.data(), count * 2);
        else std::fill(now.begin(), now.end(), 0);
        for (std::size_t i = 0; i < count; ++i) {
            const auto a = tiles[layer][i], b = now[i];
            if (a != b || (settling && solid[layer][a & 1023] != fresh[b & 1023]))
                changed = true;
        }
        tiles[layer] = now;
        std::memcpy(solid[layer], fresh, sizeof fresh);
        for (std::size_t i = 0; i < count; ++i) stage_tiles[(1 + layer) * count + i] = from ? now[i] : 0xFFFF;
    }
    bases[0] = (io[8 + 3 * 2] >> 2 & 3) * 0x4000;
    if (const auto floor = r32(w.map + 16)) read(floor, stage_tiles.data(), count * 2);
    else std::fill_n(stage_tiles.begin(), count, 0xFFFF);
    if (settling) --settling;
    // Colors arrive after the map, and they tell weeds from stones.
    static unsigned look = 0;
    if ((map_id & ~1u) == kField.map && !plants.empty() && ++look % 32 == 0) {
        const auto was = plants;
        find_plants();
        if (plants != was) ++version;
    }
    // While a map loads the screen is dark, so the search may take its time. Later it runs on
    // another core and always lands the same number of steps after the change.
    static std::future<Shape> later;
    static int wait = 0;
    if (settling) later = {};
    if (later.valid() && --wait <= 0) adopt(later.get());
    if (changed && settling % kSettleStep == 0 && !later.valid()) {
        changed = false;
        if (settling) adopt(find_shape(drawing));
        else {
            later = std::async(std::launch::async, find_shape, drawing);
            wait = kShapeSteps;
        }
    }
    return true;
}

struct Hour { float at, sun[3], sky[3], length, strength; };
// The game palette already follows the clock. In the sun, sun + sky stays near 1, so colors match the original.
constexpr Hour kDay[] = {
    {0, {.34f, .36f, .42f}, {.60f, .62f, .70f}, .8f, .50f},
    {5, {.34f, .36f, .42f}, {.60f, .62f, .70f}, .9f, .50f},
    {6.5f, {.68f, .59f, .46f}, {.36f, .42f, .54f}, 1.5f, .85f},
    {9, {.64f, .59f, .50f}, {.38f, .43f, .51f}, .9f, .85f},
    {12, {.62f, .59f, .53f}, {.39f, .43f, .49f}, .55f, .85f},
    {15, {.64f, .59f, .50f}, {.38f, .43f, .51f}, .9f, .85f},
    {17.5f, {.72f, .58f, .42f}, {.36f, .42f, .54f}, 1.6f, .85f},
    {19, {.50f, .44f, .46f}, {.50f, .54f, .62f}, 1.2f, .65f},
    {20.5f, {.34f, .36f, .42f}, {.60f, .62f, .70f}, .8f, .50f},
    {24, {.34f, .36f, .42f}, {.60f, .62f, .70f}, .8f, .50f}};

void light(float hour, bool interior, gbarecomp::NativeDiorama& out) {
    if (interior) hour = 12;
    int i = 0;
    while (kDay[i + 1].at < hour) ++i;
    const auto &a = kDay[i], &b = kDay[i + 1];
    const float t = std::clamp((hour - a.at) / (b.at - a.at), 0.f, 1.f);
    const auto mix = [t](float x, float y) { return x + (y - x) * t; };
    for (int c = 0; c < 3; ++c) {
        out.sun_color[c] = mix(a.sun[c], b.sun[c]);
        out.ambient[c] = mix(a.sky[c], b.sky[c]);
    }
    const float length = mix(a.length, b.length);
    out.sun[0] = -length;
    out.sun[1] = -0.32f;
    out.sun[2] = mix(a.strength, b.strength);
    out.sun[3] = interior ? 0.f : std::clamp(std::fabs(hour - 12.5f) - 5.5f, 0.f, 1.f);
    if (interior) {
        out.sun[0] = -0.35f;
        out.sun[2] = 0.38f;
        const float lamp[3] = {.57f, .54f, .47f}, room[3] = {.46f, .47f, .49f};
        std::copy(lamp, lamp + 3, out.sun_color);
        std::copy(room, room + 3, out.ambient);
    }
}

// The stage of the tilted camera. It stands back and low.
struct Air { float at, color[3], clouds, dusk; };
constexpr Air kAir[] = {{0, {.09f, .13f, .25f}, 0, 1}, {5, {.12f, .16f, .30f}, 0, 1}, {6.5f, {.94f, .72f, .52f}, .9f, .4f},
                        {9, {.66f, .84f, .90f}, .8f, 0}, {15, {.66f, .84f, .90f}, .8f, 0}, {17.5f, {.98f, .66f, .42f}, 1, .5f},
                        {19, {.42f, .30f, .42f}, .3f, 1}, {20.5f, {.09f, .13f, .25f}, 0, 1}, {24, {.09f, .13f, .25f}, 0, 1}};

// Draws each figure once into a sheet, with its own transparency.
void gather_cast(gbarecomp::NativeDiorama& out, int width, int height) {
    constexpr int size = gbarecomp::NativeDiorama::cast_size, limit = gbarecomp::NativeDiorama::cast_max;
    static std::vector<std::uint32_t> sheet;
    sheet.assign(size * size, 0);
    int shelf_x = 4, shelf_y = 4, shelf_h = 0;
    out.people = out.shades = 0;
    for (const auto& f : view::cast()) {
        const int sx = f.x - out.map_x, sy = f.foot - out.map_y;
        if (sx < -260 || sx > width + 260 || sy < -260 || sy > height + 140 || f.parts.empty()) continue;
        int x0 = 999, y0 = 999, x1 = -999, y1 = -999;
        for (const auto& p : f.parts) {
            x0 = std::min(x0, p.x), y0 = std::min(y0, p.y);
            x1 = std::max(x1, p.x + p.w), y1 = std::max(y1, p.y + p.h);
        }
        if (f.shadow) {
            // It moves with its owner, and its size does not follow the pose.
            int tall = 24, dx = f.dx, dy = f.dy;
            for (const auto& body : view::cast())
                if (!body.shadow && std::abs(body.x - f.x) <= 2 && std::abs(body.y - f.y) <= 24) {
                    tall = body.parts.size() > 1 || body.player ? 30 : 18;
                    dx = body.dx, dy = body.dy;
                }
            if (out.shades < limit) out.shade[out.shades++] = {f.x, f.y, dx, dy, (x1 - x0) / 2, tall};
            continue;
        }
        const int w = x1 - x0, h = y1 - y0;
        if (w > 128 || h > 128 || out.people >= limit) continue;
        if (shelf_x + w + 4 > size) shelf_x = 4, shelf_y += shelf_h + 4, shelf_h = 0;
        if (shelf_y + h + 4 > size) break;
        for (auto p = f.parts.rbegin(); p != f.parts.rend(); ++p)  // the first part is in front
            for (int y = 0; y < p->h; ++y)
                for (int x = 0; x < p->w; ++x) {
                    const int u = p->flip_x ? p->w - 1 - x : x, v = p->flip_y ? p->h - 1 - y : y;
                    const int at = 0x10000 + ((p->tile + v / 8 * (p->w / 8) + u / 8) & 1023) * 32 + (v & 7) * 4 + (u & 7) / 2;
                    const int c = u & 1 ? video[at] >> 4 : video[at] & 15;
                    if (!c) continue;
                    const unsigned k = p->colors[c], r = k & 31, g = k >> 5 & 31, b = k >> 10 & 31;
                    const int mx = f.x + p->x + x, my = f.y + p->y + y;
                    bool covered = false;
                    if (mx >= 0 && my >= 0 && mx < map_w && my < map_h) {
                        const unsigned e = stage_tiles[std::size_t(map_w / 8) * (map_h / 8 * 2 + my / 8) + mx / 8];
                        const int bx = e & 1024 ? 7 - (mx & 7) : mx & 7, by = e & 2048 ? 7 - (my & 7) : my & 7;
                        covered = e != 0xFFFF && (solid[1][e & 1023] >> (by * 8 + bx) & 1);
                    }
                    sheet[(shelf_y + p->y - y0 + y) * size + shelf_x + p->x - x0 + x] =
                        (covered ? 0xFE000000u : 0xFF000000u) | (b << 3 | b >> 2) << 16 | (g << 3 | g >> 2) << 8 | (r << 3 | r >> 2);
                }
        out.person[out.people++] = {shelf_x, shelf_y, w, h, f.x + x0, f.y + y0, f.foot, f.dx, f.dy, f.player, f.ground};
        shelf_x += w + 4;
        shelf_h = std::max(shelf_h, h);
    }
    std::stable_sort(out.person, out.person + out.people,
                     [](const auto& a, const auto& b) { return a.ground != b.ground ? a.ground : a.foot < b.foot; });
    out.cast_art = reinterpret_cast<const std::uint8_t*>(sheet.data());
}

float tuned(const char* name, float fallback) {
    const char* v = std::getenv(name);
    return v ? float(std::atof(v)) : fallback;
}

void stage(const World& w, float hour, gbarecomp::NativeDiorama& out) {
    static const float pitch = tuned("MFOMT_PITCH", 46.f), back = tuned("MFOMT_BACK", 330.f), zoom = tuned("MFOMT_ZOOM", .88f),
                       shift = tuned("MFOMT_SHIFT", -6.f);
    out.camera[0] = std::sin(pitch * 3.14159f / 180);
    out.camera[1] = std::cos(pitch * 3.14159f / 180);
    out.camera[2] = back;
    out.camera[3] = zoom;
    out.camera_shift = shift;
    int i = 0;
    while (kAir[i + 1].at < hour) ++i;
    const auto &a = kAir[i], &b = kAir[i + 1];
    const float t = std::clamp((hour - a.at) / (b.at - a.at), 0.f, 1.f);
    for (int c = 0; c < 3; ++c) out.air[c] = a.color[c] + (b.color[c] - a.color[c]) * t;
    out.air[3] = a.clouds + (b.clouds - a.clouds) * t;
    const float dusk = a.dusk + (b.dusk - a.dusk) * t;
    for (int c = 0; c < 3; ++c) {  // more distance between light and shade than in the flat view
        out.sun_color[c] *= 1.16f;
        out.ambient[c] *= c == 2 ? .86f : .74f;
    }
    const float wind[4] = {1, 1, 0, dusk}, lens[4] = {float(kFocus), 0, .30f, .22f};
    std::copy(wind, wind + 4, out.wind);
    std::copy(lens, lens + 4, out.lens);
    const int season = r32(w.save + 0x10) >> 8 & 3;
    const bool night = hour < 5 || hour >= 19.5f;
    out.motes = season == 3 ? 3 : night && season == 1 ? 4 : season == 0 ? 1 : season == 2 ? 2 : 0;
    out.mote_amount = season == 3 ? .55f : night && season != 1 ? .25f : .8f;
    out.tiles = stage_tiles.data();
    std::copy(bases, bases + 3, out.bases);
    out.plants = plants.data();
    out.feet = feet.data();
    out.season = season;
    out.night = night;
    gather_cast(out, 240 + view::on_screen().left + view::on_screen().right, 160);
}

bool scene(const std::uint8_t* vram, const std::uint8_t* io, const std::uint8_t* palette, gbarecomp::NativeDiorama* out) {
    video = vram;
    colors = palette;
    const auto shown = view::on_screen();
    const auto& w = shown.world;
    if (!w) return false;
    out->sprite_first = shown.first_sprite;
    out->sprite_last = shown.last_sprite;
    out->lit = mode && update(w, vram, io);
    if (!out->lit) return true;
    const bool interior = w.data_id >= kFirstInterior;
    out->tilted = mode == 2 && !interior && (w.data_id & ~1u) != kPeak && !plants.empty();  // rooms are small: tilting would cut the walls
    out->map_x = shown.camera_x - shown.left;
    out->map_y = shown.camera_y;
    out->map_w = map_w;
    out->map_h = map_h;
    out->heights = heights.data();
    out->heights_version = version;
    light(hour(w), interior, *out);
    const float lens[4] = {float(kFocus), interior ? .35f : .70f, interior ? .05f : .10f, .16f};
    std::copy(lens, lens + 4, out->lens);
    if (out->tilted) stage(w, hour(w), *out);
    return true;
}
}  // namespace

void apply(int choice) {
    mode = choice;
    gbarecomp::g_native_lit = choice != 0;
    gbarecomp::g_native_diorama = scene;
    gbarecomp::g_native_scene_file = "last_scene.tga";  // the launcher opens on it
}

}  // namespace mfomt::hd2d
