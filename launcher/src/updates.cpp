#include "updates.h"

#include "launcher_core.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <compressapi.h>
#include <winhttp.h>
#endif

namespace updates
{
    int compareVersions(const std::string &a, const std::string &b)
    {
        auto parts = [](const std::string &text) {
            std::vector<long> numbers;
            size_t at = (!text.empty() && (text[0] == 'v' || text[0] == 'V')) ? 1 : 0;
            while (at < text.size() && std::isdigit(static_cast<unsigned char>(text[at])))
            {
                char *end = nullptr;
                numbers.push_back(std::strtol(text.c_str() + at, &end, 10));
                at = static_cast<size_t>(end - text.c_str());
                if (at < text.size() && text[at] == '.')
                    ++at;
                else
                    break;
            }
            return numbers;
        };
        const std::vector<long> x = parts(a), y = parts(b);
        for (size_t i = 0; i < std::max(x.size(), y.size()); ++i)
        {
            const long p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
            if (p != q)
                return p < q ? -1 : 1;
        }
        return 0;
    }

    std::string jsonString(const std::string &json, const std::string &field)
    {
        const std::string key = "\"" + field + "\"";
        size_t at = json.find(key);
        if (at == std::string::npos)
            return {};
        at = json.find(':', at + key.size());
        if (at == std::string::npos)
            return {};
        at = json.find_first_not_of(" \t\r\n", at + 1);
        if (at == std::string::npos || json[at] != '"')
            return {};
        std::string out;
        for (++at; at < json.size() && json[at] != '"'; ++at)
        {
            if (json[at] != '\\' || at + 1 >= json.size())
            {
                out.push_back(json[at]);
                continue;
            }
            const char c = json[++at];
            switch (c)
            {
            case 'n': out.push_back('\n'); break;
            case 'r': break;
            case 't': out.push_back('\t'); break;
            case 'u':
                if (at + 4 < json.size())
                {
                    const unsigned code = static_cast<unsigned>(std::strtoul(json.substr(at + 1, 4).c_str(), nullptr, 16));
                    at += 4;
                    if (code < 0x80)
                        out.push_back(static_cast<char>(code));
                    else if (code < 0x800)
                        out += {static_cast<char>(0xC0 | (code >> 6)), static_cast<char>(0x80 | (code & 0x3F))};
                    else
                        out += {static_cast<char>(0xE0 | (code >> 12)), static_cast<char>(0x80 | ((code >> 6) & 0x3F)),
                                static_cast<char>(0x80 | (code & 0x3F))};
                }
                break;
            default: out.push_back(c); break;
            }
        }
        return out;
    }

    // ---- SHA-256 (FIPS 180-4) ----------------------------------------------------------------------------------------

    namespace
    {
        struct Sha256
        {
            uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
            uint8_t block[64];
            size_t used = 0;
            uint64_t length = 0;

            static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

