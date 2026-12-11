// Windows dialogs, kept apart from raylib's header (its names clash with windows.h).
#pragma once

#include <filesystem>
#include <string>

namespace launcher
{
    // The system's Open dialog for a PCSX2 memory card image (.ps2); empty when cancelled.
    std::filesystem::path chooseMemoryCard();
    // Opens a folder or a web page with the system's handler.
    // Opens a folder in Explorer, making it first when it is not there yet
    void openFolder(const std::filesystem::path &folder);
    // A Yes/No question in a system box.
    bool askYesNo(const std::string &title, const std::string &text);
    // The system's Open dialog for a mod: a zip, a text pack (.txt) or MKSMHook (.elf); empty when cancelled.
    std::filesystem::path chooseModFile();
    // The launcher's own folder.
    std::filesystem::path launcherFolder();
    // A file built into the launcher (launcher.rc: the logo, the lettering); empty when missing.
    std::string resourceBytes(const wchar_t *name);
    // The first start of a launcher downloaded alone (on the Desktop, say): it makes a folder named after the port
    // beside itself, moves itself into it and starts again from there, so its files are not scattered around. True
    // when it did (the caller exits).
    bool moveIntoOwnFolder(const char *folderName);
    // Starts a program and does not wait.
    bool startProgram(const std::filesystem::path &exe, const std::wstring &arguments);
    // Runs a program, waits for it and gives its exit code (-1 when it cannot start); no console window.
    int runProgram(const std::filesystem::path &exe, const std::wstring &arguments);
}
