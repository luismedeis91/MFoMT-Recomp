#pragma once
// Opção do jogo mostrada no cartão de vídeo do launcher.
struct LauncherChoice {
    const char *label, *tip;
    const char* const* names;
    int count;
    int (*get)();
    void (*set)(int);
};
const LauncherChoice& launcher_choice();
