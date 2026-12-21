#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace shrike {

    // Persistent per-user ad-blocking settings: a per-domain allowlist and
    // cumulative block statistics. Shared between the browser process and the
    // render process through small text files in the Shrike data directory.
    class AdblockSettings {
    public:
        AdblockSettings() = default;

        void Configure(const std::string &allowlist_path, const std::string &stats_path);

        void LoadAllowlist();
        void SaveAllowlist() const;
        void LoadStats();
        void SaveStats() const;

        // Reloads the allowlist file if it changed on disk (throttled).
        void MaybeRefreshAllowlist();

        // Accepts either a bare domain ("example.com") or a URL and normalizes
        // it to a lowercase hostname. Returns an empty string for invalid input.
        static std::string NormalizeDomain(const std::string &input);

        bool IsAllowlistedUrl(const std::string &url) const;
        bool IsAllowlistedDomain(const std::string &domain) const;
        bool AddAllowlistEntry(const std::string &input);
        bool RemoveAllowlistEntry(const std::string &input);
        std::vector<std::string> Allowlist() const;

        uint64_t BlockedCount() const;
        uint64_t RulesCount() const;
        void RecordBlocked(uint64_t count = 1);
        void SetRulesCount(uint64_t count);

        // Writes the stats file if it has not been flushed recently.
        void MaybeFlushStats(bool force = false);

    private:
        mutable std::mutex mutex_;
        std::set<std::string> allowlist_;
        std::string allowlist_path_;
        std::string stats_path_;
        std::atomic<uint64_t> blocked_{0};
        std::atomic<uint64_t> rules_count_{0};
        mutable std::atomic<uint64_t> last_flush_ms_{0};
        std::atomic<uint64_t> last_refresh_ms_{0};
        mutable std::atomic<bool> stats_dirty_{false};
    };

} // namespace shrike
