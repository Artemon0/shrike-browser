#include <string>

#include "include/cef_app.h"
#include "shrike_app.h"
#include "platform/platform.h"

#ifdef _WIN32

int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, LPTSTR /*lpCmdLine*/, int /*nCmdShow*/) {
    shrike::platform::ConfigureProcess();

    CefMainArgs main_args(hInstance);
    CefRefPtr<shrike::ShrikeApp> app(new shrike::ShrikeApp());

    const int exit_code = CefExecuteProcess(main_args, app, nullptr);
    if (exit_code >= 0) {
        return exit_code;
    }

    CefSettings settings;
    settings.no_sandbox = true;
    settings.multi_threaded_message_loop = false;
    settings.log_severity = LOGSEVERITY_WARNING;
    settings.chrome_app_icon_id = 1;
    CefString(&settings.user_agent_product) = "Shrike/" SHRIKE_VERSION;
    CefString(&settings.root_cache_path) = shrike::platform::UserDataDir();

    if (!CefInitialize(main_args, settings, app, nullptr)) {
        return 1;
    }

    CefRunMessageLoop();
    CefShutdown();
    return 0;
}

#else

int main(int argc, char **argv) {
    shrike::platform::ConfigureProcess();

    CefMainArgs main_args(argc, argv);
    CefRefPtr<shrike::ShrikeApp> app(new shrike::ShrikeApp());

    const int exit_code = CefExecuteProcess(main_args, app, nullptr);
    if (exit_code >= 0) {
        return exit_code;
    }

    CefSettings settings;
    settings.no_sandbox = true;
    settings.multi_threaded_message_loop = false;
    settings.log_severity = LOGSEVERITY_WARNING;
    CefString(&settings.user_agent_product) = "Shrike/" SHRIKE_VERSION;
    CefString(&settings.root_cache_path) = shrike::platform::UserDataDir();

    if (!CefInitialize(main_args, settings, app, nullptr)) {
        return 1;
    }

    CefRunMessageLoop();
    CefShutdown();
    return 0;
}

#endif
