#include "shrike_app.h"

#include <cstdio>
#include <string>
#include <unordered_map>

#include "include/cef_browser.h"
#include "include/cef_v8.h"
#include "include/cef_command_line.h"
#include "include/cef_id_mappers.h"
#include "include/cef_request_context.h"
#include "include/cef_values.h"
#include "include/wrapper/cef_helpers.h"
#include "shrike_client.h"
#include "platform/platform.h"

namespace shrike {
    namespace {

        std::string EscapeJson(const std::string &input) {
            std::string out;
            out.reserve(input.size() + 8);
            for (const char c: input) {
                switch (c) {
                    case '\\': out += "\\\\"; break;
                    case '"': out += "\\\""; break;
                    case '\n': out += "\\n"; break;
                    case '\r': out += "\\r"; break;
                    case '\t': out += "\\t"; break;
                    default:
                        if (static_cast<unsigned char>(c) < 0x20) {
                            char buf[8];
                            std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
                            out += buf;
                        } else {
                            out.push_back(c);
                        }
                }
            }
            return out;
        }

        class ShrikeApiV8Handler : public CefV8Handler {
        public:
            explicit ShrikeApiV8Handler(AdblockSettings *settings) : settings_(settings) {}

            bool Execute(const CefString &name, CefRefPtr<CefV8Value> /*object*/,
                         const CefV8ValueList &arguments, CefRefPtr<CefV8Value> &retval,
                         CefString &exception) override {
                if (settings_ == nullptr) {
                    retval = CefV8Value::CreateNull();
                    return true;
                }
                const std::string method = name.ToString();
                if (method == "getState") {
                    settings_->LoadStats();
                    settings_->LoadAllowlist();
                    const std::vector<std::string> allowlist = settings_->Allowlist();
                    std::string json = "{\"blocked\":" + std::to_string(settings_->BlockedCount()) +
                                       ",\"rules\":" + std::to_string(settings_->RulesCount()) +
                                       ",\"allowlist\":[";
                    for (size_t i = 0; i < allowlist.size(); ++i) {
                        if (i > 0) json.push_back(',');
                        json += "\"" + EscapeJson(allowlist[i]) + "\"";
                    }
                    json += "]}";
                    retval = CefV8Value::CreateString(json);
                    return true;
                }
                if (method == "addAllowlist" || method == "removeAllowlist") {
                    if (arguments.empty() || !arguments[0]->IsString()) {
                        retval = CefV8Value::CreateBool(false);
                        return true;
                    }
                    const std::string value = arguments[0]->GetStringValue().ToString();
                    const bool ok = method == "addAllowlist" ? settings_->AddAllowlistEntry(value)
                                                              : settings_->RemoveAllowlistEntry(value);
                    retval = CefV8Value::CreateBool(ok);
                    return true;
                }
                exception = "Unknown Shrike API method";
                return false;
            }

        private:
            AdblockSettings *settings_;
            IMPLEMENT_REFCOUNTING(ShrikeApiV8Handler);
        };

        void BindShrikeApi(CefRefPtr<CefV8Context> context, AdblockSettings *settings) {
            if (!context) return;
            CefRefPtr<CefV8Value> window = context->GetGlobal();
            if (!window) return;
            CefRefPtr<CefV8Handler> handler(new ShrikeApiV8Handler(settings));
            CefRefPtr<CefV8Value> api = CefV8Value::CreateObject(nullptr, nullptr);
            api->SetValue("getState", CefV8Value::CreateFunction("getState", handler),
                          V8_PROPERTY_ATTRIBUTE_NONE);
            api->SetValue("addAllowlist", CefV8Value::CreateFunction("addAllowlist", handler),
                          V8_PROPERTY_ATTRIBUTE_NONE);
            api->SetValue("removeAllowlist", CefV8Value::CreateFunction("removeAllowlist", handler),
                          V8_PROPERTY_ATTRIBUTE_NONE);
            window->SetValue("shrike", api, V8_PROPERTY_ATTRIBUTE_NONE);
        }

        bool IsLocalNewTabUrl(const std::string &url) {
            return url.rfind("file://", 0) == 0 && url.find("newtab.html") != std::string::npos;
        }

