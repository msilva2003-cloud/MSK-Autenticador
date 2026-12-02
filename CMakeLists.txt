cmake_minimum_required(VERSION 3.24)
project("MSK Authenticator" VERSION 0.1.14 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
set(ZXING_READERS ON CACHE BOOL "" FORCE)
set(ZXING_WRITERS ON CACHE BOOL "" FORCE)
set(ZXING_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ZXING_TESTS OFF CACHE BOOL "" FORCE)
set(ZXING_PYTHON_MODULE OFF CACHE BOOL "" FORCE)
set(ZXING_C_API OFF CACHE BOOL "" FORCE)
FetchContent_Declare(zxing
  GIT_REPOSITORY https://github.com/zxing-cpp/zxing-cpp.git
  GIT_TAG 287c85df6f961c8efbfb5ffd736cd9457b8b890e
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(zxing)

configure_file(src/app.rc.in "${CMAKE_CURRENT_BINARY_DIR}/app.rc" @ONLY)

add_executable(MSKAuthenticator WIN32
  "${CMAKE_CURRENT_BINARY_DIR}/app.rc"
  src/main.cpp
  src/right_sidebar.cpp
  src/right_sidebar.h
  src/clipboard_import.cpp
  src/clipboard_import.h
  src/access.cpp
  src/access.h
  src/ui_dialog.cpp
  src/ui_dialog.h
  src/authenticator.cpp
  src/authenticator.h
  src/update.cpp
  src/update.h
  src/qr_export.cpp
  src/qr_export.h
  src/camera.cpp
  src/camera.h)
target_compile_definitions(MSKAuthenticator PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(MSKAuthenticator PRIVATE /W4 /permissive- /sdl /guard:cf /utf-8)
target_link_options(MSKAuthenticator PRIVATE /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA /GUARD:CF)
target_link_libraries(MSKAuthenticator PRIVATE ZXing::ZXing
  bcrypt crypt32 windowscodecs ole32 comdlg32 shell32 advapi32 gdiplus dwmapi winhttp mf mfplat mfreadwrite mfuuid)

option(MSK_BUILD_TESTS "Build isolated QR import regression tests" OFF)
if(MSK_BUILD_TESTS)
  enable_testing()
  add_executable(ClipboardQrTests tests/clipboard_qr_tests.cpp src/authenticator.cpp src/clipboard_import.cpp)
  target_include_directories(ClipboardQrTests PRIVATE src)
  target_compile_definitions(ClipboardQrTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(ClipboardQrTests PRIVATE /W4 /permissive- /utf-8)
  target_link_libraries(ClipboardQrTests PRIVATE ZXing::ZXing bcrypt crypt32 windowscodecs ole32 shell32 gdi32)
  add_test(NAME ClipboardQrTests COMMAND ClipboardQrTests)
  add_executable(QrCopyTests tests/qr_copy_tests.cpp src/authenticator.cpp)
  target_include_directories(QrCopyTests PRIVATE src)
  target_compile_definitions(QrCopyTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(QrCopyTests PRIVATE /W4 /permissive- /utf-8)
  target_link_libraries(QrCopyTests PRIVATE ZXing::ZXing bcrypt crypt32 windowscodecs ole32 shell32 gdi32)
  add_test(NAME QrCopyTests COMMAND QrCopyTests)
  add_executable(UiDialogTests tests/ui_dialog_tests.cpp src/ui_dialog.cpp "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
  target_include_directories(UiDialogTests PRIVATE src)
  target_compile_definitions(UiDialogTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(UiDialogTests PRIVATE /W4 /permissive- /utf-8)
  target_link_libraries(UiDialogTests PRIVATE gdiplus dwmapi ole32)
  add_test(NAME UiDialogTests COMMAND UiDialogTests)
  add_executable(SidebarTests tests/sidebar_tests.cpp src/right_sidebar.cpp)
  target_include_directories(SidebarTests PRIVATE src)
  target_compile_definitions(SidebarTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(SidebarTests PRIVATE /W4 /permissive- /utf-8)
  target_link_libraries(SidebarTests PRIVATE shell32 advapi32)
  add_test(NAME SidebarTests COMMAND SidebarTests)
  set_tests_properties(SidebarTests PROPERTIES RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
  add_executable(CompactLayoutTests tests/compact_layout_tests.cpp src/right_sidebar.cpp
    src/authenticator.cpp src/clipboard_import.cpp src/access.cpp src/ui_dialog.cpp src/update.cpp
    src/qr_export.cpp src/camera.cpp "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
  target_include_directories(CompactLayoutTests PRIVATE src)
  target_compile_definitions(CompactLayoutTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(CompactLayoutTests PRIVATE /W4 /permissive- /utf-8)
  target_link_libraries(CompactLayoutTests PRIVATE ZXing::ZXing bcrypt crypt32 windowscodecs ole32
    comdlg32 shell32 advapi32 gdiplus dwmapi winhttp mf mfplat mfreadwrite mfuuid)
  add_test(NAME CompactLayoutTests COMMAND CompactLayoutTests)
endif()
