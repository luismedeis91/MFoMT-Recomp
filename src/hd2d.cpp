#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "game.h"
#include "hd_gpu_renderer.h"

// Modo HD-2D. O jogo separa chão (BG3), objetos em pé (BG2) e copas e telhados (BG1):
// daí sai a altura de cada pixel do mapa, sem arte nova.
namespace mfomt::hd2d {
namespace {
constexpr int kTallest = 112, kReach = 24, kOverhang = 28, kLowest = 6, kWindowArea = 1400;
constexpr unsigned kFirstInterior = 18;

struct Flat { unsigned map; int x0, y0, x1, y1; };
// Desenhos deitados que o jogo guarda na camada de objetos (pixels do mapa).
constexpr Flat kFlats[] = {
    {0, 240, 636, 288, 704},                                   // ponte
    {0, 0, 368, 128, 704}, {0, 104, 640, 1024, 704},           // margem do rio
    {0, 200, 296, 256, 360},                                   // borda do lago
    {4, 136, 112, 168, 168}, {4, 880, 296, 1184, 464},         // canteiros
};
constexpr Flat kRaised[] = {{0, 72, 448, 112, 512}, {0, 96, 312, 152, 376}};  // moinho e árvore na margem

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

struct Box {
    int x0 = 1 << 20, y0 = 1 << 20, x1 = 0, y1 = 0;
    void add(int x, int y) { x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x + 8); y1 = std::max(y1, y + 8); }
};

// Janela e parede furadas deixam ver a camada de baixo, mas pertencem à casa.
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

// Cada coluna de pixels em pé se apoia na linha mais baixa do vizinho que toca nela:
// a copa herda o pé do tronco. Colunas altas demais são cercas vistas de cima.
void rebuild(Box box) {
    const int x0 = std::max(0, box.x0 - 64), x1 = std::min(map_w, box.x1 + 64);
    const int y0 = std::max(0, box.y0 - 128), y1 = std::min(map_h, box.y1 + 128);
    const int w = x1 - x0, h = y1 - y0, columns = map_w / 8;
    if (w <= 0 || h <= 0) return;
    std::vector<std::uint8_t> mask(std::size_t(w) * h);
    for (int layer = 0; layer < 2; ++layer)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const auto e = tiles[layer][(y + y0) / 8 * columns + (x + x0) / 8];
                const int px = (x + x0) & 7, py = (y + y0) & 7;
                const int bit = (e & 2048 ? 7 - py : py) * 8 + (e & 1024 ? 7 - px : px);
                mask[y * w + x] |= solid[layer][e & 1023] >> bit & 1;
            }
    fill_windows(mask, w, h);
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
    std::vector<int> next(runs.size());
    for (int step = 0; step < kReach; ++step) {
        for (std::size_t i = 0; i < runs.size(); ++i) next[i] = runs[i].foot;
        for (int x = 0; x + 1 < w; ++x)
            for (int a = first[x], b = first[x + 1]; a < first[x + 1] && b < first[x + 2 > w ? w : x + 2];) {
                auto &l = runs[a], &r = runs[b];
                if (l.top < r.bottom && r.top < l.bottom && usable(l) && usable(r)) {
                    if (r.foot - l.top <= kTallest && r.foot - l.bottom <= kOverhang) next[a] = std::max(next[a], r.foot);
                    if (l.foot - r.top <= kTallest && l.foot - r.bottom <= kOverhang) next[b] = std::max(next[b], l.foot);
                }
                l.bottom < r.bottom ? ++a : ++b;
            }
        for (std::size_t i = 0; i < runs.size(); ++i) runs[i].foot = next[i];
    }
    const int left = x0 ? 64 : 0, right = x1 < map_w ? 64 : 0, top = y0 ? 64 : 0, bottom = y1 < map_h ? 64 : 0;
    for (int x = left; x < w - right; ++x) {
        for (int y = top; y < h - bottom; ++y) heights[(y + y0) * map_w + x + x0] = 0;
        for (int i = first[x]; i < first[x + 1]; ++i) {
            const auto& r = runs[i];
            if (!usable(r) || r.foot - r.top <= kLowest) continue;
            for (int y = std::max(r.top, top); y < std::min(r.bottom, h - bottom); ++y) {
                const int mx = x + x0, my = y + y0;
                if (inside(kFlats, std::size(kFlats), map_id & ~1u, mx, my) &&
                    !inside(kRaised, std::size(kRaised), map_id & ~1u, mx, my)) continue;
                heights[my * map_w + mx] = std::uint8_t(r.foot - y);
            }
        }
    }
    ++version;
}