        std::string Base64Encode(const std::string &input) {
            static constexpr char kAlphabet[] =
                    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            std::string out;
            out.reserve(((input.size() + 2) / 3) * 4);
            size_t i = 0;
            while (i + 2 < input.size()) {
                const uint32_t chunk = (static_cast<uint32_t>(static_cast<unsigned char>(input[i])) << 16) |
                                       (static_cast<uint32_t>(static_cast<unsigned char>(input[i + 1])) << 8) |
                                       static_cast<uint32_t>(static_cast<unsigned char>(input[i + 2]));
                out.push_back(kAlphabet[(chunk >> 18) & 63]);
                out.push_back(kAlphabet[(chunk >> 12) & 63]);
                out.push_back(kAlphabet[(chunk >> 6) & 63]);
                out.push_back(kAlphabet[chunk & 63]);
                i += 3;
            }
            if (i < input.size()) {
                uint32_t chunk = static_cast<uint32_t>(static_cast<unsigned char>(input[i])) << 16;
                if (i + 1 < input.size()) {
                    chunk |= static_cast<uint32_t>(static_cast<unsigned char>(input[i + 1])) << 8;
                }
                out.push_back(kAlphabet[(chunk >> 18) & 63]);
                out.push_back(kAlphabet[(chunk >> 12) & 63]);
                out.push_back(i + 1 < input.size() ? kAlphabet[(chunk >> 6) & 63] : '=');
                out.push_back('=');
            }
            return out;
        }

        void InjectCosmeticCss(CefRefPtr<CefFrame> frame, const std::string &url, const std::string &css) {
            if (!frame || css.empty()) return;
            const std::string encoded = Base64Encode(css);
            std::string script =
                    "(function(){try{"
                    "var b=atob('" + encoded + "');"
                    "var u=new Uint8Array(b.length);"
                    "for(var i=0;i<b.length;i++)u[i]=b.charCodeAt(i);"
                    "var css=new TextDecoder('utf-8').decode(u);"
                    "var apply=function(){try{"
                    "var s=document.getElementById('shrike-adblock-style');"
                    "if(!s){s=document.createElement('style');s.id='shrike-adblock-style';"
                    "(document.head||document.documentElement).appendChild(s);}"
                    "if(s.textContent!==css)s.textContent=css;"
                    "}catch(e){}};"
                    "if(document.documentElement)apply();"
                    "else document.addEventListener('DOMContentLoaded',apply,{once:true});"
                    "}catch(e){}})();";
            frame->ExecuteJavaScript(CefString(script), CefString(url), 0);
        }

    } // namespace

    ShrikeApp::ShrikeApp() {
        adblock_settings_.Configure(platform::AdblockAllowlistPath(), platform::AdblockStatsPath());
        adblock_settings_.LoadAllowlist();
        adblock_settings_.LoadStats();
    }

    CefRefPtr<CefClient> ShrikeApp::GetDefaultClient() {
        // Used by Chrome style for every tab created via the Chrome UI (Ctrl+T, the
        // new-tab button, popups that we redirect to tabs, etc.).
        return new ShrikeClient(&adblock_engine_, &adblock_settings_);
    }

    void ShrikeApp::OnBeforeCommandLineProcessing(const CefString &process_type,
                                                   CefRefPtr<CefCommandLine> command_line) {
        command_line->AppendSwitch("process-per-site");
        command_line->AppendSwitchWithValue("renderer-process-limit", "1");
        // Chromium's hardware compositor can crash in the GPU process on some
        // drivers (notably AMD DirectComposition setups), which leaves renderers
        // unable to create shared GPU contexts and pages painted as a solid
        // background rectangle. Render with the software compositor instead so
        // web content and transparency always paint correctly.
        command_line->AppendSwitch("disable-gpu");
        command_line->AppendSwitch("disable-gpu-compositing");
        command_line->AppendSwitch("disable-direct-composition");
        command_line->AppendSwitch("disable-background-networking");
        command_line->AppendSwitch("disable-component-update");
        command_line->AppendSwitch("disable-domain-reliability");
        command_line->AppendSwitch("disable-sync");
        command_line->AppendSwitch("disable-component-extensions-with-background-pages");
        command_line->AppendSwitch("no-pings");
        command_line->AppendSwitch("disable-popup-blocking");
        command_line->AppendSwitchWithValue("disable-features",
                                            "MediaRouter,OptimizationHints,BackForwardCache,"
                                            "InterestFeedContentSuggestions,AutofillServerCommunication,"
                                            "SpareRendererForSitePerProcess,Translate");

#ifdef _WIN32
        const std::string platform_token = "Windows NT 10.0; Win64; x64";
#else
        const std::string platform_token = "X11; Linux x86_64";
#endif
        command_line->AppendSwitchWithValue("user-agent", "Mozilla/5.0 (" + platform_token +
                                                                  ") AppleWebKit/537.36 (KHTML, like Gecko) "
                                                                  "Shrike/" SHRIKE_VERSION
                                                                  " Safari/537.36");

    }

