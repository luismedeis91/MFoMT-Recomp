#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <utility>

#include "game.h"
#include "input_synth.h"
#include "launcher_choice.h"
#include "recomp_runtime_ui.h"
#include "touch_input.h"

extern "C" int gbarecomp_primary_controller;

namespace mfomt::controls {
namespace {
using namespace gbarecomp;

struct Setting { const char* key; int value; };
Setting settings[] = {{"ctl.mouse", 1}, {"ctl.always_run", 0}, {"ctl.wasd", 0}, {"ctl.right_stick", 1},
                      {"ctl.turbo", 6}, {"ctl.all_pads", 1}, {"ctl.rumble", 50}, {"ctl.icons", 1},
                      {"img.filter", 1}, {"img.panel", 12}, {"img.panel_tint", 0}, {"img.portraits", 1}, {"img.hd2d", 0}};
enum { kMouse, kAlwaysRun, kWasd, kRightStick, kTurbo, kAllPads, kRumble, kIcons, kFilter, kPanel, kPanelTint, kPortraits, kHd2d };

const char* const kStick[] = {"Desligado", "Trocar item e ferramenta", "Andar"};
const char* const kIconModes[] = {"Desligado", "Ao conectar ou trocar", "Sempre"};
const char* const kTurboNames[] = {"15 por segundo", "10 por segundo", "7 por segundo", "5 por segundo"};
const int kTurboFrames[] = {4, 6, 8, 12};
const char* const kFilters[] = {"Pixels originais", "Suave (xBR)"};
const char* const kHd2dModes[] = {"Desligado", "Luz e sombra", "Diorama (camera inclinada)"};
const char* const kPortraitModes[] = {"Originais", "HD, traco limpo", "HD, cores mais fieis"};
const char* const kPanels[] = {"Xadrez original", "50%", "75%", "88%", "Solida"};
const int kPanelLevels[] = {0, 8, 12, 14, 16};
const char* const kTints[] = {"Original", "Branco", "Papel", "Azul", "Rosa", "Verde"};
const RecompRuntimeUiItem items[] = {
    {"ctl.mouse", "Controles", "Mouse", "Segurar o botao esquerdo anda ate o cursor; clique = A, direito = B, roda = trocar ferramenta (Shift = item).",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"ctl.always_run", "Controles", "Correr sempre", "Corre sem segurar R.", RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"ctl.wasd", "Controles", "WASD extra", "WASD anda, J = A, K = B, Q = L, E = R. Soma ao teclado configurado no launcher.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"ctl.right_stick", "Controles", "Analogico direito", "O que o analogico direito faz.", RECOMP_RUNTIME_UI_CHOICE, 0, 2, 1, kStick, 3, nullptr},
    {"ctl.turbo", "Controles", "Turbo", "Ritmo do turbo. X ou T repete A; Y (controle ou teclado) repete B.",
     RECOMP_RUNTIME_UI_CHOICE, 4, 12, 1, kTurboNames, 4, kTurboFrames},
    {"ctl.all_pads", "Controles", "Aceitar todos os controles", "Todos os controles conectados jogam juntos.",
     RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, nullptr, 0, nullptr},
    {"ctl.rumble", "Controles", "Vibracao", "Vibra quando uma acao gasta energia.", RECOMP_RUNTIME_UI_INT, 0, 100, 25, nullptr, 0, nullptr},
    {"ctl.icons", "Controles", "Icones do controle", "Mostra o controle em uso e o que cada botao faz.", RECOMP_RUNTIME_UI_CHOICE, 0, 2, 1, kIconModes, 3, nullptr},
    {"img.hd2d", "Imagem", "HD-2D", "Sol conforme a hora, sombras, brilho e desfoque. O diorama tambem inclina a camera.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 2, 1, kHd2dModes, 3, nullptr},
    {"img.filter", "Imagem", "Filtro", "Contornos suaves ou os pixels do GBA. O suave desliga o Movimento fluido.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 1, 1, kFilters, 2, nullptr},
    {"img.portraits", "Imagem", "Retratos", "HD precisa do filtro suave e de graficos/retratos.hd.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 2, 1, kPortraitModes, 3, nullptr},
    {"img.panel", "Imagem", "Caixa de texto", "Quanto o fundo da caixa cobre o cenario.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 16, 1, kPanels, 5, kPanelLevels},
    {"img.panel_tint", "Imagem", "Cor da caixa", "Vale quando a caixa nao esta no xadrez original.",
     RECOMP_RUNTIME_UI_CHOICE, 0, 5, 1, kTints, 6, nullptr},
};

int value(int i) { return settings[i].value; }

void apply_image() {
    pixels::apply(value(kFilter), value(kPanel), value(kPanelTint));
    portraits::apply(value(kPortraits));
    hd2d::apply(value(kHd2d));
}

std::string config_path() { return base_dir() + "controles.ini"; }

void load_settings() {
    if (FILE* f = std::fopen(config_path().c_str(), "r")) {
        char key[64];
        int v;
        while (std::fscanf(f, " %63[^= ] = %d", key, &v) == 2)
            for (auto& s : settings)
                if (!std::strcmp(s.key, key)) s.value = v;
        std::fclose(f);
    }
}

int ui_get(const char* key, int* out) {
    for (const auto& s : settings)
        if (!std::strcmp(s.key, key)) return *out = s.value, 1;
    return 0;
}

int ui_set(const char* key, int v) {
    for (auto& s : settings) {
        if (std::strcmp(s.key, key)) continue;
        s.value = v;
        apply_image();
        if (FILE* f = std::fopen(config_path().c_str(), "w")) {
            for (const auto& each : settings) std::fprintf(f, "%s = %d\n", each.key, each.value);
            std::fclose(f);
        }
        return 1;
    }
    return 0;
}

std::map<SDL_JoystickID, SDL_GameController*> pads;
int wheel = 0;
Device active;

void use(int id, bool lost = false) {
    if (id != active.id || lost) active = {id, SDL_GetTicks() | 1, lost};
}

// Controle sem mapeamento conhecido entra com o layout genérico mais comum.
void adopt(int device) {
    if (!SDL_IsGameController(device)) {
        char guid[40];
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(device), guid, sizeof guid);
        const std::string map = std::string(guid) +
            ",Controle generico,a:b0,b:b1,x:b2,y:b3,leftshoulder:b4,rightshoulder:b5,back:b6,start:b7,"
            "dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8,leftx:a0,lefty:a1,rightx:a2,righty:a3,";
        if (SDL_GameControllerAddMapping(map.c_str()) < 0) return;
    }
    if (auto* pad = SDL_GameControllerOpen(device)) {
        const auto id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad));
        if (pads.emplace(id, pad).second) use(id);
        else SDL_GameControllerClose(pad);
    }
}

int SDLCALL watch(void*, SDL_Event* e) {
    if (e->type == SDL_MOUSEWHEEL) wheel = std::clamp(wheel + (e->wheel.y > 0) - (e->wheel.y < 0), -4, 4);
    if (e->type == SDL_KEYDOWN) use(-1);
    if (e->type == SDL_CONTROLLERBUTTONDOWN) use(e->cbutton.which);
    if (e->type == SDL_CONTROLLERAXISMOTION && std::abs(e->caxis.value) > 16000) use(e->caxis.which);
    return 0;
}

void poll_devices() {
    static bool ready = false;
    static Uint32 next = 0;
    if (!ready) {
        ready = true;
        SDL_AddEventWatch(watch, nullptr);
    }
    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER) || !SDL_TICKS_PASSED(SDL_GetTicks(), next)) return;
    next = SDL_GetTicks() + 1000;
    for (auto it = pads.begin(); it != pads.end();) {
        if (SDL_GameControllerGetAttached(it->second)) { ++it; continue; }
        if (it->first == active.id) use(-1, true);
        SDL_GameControllerClose(it->second);
        it = pads.erase(it);
    }
    for (int i = 0; i < SDL_NumJoysticks(); ++i)
        if (!pads.count(SDL_JoystickGetDeviceInstanceID(i))) adopt(i);
}

std::uint16_t stick_keys(int x, int y) {
    constexpr int dead = 12000;
    if (std::max(std::abs(x), std::abs(y)) < dead) return 0;
    if (std::abs(x) > std::abs(y)) return x > 0 ? kGbaKeyRight : kGbaKeyLeft;
    return y > 0 ? kGbaKeyDown : kGbaKeyUp;
}

std::uint16_t pad_keys(SDL_GameController* pad) {
    static const struct { SDL_GameControllerButton button; std::uint16_t key; } map[] = {
        {SDL_CONTROLLER_BUTTON_A, kGbaKeyA}, {SDL_CONTROLLER_BUTTON_B, kGbaKeyB},
        {SDL_CONTROLLER_BUTTON_BACK, kGbaKeySelect}, {SDL_CONTROLLER_BUTTON_START, kGbaKeyStart},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, kGbaKeyL}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, kGbaKeyR},
        {SDL_CONTROLLER_BUTTON_DPAD_UP, kGbaKeyUp}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, kGbaKeyDown},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT, kGbaKeyLeft}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, kGbaKeyRight}};
    std::uint16_t keys = stick_keys(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX),
                                    SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY));
    for (const auto& m : map)
        if (SDL_GameControllerGetButton(pad, m.button)) keys |= m.key;
    return keys;
}

