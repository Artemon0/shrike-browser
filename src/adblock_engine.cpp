#include "adblock_engine.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace shrike {
    namespace {

        constexpr uint32_t TypeBit(AdblockResourceType type) {
            return 1u << static_cast<unsigned>(type);
        }

        constexpr uint32_t kAllTypes = (1u << 12) - 1u;

        constexpr uint8_t kRuleException = 1u << 0;
        constexpr uint8_t kRuleMatchCase = 1u << 1;
        constexpr uint8_t kRuleThirdParty = 1u << 2;
        constexpr uint8_t kRuleFirstParty = 1u << 3;
        constexpr uint8_t kRuleImportant = 1u << 4;
        constexpr uint8_t kRuleDocumentException = 1u << 5;

        inline char ToLowerChar(char c) {
            return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }

        std::string ToLowerAscii(std::string_view input) {
            std::string out(input);
            for (char &c: out) c = ToLowerChar(c);
            return out;
        }

        std::string_view Trim(std::string_view s) {
            size_t begin = 0;
            while (begin < s.size() && std::isspace(static_cast<unsigned char>(s[begin]))) ++begin;
            size_t end = s.size();
            while (end > begin && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
            return s.substr(begin, end - begin);
        }

        bool IsSeparator(char c) {
            const unsigned char uc = static_cast<unsigned char>(c);
            return !std::isalnum(uc) && c != '_' && c != '-' && c != '.' && c != '%';
        }

        struct UrlInfo {
            std::string lower_url;
            std::string host;
            size_t host_start = 0;
            size_t host_end = 0;

            bool has_host() const { return !host.empty(); }
        };

        UrlInfo ParseUrl(const std::string &url) {
            UrlInfo info;
            info.lower_url = ToLowerAscii(url);
            const size_t scheme = url.find("://");
            if (scheme == std::string::npos) {
                return info;
            }
            const size_t authority_start = scheme + 3;
            size_t authority_end = url.find_first_of("/?#", authority_start);
            if (authority_end == std::string::npos) authority_end = url.size();
            size_t host_start = authority_start;
            const size_t at = url.rfind('@', authority_end);
            if (at != std::string::npos && at >= authority_start) host_start = at + 1;

            size_t host_end = authority_end;
            if (host_start < authority_end && url[host_start] == '[') {
                const size_t close = url.find(']', host_start);
                if (close != std::string::npos && close < authority_end) host_end = close + 1;
            } else {
                const size_t colon = url.find(':', host_start);
                if (colon != std::string::npos && colon < host_end) host_end = colon;
            }
            info.host_start = host_start;
            info.host_end = host_end;
            if (host_start < host_end) {
                info.host = ToLowerAscii(std::string_view(url).substr(host_start, host_end - host_start));
                while (!info.host.empty() && info.host.back() == '.') info.host.pop_back();
            }
            return info;
        }

        bool IsHttpUrl(const std::string &url) {
            return url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0 ||
                   url.rfind("ws://", 0) == 0 || url.rfind("wss://", 0) == 0;
        }

        bool HostMatchesDomain(const std::string &host, const std::string &domain) {
            if (host.empty() || domain.empty()) return false;
            if (host == domain) return true;
            if (host.size() <= domain.size()) return false;
            const size_t offset = host.size() - domain.size();
            return host[offset - 1] == '.' && host.compare(offset, domain.size(), domain) == 0;
        }

        std::vector<std::string> HostSuffixes(const std::string &host) {
            std::vector<std::string> suffixes;
            size_t pos = 0;
            while (pos < host.size()) {
                suffixes.push_back(host.substr(pos));
                const size_t dot = host.find('.', pos);
                if (dot == std::string::npos) break;
                pos = dot + 1;
            }
            return suffixes;
        }

        std::string RegistrableDomain(const std::string &host) {
            if (host.empty()) return {};
            if (host.find(':') != std::string::npos) return host; // IPv6 literal
            bool numeric_host = true;
            for (const char c: host) {
                if (c == '.') continue;
                if (!std::isdigit(static_cast<unsigned char>(c))) {
                    numeric_host = false;
                    break;
                }
            }
            if (numeric_host) return host; // IPv4 literal
            std::vector<std::string_view> labels;
            size_t pos = 0;
            while (pos <= host.size()) {
                const size_t dot = host.find('.', pos);
                if (dot == std::string::npos) {
                    labels.emplace_back(host.data() + pos, host.size() - pos);
                    break;
                }
                labels.emplace_back(host.data() + pos, dot - pos);
                pos = dot + 1;
            }
            if (labels.size() <= 2) return host;

            static const char *const kTwoLevelSuffixes[] = {
                    "co.uk",  "org.uk", "ac.uk",  "gov.uk", "me.uk",  "net.uk", "co.jp",  "ne.jp",  "or.jp",
                    "com.au", "net.au", "org.au", "co.nz",  "net.nz", "com.br", "net.br", "com.cn", "net.cn",
                    "com.tr", "com.mx", "com.ar", "com.tw", "com.hk", "com.sg", "co.za",  "com.ua", "com.pl",
                    "co.il",  "co.id",  "com.my", "com.ph", "com.vn", "co.th",  "co.kr",  "co.in",  "com.co",
            };
            const std::string last_two =
                    std::string(labels[labels.size() - 2]) + "." + std::string(labels[labels.size() - 1]);
            for (const char *suffix: kTwoLevelSuffixes) {
                if (last_two == suffix && labels.size() >= 3) {
                    return std::string(labels[labels.size() - 3]) + "." + last_two;
                }
            }
            return last_two;
        }

        bool IsThirdParty(const std::string &request_host, const std::string &page_host) {
            if (request_host.empty() || page_host.empty()) return false;
            if (HostMatchesDomain(request_host, page_host) || HostMatchesDomain(page_host, request_host)) {
                return false;
            }
            const std::string request_site = RegistrableDomain(request_host);
            const std::string page_site = RegistrableDomain(page_host);
            return !request_site.empty() && !page_site.empty() && request_site != page_site;
        }

        template<typename Callback>
        void ForEachToken(std::string_view text, Callback &&callback) {
            size_t i = 0;
            while (i < text.size()) {
                while (i < text.size() && !std::isalnum(static_cast<unsigned char>(text[i]))) ++i;
                const size_t start = i;
                while (i < text.size() && std::isalnum(static_cast<unsigned char>(text[i]))) ++i;
                if (i - start >= 2) {
                    callback(text.substr(start, i - start));
                }
            }
        }

        std::string LongestToken(std::string_view text) {
            std::string best;
            size_t i = 0;
            while (i < text.size()) {
                while (i < text.size() && !std::isalnum(static_cast<unsigned char>(text[i]))) ++i;
                const size_t start = i;
                while (i < text.size() && std::isalnum(static_cast<unsigned char>(text[i]))) ++i;
                if (i - start > best.size()) {
                    best.assign(text.substr(start, i - start));
                    for (char &c: best) c = ToLowerChar(c);
                }
            }
            return best;
        }

        bool MatchGlobAt(const std::string &pattern, const std::string &text, size_t start, bool match_case,
                         bool require_end) {
            const size_t pn = pattern.size();
            const size_t tn = text.size();
            size_t pi = 0;
            size_t ti = start;
            size_t star_pi = std::string::npos;
            size_t star_ti = 0;

            while (true) {
                if (pi == pn) {
                    return !require_end || ti == tn;
                }
                const char pc = pattern[pi];
                if (pc == '*') {
                    while (pi < pn && pattern[pi] == '*') ++pi;
                    if (pi == pn) return true;
                    star_pi = pi;
                    star_ti = ti;
                    continue;
                }
                bool matched = false;
                bool consumed = false;
                if (ti < tn) {
                    if (pc == '^') {
                        matched = IsSeparator(text[ti]);
                    } else {
                        matched = match_case ? (pc == text[ti]) : (ToLowerChar(pc) == ToLowerChar(text[ti]));
                    }
                    consumed = matched;
                } else if (pc == '^') {
                    matched = true;
                    consumed = false;
                }
                if (matched) {
                    ++pi;
                    if (consumed) ++ti;
                    continue;
                }
                if (star_pi != std::string::npos) {
                    if (star_ti >= tn) return false;
                    ++star_ti;
                    pi = star_pi;
                    ti = star_ti;
                    continue;
                }
                return false;
            }
        }

        struct RuleOptions {
            std::vector<std::string> include_domains;
            std::vector<std::string> exclude_domains;
            std::vector<std::string> denyallow_domains;
        };

        struct NetworkRule {
            std::string pattern;
            std::unique_ptr<RuleOptions> options;
            uint32_t type_mask = kAllTypes;
            uint32_t excluded_types = 0;
            uint8_t anchor = 0; // 0 = anywhere, 1 = start '|', 2 = domain '||'
            uint8_t flags = 0;
            bool suffix_anchor = false;
            bool has_special = false; // '*' or '^'
            bool is_document_exception = false;
        };

        struct CosmeticRule {
            std::string selector;
            std::vector<std::string> include_domains;
            std::vector<std::string> exclude_domains;
            bool exception = false;
        };

        bool ParseDomainList(std::string_view value, std::vector<std::string> &include,
                             std::vector<std::string> &exclude) {
            size_t pos = 0;
            bool any = false;
            while (pos <= value.size()) {
                const size_t bar = value.find('|', pos);
                const std::string_view part =
                        Trim(value.substr(pos, bar == std::string_view::npos ? value.size() - pos : bar - pos));
                if (!part.empty()) {
                    any = true;
                    bool negated = false;
                    std::string_view domain = part;
                    if (domain.front() == '~') {
                        negated = true;
                        domain.remove_prefix(1);
                    }
                    if (domain.size() > 2 && domain[0] == '*' && domain[1] == '.') domain.remove_prefix(2);
                    if (domain.empty()) return false;
                    for (const char c: domain) {
                        const unsigned char uc = static_cast<unsigned char>(c);
                        if (!(std::isalnum(uc) || c == '.' || c == '-' || c == '_')) return false;
                    }
                    std::string normalized = ToLowerAscii(domain);
                    while (!normalized.empty() && normalized.back() == '.') normalized.pop_back();
                    if (normalized.empty()) return false;
                    if (negated) exclude.push_back(std::move(normalized));
                    else include.push_back(std::move(normalized));
                }
                if (bar == std::string_view::npos) break;
                pos = bar + 1;
            }
            return any;
        }

        bool ParseTypeName(std::string_view name, uint32_t &bit) {
            if (name == "document" || name == "doc") {
                bit = TypeBit(AdblockResourceType::Document);
            } else if (name == "subdocument") {
                bit = TypeBit(AdblockResourceType::Subdocument);
            } else if (name == "stylesheet" || name == "css") {
                bit = TypeBit(AdblockResourceType::Stylesheet);
            } else if (name == "script") {
                bit = TypeBit(AdblockResourceType::Script);
            } else if (name == "image") {
                bit = TypeBit(AdblockResourceType::Image);
            } else if (name == "font") {
                bit = TypeBit(AdblockResourceType::Font);
            } else if (name == "media") {
                bit = TypeBit(AdblockResourceType::Media);
            } else if (name == "xmlhttprequest" || name == "xhr") {
                bit = TypeBit(AdblockResourceType::Xhr);
            } else if (name == "ping" || name == "beacon") {
                bit = TypeBit(AdblockResourceType::Ping);
            } else if (name == "object" || name == "object-subrequest") {
                bit = TypeBit(AdblockResourceType::Object);
            } else if (name == "websocket") {
                bit = TypeBit(AdblockResourceType::Websocket);
            } else if (name == "other") {
                bit = TypeBit(AdblockResourceType::Other);
            } else {
                return false;
            }
            return true;
        }

        bool ParseOptions(std::string_view options_text, NetworkRule &rule) {
            if (options_text.empty()) return false;
            uint32_t include_types = 0;
            uint32_t exclude_types = 0;
            bool has_type_option = false;
            bool document_option = false;
            bool third_party = false;
            bool first_party = false;
            bool match_case = false;
            bool important = false;

            size_t pos = 0;
            while (pos <= options_text.size()) {
                const size_t comma = options_text.find(',', pos);
                const std::string_view token = Trim(options_text.substr(
                        pos, comma == std::string_view::npos ? options_text.size() - pos : comma - pos));
                if (!token.empty()) {
                    bool negated = false;
                    std::string_view body = token;
                    if (body.front() == '~') {
                        negated = true;
                        body.remove_prefix(1);
                    }
                    const size_t equal = body.find('=');
                    const std::string name = ToLowerAscii(Trim(body.substr(0, equal)));
                    const std::string_view value =
                            equal == std::string_view::npos ? std::string_view() : Trim(body.substr(equal + 1));

                    if (name == "domain") {
                        if (negated || value.empty()) return false;
                        if (!rule.options) rule.options = std::make_unique<RuleOptions>();
                        if (!ParseDomainList(value, rule.options->include_domains,
                                             rule.options->exclude_domains)) {
                            return false;
                        }
                    } else if (name == "denyallow") {
                        if (negated || value.empty()) return false;
                        if (!rule.options) rule.options = std::make_unique<RuleOptions>();
                        std::vector<std::string> ignored_excludes;
                        if (!ParseDomainList(value, rule.options->denyallow_domains, ignored_excludes)) {
                            return false;
                        }
                    } else if (name == "third-party" || name == "3p") {
                        if (negated) first_party = true;
                        else third_party = true;
                    } else if (name == "first-party" || name == "1p") {
                        if (negated) third_party = true;
                        else first_party = true;
                    } else if (name == "match-case") {
                        if (negated) return false;
                        match_case = true;
                    } else if (name == "important") {
                        if (negated) return false;
                        important = true;
                    } else if (name == "badfilter") {
                        return false;
                    } else if (name == "redirect" || name == "redirect-rule") {
                        if (negated) return false;
                        // A redirected request is still a blocked request for our
                        // purposes; the URL-specific redirect target is ignored.
                    } else if (name == "all") {
                        if (negated) return false;
                        include_types |= kAllTypes;
                        has_type_option = true;
                    } else if (name == "document" || name == "doc") {
                        if (negated) exclude_types |= TypeBit(AdblockResourceType::Document);
                        else {
                            document_option = true;
                            include_types |= TypeBit(AdblockResourceType::Document);
                        }
                        has_type_option = true;
                    } else if (name == "csp" || name == "removeparam" || name == "removeheader" ||
                               name == "cookie" || name == "header" || name == "replace" ||
                               name == "urltransform" || name == "jsonprune" || name == "hls" ||
                               name == "stealth" || name == "extension" || name == "popup" ||
                               name == "elemhide" || name == "generichide" || name == "specifichide" ||
                               name == "jsinject" || name == "content" || name == "app" || name == "sitekey" ||
                               name == "method" || name == "to" || name == "from" || name == "permissions" ||
                               name == "webrtc" || name == "ipaddress" || name == "empty" ||
                               name == "mp4" || name == "nooptext" || name == "noopjs" ||
                               name == "noopcss" || name == "noophtml" || name == "noopframe") {
                        return false;
                    } else {
                        uint32_t bit = 0;
                        if (ParseTypeName(name, bit)) {
                            has_type_option = true;
                            if (negated) exclude_types |= bit;
                            else include_types |= bit;
                        } else {
                            // Unknown modifiers are skipped instead of risking
                            // over-blocking requests the filter author did not intend.
                            return false;
                        }
                    }
                }
                if (comma == std::string_view::npos) break;
                pos = comma + 1;
            }

            if (has_type_option) {
                if (include_types == 0) {
                    rule.type_mask = kAllTypes & ~exclude_types;
                } else {
                    rule.type_mask = include_types & ~exclude_types;
                }
            } else {
                rule.type_mask = kAllTypes & ~exclude_types;
            }
            if (rule.type_mask == 0) return false;
            rule.excluded_types = exclude_types;
            if (match_case) rule.flags |= kRuleMatchCase;
            if (third_party) rule.flags |= kRuleThirdParty;
            if (first_party) rule.flags |= kRuleFirstParty;
            if (important) rule.flags |= kRuleImportant;
            if ((rule.flags & kRuleException) && document_option) {
                rule.flags |= kRuleDocumentException;
                rule.is_document_exception = true;
            }
            return true;
        }

        bool ParseNetworkRule(std::string line, NetworkRule &rule) {
            line = std::string(Trim(line));
            if (line.empty()) return false;

            if (line.rfind("@@", 0) == 0) {
                rule.flags |= kRuleException;
                line.erase(0, 2);
            }
            if (line.empty()) return false;

            size_t dollar = line.rfind('$');
            if (dollar != std::string::npos) {
                const std::string_view options_text(line.data() + dollar + 1, line.size() - dollar - 1);
                line.resize(dollar);
                if (!ParseOptions(options_text, rule)) return false;
            }
            line = std::string(Trim(line));
            if (line.empty()) return false;

            if (line.front() == '/') {
                const size_t closing = line.rfind('/');
                if (closing != 0 && closing != std::string::npos) {
                    // Regular-expression filters are uncommon and would make
                    // every request much more expensive; skip them.
                    return false;
                }
            }

            if (line.rfind("||", 0) == 0) {
                rule.anchor = 2;
                line.erase(0, 2);
            } else if (line.front() == '|') {
                rule.anchor = 1;
                line.erase(0, 1);
            }
            if (!line.empty() && line.back() == '|') {
                rule.suffix_anchor = true;
                line.pop_back();
            }
            if (line.empty()) return false;

            if (line.find("$$") != std::string::npos) return false;
            rule.pattern = std::move(line);
            if (!(rule.flags & kRuleMatchCase)) {
                for (char &c: rule.pattern) c = ToLowerChar(c);
            }
            rule.has_special = rule.pattern.find('*') != std::string::npos ||
                               rule.pattern.find('^') != std::string::npos;
            return true;
        }

        bool ParseCosmeticRule(std::string_view line, CosmeticRule &rule, bool &recognized) {
            recognized = false;
            const std::string_view markers[] = {"#@?#", "#@$#", "#@%#", "#@#", "#?#", "#$#", "#%#", "##"};
            size_t marker_pos = std::string_view::npos;
            std::string_view marker;
            for (const std::string_view candidate: markers) {
                const size_t pos = line.find(candidate);
                if (pos != std::string_view::npos &&
                    (marker_pos == std::string_view::npos || pos < marker_pos ||
                     (pos == marker_pos && candidate.size() > marker.size()))) {
                    marker_pos = pos;
                    marker = candidate;
                }
            }
            if (marker_pos == std::string_view::npos) return false;
            recognized = true;

            const std::string_view domains_part = line.substr(0, marker_pos);
            std::string_view selector = Trim(line.substr(marker_pos + marker.size()));
            if (selector.empty()) return false;
            if (marker == "#%#" || marker == "#@%#" || marker == "#$#" || marker == "#@$#") {
                // Scriptlet and CSS-injection rules are not supported by the
                // native cosmetics injector.
                return false;
            }
            const bool exception =
                    marker == "#@#" || marker == "#@?#" || marker == "#@$#" || marker == "#@%#";
            if (selector.find('{') != std::string_view::npos ||
                selector.find('}') != std::string_view::npos ||
                selector.find('\n') != std::string_view::npos ||
                selector.front() == '+') {
                return false;
            }
            if (marker == "#?#" || marker == "#@?#") {
                // Keep standard Chromium CSS selectors (including :has), but skip
                // AdGuard-specific extended pseudo-classes Chromium cannot parse.
                static constexpr const char *kUnsupported[] = {
                        ":contains(", ":has-text(", ":upward(", ":xpath(", ":matches-css", ":matches-attr",
                        ":matches-property", ":nth-ancestor(", ":remove(", ":style(", ":property(",
                };
                for (const char *needle: kUnsupported) {
                    if (selector.find(needle) != std::string_view::npos) return false;
                }
            }

            if (!domains_part.empty()) {
                size_t pos = 0;
                while (pos <= domains_part.size()) {
                    const size_t comma = domains_part.find(',', pos);
                    const std::string_view raw = Trim(domains_part.substr(
                            pos, comma == std::string_view::npos ? domains_part.size() - pos : comma - pos));
                    if (!raw.empty()) {
                        bool negated = false;
                        std::string_view domain = raw;
                        if (domain.front() == '~') {
                            negated = true;
                            domain.remove_prefix(1);
                        }
                        if (domain.size() > 2 && domain[0] == '*' && domain[1] == '.') domain.remove_prefix(2);
                        if (domain.empty()) return false;
                        for (const char c: domain) {
                            const unsigned char uc = static_cast<unsigned char>(c);
                            if (!(std::isalnum(uc) || c == '.' || c == '-' || c == '_')) return false;
                        }
                        std::string normalized = ToLowerAscii(domain);
                        while (!normalized.empty() && normalized.back() == '.') normalized.pop_back();
                        if (normalized.empty()) return false;
                        if (negated) rule.exclude_domains.push_back(std::move(normalized));
                        else rule.include_domains.push_back(std::move(normalized));
                    }
                    if (comma == std::string_view::npos) break;
                    pos = comma + 1;
                }
            }
            rule.selector = std::string(selector);
            rule.exception = exception;
            return true;
        }


        bool ParseCosmeticExceptionDomain(std::string_view line,
                                          std::unordered_set<std::string> &generichide_domains,
                                          std::unordered_set<std::string> &elemhide_domains) {
            if (line.size() < 5 || line[0] != '@' || line[1] != '@') return false;
            const size_t dollar = line.rfind('$');
            if (dollar == std::string_view::npos) return false;

            const std::string_view options = line.substr(dollar + 1);
            bool has_generichide = false;
            bool has_elemhide = false;
            bool has_document = false;
            size_t opt_pos = 0;
            while (opt_pos <= options.size()) {
                const size_t comma = options.find(',', opt_pos);
                const std::string_view raw_opt = Trim(options.substr(
                        opt_pos, comma == std::string_view::npos ? options.size() - opt_pos : comma - opt_pos));
                if (raw_opt == "generichide" || raw_opt == "ghide") has_generichide = true;
                else if (raw_opt == "elemhide" || raw_opt == "ehide") has_elemhide = true;
                else if (raw_opt == "document" || raw_opt == "doc") has_document = true;
                if (comma == std::string_view::npos) break;
                opt_pos = comma + 1;
            }
            if (!has_generichide && !has_elemhide && !has_document) return false;

            std::string_view pat = Trim(line.substr(2, dollar - 2));
            if (pat.size() >= 2 && pat[0] == '|' && pat[1] == '|') {
                pat.remove_prefix(2);
            } else {
                // Only domain-anchored exceptions apply safely at host level.
                return false;
            }
            const size_t stop = pat.find_first_of("^/?#");
            std::string_view host_view = stop == std::string_view::npos ? pat : pat.substr(0, stop);
            // Require rule to target the whole host (not just a specific subpath).
            if (stop != std::string_view::npos && pat[stop] == '/' && stop + 1 < pat.size()) return false;
            if (host_view.empty()) return false;
            if (host_view.find('*') != std::string_view::npos) return false;
            for (const char c: host_view) {
                const unsigned char uc = static_cast<unsigned char>(c);
                if (!(std::isalnum(uc) || c == '.' || c == '-' || c == '_')) return false;
            }
            std::string domain = ToLowerAscii(host_view);
            while (!domain.empty() && domain.back() == '.') domain.pop_back();
            if (domain.empty()) return false;

            if (has_elemhide || has_document) elemhide_domains.insert(domain);
            if (has_generichide) generichide_domains.insert(std::move(domain));
            return true;
        }

    } // namespace

    struct AdblockEngine::Impl {
        std::vector<NetworkRule> network_rules;
        std::unordered_map<std::string, std::vector<uint32_t>> token_index;
        std::vector<uint32_t> fallback_rule_ids;

        std::vector<CosmeticRule> cosmetic_rules;
        std::unordered_map<std::string, std::vector<uint32_t>> cosmetic_domain_index;
        std::vector<uint32_t> cosmetic_generic_ids;
        std::vector<uint32_t> cosmetic_scoped_ids;
        std::unordered_set<std::string> generichide_domains;
        std::unordered_set<std::string> elemhide_domains;

        size_t network_rule_count = 0;
        size_t cosmetic_rule_count = 0;

        static bool DomainListMatches(const std::string &host, const std::vector<std::string> &domains) {
            for (const std::string &domain: domains) {
                if (HostMatchesDomain(host, domain)) return true;
            }
            return false;
        }

        static bool RuleDomainMatches(const CosmeticRule &rule, const std::string &host) {
            if (!rule.include_domains.empty() && !DomainListMatches(host, rule.include_domains)) {
                return false;
            }
            if (!rule.exclude_domains.empty() && DomainListMatches(host, rule.exclude_domains)) {
                return false;
            }
            return true;
        }

        bool MatchPattern(const NetworkRule &rule, const std::string &url, const UrlInfo &info) const {
            const std::string &pattern = rule.pattern;
            const bool match_case = (rule.flags & kRuleMatchCase) != 0;
            const std::string &text = match_case ? url : info.lower_url;

            if (rule.anchor == 2) {
                if (!info.has_host()) return false;
                const size_t host_start = info.host_start;
                const size_t host_end = info.host_end;
                if (host_start >= text.size()) return false;
                if (MatchGlobAt(pattern, text, host_start, match_case, rule.suffix_anchor)) return true;
                for (size_t pos = host_start; pos < host_end && pos < text.size(); ++pos) {
                    if (text[pos] == '.' && pos + 1 < text.size()) {
                        if (MatchGlobAt(pattern, text, pos + 1, match_case, rule.suffix_anchor)) return true;
                    }
                }
                return false;
            }
            if (rule.anchor == 1) {
                if (text.empty()) return false;
                return MatchGlobAt(pattern, text, 0, match_case, rule.suffix_anchor);
            }
            if (!rule.has_special) {
                if (pattern.empty()) return false;
                return text.find(pattern) != std::string::npos;
            }

            size_t pattern_start = 0;
            while (pattern_start < pattern.size() && pattern[pattern_start] == '*') ++pattern_start;
            if (pattern_start == pattern.size()) return true;
            const std::string sub = pattern.substr(pattern_start);

            size_t literal_len = 0;
            while (literal_len < sub.size() && sub[literal_len] != '*' && sub[literal_len] != '^') {
                ++literal_len;
            }
            if (literal_len > 0) {
                const std::string first = sub.substr(0, literal_len);
                size_t pos = text.find(first);
                while (pos != std::string::npos) {
                    if (MatchGlobAt(sub, text, pos, match_case, rule.suffix_anchor)) return true;
                    pos = text.find(first, pos + 1);
                }
                return false;
            }
            for (size_t start = 0; start <= text.size(); ++start) {
                if (MatchGlobAt(sub, text, start, match_case, rule.suffix_anchor)) return true;
            }
            return false;
        }

        bool MatchesRequest(const NetworkRule &rule, const AdblockRequest &request, const UrlInfo &url_info,
                            const std::string &page_host, bool third_party) const {
            const uint32_t bit = TypeBit(request.resource_type);
            if ((rule.type_mask & bit) == 0) return false;
            if ((rule.excluded_types & bit) != 0) return false;

            if ((rule.flags & kRuleThirdParty) && !third_party) return false;
            if ((rule.flags & kRuleFirstParty) && third_party) return false;

            if (rule.options) {
                const RuleOptions &options = *rule.options;
                if (!options.include_domains.empty() &&
                    !DomainListMatches(page_host, options.include_domains)) {
                    return false;
                }
                if (!options.exclude_domains.empty() &&
                    DomainListMatches(page_host, options.exclude_domains)) {
                    return false;
                }
                if (!options.denyallow_domains.empty() &&
                    DomainListMatches(url_info.host, options.denyallow_domains)) {
                    return false;
                }
            }
            return MatchPattern(rule, request.url, url_info);
        }

        struct SeenTracker {
            const void *owner = nullptr;
            std::vector<uint32_t> stamps;
            uint32_t generation = 0;
        };

        static void BeginTracker(SeenTracker &tracker, const void *owner, size_t rule_count) {
            if (tracker.owner != owner || tracker.stamps.size() != rule_count) {
                tracker.owner = owner;
                tracker.stamps.assign(rule_count, 0);
                tracker.generation = 0;
            }
            if (++tracker.generation == 0) {
                std::fill(tracker.stamps.begin(), tracker.stamps.end(), 0);
                tracker.generation = 1;
            }
        }

        static bool MarkSeen(SeenTracker &tracker, uint32_t id) {
            if (tracker.stamps[id] == tracker.generation) return false;
            tracker.stamps[id] = tracker.generation;
            return true;
        }

        template<typename Visitor>
        void ForEachCandidate(const std::string &url, const UrlInfo &info, Visitor &&visitor) const {
            thread_local SeenTracker tracker;
            const size_t count = network_rules.size();
            BeginTracker(tracker, this, count);
            std::vector<std::string> tokens;
            ForEachToken(info.lower_url, [&tokens](std::string_view token) {
                std::string value(token);
                if (std::find(tokens.begin(), tokens.end(), value) == tokens.end()) {
                    tokens.push_back(std::move(value));
                }
            });
            for (const std::string &token: tokens) {
                const auto it = token_index.find(token);
                if (it == token_index.end()) continue;
                for (const uint32_t id: it->second) {
                    if (!MarkSeen(tracker, id)) continue;
                    if (!visitor(network_rules[id])) return;
                }
            }
            for (const uint32_t id: fallback_rule_ids) {
                if (!MarkSeen(tracker, id)) continue;
                if (!visitor(network_rules[id])) return;
            }
        }

        bool IsPageAllowed(const std::string &page_url) const {
            struct CacheEntry {
                const void *owner = nullptr;
                std::string url;
                bool allowed = false;
            };
            thread_local CacheEntry cache[8];
            thread_local size_t next_cache_slot = 0;
            for (const CacheEntry &entry: cache) {
                if (entry.owner == this && entry.url == page_url) return entry.allowed;
            }

            bool allowed = false;
            if (IsHttpUrl(page_url)) {
                const UrlInfo info = ParseUrl(page_url);
                thread_local SeenTracker tracker;
                const size_t count = network_rules.size();
                BeginTracker(tracker, this, count);
                std::vector<std::string> tokens;
                ForEachToken(info.lower_url, [&tokens](std::string_view token) {
                    std::string value(token);
                    if (std::find(tokens.begin(), tokens.end(), value) == tokens.end()) {
                        tokens.push_back(std::move(value));
                    }
                });
                auto evaluate = [&](uint32_t id) -> bool {
                    if (!MarkSeen(tracker, id)) return true;
                    const NetworkRule &rule = network_rules[id];
                    if (!rule.is_document_exception) return true;
                    if (!MatchPattern(rule, page_url, info)) return true;
                    if (rule.options) {
                        const RuleOptions &options = *rule.options;
                        if (!options.include_domains.empty() &&
                            !DomainListMatches(info.host, options.include_domains)) {
                            return true;
                        }
                        if (!options.exclude_domains.empty() &&
                            DomainListMatches(info.host, options.exclude_domains)) {
                            return true;
                        }
                    }
                    allowed = true;
                    return false;
                };
                for (const std::string &token: tokens) {
                    const auto it = token_index.find(token);
                    if (it == token_index.end()) continue;
                    for (const uint32_t id: it->second) {
                        if (!evaluate(id)) break;
                    }
                    if (allowed) break;
                }
                if (!allowed) {
                    for (const uint32_t id: fallback_rule_ids) {
                        if (!evaluate(id)) break;
                    }
                }
            }

            CacheEntry &slot = cache[next_cache_slot];
            next_cache_slot = (next_cache_slot + 1) % 8;
            slot.owner = this;
            slot.url = page_url;
            slot.allowed = allowed;
            return allowed;
        }

        void BuildNetworkIndex() {
            token_index.clear();
            fallback_rule_ids.clear();
            token_index.reserve(network_rules.size() / 2 + 16);
            for (uint32_t id = 0; id < network_rules.size(); ++id) {
                const std::string token = LongestToken(network_rules[id].pattern);
                if (token.size() >= 2) {
                    token_index[token].push_back(id);
                } else {
                    fallback_rule_ids.push_back(id);
                }
            }
        }

        void BuildCosmeticIndex() {
            cosmetic_domain_index.clear();
            cosmetic_generic_ids.clear();
            cosmetic_scoped_ids.clear();
            for (uint32_t id = 0; id < cosmetic_rules.size(); ++id) {
                const CosmeticRule &rule = cosmetic_rules[id];
                if (rule.include_domains.empty()) {
                    if (rule.exclude_domains.empty()) cosmetic_generic_ids.push_back(id);
                    else cosmetic_scoped_ids.push_back(id);
                } else {
                    for (const std::string &domain: rule.include_domains) {
                        cosmetic_domain_index[domain].push_back(id);
                    }
                }
            }
        }

        std::string BuildCosmeticCss(const std::string &url) const {
            if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) return {};
            const UrlInfo info = ParseUrl(url);
            if (!info.has_host()) return {};

            const std::vector<std::string> suffixes = HostSuffixes(info.host);
            bool skip_generic = false;
            for (const std::string &suffix: suffixes) {
                if (elemhide_domains.find(suffix) != elemhide_domains.end()) {
                    return {};
                }
                if (generichide_domains.find(suffix) != generichide_domains.end()) {
                    skip_generic = true;
                }
            }

            std::vector<uint32_t> candidates;
            if (!skip_generic) {
                candidates = cosmetic_generic_ids;
                candidates.insert(candidates.end(), cosmetic_scoped_ids.begin(), cosmetic_scoped_ids.end());
            }
            for (const std::string &suffix: suffixes) {
                const auto it = cosmetic_domain_index.find(suffix);
                if (it == cosmetic_domain_index.end()) continue;
                candidates.insert(candidates.end(), it->second.begin(), it->second.end());
            }
            if (candidates.empty()) return {};
            std::sort(candidates.begin(), candidates.end());
            candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());

            std::unordered_set<std::string> excepted;
            std::vector<const std::string *> selected;
            selected.reserve(candidates.size());
            for (const uint32_t id: candidates) {
                const CosmeticRule &rule = cosmetic_rules[id];
                if (!RuleDomainMatches(rule, info.host)) continue;
                if (rule.exception) {
                    excepted.insert(rule.selector);
                } else {
                    selected.push_back(&rule.selector);
                }
            }
            if (selected.empty()) return {};

            std::string css;
            std::unordered_set<std::string_view> emitted;
            emitted.reserve(selected.size());
            size_t batch_count = 0;
            constexpr size_t kSelectorsPerBlock = 40;
            for (const std::string *selector: selected) {
                if (excepted.find(*selector) != excepted.end()) continue;
                if (!emitted.insert(*selector).second) continue;
                if (batch_count > 0) css.push_back(',');
                css.append(*selector);
                ++batch_count;
                if (batch_count >= kSelectorsPerBlock) {
                    css.append("{display:none!important}\n");
                    batch_count = 0;
                }
            }
            if (batch_count > 0) {
                css.append("{display:none!important}\n");
            }
            return css;
        }
    };

    AdblockEngine::AdblockEngine() : impl_(std::make_unique<Impl>()) {}

    AdblockEngine::~AdblockEngine() = default;

    bool AdblockEngine::LoadFromDirectory(const std::string &directory, LoadMode mode) {
        impl_->network_rules.clear();
        impl_->token_index.clear();
        impl_->fallback_rule_ids.clear();
        impl_->cosmetic_rules.clear();
        impl_->cosmetic_domain_index.clear();
        impl_->cosmetic_generic_ids.clear();
        impl_->cosmetic_scoped_ids.clear();
        impl_->generichide_domains.clear();
        impl_->elemhide_domains.clear();
        impl_->network_rule_count = 0;
        impl_->cosmetic_rule_count = 0;

        std::error_code ec;
        std::filesystem::path dir(directory);
        if (!std::filesystem::is_directory(dir, ec)) return false;

        std::vector<std::filesystem::path> files;
        for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->is_regular_file(ec) && it->path().extension() == ".txt") {
                files.push_back(it->path());
            }
        }
        std::sort(files.begin(), files.end());

        for (const std::filesystem::path &file: files) {
            std::ifstream in(file, std::ios::binary);
            if (!in.is_open()) continue;
            std::string line;
            bool first_line = true;
            while (std::getline(in, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (first_line) {
                    first_line = false;
                    if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
                        static_cast<unsigned char>(line[1]) == 0xBB &&
                        static_cast<unsigned char>(line[2]) == 0xBF) {
                        line.erase(0, 3);
                    }
                }
                const std::string_view trimmed = Trim(line);
                if (trimmed.empty() || trimmed.front() == '!' || trimmed.front() == '[') {
                    continue;
                }
                if (mode == LoadMode::NetworkOnly) {
                    if (trimmed.front() == '#' || line.find("##") != std::string::npos ||
                        line.find("#@#") != std::string::npos || line.find("#?#") != std::string::npos ||
                        line.find("#@?#") != std::string::npos || line.find("#$#") != std::string::npos ||
                        line.find("#@$#") != std::string::npos || line.find("#%#") != std::string::npos ||
                        line.find("#@%#") != std::string::npos) {
                        continue;
                    }
                    NetworkRule rule;
                    if (!ParseNetworkRule(line, rule)) continue;
                    impl_->network_rules.push_back(std::move(rule));
                    ++impl_->network_rule_count;
                } else {
                    if (trimmed.rfind("@@", 0) == 0) {
                        ParseCosmeticExceptionDomain(trimmed, impl_->generichide_domains, impl_->elemhide_domains);
                        continue;
                    }
                    CosmeticRule rule;
                    bool recognized = false;
                    if (!ParseCosmeticRule(trimmed, rule, recognized)) {
                        if (recognized) continue;
                        continue;
                    }
                    impl_->cosmetic_rules.push_back(std::move(rule));
                    ++impl_->cosmetic_rule_count;
                }
            }
        }

        if (mode == LoadMode::NetworkOnly) {
            impl_->BuildNetworkIndex();
            return impl_->network_rule_count > 0;
        }
        impl_->BuildCosmeticIndex();
        return impl_->cosmetic_rule_count > 0;
    }

    AdblockDecision AdblockEngine::Check(const AdblockRequest &request) const {
        if (!impl_ || impl_->network_rules.empty()) return AdblockDecision::Allow;
        if (!IsHttpUrl(request.url)) return AdblockDecision::Allow;

        const std::string &page_url = request.page_url.empty() ? request.url : request.page_url;
        if (impl_->IsPageAllowed(page_url)) return AdblockDecision::Allow;

        const UrlInfo url_info = ParseUrl(request.url);
        const UrlInfo page_info = ParseUrl(page_url);
        const std::string &page_host = page_info.has_host() ? page_info.host : url_info.host;
        const bool third_party = IsThirdParty(url_info.host, page_host);

        bool allowed = false;
        bool blocked = false;
        auto visitor = [&](const NetworkRule &rule) -> bool {
            if (rule.is_document_exception) return true;
            if (!impl_->MatchesRequest(rule, request, url_info, page_host, third_party)) return true;
            if (rule.flags & kRuleException) {
                allowed = true;
                return true;
            }
            if (rule.flags & kRuleImportant) {
                blocked = true;
                allowed = false;
                return false;
            }
            blocked = true;
            return true;
        };
        impl_->ForEachCandidate(request.url, url_info, visitor);
        if (blocked && !allowed) return AdblockDecision::Block;
        if (allowed) return AdblockDecision::Allow;
        return AdblockDecision::Allow;
    }

    std::string AdblockEngine::CosmeticCssForUrl(const std::string &url) const {
        if (!impl_) return {};
        return impl_->BuildCosmeticCss(url);
    }

    size_t AdblockEngine::NetworkRuleCount() const { return impl_ ? impl_->network_rule_count : 0; }

    size_t AdblockEngine::CosmeticRuleCount() const { return impl_ ? impl_->cosmetic_rule_count : 0; }

} // namespace shrike
