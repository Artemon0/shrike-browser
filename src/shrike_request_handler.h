#pragma once

#include <functional>
#include <string>

#include "adblock_engine.h"
#include "include/cef_request_handler.h"
#include "include/cef_resource_request_handler.h"

namespace shrike {

    class ShrikeResourceRequestHandler : public CefResourceRequestHandler {
    public:
        explicit ShrikeResourceRequestHandler(const AdblockEngine *adblock_engine);

        ReturnValue OnBeforeResourceLoad(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                         CefRefPtr<CefRequest> request, CefRefPtr<CefCallback> callback) override;

    private:
        const AdblockEngine *adblock_engine_;

        IMPLEMENT_REFCOUNTING(ShrikeResourceRequestHandler);
    };

    class ShrikeRequestHandler : public CefRequestHandler {
    public:
        using OpenUrlCallback = std::function<void(CefRefPtr<CefBrowser>, const std::string &)>;

        explicit ShrikeRequestHandler(const AdblockEngine *adblock_engine, OpenUrlCallback open_url = nullptr);

        CefRefPtr<CefResourceRequestHandler>
        GetResourceRequestHandler(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                  CefRefPtr<CefRequest> request, bool is_navigation, bool is_download,
                                  const CefString &request_initiator, bool &disable_default_handling) override;

        // Redirect requests that would open a new window/tab into a tab in the
        // existing window instead.
        bool OnOpenURLFromTab(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, const CefString &target_url,
                              WindowOpenDisposition target_disposition, bool user_gesture) override;

    private:
        CefRefPtr<ShrikeResourceRequestHandler> resource_handler_;
        OpenUrlCallback open_url_;

        IMPLEMENT_REFCOUNTING(ShrikeRequestHandler);
    };

} // namespace shrike