KeySynth taps;

bool hands_free(const World& w) {
    const auto held = w.save + 0x1BE8 + 0x54;
    const unsigned id = r16(held + 2);
    switch (r8(held) & 7) {
        case 0: return (id & 0xFF) >= 0xAB;
        case 1: return (id & 0xFF) >= 0x6A;
        case 2: case 4: return false;
        case 3: return (id & 0xFF) >= 8;
        case 5: return id == 0xFFFF;
        default: return true;
    }
}

// Acorde do próprio jogo: L segurado, depois B (ferramenta) ou A (item).
// Com comida na mão, L+B come a comida, então a troca de ferramenta espera.
void cycle(const World& w, bool tool) {
    if (!taps.idle() || (tool && !hands_free(w))) return;
    taps.set_held(kGbaKeyL);
    taps.wait(3);
    taps.tap(tool ? kGbaKeyB : kGbaKeyA, 3, 3);
}

std::uint16_t mouse_keys(const TouchFrameInfo& info, const World& w) {
    static int held = 0;
    static bool was_right = false;
    int mx, my;
    const Uint32 buttons = SDL_GetMouseState(&mx, &my);
    SDL_Window* window = SDL_GetMouseFocus();
    const int turns = std::exchange(wheel, 0);
    if (!window || !info.game_rect.width) return held = 0;
    if (turns) {
        if (w) cycle(w, !(SDL_GetModState() & KMOD_SHIFT));
        else taps.tap(turns > 0 ? kGbaKeyUp : kGbaKeyDown);
    }
    std::uint16_t keys = 0;
    if (buttons & SDL_BUTTON_RMASK) keys |= kGbaKeyB;
    if (buttons & SDL_BUTTON_MMASK) keys |= kGbaKeyStart;
    if (buttons & SDL_BUTTON_X1MASK) keys |= kGbaKeySelect;
    const bool left = buttons & SDL_BUTTON_LMASK;
    if (!w) return held = 0, keys | (left ? kGbaKeyA : 0);
    if (!left) {
        if (held > 0 && held < 10) taps.tap(kGbaKeyA, 2, 2);
        held = 0;
        return keys;
    }
    if (++held < 10) return keys;
    int ww = 1, wh = 1;
    SDL_GetWindowSize(window, &ww, &wh);
    const float dx = float(mx) * info.drawable_width / ww, dy = float(my) * info.drawable_height / wh;
    const float vx = (dx - info.game_rect.x) * info.view_width / info.game_rect.width;
    const float vy = (dy - info.game_rect.y) * info.view_height / info.game_rect.height;
    const auto player = r32(w.object + 8);
    const int tx = int(vx) - view::native_left() - (std::int16_t(r16(player + 10)) - w.camera_x);
    const int ty = int(vy) - int(info.extra_top) - (std::int16_t(r16(player + 14)) - w.camera_y);
    static bool horizontal = true;
    if (std::abs(tx) > std::abs(ty) + 8) horizontal = true;
    if (std::abs(ty) > std::abs(tx) + 8) horizontal = false;
    if (horizontal && std::abs(tx) < 6) horizontal = false;
    if (!horizontal && std::abs(ty) < 6 && std::abs(tx) >= 6) horizontal = true;
    if (horizontal && std::abs(tx) >= 6) keys |= tx > 0 ? kGbaKeyRight : kGbaKeyLeft;
    if (!horizontal && std::abs(ty) >= 6) keys |= ty > 0 ? kGbaKeyDown : kGbaKeyUp;
    if (std::max(std::abs(tx), std::abs(ty)) > 56 && !(r32(w.save + 0x224C) & 1)) keys |= kGbaKeyR;
    return keys;
}

