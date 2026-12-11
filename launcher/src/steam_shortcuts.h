// Adding the game to a Steam library as a non-Steam game (docs/QOL.md, section 7): Steam's per-user
// userdata\<id>\config\shortcuts.vdf (a binary VDF) and the artwork in config\grid named by the shortcut's id.
// No Windows dependencies (tested by launcher/tests); finding Steam is in steam_windows.cpp.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace steam
{
    // A binary VDF node: a map of named children, or a value (string, 32-bit integer, or raw bytes of another type).
    struct Node
    {
        uint8_t type = 0; // 0 map, 1 string, 2 int32, others kept as raw bytes
        std::string name;
        std::string text;      // type 1
        int32_t number = 0;    // type 2
        std::string raw;       // other types: the value's bytes
        std::vector<Node> children; // type 0

        Node *child(const std::string &childName);
        const Node *child(const std::string &childName) const;
        std::string string(const std::string &childName) const; // a string child's text, or empty
    };

    // Parses a whole binary VDF (the file's top map); false on damaged data.
    bool parse(const std::string &data, Node &root);
    std::string write(const Node &root);

    // The shortcut's id: CRC-32 of exe + name with the top bit set (Steam's rule for non-Steam games), as an unsigned
    // number; the grid pictures are named after it.
    uint32_t shortcutId(const std::string &exe, const std::string &name);

    struct Shortcut
    {
        std::string name;          // "WuShi Recomp"
        std::string exe;           // quoted path
        std::string startDir;      // quoted folder
        std::string icon;          // path
        std::string launchOptions; // "--play"
    };

    // Adds the shortcut to the shortcuts map, or updates the one with the same name; returns its id.
    uint32_t addOrUpdate(Node &root, const Shortcut &shortcut);
    // True when a shortcut with this name is there.
    bool has(const Node &root, const std::string &name);
    // Removes the shortcut with this name (the others are renumbered); true if one was removed.
    bool remove(Node &root, const std::string &name);

    // Reads shortcuts.vdf (an empty map when the file does not exist yet); false when the file is damaged.
    bool readFile(const std::filesystem::path &file, Node &root);
    // Writes it through a temporary file, after a copy of the old one in backupFolder.
    bool writeFile(const std::filesystem::path &file, const Node &root, const std::filesystem::path &backupFolder, std::string &error);

    // The Steam side (steam_windows.cpp)
    struct User
    {
        std::string id;   // the userdata folder's name (the account id)
        std::string name; // the persona name from loginusers.vdf, when found
        // the order of the list: the account signed in now (the registry's ActiveUser), then the last one to sign in
        // (loginusers.vdf's MostRecent, else its newest timestamp); folders of accounts not in loginusers.vdf last
        bool active = false, known = false, mostRecent = false, autoLogin = false;
        unsigned long long timestamp = 0;
    };
    std::filesystem::path steamFolder(); // from the registry; empty when Steam is not installed
    std::vector<User> users(const std::filesystem::path &steam);
    bool steamRunning();
    // Asks a running Steam to close (steam.exe -shutdown); false when it could not be asked
    bool shutdownSteam(const std::filesystem::path &steam);
    // Starts Steam (or brings it forward) on the library
    void openLibrary();
}
