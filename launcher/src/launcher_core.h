// The launcher's model: where the game is, its settings file, the install from a disc image, starting the game.
#pragma once

#include "iso9660.h"

#include <atomic>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>

namespace launcher
{
    constexpr const char *kGameElf = "SLES_535.24"; // the PAL disc's executable (docs/MKSM.md)
    constexpr const char *kVersion = "0.1.0";

    struct Paths
    {
        std::filesystem::path root;     // holds game\, settings.ini, Packs\ (a release folder or the repository)
        std::filesystem::path game;     // root\game
        std::filesystem::path settings; // root\settings.ini (MKSM_SETTINGS names another)
        std::filesystem::path runner;   // ps2EntryRunner.exe; empty when not found
    };

    // Finds the folders from the launcher's own place: beside it in a release, up the tree in the repository.
    Paths findPaths(const std::filesystem::path &launcherFolder);
    std::filesystem::path findRunner(const std::filesystem::path &root, const std::filesystem::path &launcherFolder);

    // The game folder holds the PAL disc's files: its SYSTEM.CNF boots SLES_535.24 and the executable is there.
    bool gameInstalled(const std::filesystem::path &game, std::string *why = nullptr);

    class Settings
    {
    public:
        void load(const std::filesystem::path &file);
        bool save(); // through a temporary file renamed over the old one
        std::string get(const std::string &key) const;
        void set(const std::string &key, const std::string &value);
        bool fromEnvironment(const std::string &key) const; // the variable is set: it wins over the file
        const std::filesystem::path &file() const { return m_file; }

    private:
        std::filesystem::path m_file;
        std::map<std::string, std::string> m_values;
    };

    // The first-run install, on a thread of its own.
    class Installer
    {
    public:
        enum class State { Idle, Running, Done, Failed };
        ~Installer();
        // Checks the image (an ISO 9660 image of the PAL disc) and starts copying it into game.
        bool start(const std::filesystem::path &iso, const std::filesystem::path &game, std::string &error);
        State state() const { return m_state; }
        double fraction() const;
        std::string message() const;
        void cancel() { m_progress.cancel = true; }
        void reset();

    private:
        std::thread m_thread;
        std::atomic<State> m_state{State::Idle};
        iso9660::Progress m_progress;
        mutable std::mutex m_mutex;
        std::string m_message;
    };

    // Starts the game: the runner with the game's executable; false with the reason. With wait, returns when the
    // game has closed (the launcher's --play, which Steam starts, so that Steam sees the game running).
    bool startGame(const Paths &paths, std::string &error, bool wait = false);
}