            void compress(const uint8_t *p)
            {
                static const uint32_t k[64] = {
                    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
                    0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
                    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
                    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
                    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
                    0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
                    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
                uint32_t w[64];
                for (int i = 0; i < 16; ++i)
                    w[i] = (uint32_t(p[4 * i]) << 24) | (uint32_t(p[4 * i + 1]) << 16) | (uint32_t(p[4 * i + 2]) << 8) | p[4 * i + 3];
                for (int i = 16; i < 64; ++i)
                {
                    const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
                    const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
                    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
                }
                uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
                for (int i = 0; i < 64; ++i)
                {
                    const uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
                    const uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
                    hh = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
                }
                h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g, h[7] += hh;
            }

            void add(const uint8_t *data, size_t size)
            {
                length += size;
                while (size > 0)
                {
                    const size_t n = std::min(size, sizeof(block) - used);
                    std::memcpy(block + used, data, n);
                    used += n, data += n, size -= n;
                    if (used == sizeof(block))
                        compress(block), used = 0;
                }
            }

            std::string finish()
            {
                const uint64_t bits = length * 8;
                const uint8_t one = 0x80, zero = 0;
                add(&one, 1);
                while (used != 56)
                    add(&zero, 1);
                uint8_t tail[8];
                for (int i = 0; i < 8; ++i)
                    tail[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
                add(tail, 8);
                static const char *hex = "0123456789abcdef";
                std::string out;
                for (uint32_t word : h)
                    for (int shift = 28; shift >= 0; shift -= 4)
                        out.push_back(hex[(word >> shift) & 15]);
                return out;
            }
        };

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

    std::string sha256(const void *data, size_t size)
    {
        Sha256 hash;
        hash.add(static_cast<const uint8_t *>(data), size);
        return hash.finish();
    }

    std::string sha256File(const std::filesystem::path &file)
    {
        FILE *in = openFile(file, "rb");
        if (!in)
            return {};
        Sha256 hash;
        std::vector<uint8_t> buffer(1u << 20);
        for (size_t n; (n = std::fread(buffer.data(), 1, buffer.size(), in)) > 0;)
            hash.add(buffer.data(), n);
        std::fclose(in);
        return hash.finish();
    }

    namespace
    {
        bool safePath(const std::string &path)
        {
            return !path.empty() && path[0] != '/' && path.find('\\') == std::string::npos && path.find(':') == std::string::npos &&
                   ("/" + path + "/").find("/../") == std::string::npos && ("/" + path + "/").find("/./") == std::string::npos;
        }

        bool isHex64(const std::string &text)
        {
            return text.size() == 64 && text.find_first_not_of("0123456789abcdef") == std::string::npos;
        }

        uint32_t le32(const std::string &bytes, size_t at)
        {
            return static_cast<uint32_t>(static_cast<uint8_t>(bytes[at])) | static_cast<uint32_t>(static_cast<uint8_t>(bytes[at + 1])) << 8 |
                   static_cast<uint32_t>(static_cast<uint8_t>(bytes[at + 2])) << 16 | static_cast<uint32_t>(static_cast<uint8_t>(bytes[at + 3])) << 24;
        }
    }

    bool parsePackageHeader(const std::string &bytes, uint32_t &indexSize, std::string &checksum)
    {
        static const char magic[8] = {'W', 'S', 'P', 'A', 'K', 0, 0, 1};
        if (bytes.size() < kPackageHeaderSize || std::memcmp(bytes.data(), magic, 8) != 0 || le32(bytes, 12) != 0)
            return false;
        indexSize = le32(bytes, 8);
        checksum = bytes.substr(16, 64);
        return isHex64(checksum) && indexSize > 0 && indexSize < (16u << 20);
    }

    bool parsePackageIndex(const std::string &text, std::string &version, std::vector<FileEntry> &files)
    {
        files.clear();
        version.clear();
        std::istringstream lines(text);
        std::string line;
        while (std::getline(lines, line))
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.rfind("#version ", 0) == 0)
            {
                version = line.substr(9);
                continue;
            }
            if (line.empty() || line[0] == '#')
                continue;
            // five fields separated by single spaces, then the path (which may hold spaces)
            size_t at = 0;
            std::string field[5];
            for (std::string &value : field)
            {
                const size_t space = line.find(' ', at);
                if (space == std::string::npos)
                    return false;
                value = line.substr(at, space - at);
                at = space + 1;
            }
            auto number = [](const std::string &digits, uint64_t &value) {
                if (digits.empty() || digits.size() > 19 || digits.find_first_not_of("0123456789") != std::string::npos)
                    return false;
                value = std::strtoull(digits.c_str(), nullptr, 10);
                return true;
            };
            FileEntry entry;
            uint64_t method = 0;
            entry.sha256 = field[0];
            entry.path = line.substr(at);
            if (!isHex64(entry.sha256) || !number(field[1], entry.size) || !number(field[2], method) || method > 1 ||
                !number(field[3], entry.packed) || !number(field[4], entry.offset) || !safePath(entry.path) ||
                (method == 0 && entry.packed != entry.size))
                return false;
            entry.method = static_cast<int>(method);
            files.push_back(entry);
        }
        return !files.empty();
    }

    bool unpack(const FileEntry &entry, const std::string &packed, std::string &data)
    {
        if (packed.size() != entry.packed)
            return false;
        if (entry.method == 0)
        {
            data = packed;
            return true;
        }
#ifdef _WIN32
        DECOMPRESSOR_HANDLE decompressor = nullptr;
        if (entry.method != 1 || !CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &decompressor))
            return false;
        data.assign(static_cast<size_t>(entry.size), '\0');
        SIZE_T written = 0;
        const bool ok = Decompress(decompressor, packed.data(), packed.size(), data.empty() ? nullptr : &data[0], data.size(), &written) &&
                        written == entry.size;
        CloseDecompressor(decompressor);
        return ok;
#else
        return false;
#endif
    }

    Installed readInstalled(const std::filesystem::path &root)
    {
        Installed installed;
        FILE *in = openFile(root / "bin" / "release.txt", "rb");
        if (!in)
            in = openFile(root / "release.txt", "rb"); // v0.1.0 kept it beside the launcher
        if (!in)
            return installed;
        char line[256] = {};
        if (std::fgets(line, sizeof(line), in))
        {
            std::istringstream fields(line);
            fields >> installed.tag >> installed.checksum;
            if (!isHex64(installed.checksum))
                installed = {};
        }
        std::fclose(in);
        return installed;
    }

