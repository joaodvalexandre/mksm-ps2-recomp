#include "updates.h"

#include "launcher_core.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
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

    Checker::~Checker()
    {
        if (m_thread.joinable())
            m_thread.join();
    }

    Release Checker::release() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_release;
    }

    std::string Checker::error() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_error;
    }

    namespace
    {
#ifdef _WIN32
        // GET https://api.github.com/<path>; the status code, or 0 when there is no answer
        int httpGet(const std::wstring &path, std::string &body)
        {
            int status = 0;
            HINTERNET session = WinHttpOpen(L"WuShiRecomp-Launcher", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                            WINHTTP_NO_PROXY_BYPASS, 0);
            HINTERNET connection = session ? WinHttpConnect(session, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
            HINTERNET request = connection ? WinHttpOpenRequest(connection, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                                WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                           : nullptr;
            if (request)
                WinHttpSetTimeouts(request, 5000, 5000, 10000, 10000);
            if (request && WinHttpSendRequest(request, L"Accept: application/vnd.github+json\r\n", static_cast<DWORD>(-1L),
                                              WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(request, nullptr))
            {
                DWORD code = 0, size = sizeof(code);
                WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code,
                                    &size, WINHTTP_NO_HEADER_INDEX);
                status = static_cast<int>(code);
                for (DWORD available = 0; WinHttpQueryDataAvailable(request, &available) && available > 0 && body.size() < (4u << 20);)
                {
                    std::string chunk(available, '\0');
                    DWORD read = 0;
                    if (!WinHttpReadData(request, chunk.data(), available, &read) || read == 0)
                        break;
                    body.append(chunk.data(), read);
                }
            }
            if (request)
                WinHttpCloseHandle(request);
            if (connection)
                WinHttpCloseHandle(connection);
            if (session)
                WinHttpCloseHandle(session);
            return status;
        }
#endif
    }

    void Checker::start()
    {
        if (m_state == State::Checking)
            return;
        if (m_thread.joinable())
            m_thread.join();
        m_state = State::Checking;
        m_thread = std::thread([this]() {
#ifdef _WIN32
            std::string body;
            const std::string repository = kRepository;
            const int status = httpGet(L"/repos/" + std::wstring(repository.begin(), repository.end()) + L"/releases/latest", body);
            std::lock_guard<std::mutex> lock(m_mutex);
            if (status == 404)
            {
                m_state = State::NoRelease;
                return;
            }
            if (status != 200)
            {
                m_error = status ? "GitHub answered " + std::to_string(status) : std::string("no connection to GitHub");
                m_state = State::Failed;
                return;
            }
            m_release.tag = jsonString(body, "tag_name");
            m_release.name = jsonString(body, "name");
            m_release.url = jsonString(body, "html_url");
            m_release.notes = jsonString(body, "body");
            m_state = compareVersions(m_release.tag, launcher::kVersion) > 0 ? State::Available : State::UpToDate;
#else
            std::lock_guard<std::mutex> lock(m_mutex);
            m_error = "only written for Windows";
            m_state = State::Failed;
#endif
        });
    }
}
