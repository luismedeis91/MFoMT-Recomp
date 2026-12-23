// Test-only library (LD_PRELOAD): presses keys and photographs the window.
//   PROBE_KEYS="frame:key,..."  PROBE_SHOTS="frame,..."  PROBE_OUT=prefix
#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void photo(SDL_Renderer* r, int frame) {
    int w, h;
    char path[512];
    SDL_GetRendererOutputSize(r, &w, &h);
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_RenderReadPixels(r, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch);
    snprintf(path, sizeof path, "%s_%d.bmp", getenv("PROBE_OUT"), frame);
    SDL_SaveBMP(s, path);
    SDL_FreeSurface(s);
}

void SDL_RenderPresent(SDL_Renderer* r) {
    static void (*real)(SDL_Renderer*);
    static int frame;
    if (!real) real = dlsym(RTLD_NEXT, "SDL_RenderPresent");
    ++frame;
    const char* k = getenv("PROBE_KEYS");
    int at, used;
    char name[32];
    while (k && *k && sscanf(k, "%d:%31[^,]%n", &at, name, &used) == 2) {
        if (at == frame || at + 3 == frame) {
            SDL_Event e;
            memset(&e, 0, sizeof e);
            e.type = at == frame ? SDL_KEYDOWN : SDL_KEYUP;
            e.key.state = at == frame;
            e.key.keysym.scancode = SDL_GetScancodeFromName(name);
            e.key.keysym.sym = SDL_GetKeyFromScancode(e.key.keysym.scancode);
            e.key.windowID = SDL_GetWindowID(SDL_RenderGetWindow(r));
            SDL_PushEvent(&e);
        }
        k += used;
        if (*k == ',') ++k;
    }
    const char* f = getenv("PROBE_SHOTS");
    while (f && *f) {
        if (strtol(f, (char**)&f, 10) == frame) photo(r, frame);
        if (*f) ++f;
    }
    real(r);
}