    bool writeInstalled(const std::filesystem::path &root, const Installed &installed)
    {
        std::error_code error;
        std::filesystem::create_directories(root / "bin", error);
        FILE *out = openFile(root / "bin" / "release.txt", "wb");
        if (!out)
            return false;
        const std::string line = installed.tag + " " + installed.checksum + "\n";
        const bool ok = std::fwrite(line.data(), 1, line.size(), out) == line.size();
        if (std::fclose(out) != 0 || !ok)
            return false;
        std::filesystem::remove(root / "release.txt", error); // where v0.1.0 kept it
        return true;
    }

    std::vector<Asset> parseAssets(const std::string &json)
    {
        // the assets come in order, each ending with its browser_download_url; its name (before the uploader), size
        // and digest are the first ones after the previous asset
        std::vector<Asset> assets;
        const std::string key = "\"browser_download_url\"";
        size_t previous = json.find("\"assets\"");
        if (previous == std::string::npos)
            return assets;
        for (size_t at = json.find(key); at != std::string::npos; previous = at, at = json.find(key, at + key.size()))
        {
            const std::string object = json.substr(previous, at - previous);
            Asset asset;
            asset.url = jsonString(json.substr(at), "browser_download_url");
            const size_t name = object.find("\"name\"");
            if (name != std::string::npos)
                asset.name = jsonString(object.substr(name), "name");
            const size_t size = object.find("\"size\"");
            if (size != std::string::npos)
            {
                size_t digit = object.find_first_of("0123456789", size);
                while (digit < object.size() && object[digit] >= '0' && object[digit] <= '9')
                    asset.size = asset.size * 10 + static_cast<uint64_t>(object[digit++] - '0');
            }
            const size_t digest = object.find("\"digest\"");
            if (digest != std::string::npos)
            {
                const std::string value = jsonString(object.substr(digest), "digest");
                if (value.rfind("sha256:", 0) == 0)
                    asset.sha256 = value.substr(7);
            }
            if (!asset.url.empty())
                assets.push_back(asset);
        }
        return assets;
    }

    std::vector<FileEntry> changedFiles(const std::vector<FileEntry> &files, const std::filesystem::path &root)
    {
        std::vector<FileEntry> changed;
        for (const FileEntry &entry : files)
        {
            const std::filesystem::path local = root / std::filesystem::u8path(entry.path);
            std::error_code error;
            if (!std::filesystem::is_regular_file(local, error) || std::filesystem::file_size(local, error) != entry.size ||
                sha256File(local) != entry.sha256)
                changed.push_back(entry);
        }
        return changed;
    }

    // ---- HTTP ---------------------------------------------------------------------------------------------------------

#ifdef _WIN32
    namespace
    {
        // GET a URL; the body goes to sink (data, size, status; false from it stops); the HTTP status, 0 without an
        // answer, -1 when the sink stopped it
        template <typename Sink>
        int request(const std::string &url, Sink sink, std::string &error, const std::wstring &headers = std::wstring())
        {
            const std::wstring wide(url.begin(), url.end());
            URL_COMPONENTS parts{};
            parts.dwStructSize = sizeof(parts);
            wchar_t host[256], path[2048];
            parts.lpszHostName = host;
            parts.dwHostNameLength = 256;
            parts.lpszUrlPath = path;
            parts.dwUrlPathLength = 2048;
            if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts))
            {
                error = "a bad address";
                return 0;
            }
            int status = 0;
            HINTERNET session = WinHttpOpen(L"WuShiRecomp-Launcher", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                            WINHTTP_NO_PROXY_BYPASS, 0);
            HINTERNET connection = session ? WinHttpConnect(session, host, parts.nPort, 0) : nullptr;
            HINTERNET handle = connection ? WinHttpOpenRequest(connection, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                               parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                                          : nullptr;
            if (handle)
                WinHttpSetTimeouts(handle, 10000, 10000, 30000, 30000);
            const std::wstring allHeaders = L"Accept: application/vnd.github+json, */*\r\n" + headers;
            if (handle && WinHttpSendRequest(handle, allHeaders.c_str(), static_cast<DWORD>(-1L),
                                             WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(handle, nullptr))
            {
                DWORD code = 0, size = sizeof(code);
                WinHttpQueryHeaders(handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size,
                                    WINHTTP_NO_HEADER_INDEX);
                status = static_cast<int>(code);
                std::vector<char> chunk(1u << 16);
                for (DWORD read = 0; (status == 200 || status == 206) &&
                                     WinHttpReadData(handle, chunk.data(), static_cast<DWORD>(chunk.size()), &read) && read > 0;)
                    if (!sink(chunk.data(), read, status))
                    {
                        error = "the download stopped";
                        status = -1;
                        break;
                    }
            }
            else
                error = "no connection";
            if (handle)
                WinHttpCloseHandle(handle);
            if (connection)
                WinHttpCloseHandle(connection);
            if (session)
                WinHttpCloseHandle(session);
            return status;
        }
    }