bool update(const World& w, const std::uint8_t* vram, const std::uint8_t* io) {
    // Os gráficos chegam alguns quadros depois do mapa. Passado isso, só mudam por animação.
    static int settling = 0;
    Box changed;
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
                changed.add(int(i) % w.width * 8, int(i) / w.width * 8);
        }
        tiles[layer] = now;
        std::memcpy(solid[layer], fresh, sizeof fresh);
    }
    if (settling) --settling;
    if (changed.x1) {
        static const bool trace = std::getenv("MFOMT_HD2D_LOG");
        const auto t = std::chrono::steady_clock::now();
        rebuild(changed);
        if (trace) std::fprintf(stderr, "[hd2d] altura %d,%d-%d,%d em %.2f ms\n", changed.x0, changed.y0, changed.x1, changed.y1,
                                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
    }
    return true;
}

struct Hour { float at, sun[3], sky[3], length, strength; };
constexpr Hour kDay[] = {
    {0, {.20f, .26f, .48f}, {.54f, .60f, .84f}, .8f, .30f},
    {5, {.24f, .28f, .46f}, {.54f, .60f, .82f}, .9f, .30f},
    {6.5f, {.78f, .56f, .36f}, {.38f, .41f, .54f}, 1.5f, .80f},
    {9, {.66f, .58f, .44f}, {.36f, .41f, .50f}, .9f, .82f},
    {12, {.60f, .56f, .47f}, {.36f, .40f, .46f}, .55f, .80f},
    {15, {.66f, .57f, .42f}, {.36f, .39f, .47f}, .9f, .82f},
    {17.5f, {.84f, .50f, .26f}, {.38f, .36f, .50f}, 1.6f, .80f},
    {19, {.44f, .34f, .44f}, {.48f, .48f, .70f}, 1.2f, .45f},
    {20.5f, {.20f, .26f, .48f}, {.54f, .60f, .84f}, .8f, .30f},
    {24, {.20f, .26f, .48f}, {.54f, .60f, .84f}, .8f, .30f}};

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
        const float lamp[3] = {.52f, .43f, .31f}, room[3] = {.40f, .39f, .41f};
        std::copy(lamp, lamp + 3, out.sun_color);
        std::copy(room, room + 3, out.ambient);
    }
}

// Câmera inclinada: aproxima só o bastante pra borda do quadro nunca aparecer.
void tilt(gbarecomp::NativeDiorama& out) {
    constexpr float pitch = 0.98f, distance = 430.f, h = 160.f;
    const float s = std::sin(pitch), c = std::cos(pitch);
    const auto row = [&](float up) { return -up / (s - up * c / distance); };  // a partir do centro
    float scale = 1.f, shift = 0.f;
    for (; scale < 2.f; scale += 0.005f) {
        shift = 0.f;  // divide a folga entre topo e base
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
    out->tilted = mode == 2 && !interior;  // cômodo é pequeno: inclinar cortaria as paredes
    out->sprite_first = shown.first_sprite;
    out->sprite_last = shown.last_sprite;
    out->map_x = shown.camera_x - shown.left;
    out->map_y = shown.camera_y;
    out->map_w = map_w;
    out->map_h = map_h;
    out->heights = heights.data();
    out->heights_version = version;
    static const char* fixed = std::getenv("MFOMT_HORA");
    light(fixed ? std::clamp(float(std::atof(fixed)), 0.f, 24.f) : hour(w), interior, *out);
    const float lens[4] = {88.f, interior ? .45f : .85f, interior ? .10f : .28f, .30f};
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
