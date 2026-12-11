// The update check (docs/QOL.md, section 7): the newest release of the port on GitHub (the public releases API, no
// account), on a thread of its own. Installing an update comes with the first packaged release.
#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace updates
{
    constexpr const char *kRepository = "joaodvalexandre/wushi-recomp";

    struct Release
    {
        std::string tag;  // "v0.2.0"
        std::string name;
        std::string url;  // the release's page
        std::string notes;
    };

    // "v1.2.3" or "1.2" against "1.2.0": negative, zero or positive
    int compareVersions(const std::string &a, const std::string &b);
    // The fields of the API's JSON answer (a string field's value, with its escapes undone)
    std::string jsonString(const std::string &json, const std::string &field);

    class Checker
    {
    public:
        enum class State { Idle, Checking, UpToDate, Available, NoRelease, Failed };
        ~Checker();
        void start();
        State state() const { return m_state; }
        Release release() const;
        std::string error() const;

    private:
        std::thread m_thread;
        std::atomic<State> m_state{State::Idle};
        mutable std::mutex m_mutex;
        Release m_release;
        std::string m_error;
    };
}
