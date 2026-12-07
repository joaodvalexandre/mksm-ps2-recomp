// Discord Rich Presence, first step (docs/QOL.md, section 6): "Playing Mortal Kombat: Shaolin Monks" and the time
// played, shown by the local Discord client. Host side only: a thread of its own talks to Discord's IPC pipe
// (runtime/ps2_discord_rpc.h, patches/0067), never blocking the game, silent when Discord is not running.
//
//   MKSM_DISCORD_APP_ID=<id>       the Discord application's id (the owner creates it in the developer portal);
//                                  unset or empty: nothing starts (the default)
//   MKSM_DISCORD_LARGE_IMAGE=<key> (optional) the key of the large image uploaded to that application's Rich Presence
//                                  assets; without it the presence has no image
//
// The file name sorts after sub_*: the runner compiles src/ in unity batches in name order (AGENTS.md).
#include "runtime/ps2_discord_rpc.h"

#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>

namespace
{
    struct MksmDiscordPresence
    {
        std::unique_ptr<ps2_discord_rpc::Client> client;

        MksmDiscordPresence()
        {
            const char *id = std::getenv("MKSM_DISCORD_APP_ID");
            if (!id || !*id)
                return;
            ps2_discord_rpc::Activity activity;
            activity.details = "Playing Mortal Kombat: Shaolin Monks";
            activity.startUnix = std::chrono::duration_cast<std::chrono::seconds>(
                                     std::chrono::system_clock::now().time_since_epoch())
                                     .count();
            if (const char *image = std::getenv("MKSM_DISCORD_LARGE_IMAGE"))
            {
                activity.largeImage = image;
                activity.largeText = "Mortal Kombat: Shaolin Monks";
            }
            client = std::make_unique<ps2_discord_rpc::Client>(id, activity);
            client->start();
        }
        ~MksmDiscordPresence()
        {
            if (client)
                client->stop();
        }
    };

    const MksmDiscordPresence g_mksmDiscordPresence;
}
