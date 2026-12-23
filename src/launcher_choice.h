#pragma once
// Game option shown on the video card of the launcher.
struct LauncherChoice {
    const char *label, *tip;
    const char* const* names;
    int count;
    int (*get)();
    void (*set)(int);
};
const LauncherChoice& launcher_choice();
