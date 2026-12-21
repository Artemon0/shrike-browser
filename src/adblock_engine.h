#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace shrike {

    enum class AdblockResourceType {
        Document,
        Subdocument,
        Stylesheet,
        Script,
        Image,
        Font,
        Media,
        Xhr,
        Ping,
        Object,
        Websocket,
        Other,
    };

    struct AdblockRequest {
        std::string url;
        std::string page_url;
        AdblockResourceType resource_type = AdblockResourceType::Other;
        bool third_party = false;
    };

    enum class AdblockDecision {
        Allow,
        Block,
    };

    // Native ad blocker that parses AdGuard/Adblock Plus filter list syntax.
    //
    // Network rules are evaluated in the browser process inside
    // CefResourceRequestHandler::OnBeforeResourceLoad(). Cosmetic rules are
    // injected in the render process. The engine is immutable after loading, so
    // Check() may be called from the IO thread while other threads only read the
    // loaded rule tables.
    class AdblockEngine {
    public:
        enum class LoadMode {
            NetworkOnly,
            CosmeticOnly,
        };

        AdblockEngine();
        ~AdblockEngine();

        AdblockEngine(const AdblockEngine &) = delete;
        AdblockEngine &operator=(const AdblockEngine &) = delete;

        // Loads all *.txt filter lists from |directory|. Returns false when the
        // directory is missing or contains no usable rules.
        bool LoadFromDirectory(const std::string &directory, LoadMode mode);

        AdblockDecision Check(const AdblockRequest &request) const;

        // Returns CSS that hides the cosmetic selectors matching |url|. The
        // returned string is empty for non-HTTP(S) URLs or when no selectors
        // match.
        std::string CosmeticCssForUrl(const std::string &url) const;

        size_t NetworkRuleCount() const;
        size_t CosmeticRuleCount() const;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };

} // namespace shrike
