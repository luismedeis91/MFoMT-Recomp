#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "game.h"
#include "hd_gpu_renderer.h"

// HD-2D mode. The game keeps ground (BG3), standing objects (BG2) and canopies and roofs
// (BG1) apart, which gives the height of every map pixel without new art.
namespace mfomt::hd2d {
namespace {
constexpr int kTallest = 136, kOverhang = 64, kLowest = 6, kWindowArea = 1400, kSettleStep = 15;
constexpr unsigned kFirstInterior = 18;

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
std::vector<std::uint8_t> heights;
std::vector<std::uint16_t> tiles[2];
std::uint64_t solid[2][1024];
unsigned version = 0, map_id = ~0u;
int map_w = 0, map_h = 0;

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

// Each standing pixel column rests on the lowest line of the neighbor that touches it:
// a canopy inherits the foot of its trunk. Columns too tall are fences seen from above.
void rebuild() {
    const int w = map_w, h = map_h, columns = map_w / 8;
    std::vector<std::uint8_t> mask(std::size_t(w) * h);
    for (int layer = 0; layer < 2; ++layer)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const auto e = tiles[layer][y / 8 * columns + x / 8];
                const int px = x & 7, py = y & 7;
                const int bit = (e & 2048 ? 7 - py : py) * 8 + (e & 1024 ? 7 - px : px);
                mask[y * w + x] |= solid[layer][e & 1023] >> bit & 1;
            }
    fill_windows(mask, w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (inside(kFlats, std::size(kFlats), map_id & ~1u, x, y) &&
                !inside(kRaised, std::size(kRaised), map_id & ~1u, x, y)) mask[y * w + x] = 0;
    struct Run { int top, bottom, foot; };
    std::vector<Run> runs;
    std::vector<int> first(w + 1);
    for (int x = 0; x < w; ++x) {
        first[x] = int(runs.size());
        for (int y = 0; y < h;) {
            while (y < h && !mask[y * w + x]) ++y;
            const int top = y;
            while (y < h && mask[y * w + x]) ++y;
            if (y > top) runs.push_back({top, y, y});
        }
    }
    first[w] = int(runs.size());
    const auto usable = [](const Run& r) { return r.bottom - r.top <= kTallest; };
    bool moved = true;
    const auto settle = [&](int x) {
        for (int a = first[x], b = first[x + 1]; a < first[x + 1] && b < first[x + 2];) {
            auto &l = runs[a], &r = runs[b];
            if (l.top < r.bottom && r.top < l.bottom && usable(l) && usable(r) && l.foot != r.foot) {
                auto &low = l.foot > r.foot ? l : r, &high = l.foot > r.foot ? r : l;
                if (low.foot - high.top <= kTallest && low.foot - high.bottom <= kOverhang) high.foot = low.foot, moved = true;
            }
            l.bottom < r.bottom ? ++a : ++b;
        }
    };
    while (moved) {
        moved = false;
        for (int x = 0; x + 1 < w; ++x) settle(x);
        for (int x = w - 2; x >= 0; --x) settle(x);
    }
    std::fill(heights.begin(), heights.end(), 0);
    for (int x = 0; x < w; ++x)
        for (int i = first[x]; i < first[x + 1]; ++i) {
            const auto& r = runs[i];
            if (!usable(r) || r.foot - r.top <= kLowest) continue;
            for (int y = r.top; y < r.bottom; ++y) heights[y * w + x] = std::uint8_t(r.foot - y);
        }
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
    }
    static std::vector<std::uint16_t> now;
    for (int layer = 0; layer < 2; ++layer) {
        const int cnt = io[8 + (2 - layer) * 2];
        if (cnt & 128) return false;
        const auto* art = vram + (cnt >> 2 & 3) * 0x4000;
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
    }
    if (settling) --settling;
    if (changed && settling % kSettleStep == 0) {
        static const bool trace = std::getenv("MFOMT_HD2D_LOG");
        const auto t = std::chrono::steady_clock::now();
        rebuild();
        changed = false;
        if (trace) std::fprintf(stderr, "[hd2d] heights in %.2f ms\n",
                                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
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

// Tilted camera: moves in just enough to never show the edge of the frame.
void tilt(gbarecomp::NativeDiorama& out) {
    constexpr float pitch = 0.98f, distance = 430.f, h = 160.f;
    const float s = std::sin(pitch), c = std::cos(pitch);
    const auto row = [&](float up) { return -up / (s - up * c / distance); };  // from the center
    float scale = 1.f, shift = 0.f;
    for (; scale < 2.f; scale += 0.005f) {
        shift = 0.f;  // split the slack between top and bottom
        for (int i = 0; i < 24; ++i) shift += (row((-h / 2 + shift) / scale) + row((h / 2 + shift) / scale)) * 0.5f;
        const float top = row((h / 2 + shift) / scale);
        if (top >= -h / 2 && (1.f - c * top / distance) / scale <= 1.f) break;
    }
    out.camera[0] = s;
    out.camera[1] = c;
    out.camera[2] = distance;
    out.camera[3] = scale;
    out.camera_shift = shift;
}

bool scene(const std::uint8_t* vram, const std::uint8_t* io, gbarecomp::NativeDiorama* out) {
    const auto shown = view::on_screen();
    const auto& w = shown.world;
    if (!w || !update(w, vram, io)) return false;
    const bool interior = w.data_id >= kFirstInterior;
    out->tilted = mode == 2 && !interior;  // rooms are small: tilting would cut the walls
    out->sprite_first = shown.first_sprite;
    out->sprite_last = shown.last_sprite;
    out->map_x = shown.camera_x - shown.left;
    out->map_y = shown.camera_y;
    out->map_w = map_w;
    out->map_h = map_h;
    out->heights = heights.data();
    out->heights_version = version;
    light(hour(w), interior, *out);
    const float lens[4] = {88.f, interior ? .35f : .70f, interior ? .05f : .10f, .16f};
    std::copy(lens, lens + 4, out->lens);
    if (out->tilted) tilt(*out);
    return true;
}
}  // namespace

void apply(int choice) {
    mode = choice;
    gbarecomp::g_native_diorama = choice ? scene : nullptr;
}

}  // namespace mfomt::hd2d
