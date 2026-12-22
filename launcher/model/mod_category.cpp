#include "model/mod_category.h"
#include "util/u8path.h" // u8 / pathOf: a path as UTF-8 text and back

#include <chrono>
#include <map>
#include <mutex>

namespace launcher::modcat
{
    namespace
    {
        struct Cached
        {
            Info info;
            std::chrono::steady_clock::time_point at;
        };
        std::mutex g_mutex;
        std::map<std::string, Cached> g_cache;
    }

    const Info &read(const std::filesystem::path &modFolder)
    {
        static const Info none;
        if (modFolder.empty())
            return none;
        const std::string key = sa_util::u8(modFolder);
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lock(g_mutex);
        auto it = g_cache.find(key);
        if (it != g_cache.end() && now - it->second.at < std::chrono::seconds(30))
            return it->second.info;
        Cached &c = g_cache[key];
        c.info = core::modmeta::classifyFolder(modFolder);
        c.at = now;
        return c.info; // std::map nodes are stable; a refresh overwrites in place (the UI thread is the only reader)
    }

    void forget()
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_cache.clear(); // (a reference handed out earlier is only used within one frame, on this thread)
    }
}
