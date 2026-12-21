#include "shrike_request_handler.h"

#include <string>

#include "include/cef_browser.h"
#include "include/cef_frame.h"
#include "include/cef_request.h"

namespace shrike {
    namespace {

        AdblockResourceType ToAdblockResourceType(cef_resource_type_t type, const std::string &url) {
            if (url.rfind("ws://", 0) == 0 || url.rfind("wss://", 0) == 0) {
                return AdblockResourceType::Websocket;
            }
            switch (type) {
                case RT_MAIN_FRAME:
                case RT_NAVIGATION_PRELOAD_MAIN_FRAME:
                    return AdblockResourceType::Document;
                case RT_SUB_FRAME:
                case RT_NAVIGATION_PRELOAD_SUB_FRAME:
                    return AdblockResourceType::Subdocument;
                case RT_STYLESHEET:
                    return AdblockResourceType::Stylesheet;
                case RT_SCRIPT:
                case RT_WORKER:
                case RT_SHARED_WORKER:
                case RT_SERVICE_WORKER:
                    return AdblockResourceType::Script;
                case RT_IMAGE:
                    return AdblockResourceType::Image;
                case RT_FONT_RESOURCE:
                    return AdblockResourceType::Font;
                case RT_MEDIA:
                    return AdblockResourceType::Media;
                case RT_XHR:
                    return AdblockResourceType::Xhr;
                case RT_PING:
                    return AdblockResourceType::Ping;
                case RT_OBJECT:
                case RT_PLUGIN_RESOURCE:
                    return AdblockResourceType::Object;
                default:
                    return AdblockResourceType::Other;
            }
        }

        bool IsFilterableUrl(const std::string &url) {
            return url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0 ||
                   url.rfind("ws://", 0) == 0 || url.rfind("wss://", 0) == 0;
        }

    } // namespace

    ShrikeResourceRequestHandler::ShrikeResourceRequestHandler(const AdblockEngine *adblock_engine,
                                                               AdblockSettings *adblock_settings) :
        adblock_engine_(adblock_engine), adblock_settings_(adblock_settings) {}

    CefResourceRequestHandler::ReturnValue ShrikeResourceRequestHandler::OnBeforeResourceLoad(
            CefRefPtr<CefBrowser> /*browser*/, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request,
            CefRefPtr<CefCallback> /*callback*/) {
        if (adblock_engine_ == nullptr || !request) return RV_CONTINUE;
        const std::string url = request->GetURL().ToString();
        if (!IsFilterableUrl(url)) return RV_CONTINUE;

        AdblockRequest adblock_request;
        adblock_request.url = url;
        adblock_request.resource_type = ToAdblockResourceType(request->GetResourceType(), url);

        const cef_resource_type_t resource_type = request->GetResourceType();
        if (resource_type == RT_MAIN_FRAME || resource_type == RT_NAVIGATION_PRELOAD_MAIN_FRAME) {
            adblock_request.page_url = url;
        } else {
            if (frame && frame->IsValid()) {
                const std::string frame_url = frame->GetURL().ToString();
                if (IsFilterableUrl(frame_url)) adblock_request.page_url = frame_url;
            }
            if (adblock_request.page_url.empty()) {
                const std::string first_party = request->GetFirstPartyForCookies().ToString();
                if (IsFilterableUrl(first_party)) adblock_request.page_url = first_party;
            }
            if (adblock_request.page_url.empty()) adblock_request.page_url = url;
        }

        if (adblock_settings_ != nullptr) {
            adblock_settings_->MaybeRefreshAllowlist();
            if (!adblock_request.page_url.empty() && adblock_settings_->IsAllowlistedUrl(adblock_request.page_url)) {
                return RV_CONTINUE;
            }
        }

        if (adblock_engine_->Check(adblock_request) == AdblockDecision::Block) {
            if (adblock_settings_ != nullptr) adblock_settings_->RecordBlocked();
            return RV_CANCEL;
        }
        return RV_CONTINUE;
    }

    ShrikeRequestHandler::ShrikeRequestHandler(const AdblockEngine *adblock_engine,
                                               AdblockSettings *adblock_settings, OpenUrlCallback open_url) :
        resource_handler_(new ShrikeResourceRequestHandler(adblock_engine, adblock_settings)),
        open_url_(std::move(open_url)) {}

    CefRefPtr<CefResourceRequestHandler>
    ShrikeRequestHandler::GetResourceRequestHandler(CefRefPtr<CefBrowser> /*browser*/, CefRefPtr<CefFrame> /*frame*/,
                                                     CefRefPtr<CefRequest> /*request*/, bool /*is_navigation*/,
                                                     bool /*is_download*/, const CefString & /*request_initiator*/,
                                                     bool & /*disable_default_handling*/) {
        return resource_handler_;
    }

    bool ShrikeRequestHandler::OnOpenURLFromTab(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> /*frame*/,
                                                 const CefString &target_url, WindowOpenDisposition target_disposition,
                                                 bool /*user_gesture*/) {
        const bool wants_new_tab =
                target_disposition == CEF_WOD_NEW_FOREGROUND_TAB || target_disposition == CEF_WOD_NEW_BACKGROUND_TAB ||
                target_disposition == CEF_WOD_NEW_POPUP || target_disposition == CEF_WOD_NEW_WINDOW ||
                target_disposition == CEF_WOD_SINGLETON_TAB;
        if (!wants_new_tab || !open_url_) {
            return false;
        }
        std::string url = target_url.ToString();
        if (url.empty()) url = "about:blank";
        open_url_(browser, url);
        return true;
    }

} // namespace shrike
