// Updates (docs/QOL.md, section 7): the newest release of the port on GitHub (the public releases API, no account),
// installed file by file like a store's update: a release carries manifest.txt (a line per file: SHA-256, size,
// path) and each file as an asset; only the files whose hash differs from the local copy are downloaded. Made by
// tools/make_release.py. The launcher replaces itself too (the running file is renamed aside first).
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace updates
{
    // Where the releases are (owner/name on GitHub)
    constexpr const char *kRepository = "joaodvalexandre/wushi-recomp";
    // Where the HD texture pack (by TheSampaio) is kept: its newest release holds the pack as
    // HDTextures.p1.zip, HDTextures.p2.zip (and MKSMHook.zip, a copy of ermaccer's hook)
    constexpr const char *kHdPackRepository = "joaodvalexandre/mksm-mods";

    struct Release
    {
        std::string tag; // "v0.2.0"
        std::string name;
        std::string url; // the release's page
        std::string notes;
    };

    // "v1.2.3" or "1.2" against "1.2.0": negative, zero or positive
    int compareVersions(const std::string &a, const std::string &b);
    // A string field's value in a JSON text, with its escapes undone (the first one found)
    std::string jsonString(const std::string &json, const std::string &field);

    // A release's files, from the releases API's answer
    struct Asset
    {
        std::string name;
        std::string url;    // browser_download_url
        uint64_t size = 0;
        std::string sha256; // from "digest": "sha256:...", empty when GitHub gave none
    };
    std::vector<Asset> parseAssets(const std::string &json);

    // SHA-256 as 64 lowercase hex digits
    std::string sha256(const void *data, size_t size);
    std::string sha256File(const std::filesystem::path &file); // empty when it cannot be read

    struct FileEntry
    {
        std::string sha256;
        uint64_t size = 0;
        std::string path; // relative, '/' between folders
    };
    // manifest.txt: "<sha256> <size> <path>" a line; false on a malformed line or an unsafe path ("..", absolute)
    bool parseManifest(const std::string &text, std::vector<FileEntry> &files);
    // The release asset that holds a file: its path with '/' as "__"
    std::string assetName(const std::string &path);
    // The files of the manifest whose local copy under root is missing or differs
    std::vector<FileEntry> changedFiles(const std::vector<FileEntry> &files, const std::filesystem::path &root);

    class Updater
    {
    public:
        enum class State { Idle, Checking, UpToDate, Available, NoRelease, Downloading, Installed, Failed };
        ~Updater();
        void check(const std::filesystem::path &root);   // the newest release and the files that differ
        void install(const std::filesystem::path &root); // downloads and puts in place what check() found
        State state() const { return m_state; }
        Release release() const;
        std::string error() const;
        std::vector<FileEntry> pending() const; // what install() would download
        uint64_t pendingBytes() const;
        double fraction() const;
        bool restartNeeded() const { return m_restart; } // the launcher itself was replaced

    private:
        void run(const std::filesystem::path &root, bool install);
        std::thread m_thread;
        std::atomic<State> m_state{State::Idle};
        std::atomic<uint64_t> m_done{0}, m_total{0};
        std::atomic<bool> m_restart{false};
        mutable std::mutex m_mutex;
        Release m_release;
        std::vector<FileEntry> m_pending;
        std::string m_error;
    };

    // Downloads a URL into a file (following redirects), adding to progress as it goes; false with error set. A set
    // cancel flag stops it (the partial file is removed).
    bool download(const std::string &url, const std::filesystem::path &file, std::atomic<uint64_t> *progress, std::string &error,
                  const std::atomic<bool> *cancel = nullptr);
    // GETs a URL into memory; the HTTP status, 0 without an answer.
    int get(const std::string &url, std::string &body);
}
