// Windows dialogs, kept apart from raylib's header (its names clash with windows.h).
#pragma once

#include <filesystem>
#include <string>

namespace launcher
{
    // The system's Open dialog for a disc image; empty when cancelled.
    std::filesystem::path chooseDiscImage();
    // The system's Open dialog for a PCSX2 memory card image (.ps2); empty when cancelled.
    std::filesystem::path chooseMemoryCard();
    // Opens a folder or a web page with the system's handler.
    void openWithShell(const std::wstring &target);
    // A Yes/No question in a system box.
    bool askYesNo(const std::string &title, const std::string &text);
    // The launcher's own folder.
    std::filesystem::path launcherFolder();
}
