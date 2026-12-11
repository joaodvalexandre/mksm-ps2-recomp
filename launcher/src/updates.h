// Updates (docs/QOL.md, section 7): the newest release of the port on GitHub (the public releases API, no account),
// installed file by file like a store's update. A release carries WuShiLauncher.exe (what a player downloads) and
// WuShiRecomp-files.wspak, a package only the launcher reads (tools/make_release.py describes it): a header with the
// release checksum, an index (a line per file: SHA-256, size, storage, place) and the files, each stored or LZMS
// compressed. The launcher reads the header and the index with HTTP range requests and downloads only the byte ranges
// of the files whose hash differs from the local copy. The launcher replaces itself too (the running file is renamed
// aside first). The release checksum (the index's SHA-256) names the exact set of files: it is kept in release.txt
// after an update, so the same version tag with other files still shows as a new release.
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

    // The release's package of files
    constexpr const char *kPackageName = "WuShiRecomp-files.wspak";
    constexpr size_t kPackageHeaderSize = 80; // magic (8), index size (4), 0 (4), index SHA-256 in hex (64)

    struct FileEntry
    {
        std::string sha256;
        uint64_t size = 0;
        int method = 0;      // 0 stored, 1 LZMS
        uint64_t packed = 0; // its bytes in the package
        uint64_t offset = 0; // from the start of the package
        std::string path;    // relative, '/' between folders
    };
    // The package's header: the index's size and the release checksum; false when it is not a package
    bool parsePackageHeader(const std::string &bytes, uint32_t &indexSize, std::string &checksum);
    // The index: "#version <tag>", then "<sha256> <size> <method> <packed> <offset> <path>" a line; false on a
    // malformed line, an unknown method or an unsafe path ("..", absolute)
    bool parsePackageIndex(const std::string &text, std::string &version, std::vector<FileEntry> &files);
    // A file's bytes from its packed bytes (decompressed when LZMS); false when they do not unpack to its size
    bool unpack(const FileEntry &entry, const std::string &packed, std::string &data);

    // What was installed by the last update, kept in <root>/bin/release.txt as "<tag> <checksum>" (v0.1.0: <root>)
    struct Installed
    {
        std::string tag, checksum;
    };
    Installed readInstalled(const std::filesystem::path &root);
    bool writeInstalled(const std::filesystem::path &root, const Installed &installed);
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
        std::string checksum() const; // the newest release's checksum (from its package)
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
        std::string m_checksum, m_packageUrl;
        std::vector<FileEntry> m_pending;
        std::string m_error;
    };

    // GitHub's API and download addresses; WUSHI_UPDATE_SERVER=<http://host:port> puts a test server in their place
    // (the same paths below it), for testing the updater without publishing a release
    std::string apiBase();      // "https://api.github.com"
    std::string downloadBase(); // "https://github.com"

    // Downloads a URL into a file (following redirects), adding to progress as it goes; false with error set. A set
    // cancel flag stops it (the partial file is removed).
    bool download(const std::string &url, const std::filesystem::path &file, std::atomic<uint64_t> *progress, std::string &error,
                  const std::atomic<bool> *cancel = nullptr);
    // GETs a URL into memory; the HTTP status, 0 without an answer.
    int get(const std::string &url, std::string &body);
    // GETs length bytes of a URL from offset (a range request; a server that answers with the whole file is read up
    // to the range); false with error set
    bool getRange(const std::string &url, uint64_t offset, uint64_t length, std::string &bytes, std::string &error,
                  std::atomic<uint64_t> *progress = nullptr);
}