    int get(const std::string &url, std::string &body)
    {
        std::string error;
        body.clear();
        return request(url, [&](const char *data, size_t size, int) {
            body.append(data, size);
            return body.size() < (16u << 20);
        }, error);
    }

    bool download(const std::string &url, const std::filesystem::path &file, std::atomic<uint64_t> *progress, std::string &error,
                  const std::atomic<bool> *cancel)
    {
        std::error_code code;
        std::filesystem::create_directories(file.parent_path(), code);
        FILE *out = openFile(file, "wb");
        if (!out)
        {
            error = "cannot write " + file.filename().string();
            return false;
        }
        const int status = request(url, [&](const char *data, size_t size, int) {
            if (progress)
                *progress += size;
            if (cancel && *cancel)
                return false;
            return std::fwrite(data, 1, size, out) == size;
        }, error);
        const bool closed = std::fclose(out) == 0;
        if (status != 200 || !closed)
        {
            if (error.empty())
                error = "the server answered " + std::to_string(status);
            std::filesystem::remove(file, code);
            return false;
        }
        return true;
    }

    bool getRange(const std::string &url, uint64_t offset, uint64_t length, std::string &bytes, std::string &error,
                  std::atomic<uint64_t> *progress)
    {
        bytes.clear();
        if (length == 0)
            return true;
        const std::wstring range = L"Range: bytes=" + std::to_wstring(offset) + L"-" + std::to_wstring(offset + length - 1) + L"\r\n";
        uint64_t skipped = 0; // a 200 answer is the whole file: its bytes before offset are skipped
        bool complete = false;
        const int status = request(url, [&](const char *data, size_t size, int answer) {
            if (answer == 200 && skipped < offset)
            {
                const uint64_t skip = std::min<uint64_t>(offset - skipped, size);
                skipped += skip;
                data += skip;
                size -= static_cast<size_t>(skip);
            }
            const size_t take = static_cast<size_t>(std::min<uint64_t>(size, length - bytes.size()));
            bytes.append(data, take);
            if (progress)
                *progress += take;
            complete = bytes.size() == length;
            return !complete; // stop once the range is read
        }, error, range);
        if (complete)
        {
            error.clear();
            return true;
        }
        if (status == 200 || status == 206 || status == -1)
            error = "the download ended early";
        else if (error.empty() || status > 0)
            error = "the server answered " + std::to_string(status);
        return false;
    }
#else
    int get(const std::string &, std::string &) { return 0; }
    bool getRange(const std::string &, uint64_t, uint64_t, std::string &, std::string &error, std::atomic<uint64_t> *)
    {
        error = "only written for Windows";
        return false;
    }
    bool download(const std::string &, const std::filesystem::path &, std::atomic<uint64_t> *, std::string &error, const std::atomic<bool> *)
    {
        error = "only written for Windows";
        return false;
    }
#endif

    std::string apiBase()
    {
        const char *server = std::getenv("WUSHI_UPDATE_SERVER");
        return server && *server ? std::string(server) : std::string("https://api.github.com");
    }

    std::string downloadBase()
    {
        const char *server = std::getenv("WUSHI_UPDATE_SERVER");
        return server && *server ? std::string(server) : std::string("https://github.com");
    }

    // ---- the updater --------------------------------------------------------------------------------------------------

    Updater::~Updater()
    {
        if (m_thread.joinable())
            m_thread.join();
    }

