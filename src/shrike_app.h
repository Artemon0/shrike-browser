#pragma once

#include "adblock_engine.h"
#include "adblock_settings.h"
#include "include/cef_app.h"
#include "include/cef_render_process_handler.h"
#include "include/cef_resource_bundle_handler.h"

namespace shrike {

    class ShrikeApp : public CefApp,
                       public CefBrowserProcessHandler,
                       public CefRenderProcessHandler,
                       public CefResourceBundleHandler {
    public:
        ShrikeApp();

        CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override { return this; }
        CefRefPtr<CefRenderProcessHandler> GetRenderProcessHandler() override { return this; }
        CefRefPtr<CefResourceBundleHandler> GetResourceBundleHandler() override { return this; }

        CefRefPtr<CefClient> GetDefaultClient() override;

        void OnBeforeCommandLineProcessing(const CefString &process_type,
                                           CefRefPtr<CefCommandLine> command_line) override;
        void OnContextInitialized() override;

        // CefRenderProcessHandler: inject native cosmetic ad-blocking CSS.
        void OnContextCreated(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                              CefRefPtr<CefV8Context> context) override;

        // CefResourceBundleHandler: rebrand Chromium's visible product strings.
        bool GetLocalizedString(int string_id, CefString &string) override;
        bool GetDataResource(int resource_id, void *&data, size_t &data_size) override;
        bool GetDataResourceForScale(int resource_id, ScaleFactor scale_factor, void *&data,
                                     size_t &data_size) override;

    private:
        AdblockEngine adblock_engine_;
        AdblockSettings adblock_settings_;
        bool cosmetic_engine_loaded_ = false;

        IMPLEMENT_REFCOUNTING(ShrikeApp);
    };

} // namespace shrike
