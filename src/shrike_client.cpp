#include "shrike_client.h"

#include <algorithm>
#include <atomic>
#include <deque>
#include <utility>

#include "include/cef_app.h"
#include "include/cef_id_mappers.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_helpers.h"
#include "platform/platform.h"

namespace shrike {
    namespace {

        struct PendingTab {
            int id = 0;
            std::string url;
        };

        std::deque<PendingTab> g_pending_tabs;
        int g_next_pending_id = 1;
        std::atomic<int> g_live_browsers{0};

        void LoadUrl(CefRefPtr<CefBrowser> browser, const std::string &url) {
            if (browser && browser->GetMainFrame()) {
                browser->GetMainFrame()->LoadURL(url);
            }
        }

        // Fallback used when Chrome UI did not create the requested new tab: navigate
        // the opener tab so a link is never lost and never opens a new native window.
        class PendingTabFallbackTask : public CefTask {
        public:
            PendingTabFallbackTask(int id, CefRefPtr<CefBrowser> opener, std::string url) :
                id_(id), opener_(std::move(opener)), url_(std::move(url)) {}

            void Execute() override {
                auto it = std::find_if(g_pending_tabs.begin(), g_pending_tabs.end(),
                                       [this](const PendingTab &p) { return p.id == id_; });
                if (it != g_pending_tabs.end()) {
                    g_pending_tabs.erase(it);
                    LoadUrl(opener_, url_);
                }
            }

        private:
            int id_;
            CefRefPtr<CefBrowser> opener_;
            std::string url_;
            IMPLEMENT_REFCOUNTING(PendingTabFallbackTask);
        };

        bool IsNewWindowCommand(int command_id) {
            static const int kNewWindow = cef_id_for_command_id_name("IDC_NEW_WINDOW");
            static const int kNewIncognito = cef_id_for_command_id_name("IDC_NEW_INCOGNITO_WINDOW");
            static const int kNewIsolated = cef_id_for_command_id_name("IDC_NEW_ISOLATED_WINDOW");
            static const int kMoveTabToNewWindow = cef_id_for_command_id_name("IDC_MOVE_TAB_TO_NEW_WINDOW");
            static const int kOpenInChrome = cef_id_for_command_id_name("IDC_OPEN_IN_CHROME");
            return command_id == kNewWindow || command_id == kNewIncognito || command_id == kNewIsolated ||
                   command_id == kMoveTabToNewWindow || command_id == kOpenInChrome;
        }

        bool IsDefaultNewTabUrl(const std::string &url) {
            return url.empty() || url == "about:blank" || url == "chrome://newtab/" || url == "chrome://newtab" ||
                   url.rfind("chrome://newtab", 0) == 0 || url.rfind("chrome-search://local-ntp", 0) == 0;
        }

    } // namespace

    void OpenUrlInNewTab(CefRefPtr<CefBrowser> browser, const std::string &url) {
        if (url.empty()) return;
        if (!browser || !browser->GetHost()) return;

        CefRefPtr<CefBrowserHost> host = browser->GetHost();
        const int new_tab_cmd = cef_id_for_command_id_name("IDC_NEW_TAB");
        if (new_tab_cmd != 0 && host->CanExecuteChromeCommand(new_tab_cmd)) {
            const int pending_id = g_next_pending_id++;
            g_pending_tabs.push_back(PendingTab{pending_id, url});

            host->ExecuteChromeCommand(new_tab_cmd, CEF_WOD_NEW_FOREGROUND_TAB);

            // If Chrome UI did not create the new tab (for example because the
            // command was rejected), fall back to navigating the current tab so the
            // link is never lost and no new window is opened.
            CefPostDelayedTask(TID_UI, new PendingTabFallbackTask(pending_id, browser, url), 1000);
            return;
        }

        LoadUrl(browser, url);
    }

    ShrikeClient::ShrikeClient(const AdblockEngine *adblock_engine, AdblockSettings *adblock_settings) :
        request_handler_(new ShrikeRequestHandler(
                adblock_engine, adblock_settings, [](CefRefPtr<CefBrowser> browser, const std::string &url) {
                    OpenUrlInNewTab(browser, url);
                })),
        adblock_settings_(adblock_settings) {}

