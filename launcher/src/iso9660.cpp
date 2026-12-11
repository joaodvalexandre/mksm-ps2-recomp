#include "iso9660.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <memory>
#include <system_error>

namespace iso9660
{
    namespace
    {
        constexpr uint32_t kSector = 2048u;

        uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24); }

        bool seek(FILE *file, uint64_t offset)
        {
#ifdef _WIN32
            return _fseeki64(file, static_cast<long long>(offset), SEEK_SET) == 0;
#else
            return fseeko(file, static_cast<off_t>(offset), SEEK_SET) == 0;
#endif
        }

        std::string lower(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        }
    }

    Image::~Image()
    {
        if (m_file)
            std::fclose(m_file);
    }

    bool Image::read(uint64_t offset, void *buffer, size_t size) const
    {
        return m_file && seek(m_file, offset) && std::fread(buffer, 1, size, m_file) == size;
    }

    bool Image::open(const std::filesystem::path &file)
    {
#ifdef _WIN32
        m_file = _wfopen(file.wstring().c_str(), L"rb");
#else
        m_file = std::fopen(file.string().c_str(), "rb");
#endif
        if (!m_file)
        {
            m_error = "the file cannot be opened";
            return false;
        }
        // the primary volume descriptor, among the descriptors from sector 16
        for (uint32_t sector = 16; sector < 32; ++sector)
        {
            uint8_t descriptor[kSector];
            if (!read(static_cast<uint64_t>(sector) * kSector, descriptor, kSector) || std::memcmp(descriptor + 1, "CD001", 5) != 0)
                break;
            if (descriptor[0] == 255)
                break; // the set's terminator
            if (descriptor[0] != 1)
                continue;
            if ((descriptor[128] | (descriptor[129] << 8)) != kSector)
            {
                m_error = "the image's block size is not 2048";
                return false;
            }
            const uint8_t *root = descriptor + 156;
            return readDirectory(le32(root + 2), le32(root + 10), "", 0);
        }
        m_error = "not an ISO 9660 disc image";
        return false;
    }

    bool Image::readDirectory(uint32_t lba, uint32_t size, const std::string &prefix, int depth)
    {
        if (depth > 16 || size > 64u * 1024u * 1024u)
        {
            m_error = "the image's folders are damaged";
            return false;
        }
        std::vector<uint8_t> data(size);
        if (!read(static_cast<uint64_t>(lba) * kSector, data.data(), size))
        {
            m_error = "the image is shorter than its folders say (an incomplete copy?)";
            return false;
        }
        for (uint32_t at = 0; at < size;)
        {
            const uint8_t length = data[at];
            if (length == 0)
            {
                at = (at / kSector + 1u) * kSector; // records never cross a sector: the rest is padding
                continue;
            }
            if (length < 34u || at + length > size)
            {
                m_error = "the image's folders are damaged";
                return false;
            }
            const uint8_t *record = data.data() + at;
            at += length;
            const uint8_t nameLength = record[32];
            if (33u + nameLength > length)
            {
                m_error = "the image's folders are damaged";
                return false;
            }
            if (nameLength == 1 && (record[33] == 0 || record[33] == 1))
                continue; // "." and ".."
            std::string name(reinterpret_cast<const char *>(record + 33), nameLength);
            if (const size_t version = name.find(';'); version != std::string::npos)
                name.erase(version);
            if (!name.empty() && name.back() == '.')
                name.pop_back(); // a file without an extension
            if (name.empty() || name.find('/') != std::string::npos || name.find('\\') != std::string::npos || name == "..")
            {
                m_error = "the image has a file with an unusable name";
                return false;
            }
            Entry entry;
            entry.path = prefix + name;
            entry.offset = static_cast<uint64_t>(le32(record + 2)) * kSector;
            entry.size = le32(record + 10);
            entry.directory = (record[25] & 2u) != 0;
            m_entries.push_back(entry);
            if (entry.directory && !readDirectory(le32(record + 2), le32(record + 10), entry.path + "/", depth + 1))
                return false;
        }
        return true;
    }

    const Entry *Image::find(const std::string &path) const
    {
        const std::string wanted = lower(path);
        for (const Entry &entry : m_entries)
            if (lower(entry.path) == wanted)
                return &entry;
        return nullptr;
    }

    bool Image::read(const Entry &entry, std::string &content) const
    {
        if (entry.directory || entry.size > 16u * 1024u * 1024u)
            return false;
        content.resize(static_cast<size_t>(entry.size));
        return entry.size == 0 || read(entry.offset, content.data(), content.size());
    }

    std::string bootExecutable(const std::string &systemCnf)
    {
        size_t at = 0;
        while ((at = systemCnf.find("BOOT2", at)) != std::string::npos)
        {
            const size_t end = systemCnf.find_first_of("\r\n", at);
            std::string line = systemCnf.substr(at, end == std::string::npos ? std::string::npos : end - at);
            at += 5;
            const size_t equals = line.find('=');
            if (equals == std::string::npos)
                continue;
            std::string value = line.substr(equals + 1);
            const size_t colon = value.find(':');
            if (colon != std::string::npos)
                value = value.substr(colon + 1);
            while (!value.empty() && (value.front() == ' ' || value.front() == '\\' || value.front() == '/'))
                value.erase(0, 1);
            if (const size_t version = value.find(';'); version != std::string::npos)
                value.erase(version);
            while (!value.empty() && (value.back() == ' ' || value.back() == '\t'))
                value.pop_back();
            return value;
        }
        return {};
    }

    bool extractAll(const Image &image, const std::filesystem::path &target, Progress &progress, std::string &error)
    {
        uint64_t total = 0;
        for (const Entry &entry : image.entries())
            if (!entry.directory)
                total += entry.size;
        progress.total = total;
        progress.done = 0;
        std::error_code code;
        std::filesystem::create_directories(target, code);
        constexpr size_t kChunk = 4u * 1024u * 1024u;
        std::unique_ptr<uint8_t[]> buffer(new uint8_t[kChunk]);
        for (const Entry &entry : image.entries())
        {
            const std::filesystem::path out = target / std::filesystem::u8path(entry.path);
            if (entry.directory)
            {
                std::filesystem::create_directories(out, code);
                if (code)
                {
                    error = "cannot create the folder " + entry.path;
                    return false;
                }
                continue;
            }
            std::filesystem::create_directories(out.parent_path(), code);
            std::filesystem::path partial = out;
            partial += ".part";
#ifdef _WIN32
            FILE *file = _wfopen(partial.wstring().c_str(), L"wb");
#else
            FILE *file = std::fopen(partial.string().c_str(), "wb");
#endif
            if (!file)
            {
                error = "cannot write " + entry.path;
                return false;
            }
            bool ok = true;
            for (uint64_t at = 0; at < entry.size && ok;)
            {
                if (progress.cancel)
                {
                    error = "cancelled";
                    ok = false;
                    break;
                }
                const size_t n = static_cast<size_t>(std::min<uint64_t>(kChunk, entry.size - at));
                if (!image.read(entry.offset + at, buffer.get(), n))
                {
                    error = "cannot read " + entry.path + " from the image (an incomplete copy?)";
                    ok = false;
                }
                else if (std::fwrite(buffer.get(), 1, n, file) != n)
                {
                    error = "cannot write " + entry.path + " (is the disk full?)";
                    ok = false;
                }
                at += n;
                progress.done += n;
            }
            if (std::fclose(file) != 0 && ok)
            {
                error = "cannot write " + entry.path + " (is the disk full?)";
                ok = false;
            }
            if (ok)
            {
                std::filesystem::rename(partial, out, code); // replaces an older copy
                if (code)
                {
                    error = "cannot replace " + entry.path + " (is the game running?)";
                    ok = false;
                }
            }
            if (!ok)
            {
                std::filesystem::remove(partial, code);
                return false;
            }
        }
        return true;
    }
}
