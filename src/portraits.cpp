#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <unordered_map>
#include <vector>

#include "game.h"
#include "hd_gpu_renderer.h"

// Reconhece na memória de vídeo os retratos da ROM e entrega a versão HD de
// graficos/retratos.hd. Qualquer diferença nos tiles ou na paleta mantém o original.
namespace mfomt::portraits {
namespace {
using Bytes = std::vector<std::uint8_t>;
constexpr int kScale = 4;  // o bit 0x1000 (mosaico) vem sempre ligado no jogo
constexpr std::uint8_t kSizes[12][2] = {{8, 8}, {16, 16}, {32, 32}, {64, 64}, {16, 8}, {32, 8},
                                        {32, 16}, {64, 32}, {8, 16}, {8, 32}, {16, 32}, {32, 64}};

struct Part { std::uint16_t a0, a1, a2; };
struct Portrait {
    int w, h, x, y;
    unsigned tiles;
    std::uint64_t all;
    std::uint8_t palette[32];
    std::vector<Part> parts;
    std::vector<Bytes> packed;
};

std::vector<Portrait> portraits;
std::unordered_multimap<std::uint64_t, int> by_first_part;
std::map<int, Bytes> ready;
int variant = 0;

int half(const std::uint8_t* p) { return p[0] | p[1] << 8; }

std::uint64_t fnv(const std::uint8_t* p, std::size_t n) {
    std::uint64_t h = 0xCBF29CE484222325u;
    while (n--) h = (h ^ *p++) * 0x100000001B3u;
    return h;
}

struct Reader {
    const Bytes& data;
    std::size_t at = 0;
    bool ok = true;
    const std::uint8_t* take(std::size_t n) {
        static const std::uint8_t zero[64] = {};
        if (!ok || n > data.size() - at) return ok = false, zero;
        at += n;
        return data.data() + at - n;
    }
    template <class T> T get() {
        T v;
        std::memcpy(&v, take(sizeof v), sizeof v);
        return v;
    }
};

bool load() {
    std::ifstream in(controls::base_dir() + "graficos/retratos.hd", std::ios::binary);
    if (!in) return false;
    const Bytes file((std::istreambuf_iterator<char>(in)), {});
    Reader r{file};
    if (std::memcmp(r.take(4), "MFHD", 4)) return false;
    const auto count = r.get<std::uint32_t>(), variants = r.get<std::uint32_t>();
    for (unsigned i = 0; i < count && r.ok; ++i) {
        Portrait p;
        p.w = r.get<std::uint16_t>();
        p.h = r.get<std::uint16_t>();
        p.x = r.get<std::int16_t>();
        p.y = r.get<std::int16_t>();
        p.parts.resize(r.get<std::uint16_t>());
        p.tiles = r.get<std::uint16_t>();
        const auto first = r.get<std::uint64_t>();
        p.all = r.get<std::uint64_t>();
        std::memcpy(p.palette, r.take(32), 32);
        for (auto& part : p.parts) part = r.get<Part>();
        for (unsigned v = 0; v < variants && r.ok; ++v) {
            const auto n = r.get<std::uint32_t>();
            const auto* data = r.take(n);
            if (r.ok) p.packed.emplace_back(data, data + n);
        }
        if (!r.ok || p.parts.empty() || p.w > 128 || p.h > 128) break;
        by_first_part.emplace(first, int(portraits.size()));
        portraits.push_back(std::move(p));
    }
    if (portraits.size() == count) return true;
    std::fprintf(stderr, "[mfomt] retratos.hd invalido\n");
    portraits.clear();
    by_first_part.clear();
    return false;
}

const std::uint8_t* image(int id) {
    const auto& p = portraits[id];
    if (variant < 1 || variant > int(p.packed.size())) return nullptr;
    const int key = id * 8 + variant;
    if (auto it = ready.find(key); it != ready.end()) return it->second.data();
    if (ready.size() > 16) ready.clear();
    Bytes out(std::size_t(p.w) * p.h * kScale * kScale * 4);
    uLongf n = out.size();
    const auto& in = p.packed[variant - 1];
    if (uncompress(out.data(), &n, in.data(), in.size()) != Z_OK || n != out.size()) return nullptr;
    return ready.emplace(key, std::move(out)).first->second.data();
}

bool place(const Portrait& p, int first, const std::uint8_t* vram, const std::uint8_t* oam,
           const std::uint8_t* palette, gbarecomp::NativePortrait& out) {
    const auto* o = oam + first * 8;
    const int base = (half(o + 4) & 1023) - (p.parts[0].a2 & 1023), bank = half(o + 4) >> 12;
    if (base < 0 || base + p.tiles > 1024) return false;
    if (std::memcmp(palette + 512 + bank * 32 + 2, p.palette + 2, 30)) return false;
    if (fnv(vram + 0x10000 + base * 32, p.tiles * 32) != p.all) return false;
    const int ox = (half(o + 2) - p.parts[0].a1) & 511, oy = (o[0] - p.parts[0].a0) & 255;
    std::memset(out.objects, 0, sizeof out.objects);
    for (const auto& part : p.parts) {
        const int a0 = (part.a0 & 0xC000) | ((part.a0 + oy) & 255);
        const int a1 = (part.a1 & 0xC000) | ((part.a1 + ox) & 511);
        int i = 0;
        for (; i < 128; ++i) {
            const auto* q = oam + i * 8;
            if ((half(q) & ~0x1000) == a0 && half(q + 2) == a1 && (half(q + 4) & 1023) == base + (part.a2 & 1023) &&
                half(q + 4) >> 12 == bank) break;
        }
        if (i == 128) return false;
        out.objects[i >> 5] |= 1u << (i & 31);
    }
    const int dx = ((p.parts[0].a1 & 511) ^ 256) - 256, dy = ((p.parts[0].a0 & 255) ^ 128) - 128;
    out.object = first;
    out.x = p.x - dx;
    out.y = p.y - dy;
    out.w = p.w;
    out.h = p.h;
    return true;
}

int find(const std::uint8_t* vram, const std::uint8_t* oam, const std::uint8_t* palette,
         gbarecomp::NativePortrait* out, int limit) {
    int count = 0;
    for (int i = 0; i < 128 && count < limit; ++i) {
        const int a0 = half(oam + i * 8), a1 = half(oam + i * 8 + 2), a2 = half(oam + i * 8 + 4);
        if ((a0 & 0x2F00) || (a1 & 0x3E00) || a0 >> 14 == 3) continue;
        const auto* size = kSizes[(a0 >> 14) * 4 + (a1 >> 14)];
        const unsigned bytes = size[0] * size[1] / 2, at = (a2 & 1023) * 32;
        if (at + bytes > 0x8000) continue;
        const auto [from, to] = by_first_part.equal_range(fnv(vram + 0x10000 + at, bytes));
        for (auto it = from; it != to; ++it) {
            if (!place(portraits[it->second], i, vram, oam, palette, out[count])) continue;
            out[count].rgba = image(it->second);
            out[count].id = it->second * 8 + variant;
            if (out[count].rgba) ++count;
            break;
        }
    }
    return count;
}
}  // namespace

void apply(int choice) {
    static const bool loaded = load();
    variant = choice;
    gbarecomp::g_native_portraits = loaded && choice ? find : nullptr;
}

}  // namespace mfomt::portraits