    void ShrikeClient::OnAfterCreated(CefRefPtr<CefBrowser> browser) {
        CEF_REQUIRE_UI_THREAD();
        browsers_.push_back(browser);
        const int live = ++g_live_browsers;

        const platform::NativeHandle handle =
                static_cast<platform::NativeHandle>(browser->GetHost()->GetWindowHandle());
        if (handle) {
            if (platform::ApplyWindowBranding(handle)) branded_ = true;
            if (live == 1) {
                platform::SetWindowTitle(handle, "Shrike");
            }
        }

        // A new tab was requested by OpenUrlInNewTab(): navigate it to the requested
        // URL instead of leaving the default new tab page.
        if (!g_pending_tabs.empty()) {
            PendingTab pending = std::move(g_pending_tabs.front());
            g_pending_tabs.pop_front();
            LoadUrl(browser, pending.url);
        } else if (browser && browser->GetMainFrame()) {
            // Tabs opened from Chrome UI (Ctrl+T, the + button) start on Chromium's
            // built-in new tab page. Replace it with Shrike's local new tab page.
            const std::string url = browser->GetMainFrame()->GetURL().ToString();
            const std::string new_tab_url = platform::NewTabPageUrl();
            if (!new_tab_url.empty() && IsDefaultNewTabUrl(url)) {
                LoadUrl(browser, new_tab_url);
            }
        }
    }

    bool ShrikeClient::DoClose(CefRefPtr<CefBrowser> /*browser*/) {
        CEF_REQUIRE_UI_THREAD();
        return false;
    }

    void ShrikeClient::OnBeforeClose(CefRefPtr<CefBrowser> browser) {
        CEF_REQUIRE_UI_THREAD();
        for (auto it = browsers_.begin(); it != browsers_.end(); ++it) {
            if ((*it)->IsSame(browser)) {
                browsers_.erase(it);
                break;
            }
        }
        if (--g_live_browsers <= 0) {
            g_live_browsers = 0;
            if (adblock_settings_ != nullptr) adblock_settings_->MaybeFlushStats(true);
            CefQuitMessageLoop();
        }
    }

    bool ShrikeClient::OnBeforePopup(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> /*frame*/, int /*popup_id*/,
                                      const CefString &target_url, const CefString & /*target_frame_name*/,
                                      WindowOpenDisposition /*target_disposition*/, bool /*user_gesture*/,
                                      const CefPopupFeatures & /*popupFeatures*/, CefWindowInfo & /*windowInfo*/,
                                      CefRefPtr<CefClient> & /*client*/, CefBrowserSettings & /*settings*/,
                                      CefRefPtr<CefDictionaryValue> & /*extra_info*/, bool * /*no_javascript_access*/) {
        CEF_REQUIRE_UI_THREAD();

        std::string url = target_url.ToString();
        if (url.empty()) url = "about:blank";
        OpenUrlInNewTab(browser, url);

        // Always cancel the default popup window creation.
        return true;
    }

    void ShrikeClient::OnLoadEnd(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int /*httpStatusCode*/) {
        CEF_REQUIRE_UI_THREAD();
        if (branded_ || !frame || !frame->IsMain() || !browser || !browser->GetHost()) return;
        const platform::NativeHandle handle =
                static_cast<platform::NativeHandle>(browser->GetHost()->GetWindowHandle());
        if (handle && platform::ApplyWindowBranding(handle)) {
            branded_ = true;
        }
    }

    void ShrikeClient::OnTitleChange(CefRefPtr<CefBrowser> browser, const CefString &title) {
        CEF_REQUIRE_UI_THREAD();
        const std::string page_title = title.ToString();
        const platform::NativeHandle handle =
                static_cast<platform::NativeHandle>(browser->GetHost()->GetWindowHandle());
        if (!handle) return;

        if (page_title.empty()) {
            platform::SetWindowTitle(handle, "Shrike");
            return;
        }
        if (page_title.ends_with(" - Shrike")) {
            platform::SetWindowTitle(handle, page_title);
        } else {
            platform::SetWindowTitle(handle, page_title + " - Shrike");
        }
    }

    bool ShrikeClient::OnChromeCommand(CefRefPtr<CefBrowser> /*browser*/, int command_id,
                                        cef_window_open_disposition_t /*disposition*/) {
        // Never allow Chrome UI commands that create additional native windows.
        return IsNewWindowCommand(command_id);
    }

    bool ShrikeClient::IsChromeAppMenuItemVisible(CefRefPtr<CefBrowser> /*browser*/, int command_id) {
        return !IsNewWindowCommand(command_id);
    }

} // namespace shrike
