#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "game.h"
#include "hq2x_filter.h"
#include "mod_runtime.h"

namespace mfomt::pixels {
namespace {
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

bool apply_ips(const Bytes& p, std::uint8_t* rom, std::size_t size) {
    if (p.size() < 8 || std::memcmp(p.data(), "PATCH", 5)) return false;
    for (std::size_t i = 5; i + 3 <= p.size();) {
        if (i + 3 == p.size()) return !std::memcmp(&p[i], "EOF", 3);
        if (i + 5 > p.size()) return false;
        const std::size_t at = p[i] << 16 | p[i + 1] << 8 | p[i + 2];
        std::size_t n = p[i + 3] << 8 | p[i + 4];
        i += 5;
        const bool run = n == 0;
        if (run) {
            if (i + 3 > p.size()) return false;
            n = p[i] << 8 | p[i + 1];
            i += 2;
        }
        const std::size_t used = run ? 1 : n;
        if (i + used > p.size() || at + n > size) return false;
        if (run) std::memset(rom + at, p[i], n);
        else std::memcpy(rom + at, &p[i], n);
        i += used;
    }
    return false;
}

gbarecomp::ModRomDataResult load_graphics(std::uint8_t* rom, std::size_t size, const char** error) {
    static std::string message;
    char* base = SDL_GetBasePath();
    const fs::path folder = fs::u8path(base ? base : "") / "graficos";
    SDL_free(base);
    std::error_code ec;
    std::vector<fs::path> files;
    for (const auto& f : fs::directory_iterator(folder, ec))
        if (f.path().extension() == ".ips") files.push_back(f.path());
    if (files.empty()) return gbarecomp::ModRomDataResult::Unchanged;
    std::sort(files.begin(), files.end());
    for (const auto& f : files) {
        std::ifstream in(f, std::ios::binary);
        const Bytes data((std::istreambuf_iterator<char>(in)), {});
        if (!apply_ips(data, rom, size)) {
            message = "patch de graficos invalido: " + f.filename().string();
            *error = message.c_str();
            return gbarecomp::ModRomDataResult::Failed;
        }
        std::fprintf(stderr, "[mfomt] graficos: %s\n", f.filename().string().c_str());
    }
    return gbarecomp::ModRomDataResult::Prepared;
}

GBA_MOD_CONSTRUCTOR(register_pixels) {
    gba_mod_register_reset_callback([] { gbarecomp::set_hqx_scale(0); });
    gba_mod_register_activation_plugin("mfomt.hqx", [] {
        const char* v = gba_mod_option_value("mfomt.pixels", "hqx", "factor");
        gbarecomp::set_hqx_scale(v ? std::atoi(v) : 0);
    });
}
}  // namespace

void configure(gbarecomp::RunOptions& o) { o.prepare_mod_rom_data = load_graphics; }

}  // namespace mfomt::pixels
