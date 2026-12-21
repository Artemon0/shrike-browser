#pragma once

#include <list>
#include <string>

#include "include/cef_client.h"
#include "include/cef_command_handler.h"
#include "include/cef_display_handler.h"
#include "include/cef_life_span_handler.h"
#include "include/cef_load_handler.h"
#include "shrike_request_handler.h"

namespace shrike {

    // Opens |url| as a foreground tab in the Chrome-style browser window that owns
    // |browser|. Falls back to navigating the current tab if opening a tab is not
    // available. Never opens a separate native window.
    void OpenUrlInNewTab(CefRefPtr<CefBrowser> browser, const std::string &url);

    // CEF client for Chrome-style Shrike browsers.
    //
    // Each Chrome-style tab gets its own CefBrowser and ShrikeClient (created via
    // CefBrowserProcessHandler::GetDefaultClient or explicitly for the first
    // browser). Popups are redirected to tabs in the existing window and new-window
    // commands are disabled so the browser never opens a second native window.
    class ShrikeClient : public CefClient,
                          public CefLifeSpanHandler,
                          public CefLoadHandler,
                          public CefDisplayHandler,
                          public CefCommandHandler {
    public:
        explicit ShrikeClient(const AdblockEngine *adblock_engine, AdblockSettings *adblock_settings = nullptr);

        CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override { return this; }
        CefRefPtr<CefLoadHandler> GetLoadHandler() override { return this; }
        CefRefPtr<CefDisplayHandler> GetDisplayHandler() override { return this; }
        CefRefPtr<CefCommandHandler> GetCommandHandler() override { return this; }
        CefRefPtr<CefRequestHandler> GetRequestHandler() override { return request_handler_; }

        // CefLifeSpanHandler:
        void OnAfterCreated(CefRefPtr<CefBrowser> browser) override;
        bool DoClose(CefRefPtr<CefBrowser> browser) override;
        void OnBeforeClose(CefRefPtr<CefBrowser> browser) override;
        bool OnBeforePopup(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int popup_id,
                           const CefString &target_url, const CefString &target_frame_name,
                           WindowOpenDisposition target_disposition, bool user_gesture,
                           const CefPopupFeatures &popupFeatures, CefWindowInfo &windowInfo,
                           CefRefPtr<CefClient> &client, CefBrowserSettings &settings,
                           CefRefPtr<CefDictionaryValue> &extra_info, bool *no_javascript_access) override;

        // CefLoadHandler:
        void OnLoadEnd(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int httpStatusCode) override;

        // CefDisplayHandler:
        void OnTitleChange(CefRefPtr<CefBrowser> browser, const CefString &title) override;

        // CefCommandHandler (Chrome style):
        bool OnChromeCommand(CefRefPtr<CefBrowser> browser, int command_id,
                             cef_window_open_disposition_t disposition) override;
        bool IsChromeAppMenuItemVisible(CefRefPtr<CefBrowser> browser, int command_id) override;

    private:
        CefRefPtr<ShrikeRequestHandler> request_handler_;
        AdblockSettings *adblock_settings_;
        std::list<CefRefPtr<CefBrowser>> browsers_;
        bool branded_ = false;

        IMPLEMENT_REFCOUNTING(ShrikeClient);
    };

} // namespace shrike