    void ShrikeApp::OnContextInitialized() {
        CEF_REQUIRE_UI_THREAD();

        // The ad blocker is built into Shrike: filter lists are parsed in the
        // browser process and requests are cancelled natively in CEF's request
        // handler. No AdGuard extension or extension service worker is loaded.
        const std::string filters_dir = platform::AdGuardFiltersDir();
        if (!filters_dir.empty()) {
            adblock_engine_.LoadFromDirectory(filters_dir, AdblockEngine::LoadMode::NetworkOnly);
        }
        adblock_settings_.SetRulesCount(adblock_engine_.NetworkRuleCount());
        std::fprintf(stderr, "[shrike] native ad blocker: %zu network rules loaded\n",
                     adblock_engine_.NetworkRuleCount());

        // Enable Cloudflare 1.1.1.1 DNS-over-HTTPS by default.
        if (auto ctx = CefRequestContext::GetGlobalContext()) {
            CefString err;
            auto mode_val = CefValue::Create();
            mode_val->SetString("secure");
            ctx->SetPreference("dns_over_https.mode", mode_val, err);

            auto tmpl_val = CefValue::Create();
            tmpl_val->SetString("https://cloudflare-dns.com/dns-query");
            ctx->SetPreference("dns_over_https.templates", tmpl_val, err);
        }

        // Create the main window with Chromium's own (Chrome style) UI. All visible
        // branding is overridden to Shrike via the resource bundle handler below.
        CefWindowInfo window_info;
        window_info.runtime_style = CEF_RUNTIME_STYLE_CHROME;
        CefString(&window_info.window_name) = "Shrike";
#ifdef _WIN32
        window_info.style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_VISIBLE;
        window_info.ex_style = 0;
        window_info.bounds = {120, 120, 1280, 820};
#else
        window_info.bounds = {100, 100, 1280, 820};
#endif

        CefBrowserSettings browser_settings;
        // Leave background_color at default (0 / transparent in windowed mode)
        // so Chromium falls back to its standard opaque white canvas when a
        // page leaves html/body transparent (e.g. gemini.google.com). Forcing
        // an opaque dark background here leaks through light-mode sites.
        browser_settings.background_color = 0;

        std::string start_url = platform::NewTabPageUrl();
        if (start_url.empty()) start_url = "https://example.com";
        if (auto cmd = CefCommandLine::GetGlobalCommandLine()) {
            CefCommandLine::ArgumentList args;
            cmd->GetArguments(args);
            for (const auto &arg: args) {
                const std::string value = arg.ToString();
                if (!value.empty() && value[0] != '-' && value.find("://") != std::string::npos) {
                    start_url = value;
                    break;
                }
            }
        }

        CefRefPtr<ShrikeClient> client(new ShrikeClient(&adblock_engine_, &adblock_settings_));
        CefBrowserHost::CreateBrowser(window_info, client, start_url, browser_settings, nullptr, nullptr);
    }

    void ShrikeApp::OnContextCreated(CefRefPtr<CefBrowser> /*browser*/, CefRefPtr<CefFrame> frame,
                                      CefRefPtr<CefV8Context> context) {
        if (!frame || !frame->IsValid()) return;
        const std::string url = frame->GetURL().ToString();
        if (IsLocalNewTabUrl(url)) {
            adblock_settings_.LoadAllowlist();
            adblock_settings_.LoadStats();
            BindShrikeApi(context, &adblock_settings_);
            return;
        }
        if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) return;

