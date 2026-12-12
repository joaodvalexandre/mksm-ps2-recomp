#include "saves.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <system_error>

namespace saves
{
    namespace
    {
        constexpr uint32_t kUsedOffset = 0x84u;
        constexpr uint32_t kCoopOffset = 0x88u;
        constexpr uint32_t kMapOffset = 0xC8u;
        constexpr uint32_t kPlayerOffset = 0xCCu;
        constexpr uint32_t kEmptyMarkOffset = 0xD8u;
        constexpr uint32_t kProgressOffset = 0xDCu;
        constexpr uint32_t kExperienceOffset = 0x4BA0u + 4u; // the first player's record

        uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24); }
        uint16_t le16(const uint8_t *p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
        void put32(uint8_t *p, uint32_t v)
        {
            for (int i = 0; i < 4; ++i)
                p[i] = static_cast<uint8_t>(v >> (8 * i));
        }

        FILE *openFile(const std::filesystem::path &path, const char *mode)
        {
#ifdef _WIN32
            const std::wstring wideMode(mode, mode + std::strlen(mode));
            return _wfopen(path.wstring().c_str(), wideMode.c_str());
#else
            return std::fopen(path.string().c_str(), mode);
#endif
        }

        bool readBytes(const std::filesystem::path &path, std::vector<uint8_t> &data)
        {
            FILE *file = openFile(path, "rb");
            if (!file)
                return false;
            data.clear();
            uint8_t buffer[65536];
            for (size_t n; (n = std::fread(buffer, 1, sizeof(buffer), file)) > 0;)
                data.insert(data.end(), buffer, buffer + n);
            std::fclose(file);
            return true;
        }

        // through a temporary file renamed over the old one
        bool writeBytes(const std::filesystem::path &path, const std::vector<uint8_t> &data)
        {
            std::filesystem::path temporary = path;
            temporary += ".tmp";
            FILE *file = openFile(temporary, "wb");
            if (!file)
                return false;
            const bool written = data.empty() || std::fwrite(data.data(), 1, data.size(), file) == data.size();
            const bool closed = std::fclose(file) == 0;
            std::error_code error;
            if (written && closed)
                std::filesystem::rename(temporary, path, error);
            if (!written || !closed || error)
            {
                std::filesystem::remove(temporary, error);
                return false;
            }
            return true;
        }

        std::string timestamp()
        {
            const std::time_t now = std::time(nullptr);
            std::tm local{};
#ifdef _WIN32
            localtime_s(&local, &now);
#else
            localtime_r(&now, &local);
#endif
            char text[32];
            std::strftime(text, sizeof(text), "%Y%m%d-%H%M%S", &local);
            return text;
        }
    }

    uint32_t crc(const uint8_t *data, size_t size)
    {
        static uint32_t table[256];
        static const bool ready = []() {
            for (uint32_t i = 0; i < 256u; ++i)
            {
                uint32_t value = i;
                for (int bit = 0; bit < 8; ++bit)
                    value = (value & 1u) ? (value >> 1) ^ 0xEDB88320u : value >> 1;
                table[i] = value;
            }
            return true;
        }();
        (void)ready;
        uint32_t value = 0u;
        for (size_t i = 0; i < size; ++i)
            value = (value >> 8) ^ table[(value ^ data[i]) & 0xFFu];
        return value;
    }

    int SaveFile::usedCount() const
    {
        return static_cast<int>(std::count_if(slots.begin(), slots.end(), [](const Slot &slot) { return slot.used; }));
    }

    std::filesystem::path saveFilePath(const std::filesystem::path &mc0) { return mc0 / kSaveName / kSaveName; }

    SaveFile read(const std::filesystem::path &file)
    {
        SaveFile save;
        std::vector<uint8_t> data;
        if (!readBytes(file, data))
            return save;
        save.exists = true;
        save.sizeOk = data.size() == kFileSize;
        if (!save.sizeOk)
            return save;
        save.crcOk = le32(data.data()) == crc(data.data() + 4, data.size() - 4u);
        for (uint32_t i = 0; i < kSlotCount; ++i)
        {
            const uint8_t *record = data.data() + kSlotsOffset + i * kSlotSize;
            Slot &slot = save.slots[i];
            slot.used = le32(record + kUsedOffset) == 1u;
            slot.coop = le32(record + kCoopOffset) != 0u;
            slot.map = le32(record + kMapOffset);
            slot.player = le32(record + kPlayerOffset);
            slot.progress = le32(record + kProgressOffset);
            slot.experience = le32(record + kExperienceOffset);
        }
        return save;
    }

    std::string characterName(uint32_t player)
    {
        // the game names a saved game's player with its text 0x67C + player (as the Load Game list does); the save
        // checked on 2026-12-10 (Load Game: "Kung Lao") holds 1
        switch (player)
        {
        case 0: return "Liu Kang";
        case 1: return "Kung Lao";
        default: return {};
        }
    }

    std::filesystem::path backup(const std::filesystem::path &file, const std::filesystem::path &backupFolder, std::string &error)
    {
        std::error_code code;
        std::filesystem::create_directories(backupFolder, code);
        const std::string base = file.filename().string() + ".bak-" + timestamp();
        std::filesystem::path target = backupFolder / base;
        for (int n = 2; std::filesystem::exists(target, code); ++n)
            target = backupFolder / (base + "-" + std::to_string(n));
        std::filesystem::copy_file(file, target, code);
        if (code)
        {
            error = "the backup could not be written to " + backupFolder.string();
            return {};
        }
        return target;
    }

    std::vector<BackupInfo> listBackups(const std::filesystem::path &backupFolder)
    {
        std::vector<BackupInfo> list;
        std::error_code code;
        if (!std::filesystem::is_directory(backupFolder, code))
            return list;
        for (const auto &entry : std::filesystem::directory_iterator(backupFolder, code))
        {
            const std::string name = entry.path().filename().string();
            if (!entry.is_regular_file(code) || name.find(".bak-") == std::string::npos)
                continue;
            list.push_back({entry.path(), name, static_cast<uint64_t>(entry.file_size(code))});
        }
        std::sort(list.begin(), list.end(), [](const BackupInfo &a, const BackupInfo &b) { return a.name > b.name; }); // newest first
        return list;
    }

    bool restore(const std::filesystem::path &backupFile, const std::filesystem::path &file, const std::filesystem::path &backupFolder,
                 std::string &error)
    {
        std::vector<uint8_t> data;
        if (!readBytes(backupFile, data) || data.size() != kFileSize)
        {
            error = "the backup is not a save file of the right size";
            return false;
        }
        std::error_code code;
        if (std::filesystem::exists(file, code) && backup(file, backupFolder, error).empty())
            return false;
        std::filesystem::create_directories(file.parent_path(), code);
        if (!writeBytes(file, data))
        {
            error = "the save file could not be written (is the game running?)";
            return false;
        }
        return true;
    }

    bool deleteSlot(const std::filesystem::path &file, int slot, const std::filesystem::path &backupFolder, std::string &error)
    {
        std::vector<uint8_t> data;
        if (!readBytes(file, data) || data.size() != kFileSize)
        {
            error = "the save file is missing or not of the right size";
            return false;
        }
        if (slot < 1 || slot > static_cast<int>(kSlotCount))
        {
            error = "no such saved game";
            return false;
        }
        uint8_t *record = data.data() + kSlotsOffset + static_cast<uint32_t>(slot - 1) * kSlotSize;
        if (le32(record + kUsedOffset) != 1u)
        {
            error = "that saved game is empty";
            return false;
        }
        if (backup(file, backupFolder, error).empty())
            return false;
        std::memset(record, 0, kSlotSize); // the game's empty saved game (0x1A6680): zeros, -1 at +0xD8
        put32(record + kEmptyMarkOffset, 0xFFFFFFFFu);
        put32(data.data(), crc(data.data() + 4, data.size() - 4u));
        if (!writeBytes(file, data))
        {
            error = "the save file could not be written (is the game running?)";
            return false;
        }
        return true;
    }

    bool copySlot(const std::filesystem::path &from, int fromSlot, const std::filesystem::path &to, int toSlot,
                  const std::filesystem::path &backupFolder, std::string &error)
    {
        std::vector<uint8_t> source, target;
        if (!readBytes(from, source) || source.size() != kFileSize || !readBytes(to, target) || target.size() != kFileSize)
        {
            error = "a save file is missing or not of the right size";
            return false;
        }
        if (fromSlot < 1 || fromSlot > static_cast<int>(kSlotCount) || toSlot < 1 || toSlot > static_cast<int>(kSlotCount))
        {
            error = "no such saved game";
            return false;
        }
        const uint8_t *record = source.data() + kSlotsOffset + static_cast<uint32_t>(fromSlot - 1) * kSlotSize;
        if (le32(record + kUsedOffset) != 1u)
        {
            error = "that saved game is empty";
            return false;
        }
        if (backup(to, backupFolder, error).empty())
            return false;
        std::memcpy(target.data() + kSlotsOffset + static_cast<uint32_t>(toSlot - 1) * kSlotSize, record, kSlotSize);
        put32(target.data(), crc(target.data() + 4, target.size() - 4u));
        if (!writeBytes(to, target))
        {
            error = "the save file could not be written (is the game running?)";
            return false;
        }
        return true;
    }

    namespace
    {
        float leFloat(const uint8_t *p)
        {
            const uint32_t bits = le32(p);
            float value;
            std::memcpy(&value, &bits, 4);
            return value;
        }
        void putFloat(uint8_t *p, float value)
        {
            uint32_t bits;
            std::memcpy(&bits, &value, 4);
            put32(p, bits);
        }
        float volume(float value) { return value >= 0.0f && value <= 1.0f ? value : value > 1.0f ? 1.0f : 0.0f; } // NaN to 0
    }

    bool readSound(const std::filesystem::path &file, Sound &sound)
    {
        std::vector<uint8_t> data;
        if (!readBytes(file, data) || data.size() != kFileSize)
            return false;
        sound.music = volume(leFloat(data.data() + kMusicOffset));
        sound.effects = volume(leFloat(data.data() + kEffectsOffset));
        sound.speech = volume(leFloat(data.data() + kSpeechOffset));
        sound.output = std::min<uint8_t>(data[kOutputOffset], 3u);
        return true;
    }

    bool writeSound(const std::filesystem::path &file, const Sound &sound, const std::filesystem::path &backupFolder, std::string &error)
    {
        std::vector<uint8_t> data;
        if (!readBytes(file, data) || data.size() != kFileSize)
        {
            error = "the save file is missing or not of the right size";
            return false;
        }
        if (!backupFolder.empty() && backup(file, backupFolder, error).empty())
            return false;
        putFloat(data.data() + kMusicOffset, volume(sound.music));
        putFloat(data.data() + kEffectsOffset, volume(sound.effects));
        putFloat(data.data() + kSpeechOffset, volume(sound.speech));
        data[kOutputOffset] = std::min<uint8_t>(sound.output, 3u);
        put32(data.data(), crc(data.data() + 4, data.size() - 4u));
        if (!writeBytes(file, data))
        {
            error = "the save file could not be written (is the game running?)";
            return false;
        }
        return true;
    }

    // The PS2 memory card file system as PCSX2 stores it (tools/mc_import.py): a superblock, pages of page_len bytes
    // (each followed by 16 bytes of ECC in most images), clusters of pages, a FAT reached through indirect clusters,
    // directories of 512-byte entries.
    bool readCard(const std::filesystem::path &cardFile, std::vector<CardFolder> &folders, std::string &error)
    {
        folders.clear();
        std::vector<uint8_t> card;
        if (!readBytes(cardFile, card))
        {
            error = "the card image cannot be read";
            return false;
        }
        static const char kMagic[] = "Sony PS2 Memory Card Format ";
        if (card.size() < 0x200 || std::memcmp(card.data(), kMagic, sizeof(kMagic) - 1) != 0)
        {
            error = "this is not a formatted PS2 memory card image";
            return false;
        }
        const uint32_t pageLength = le16(card.data() + 0x28);
        const uint32_t pagesPerCluster = le16(card.data() + 0x2A);
        const uint32_t clustersPerCard = le32(card.data() + 0x30);
        const uint32_t allocOffset = le32(card.data() + 0x34);
        const uint32_t rootCluster = le32(card.data() + 0x3C);
        if (pageLength == 0 || pageLength > 4096 || pagesPerCluster == 0 || pagesPerCluster > 16)
        {
            error = "the card image's format is not one the launcher knows";
            return false;
        }
        const size_t rawPage = card.size() % (pageLength + 16u) == 0 ? pageLength + 16u : pageLength;
        const uint32_t clusterSize = pageLength * pagesPerCluster;
        const uint32_t perCluster = clusterSize / 4u;
        bool bad = false;
        auto cluster = [&](uint32_t n) {
            std::vector<uint8_t> out;
            out.reserve(clusterSize);
            for (uint32_t p = 0; p < pagesPerCluster; ++p)
            {
                const size_t at = (static_cast<size_t>(n) * pagesPerCluster + p) * rawPage;
                if (at + pageLength > card.size())
                {
                    bad = true;
                    out.resize(clusterSize, 0);
                    return out;
                }
                out.insert(out.end(), card.begin() + at, card.begin() + at + pageLength);
            }
            return out;
        };

        std::vector<uint32_t> fatClusters;
        for (int i = 0; i < 32; ++i)
        {
            const uint32_t indirect = le32(card.data() + 0x50 + 4 * i);
            if (indirect == 0 || indirect == 0xFFFFFFFFu || fatClusters.size() * perCluster >= clustersPerCard)
                continue;
            const std::vector<uint8_t> words = cluster(indirect);
            for (uint32_t w = 0; w < perCluster; ++w)
            {
                const uint32_t value = le32(words.data() + 4 * w);
                if (value == 0xFFFFFFFFu)
                    break;
                fatClusters.push_back(value);
            }
        }
        std::vector<uint32_t> fat;
        for (uint32_t c : fatClusters)
        {
            const std::vector<uint8_t> words = cluster(c);
            for (uint32_t w = 0; w < perCluster; ++w)
                fat.push_back(le32(words.data() + 4 * w));
        }
        auto chain = [&](uint32_t first, uint32_t length) {
            std::vector<uint8_t> out;
            uint32_t c = first;
            for (uint32_t guard = 0; out.size() < length && guard < 1u << 20; ++guard)
            {
                const std::vector<uint8_t> data = cluster(allocOffset + c);
                out.insert(out.end(), data.begin(), data.end());
                if (c >= fat.size())
                    break;
                const uint32_t next = fat[c];
                if (next == 0xFFFFFFFFu || !(next & 0x80000000u))
                    break;
                c = next & 0x7FFFFFFFu;
            }
            if (out.size() < length)
                bad = true;
            out.resize(length);
            return out;
        };
        struct DirEntry
        {
            uint16_t mode;
            uint32_t length, cluster;
            std::string name;
        };
        auto entries = [&](uint32_t first, uint32_t count) {
            std::vector<DirEntry> list;
            if (count > 4096)
            {
                bad = true;
                return list;
            }
            const std::vector<uint8_t> data = chain(first, count * 512u);
            for (uint32_t i = 0; i < count; ++i)
            {
                const uint8_t *e = data.data() + i * 512u;
                DirEntry entry{le16(e), le32(e + 4), le32(e + 0x10), std::string(reinterpret_cast<const char *>(e + 0x40), strnlen(reinterpret_cast<const char *>(e + 0x40), 32))};
                if ((entry.mode & 0x8000u) && entry.name != "." && entry.name != "..")
                    list.push_back(entry);
            }
            return list;
        };

        const std::vector<uint8_t> rootFirst = chain(rootCluster, 512u);
        const uint32_t rootLength = le32(rootFirst.data() + 4);
        for (const DirEntry &folder : entries(rootCluster, rootLength))
        {
            if (!(folder.mode & 0x20u))
                continue;
            CardFolder out;
            out.name = folder.name;
            for (const DirEntry &file : entries(folder.cluster, folder.length))
                if ((file.mode & 0x10u) && file.length <= 8u * 1024u * 1024u)
                    out.files.emplace_back(file.name, chain(file.cluster, file.length));
            folders.push_back(std::move(out));
        }
        if (bad)
        {
            error = "the card image is damaged or incomplete";
            return false;
        }
        return true;
    }

    bool importFolder(const CardFolder &folder, const std::filesystem::path &mc0, const std::filesystem::path &backupFolder,
                      std::string &error)
    {
        const std::filesystem::path target = mc0 / kSaveName;
        const std::filesystem::path save = target / kSaveName;
        std::error_code code;
        if (std::filesystem::exists(save, code) && backup(save, backupFolder, error).empty())
            return false;
        std::filesystem::create_directories(target, code);
        bool hasSave = false;
        for (const auto &[name, data] : folder.files)
        {
            const std::string out = name == folder.name ? std::string(kSaveName) : name;
            hasSave |= out == kSaveName;
            if (!writeBytes(target / out, data))
            {
                error = "cannot write " + out + " (is the game running?)";
                return false;
            }
        }
        if (!hasSave)
        {
            error = "the card folder has no save file named after it";
            return false;
        }
        return true;
    }

    std::map<uint32_t, std::string> roomNames(const std::filesystem::path &elf)
    {
        std::map<uint32_t, std::string> names;
        std::vector<uint8_t> data;
        if (!readBytes(elf, data) || data.size() < 0x34 || std::memcmp(data.data(), "\x7F" "ELF", 4) != 0)
            return names;
        struct Segment
        {
            uint32_t address, offset, size;
        };
        std::vector<Segment> segments;
        const uint32_t phoff = le32(data.data() + 0x1C);
        const uint16_t phentsize = le16(data.data() + 0x2A), phnum = le16(data.data() + 0x2C);
        for (uint32_t i = 0; i < phnum; ++i)
        {
            const size_t at = phoff + static_cast<size_t>(i) * phentsize;
            if (at + 32 > data.size())
                break;
            if (le32(data.data() + at) == 1u) // PT_LOAD
                segments.push_back({le32(data.data() + at + 8), le32(data.data() + at + 4), le32(data.data() + at + 16)});
        }
        auto at = [&](uint32_t address, uint32_t size) -> const uint8_t * {
            for (const Segment &segment : segments)
                if (address >= segment.address && address - segment.address + size <= segment.size &&
                    segment.offset + (address - segment.address) + size <= data.size())
                    return data.data() + segment.offset + (address - segment.address);
            return nullptr;
        };
        constexpr uint32_t kRoomTable = 0x004E1260u;
        for (uint32_t map = 0; map < 256u; ++map)
        {
            const uint8_t *slot = at(kRoomTable + 4u * map, 4);
            const uint8_t *record = slot ? at(le32(slot), 0x20) : nullptr;
            const uint8_t *name = record ? at(le32(record + 0x1C), 1) : nullptr;
            if (!name)
                continue;
            std::string text;
            for (const uint8_t *c = name; text.size() < 48 && at(le32(record + 0x1C) + static_cast<uint32_t>(text.size()), 1) && *c; ++c)
                text.push_back(*c >= 32 && *c < 127 ? static_cast<char>(*c) : '?');
            if (!text.empty())
                names[map] = text;
        }
        return names;
    }
}
