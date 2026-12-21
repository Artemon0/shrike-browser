cmake_minimum_required(VERSION 3.21)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

project(shrike_browser VERSION 1.0.6 LANGUAGES C CXX)

if(WIN32)
  set(SHRIKE_PLATFORM "windows")
elseif(UNIX AND NOT APPLE)
  set(SHRIKE_PLATFORM "linux")
else()
  message(FATAL_ERROR "Shrike Browser supports Windows and Linux only.")
endif()

# Detect clang-cl and set appropriate flags
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
  message(STATUS "Using clang-cl compiler")
  set(SHRIKE_USE_CLANG_CL 1)
endif()

set(CEF_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/cef" CACHE PATH "Path to CEF binary distribution")
if(NOT EXISTS "${CEF_ROOT}/cmake/FindCEF.cmake")
  message(FATAL_ERROR "CEF SDK not found at ${CEF_ROOT}. Run scripts/setup-cef.ps1 (Windows) or scripts/setup-cef.sh (Linux) first.")
endif()

set(SHRIKE_ADGUARD_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/adguard/filters" CACHE PATH "Path to the bundled AdGuard filter lists")
if(NOT EXISTS "${SHRIKE_ADGUARD_DIR}" OR EXISTS "${SHRIKE_ADGUARD_DIR}/manifest.json")
  set(SHRIKE_ADGUARD_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/adguard/filters" CACHE PATH "Path to the bundled AdGuard filter lists" FORCE)
endif()
if(NOT EXISTS "${SHRIKE_ADGUARD_DIR}")
  message(FATAL_ERROR "AdGuard filter lists not found at ${SHRIKE_ADGUARD_DIR}. Run scripts/setup-adguard.ps1 (Windows) or scripts/setup-adguard.sh (Linux) first.")
endif()

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CEF_ROOT}/cmake")
# Shrike runs with settings.no_sandbox = true, so the CEF sandbox libraries are
# neither required nor linked (cef_sandbox_lib is not shipped on Linux).
set(USE_SANDBOX OFF CACHE BOOL "Enable or disable use of the CEF sandbox." FORCE)
find_package(CEF REQUIRED)

# CEF's flags enable warnings-as-errors (-Werror on Linux, /WX on Windows).
# Do not let compiler warnings break the application or wrapper build.
if(WIN32)
  list(REMOVE_ITEM CEF_COMPILER_FLAGS /WX)
elseif(UNIX AND NOT APPLE)
  list(REMOVE_ITEM CEF_COMPILER_FLAGS -Werror)
endif()

# Override CEF compiler flags for clang-cl compatibility (remove /MP and other MSVC-only flags)
if(SHRIKE_USE_CLANG_CL)
  set(CEF_COMPILER_FLAGS
    /utf-8
    /W3
    /wd4100
    /wd4127
    /wd4244
    /wd4324
    /wd4481
    /wd4512
    /wd4701
    /wd4702
    /wd4996
    /Zi
    )
  set(CEF_CXX_COMPILER_FLAGS /std:c++20)
  set(CEF_COMPILER_FLAGS_DEBUG
    /MTd
    /Od
    /RTC1
    )
  set(CEF_COMPILER_FLAGS_RELEASE
    /MT
    /O2
    /Ob2
    )
  set(CEF_LINKER_FLAGS
    /MANIFEST:NO
    /LARGEADDRESSAWARE
    /STACK:0x800000
    )
  set(CEF_LINKER_FLAGS_DEBUG /DEBUG)
endif()

# Build libcef_dll_wrapper static library
add_subdirectory(${CEF_LIBCEF_DLL_WRAPPER_PATH} libcef_dll_wrapper)

set(SHRIKE_COMMON_SOURCES
  src/main.cpp
  src/adblock_engine.h
  src/adblock_engine.cpp
  src/adblock_settings.h
  src/adblock_settings.cpp
  src/shrike_app.h
  src/shrike_app.cpp
  src/shrike_request_handler.h
  src/shrike_request_handler.cpp
  src/shrike_client.h
  src/shrike_client.cpp
  src/platform/platform.h
)

if(WIN32)
  list(APPEND SHRIKE_COMMON_SOURCES
    resources/shrike.rc
    src/platform/platform_win32.cpp
  )
  add_executable(shrike WIN32 ${SHRIKE_COMMON_SOURCES})
else()
  list(APPEND SHRIKE_COMMON_SOURCES
    src/platform/platform_gtk.cpp
  )
  add_executable(shrike ${SHRIKE_COMMON_SOURCES})
endif()

SET_EXECUTABLE_TARGET_PROPERTIES(shrike)

target_compile_definitions(shrike PRIVATE SHRIKE_VERSION="${PROJECT_VERSION}")

if(MSVC)
  target_compile_options(shrike PRIVATE /utf-8)
endif()

target_include_directories(shrike PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${CEF_ROOT}"
)

if(WIN32)
  target_link_libraries(shrike PRIVATE
    debug "${CEF_LIB_DEBUG}"
    optimized "${CEF_LIB_RELEASE}"
    libcef_dll_wrapper
    ${CEF_STANDARD_LIBS}
    psapi.lib
    dwmapi.lib
    uxtheme.lib
    comctl32.lib
    propsys.lib
    shell32.lib
    ole32.lib
  )
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(GDKPIXBUF REQUIRED IMPORTED_TARGET gdk-pixbuf-2.0)
  find_package(Threads REQUIRED)

  target_link_libraries(shrike PRIVATE
    debug "${CEF_LIB_DEBUG}"
    optimized "${CEF_LIB_RELEASE}"
    libcef_dll_wrapper
    ${CEF_STANDARD_LIBS}
    PkgConfig::GDKPIXBUF
    X11
    dl
    Threads::Threads
  )

  # Make libcef.so resolvable from the directory containing the executable.
  set_target_properties(shrike PROPERTIES
    BUILD_RPATH "$ORIGIN"
    INSTALL_RPATH "$ORIGIN"
  )
endif()

# Copy CEF binaries & resources next to the executable.
COPY_FILES(shrike "${CEF_BINARY_FILES}" "${CEF_BINARY_DIR}" "$<TARGET_FILE_DIR:shrike>")
COPY_FILES(shrike "${CEF_RESOURCE_FILES}" "${CEF_RESOURCE_DIR}" "$<TARGET_FILE_DIR:shrike>")

# Copy the bundled AdGuard filter lists and app icon next to the executable.
# Remove any stale filter files first so removed/renamed lists do not linger.
add_custom_command(TARGET shrike POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E rm -rf "$<TARGET_FILE_DIR:shrike>/resources/adguard/filters"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${SHRIKE_ADGUARD_DIR}"
          "$<TARGET_FILE_DIR:shrike>/resources/adguard/filters"
  VERBATIM)
COPY_FILES(shrike "shrike.png" "${CMAKE_CURRENT_SOURCE_DIR}/resources"
           "$<TARGET_FILE_DIR:shrike>/resources")
COPY_FILES(shrike "newtab.html" "${CMAKE_CURRENT_SOURCE_DIR}/resources"
           "$<TARGET_FILE_DIR:shrike>/resources")
COPY_FILES(shrike "styles.css" "${CMAKE_CURRENT_SOURCE_DIR}/resources"
           "$<TARGET_FILE_DIR:shrike>/resources")
COPY_FILES(shrike "app.js" "${CMAKE_CURRENT_SOURCE_DIR}/resources"
           "$<TARGET_FILE_DIR:shrike>/resources")

# Install rules (used for Linux packaging).
if(UNIX)
  include(GNUInstallDirs)
  install(TARGETS shrike RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
  install(FILES resources/shrike.desktop
          DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
  install(FILES resources/shrike.png
          DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps")
  install(FILES resources/newtab.html resources/styles.css resources/app.js
          DESTINATION "${CMAKE_INSTALL_DATADIR}/shrike/resources")
  install(DIRECTORY "${SHRIKE_ADGUARD_DIR}/"
          DESTINATION "${CMAKE_INSTALL_DATADIR}/shrike/resources/adguard/filters")
endif()

PRINT_CEF_CONFIG()