std::uint16_t frame(const TouchFrameInfo* info) {
    poll_devices();
    if (taps.idle()) taps.set_held(0);
    const World w = world();
    const Uint8* ks = SDL_GetKeyboardState(nullptr);
    std::uint16_t keys = 0;
    bool turbo_a = ks[SDL_SCANCODE_T], turbo_b = ks[SDL_SCANCODE_Y];

    if (value(kWasd)) {
        static const struct { SDL_Scancode code; std::uint16_t key; } map[] = {
            {SDL_SCANCODE_W, kGbaKeyUp}, {SDL_SCANCODE_S, kGbaKeyDown}, {SDL_SCANCODE_A, kGbaKeyLeft},
            {SDL_SCANCODE_D, kGbaKeyRight}, {SDL_SCANCODE_J, kGbaKeyA}, {SDL_SCANCODE_K, kGbaKeyB},
            {SDL_SCANCODE_Q, kGbaKeyL}, {SDL_SCANCODE_E, kGbaKeyR}};
        for (const auto& m : map)
            if (ks[m.code]) keys |= m.key;
    }

    static bool centered = true;
    std::uint16_t right = 0;
    for (auto& [id, pad] : pads) {
        // O principal já é lido pelo motor, com o mapeamento do launcher.
        if (id != gbarecomp_primary_controller) {
            if (gbarecomp_primary_controller >= 0 && !value(kAllPads)) continue;
            keys |= pad_keys(pad);
        }
        turbo_a |= SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_X) != 0;
        turbo_b |= SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_Y) != 0;
        right |= stick_keys(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX),
                            SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY));
    }
    if (value(kRightStick) == 2) keys |= right;
    if (value(kRightStick) == 1 && w && right && centered) cycle(w, right & (kGbaKeyLeft | kGbaKeyRight));
    centered = !right;

    const bool pulse = info->frame_count % value(kTurbo) < unsigned(value(kTurbo) / 2);
    if (pulse && turbo_a) keys |= kGbaKeyA;
    if (pulse && turbo_b) keys |= kGbaKeyB;
    if (value(kMouse)) keys |= mouse_keys(*info, w);

    const std::uint16_t all = keys | (~info->host_keyinput & kGbaKeyAll);
    if (w && value(kAlwaysRun) && (all & kGbaKeyDpad) && !(all & (kGbaKeyA | kGbaKeyB | kGbaKeyL)) &&
        !(r32(w.save + 0x224C) & 1))
        keys |= kGbaKeyR;
    return static_cast<std::uint16_t>(~keys & kGbaKeyAll) & taps.frame();
}
}  // namespace

