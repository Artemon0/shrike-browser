#include "adblock_settings.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace shrike {
    namespace {

        uint64_t SteadyNowMs() {
            using namespace std::chrono;
            return static_cast<uint64_t>(
                    duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
        }

        std::string Trim(std::string_view input) {
            size_t begin = 0;
            while (begin < input.size() && std::isspace(static_cast<unsigned char>(input[begin]))) ++begin;
            size_t end = input.size();
            while (end > begin && std::isspace(static_cast<unsigned char>(input[end - 1]))) --end;
            return std::string(input.substr(begin, end - begin));
        }

        std::string ExtractHost(const std::string &input) {
            std::string value = Trim(input);
            if (value.empty()) return {};

            const size_t scheme = value.find("://");
            if (scheme != std::string::npos) {
                value.erase(0, scheme + 3);
            } else if (value.rfind("//", 0) == 0) {
                value.erase(0, 2);
            }
            size_t end = value.find_first_of("/?#");
            if (end != std::string::npos) value.resize(end);
            const size_t at = value.rfind('@');
            if (at != std::string::npos) value.erase(0, at + 1);

            if (!value.empty() && value.front() == '[') {
                const size_t close = value.find(']');
                if (close != std::string::npos) value.resize(close + 1);
            } else {
                const size_t colon = value.find(':');
                if (colon != std::string::npos) value.resize(colon);
            }

            std::string host;
            host.reserve(value.size());
            for (const unsigned char c: value) {
                if (c >= 0x80) {
                    host.push_back(static_cast<char>(c));
                } else {
                    host.push_back(static_cast<char>(std::tolower(c)));
                }
            }
            while (!host.empty() && host.back() == '.') host.pop_back();
            if (host.rfind("*.", 0) == 0) host.erase(0, 2);
            if (!host.empty() && host.front() == '.') host.erase(0, 1);
            if (host.rfind("www.", 0) == 0 && host.find('.', 4) != std::string::npos) {
                host.erase(0, 4);
            }
            return host;
        }

        bool IsValidHost(const std::string &host) {
            if (host.empty() || host.size() > 253) return false;
            if (host.find_first_of(" \t\r\n\\/?#@") != std::string::npos) return false;
            bool has_alnum = false;
            for (const unsigned char c: host) {
                if (std::isalnum(c)) {
                    has_alnum = true;
                } else if (c < 0x80 && c != '.' && c != '-' && c != '_' && c != ':' && c != '[' && c != ']') {
                    return false;
                }
            }
            return has_alnum;
        }

        bool DomainMatchesHost(const std::string &host, const std::string &domain) {
            if (host.empty() || domain.empty()) return false;
            if (host == domain) return true;
            if (host.size() <= domain.size()) return false;
            const size_t offset = host.size() - domain.size();
            return host[offset - 1] == '.' && host.compare(offset, domain.size(), domain) == 0;
        }

    } // namespace

    void AdblockSettings::Configure(const std::string &allowlist_path, const std::string &stats_path) {
        std::lock_guard<std::mutex> lock(mutex_);
        allowlist_path_ = allowlist_path;
        stats_path_ = stats_path;
    }

    std::string AdblockSettings::NormalizeDomain(const std::string &input) {
        const std::string host = ExtractHost(input);
        return IsValidHost(host) ? host : std::string();
    }

    void AdblockSettings::LoadAllowlist() {
        std::set<std::string> loaded;
        std::string path;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            path = allowlist_path_;
        }
        if (!path.empty()) {
            std::ifstream in(path);
            std::string line;
            while (std::getline(in, line)) {
                const std::string domain = NormalizeDomain(line);
                if (!domain.empty()) loaded.insert(domain);
            }
        }
        std::lock_guard<std::mutex> lock(mutex_);
        allowlist_ = std::move(loaded);
    }

    void AdblockSettings::SaveAllowlist() const {
        std::string path;
        std::set<std::string> snapshot;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            path = allowlist_path_;
            snapshot = allowlist_;
        }
        if (path.empty()) return;
        std::error_code ec;
        const std::filesystem::path file(path);
        if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
        std::ofstream out(path, std::ios::trunc);
        if (!out.is_open()) return;
        for (const std::string &domain: snapshot) {
            out << domain << '\n';
        }
    }

    void AdblockSettings::LoadStats() {
        std::string path;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            path = stats_path_;
        }
        uint64_t blocked = 0;
        uint64_t rules = 0;
        if (!path.empty()) {
            std::ifstream in(path);
            std::string line;
            while (std::getline(in, line)) {
                std::istringstream ss(line);
                std::string key;
                uint64_t value = 0;
                if (!(ss >> key >> value)) continue;
                if (key == "blocked") blocked = value;
                else if (key == "rules") rules = value;
            }
        }
        blocked_.store(blocked, std::memory_order_relaxed);
        rules_count_.store(rules, std::memory_order_relaxed);
        stats_dirty_.store(false, std::memory_order_relaxed);
    }

    void AdblockSettings::SaveStats() const {
        std::string path;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            path = stats_path_;
        }
        if (path.empty()) return;
        std::error_code ec;
        const std::filesystem::path file(path);
        if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
        std::ofstream out(path, std::ios::trunc);
        if (!out.is_open()) return;
        out << "blocked\t" << blocked_.load(std::memory_order_relaxed) << '\n';
        out << "rules\t" << rules_count_.load(std::memory_order_relaxed) << '\n';
        last_flush_ms_.store(SteadyNowMs(), std::memory_order_relaxed);
        stats_dirty_.store(false, std::memory_order_relaxed);
    }

    void AdblockSettings::MaybeRefreshAllowlist() {
        const uint64_t now = SteadyNowMs();
        uint64_t last = last_refresh_ms_.load(std::memory_order_relaxed);
        if (now - last < 1000) return;
        if (!last_refresh_ms_.compare_exchange_strong(last, now, std::memory_order_relaxed)) return;
        LoadAllowlist();
    }

    bool AdblockSettings::IsAllowlistedDomain(const std::string &domain) const {
        std::string normalized = NormalizeDomain(domain);
        if (normalized.empty()) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        for (const std::string &allowed: allowlist_) {
            if (DomainMatchesHost(normalized, allowed)) return true;
        }
        return false;
    }

    bool AdblockSettings::IsAllowlistedUrl(const std::string &url) const {
        return IsAllowlistedDomain(NormalizeDomain(url));
    }

    bool AdblockSettings::AddAllowlistEntry(const std::string &input) {
        const std::string domain = NormalizeDomain(input);
        if (domain.empty()) return false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            allowlist_.insert(domain);
        }
        SaveAllowlist();
        return true;
    }

    bool AdblockSettings::RemoveAllowlistEntry(const std::string &input) {
        const std::string domain = NormalizeDomain(input);
        if (domain.empty()) return false;
        bool removed = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            removed = allowlist_.erase(domain) > 0;
        }
        if (removed) SaveAllowlist();
        return removed;
    }

    std::vector<std::string> AdblockSettings::Allowlist() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return {allowlist_.begin(), allowlist_.end()};
    }

    uint64_t AdblockSettings::BlockedCount() const {
        return blocked_.load(std::memory_order_relaxed);
    }

    uint64_t AdblockSettings::RulesCount() const {
        return rules_count_.load(std::memory_order_relaxed);
    }

    void AdblockSettings::RecordBlocked(uint64_t count) {
        blocked_.fetch_add(count, std::memory_order_relaxed);
        stats_dirty_.store(true, std::memory_order_relaxed);
        MaybeFlushStats(false);
    }

    void AdblockSettings::SetRulesCount(uint64_t count) {
        if (rules_count_.exchange(count, std::memory_order_relaxed) != count) {
            stats_dirty_.store(true, std::memory_order_relaxed);
            SaveStats();
        }
    }

    void AdblockSettings::MaybeFlushStats(bool force) {
        if (!force && !stats_dirty_.load(std::memory_order_relaxed)) return;
        const uint64_t now = SteadyNowMs();
        const uint64_t last = last_flush_ms_.load(std::memory_order_relaxed);
        if (!force && now - last < 1000) return;
        SaveStats();
    }

} // namespace shrike
