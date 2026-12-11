#include "steam_shortcuts.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <system_error>

namespace steam
{
    namespace
    {
        // the raw size of the value types Steam uses besides maps, strings and int32
        int rawSize(uint8_t type)
        {
            switch (type)
            {
            case 3: return 4; // float
            case 4: return 4; // pointer
            case 6: return 4; // colour
            case 7: return 8; // uint64
            case 10: return 8; // int64
            default: return -1;
            }
        }

        bool readString(const std::string &data, size_t &at, std::string &out)
        {
            const size_t end = data.find('\0', at);
            if (end == std::string::npos)
                return false;
            out = data.substr(at, end - at);
            at = end + 1;
            return true;
        }

        bool parseMap(const std::string &data, size_t &at, Node &map, int depth)
        {
            if (depth > 32)
                return false;
            while (at < data.size())
            {
                const uint8_t type = static_cast<uint8_t>(data[at++]);
                if (type == 8)
                    return true; // the map's end
                Node node;
                node.type = type;
                if (!readString(data, at, node.name))
                    return false;
                if (type == 0)
                {
                    if (!parseMap(data, at, node, depth + 1))
                        return false;
                }
                else if (type == 1)
                {
                    if (!readString(data, at, node.text))
                        return false;
                }
                else if (type == 2)
                {
                    if (at + 4 > data.size())
                        return false;
                    uint32_t value = 0;
                    for (int i = 0; i < 4; ++i)
                        value |= static_cast<uint32_t>(static_cast<uint8_t>(data[at + i])) << (8 * i);
                    node.number = static_cast<int32_t>(value);
                    at += 4;
                }
                else
                {
                    const int size = rawSize(type);
                    if (size < 0 || at + static_cast<size_t>(size) > data.size())
                        return false;
                    node.raw = data.substr(at, static_cast<size_t>(size));
                    at += static_cast<size_t>(size);
                }
                map.children.push_back(std::move(node));
            }
            return false; // no end mark
        }

        void writeMap(const Node &map, std::string &out)
        {
            for (const Node &node : map.children)
            {
                out.push_back(static_cast<char>(node.type));
                out += node.name;
                out.push_back('\0');
                if (node.type == 0)
                    writeMap(node, out);
                else if (node.type == 1)
                {
                    out += node.text;
                    out.push_back('\0');
                }
                else if (node.type == 2)
                    for (int i = 0; i < 4; ++i)
                        out.push_back(static_cast<char>(static_cast<uint32_t>(node.number) >> (8 * i)));
                else
                    out += node.raw;
            }
            out.push_back('\x08');
        }

        Node stringNode(const char *name, const std::string &text)
        {
            Node node;
            node.type = 1;
            node.name = name;
            node.text = text;
            return node;
        }

        Node numberNode(const char *name, int32_t number)
        {
            Node node;
            node.type = 2;
            node.name = name;
            node.number = number;
            return node;
        }

        void set(Node &map, Node value)
        {
            if (Node *existing = map.child(value.name))
                *existing = std::move(value);
            else
                map.children.push_back(std::move(value));
        }

        Node &shortcutsMap(Node &root)
        {
            Node *map = root.child("shortcuts");
            if (!map)
            {
                Node created;
                created.type = 0;
                created.name = "shortcuts";
                root.children.push_back(created);
                map = &root.children.back();
            }
            return *map;
        }

        uint32_t crc32(const std::string &text)
        {
            uint32_t value = 0xFFFFFFFFu;
            for (unsigned char c : text)
            {
                value ^= c;
                for (int bit = 0; bit < 8; ++bit)
                    value = (value & 1u) ? (value >> 1) ^ 0xEDB88320u : value >> 1;
            }
            return ~value;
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
    }

    Node *Node::child(const std::string &childName)
    {
        for (Node &node : children)
            if (node.name == childName)
                return &node;
        return nullptr;
    }

    const Node *Node::child(const std::string &childName) const
    {
        for (const Node &node : children)
            if (node.name == childName)
                return &node;
        return nullptr;
    }

    std::string Node::string(const std::string &childName) const
    {
        const Node *node = child(childName);
        return node && node->type == 1 ? node->text : std::string();
    }

    bool parse(const std::string &data, Node &root)
    {
        root = Node{};
        size_t at = 0;
        if (!parseMap(data, at, root, 0))
            return false;
        return at == data.size() || (at + 1 == data.size() && data[at] == '\x08'); // Steam ends the file with two end marks
    }

    std::string write(const Node &root)
    {
        std::string out;
        writeMap(root, out); // the top map's end mark follows the last child's: the file ends with two
        return out;
    }

    uint32_t shortcutId(const std::string &exe, const std::string &name) { return crc32(exe + name) | 0x80000000u; }