std::string base_dir() {
    char* base = SDL_GetBasePath();
    const std::string dir = base ? base : "";
    SDL_free(base);
    return dir;
}

Device active_device() { return active; }
int icon_mode() { return value(kIcons); }

void rumble() {
    const auto force = static_cast<Uint16>(value(kRumble) * 655);
    if (!force) return;
    for (auto& [id, pad] : pads) SDL_GameControllerRumble(pad, force, force / 2, 120);
}

void configure(gbarecomp::RunOptions& o) {
    SDL_SetHint(SDL_HINT_GAMECONTROLLERCONFIG_FILE, (base_dir() + "gamecontrollerdb.txt").c_str());
    load_settings();
    apply_image();
    o.input_frame = frame;
    o.ui_extra_items = items;
    o.ui_extra_item_count = std::size(items);
    o.ui_get = ui_get;
    o.ui_set = ui_set;
}

}  // namespace mfomt::controls

const LauncherChoice& launcher_choice() {
    using namespace mfomt::controls;
    static const LauncherChoice choice = {
        "HD-2D", "Sol conforme a hora, sombras, brilho e desfoque.\nO diorama tambem inclina a camera.\nDa pra trocar no jogo: Esc, secao Imagem.",
        kHd2dModes, 3, [] { return value(kHd2d); }, [](int v) { ui_set("img.hd2d", v); }};
    return choice;
}