        if (!cosmetic_engine_loaded_) {
            cosmetic_engine_loaded_ = true;
            const std::string filters_dir = platform::AdGuardFiltersDir();
            if (!filters_dir.empty()) {
                adblock_engine_.LoadFromDirectory(filters_dir, AdblockEngine::LoadMode::CosmeticOnly);
            }
        }

        adblock_settings_.MaybeRefreshAllowlist();
        if (adblock_settings_.IsAllowlistedUrl(url)) return;

        const std::string css = adblock_engine_.CosmeticCssForUrl(url);
        if (!css.empty()) {
            InjectCosmeticCss(frame, url, css);
        }
    }

    bool ShrikeApp::GetLocalizedString(int string_id, CefString &string) {
        struct BrandedString {
            const char *name;
            const char *value;
        };
        static const BrandedString kBrandedStrings[] = {
                {"IDS_PRODUCT_NAME", "Shrike"},
                {"IDS_SHORT_PRODUCT_NAME", "Shrike"},
                {"IDS_PRODUCT_DESCRIPTION", "Shrike Browser"},
                {"IDS_ACCNAME_APP", "Shrike"},
                {"IDS_WELCOME_TO_CHROME", "Welcome to Shrike"},
                {"IDS_APP_MENU_YOUR_CHROME_HEADER", "Shrike"},
                {"IDS_BROWSER_WINDOW_TITLE_FORMAT", "$1 - Shrike"},
                {"IDS_CAPTIVE_PORTAL_BROWSER_WINDOW_TITLE_FORMAT", "$1 - Shrike"},
                {"IDS_ACCESSIBLE_BROWSER_WINDOW_TITLE_FORMAT", "$1 - Shrike"},
                {"IDS_ACCESSIBLE_BETA_BROWSER_WINDOW_TITLE_FORMAT", "$1 - Shrike"},
                {"IDS_ACCESSIBLE_DEV_BROWSER_WINDOW_TITLE_FORMAT", "$1 - Shrike"},
                {"IDS_ACCESSIBLE_CANARY_BROWSER_WINDOW_TITLE_FORMAT", "$1 - Shrike"},
                {"IDS_ABOUT_VERSION_COMPANY_NAME", "Shrike"},
                {"IDS_ABOUT_VERSION_COPYRIGHT", "Copyright Shrike Browser"},
                {"IDS_PRODUCT_LOGO_ENTERPRISE_ALT_TEXT", "Shrike"},
                {"IDS_SHORT_PRODUCT_LOGO_ALT_TEXT", "Shrike"},
                {"IDS_TASK_MANAGER_TITLE", "Shrike Task Manager"},
                {"IDS_SETTINGS_ABOUT_PROGRAM", "About Shrike"},
                {"IDS_SETTINGS_GET_HELP_USING_CHROME", "Get help with Shrike"},
                {"IDS_SETTINGS_CUSTOMIZE_YOUR_CHROME_PROFILE", "Customize your Shrike profile"},
                {"IDS_SETTINGS_SIGNIN_CHROME_SIGNIN_OPTIONS_TITLE", "Shrike sign-in options"},
                {"IDS_SETTINGS_SIGNIN_CHROME_SIGNIN_OPTIONS_DESC", "Sign-in options for Shrike."},
                {"IDS_UNINSTALL_CHROME", "Uninstall Shrike"},
                {"IDS_NEW_TAB_TITLE", "New Tab"},
        };

        static const std::unordered_map<int, std::string> kResolved = [] {
            std::unordered_map<int, std::string> map;
            for (const auto &entry: kBrandedStrings) {
                const int id = cef_id_for_pack_string_name(entry.name);
                if (id != 0) {
                    map.emplace(id, entry.value);
                }
            }
            return map;
        }();

        const auto it = kResolved.find(string_id);
        if (it == kResolved.end()) {
            return false;
        }
        string = CefString(it->second);
        return true;
    }

    bool ShrikeApp::GetDataResource(int /*resource_id*/, void *& /*data*/, size_t & /*data_size*/) { return false; }

    bool ShrikeApp::GetDataResourceForScale(int /*resource_id*/, ScaleFactor /*scale_factor*/, void *& /*data*/,
                                             size_t & /*data_size*/) {
        return false;
    }

} // namespace shrike