    Release Updater::release() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_release;
    }

    std::string Updater::error() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_error;
    }

    std::string Updater::checksum() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_checksum;
    }

    std::vector<FileEntry> Updater::pending() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_pending;
    }

    uint64_t Updater::pendingBytes() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        uint64_t total = 0;
        for (const FileEntry &entry : m_pending)
            total += entry.packed;
        return total;
    }

    double Updater::fraction() const
    {
        const uint64_t total = m_total;
        return total ? static_cast<double>(m_done) / static_cast<double>(total) : 0.0;
    }

    void Updater::check(const std::filesystem::path &root)
    {
        if (m_state == State::Checking || m_state == State::Downloading)
            return;
        if (m_thread.joinable())
            m_thread.join();
        m_state = State::Checking;
        m_thread = std::thread([this, root]() { run(root, false); });
    }

    void Updater::install(const std::filesystem::path &root)
    {
        if (m_state != State::Available)
            return;
        if (m_thread.joinable())
            m_thread.join();
        m_state = State::Downloading;
        m_thread = std::thread([this, root]() { run(root, true); });
    }

    void Updater::run(const std::filesystem::path &root, bool install)
    {
        auto fail = [&](const std::string &why) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_error = why;
            m_state = State::Failed;
        };
        if (!install)
        {
            std::string body;
            const int status = get(apiBase() + "/repos/" + kRepository + "/releases/latest", body);
            if (status == 404)
            {
                m_state = State::NoRelease;
                return;
            }
            if (status != 200)
                return fail(status ? "GitHub answered " + std::to_string(status) : std::string("no connection to GitHub"));
            Release release;
            release.tag = jsonString(body, "tag_name");
            release.name = jsonString(body, "name");
            release.url = jsonString(body, "html_url");
            release.notes = jsonString(body, "body");
            std::string url;
            for (const Asset &asset : parseAssets(body))
                if (asset.name == kPackageName)
                    url = asset.url;
            if (url.empty())
                return fail("the release " + release.tag + " has no package of files (" + kPackageName + ")");
            // the header, then the index it announces, checked against the release checksum
            std::string header, index, checksum, version, error;
            uint32_t indexSize = 0;
            if (!getRange(url, 0, kPackageHeaderSize, header, error))
                return fail("the release's package: " + error);
            if (!parsePackageHeader(header, indexSize, checksum))
                return fail("the release's package is not one the launcher reads (a newer format?)");
            if (!getRange(url, kPackageHeaderSize, indexSize, index, error))
                return fail("the release's file list: " + error);
            std::vector<FileEntry> files;
            if (sha256(index.data(), index.size()) != checksum || !parsePackageIndex(index, version, files))
                return fail("the release's file list is damaged");
            std::vector<FileEntry> changed = changedFiles(files, root);
            if (changed.empty())
                writeInstalled(root, {release.tag, checksum}); // the files are those of the release
            std::lock_guard<std::mutex> lock(m_mutex);
            m_release = release;
            m_checksum = checksum;
            m_packageUrl = url;
            m_pending = std::move(changed);
            m_state = m_pending.empty() ? State::UpToDate : State::Available;
            return;
        }

        // download every changed file's bytes from the package, unpack and check it into .update, then put them in place
        const std::vector<FileEntry> files = pending();
        std::string url, checksum;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            url = m_packageUrl;
            checksum = m_checksum;
        }
        const std::string tag = release().tag;
        const std::filesystem::path staging = root / ".update";
        m_done = 0;
        m_total = pendingBytes();
        for (const FileEntry &entry : files)
        {
            const std::filesystem::path target = staging / std::filesystem::u8path(entry.path);
            std::string packed, data, error;
            if (!getRange(url, entry.offset, entry.packed, packed, error, &m_done))
                return fail(entry.path + ": " + error);
            if (!unpack(entry, packed, data) || sha256(data.data(), data.size()) != entry.sha256)
                return fail(entry.path + " arrived damaged (its check sum differs)");
            std::error_code made;
            std::filesystem::create_directories(target.parent_path(), made);
            FILE *out = openFile(target, "wb");
            const bool written = out && std::fwrite(data.data(), 1, data.size(), out) == data.size();
            if (!out || std::fclose(out) != 0 || !written)
                return fail("cannot write " + entry.path + " (is the disk full?)");
        }
        std::error_code code;
        for (const FileEntry &entry : files)
        {
            const std::filesystem::path target = root / std::filesystem::u8path(entry.path);
            std::filesystem::create_directories(target.parent_path(), code);
            // a program that runs (the launcher itself) cannot be overwritten, but it can be renamed aside
            std::filesystem::path aside = target;
            aside += ".old";
            std::filesystem::remove(aside, code);
            if (std::filesystem::exists(target, code))
                std::filesystem::rename(target, aside, code);
            std::filesystem::rename(staging / std::filesystem::u8path(entry.path), target, code);
            if (code)
                return fail("cannot replace " + entry.path + " (is the game running?)");
            if (target.filename() == "WuShiLauncher.exe")
                m_restart = true;
            else
                std::filesystem::remove(aside, code);
        }
        std::filesystem::remove_all(staging, code);
        writeInstalled(root, {tag, checksum});
        m_state = State::Installed;
    }
}
