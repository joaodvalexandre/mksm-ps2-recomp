// The PC settings file (docs/QOL.md, section 1): settings.ini in the folder that holds the game folder (beside
// Packs/), or the file MKSM_SETTINGS names. Implemented in z_settings.cpp.
#pragma once

#include <filesystem>
#include <string>

namespace mksm_settings
{
    // The file read at start (it may not exist yet).
    const std::filesystem::path &path();
    // A setting's value ("display.aspect"...), from the file or its default; empty for an unknown key.
    std::string value(const std::string &key);
    // Changes a setting in memory; save() writes the file.
    bool setValue(const std::string &key, const std::string &value);
    // Writes every setting to the file (through a temporary file renamed over it). False when it cannot be written.
    bool save();
    // True when the environment variable of the setting was set before start: it wins over the file.
    bool overriddenByEnvironment(const std::string &key);
}