    uint32_t addOrUpdate(Node &root, const Shortcut &shortcut)
    {
        Node &map = shortcutsMap(root);
        const uint32_t id = shortcutId(shortcut.exe, shortcut.name);
        Node *entry = nullptr;
        for (Node &node : map.children)
            if (node.type == 0 && (node.string("AppName") == shortcut.name || node.string("appname") == shortcut.name))
                entry = &node;
        if (!entry)
        {
            Node created;
            created.type = 0;
            created.name = std::to_string(map.children.size());
            map.children.push_back(created);
            entry = &map.children.back();
        }
        set(*entry, numberNode("appid", static_cast<int32_t>(id)));
        set(*entry, stringNode("AppName", shortcut.name));
        set(*entry, stringNode("Exe", shortcut.exe));
        set(*entry, stringNode("StartDir", shortcut.startDir));
        set(*entry, stringNode("icon", shortcut.icon));
        if (!entry->child("ShortcutPath"))
            set(*entry, stringNode("ShortcutPath", ""));
        set(*entry, stringNode("LaunchOptions", shortcut.launchOptions));
        for (const char *flag : {"IsHidden", "OpenVR", "Devkit", "DevkitOverrideAppID", "LastPlayTime"})
            if (!entry->child(flag))
                set(*entry, numberNode(flag, 0));
        for (const char *flag : {"AllowDesktopConfig", "AllowOverlay"})
            if (!entry->child(flag))
                set(*entry, numberNode(flag, 1));
        if (!entry->child("DevkitGameID"))
            set(*entry, stringNode("DevkitGameID", ""));
        if (!entry->child("FlatpakAppID"))
            set(*entry, stringNode("FlatpakAppID", ""));
        if (!entry->child("tags"))
        {
            Node tags;
            tags.type = 0;
            tags.name = "tags";
            entry->children.push_back(tags);
        }
        return id;
    }

    bool has(const Node &root, const std::string &name)
    {
        const Node *map = root.child("shortcuts");
        if (!map)
            return false;
        for (const Node &node : map->children)
            if (node.string("AppName") == name || node.string("appname") == name)
                return true;
        return false;
    }

    bool remove(Node &root, const std::string &name)
    {
        Node *map = root.child("shortcuts");
        if (!map)
            return false;
        bool removed = false;
        for (size_t i = 0; i < map->children.size();)
        {
            const Node &node = map->children[i];
            if (node.string("AppName") == name || node.string("appname") == name)
            {
                map->children.erase(map->children.begin() + static_cast<std::ptrdiff_t>(i));
                removed = true;
            }
            else
                ++i;
        }
        for (size_t i = 0; i < map->children.size(); ++i)
            map->children[i].name = std::to_string(i);
        return removed;
    }

    bool readFile(const std::filesystem::path &file, Node &root)
    {
        FILE *in = openFile(file, "rb");
        if (!in)
        {
            root = Node{};
            shortcutsMap(root);
            return true; // no shortcuts yet
        }
        std::string data;
        char buffer[65536];
        for (size_t n; (n = std::fread(buffer, 1, sizeof(buffer), in)) > 0;)
            data.append(buffer, n);
        std::fclose(in);
        if (data.empty())
        {
            root = Node{};
            shortcutsMap(root);
            return true;
        }
        return parse(data, root);
    }

    bool writeFile(const std::filesystem::path &file, const Node &root, const std::filesystem::path &backupFolder, std::string &error)
    {
        std::error_code code;
        std::filesystem::create_directories(file.parent_path(), code);
        if (std::filesystem::exists(file, code))
        {
            std::filesystem::create_directories(backupFolder, code);
            const std::time_t now = std::time(nullptr);
            std::tm local{};
#ifdef _WIN32
            localtime_s(&local, &now);
#else
            localtime_r(&now, &local);
#endif
            char stamp[32];
            std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local);
            std::filesystem::copy_file(file, backupFolder / ("shortcuts.vdf.bak-" + std::string(stamp)),
                                       std::filesystem::copy_options::overwrite_existing, code);
            if (code)
            {
                error = "the old shortcuts.vdf could not be backed up";
                return false;
            }
        }
        const std::string data = write(root);
        std::filesystem::path temporary = file;
        temporary += ".tmp";
        FILE *out = openFile(temporary, "wb");
        if (!out)
        {
            error = "shortcuts.vdf could not be written";
            return false;
        }
        const bool written = std::fwrite(data.data(), 1, data.size(), out) == data.size();
        const bool closed = std::fclose(out) == 0;
        if (written && closed)
            std::filesystem::rename(temporary, file, code);
        if (!written || !closed || code)
        {
            std::filesystem::remove(temporary, code);
            error = "shortcuts.vdf could not be written";
            return false;
        }
        return true;
    }
}
