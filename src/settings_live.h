#pragma once
// What the PC settings menu (z_settings_menu.cpp) can change while the game runs; mksm_overrides.cpp implements it,
// where the runtime and the game's addresses are. No Windows or raylib headers here: both files include it.
#include <string>

namespace mksm_live
{
    bool applyAspect(const std::string &setting);      // "4:3", "16:9", any "<w>:<h>", or "window"
    void applyFilter(const std::string &setting);      // "bilinear" or "nearest"
    void applyDeinterlace(const std::string &setting); // "1" or "0"
    void applyFramerate(const std::string &setting);   // "60", "120" or "monitor"
    void applyPicture();                               // super-sampling and progressive, as the settings now say
    void applySkipMovies(const std::string &setting);  // "1" or "0"
    void holdGamePad(bool hold); // the game sees no button pressed while held (the menu takes the input)
}

// Registers the settings menu as the runtime's overlay (patches/0076); called once by the override setup.
void mksmInstallSettingsMenu();
