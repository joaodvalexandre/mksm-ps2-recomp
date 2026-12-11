// Reads the files of an ISO 9660 disc image (a PS2 DVD image) and extracts them: the launcher's first-run install
// copies the player's own disc into game\. No Windows dependencies (tested by launcher/tests).
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace iso9660
{
    struct Entry
    {
        std::string path; // relative, with '/' between folders, without the ";1" version
        uint64_t offset = 0; // in the image, in bytes
        uint64_t size = 0;
        bool directory = false;
    };

    class Image
    {
    public:
        ~Image();
        // Opens the image and reads its directory tree; false with error() set when it is not an ISO 9660 image.
        bool open(const std::filesystem::path &file);
        const std::vector<Entry> &entries() const { return m_entries; }
        const std::string &error() const { return m_error; }
        const Entry *find(const std::string &path) const; // case-insensitive
        bool read(const Entry &entry, std::string &content) const; // a whole (small) file
        bool read(uint64_t offset, void *buffer, size_t size) const;

    private:
        bool readDirectory(uint32_t lba, uint32_t size, const std::string &prefix, int depth);
        FILE *m_file = nullptr;
        std::vector<Entry> m_entries;
        std::string m_error;
    };

    // The executable named by SYSTEM.CNF's BOOT2 line ("cdrom0:\SLES_535.24;1" gives "SLES_535.24"); empty if none.
    std::string bootExecutable(const std::string &systemCnf);

    struct Progress
    {
        std::atomic<uint64_t> done{0};
        std::atomic<uint64_t> total{0};
        std::atomic<bool> cancel{false};
    };

    // Copies every file of the image under target (folders created); false with the reason in error.
    bool extractAll(const Image &image, const std::filesystem::path &target, Progress &progress, std::string &error);
}
