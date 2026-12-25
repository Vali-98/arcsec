cmake_minimum_required(VERSION 3.24)
project(ArcsecClient LANGUAGES CXX RC)
option(ARCSEC_DEVELOPMENT_UI "Include development graphs and diagnostics" OFF)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../shared/DatagramTransport" "${CMAKE_CURRENT_BINARY_DIR}/datagram")
set(ARCSEC_ICON "${CMAKE_CURRENT_SOURCE_DIR}/../build/assets/arcsec.ico")
configure_file(src/app.rc.in "${CMAKE_CURRENT_BINARY_DIR}/app.rc" @ONLY)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_executable(ArcsecAssets ../tools/Assets/main.cpp ../tools/Assets/svg_renderer.cpp)
target_compile_features(ArcsecAssets PRIVATE cxx_std_20)
target_compile_definitions(ArcsecAssets PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(ArcsecAssets PRIVATE /W4 /EHsc /utf-8 /MP4)
target_link_libraries(ArcsecAssets PRIVATE d2d1 d3d11 dxgi windowscodecs ole32 shlwapi)
add_custom_command(OUTPUT "${ARCSEC_ICON}" "${CMAKE_SOURCE_DIR}/../build/assets/complete.stamp"
    COMMAND $<TARGET_FILE:ArcsecAssets> "${CMAKE_SOURCE_DIR}/../assets/arcsec.svg" "${CMAKE_SOURCE_DIR}/../build/assets"
    COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_SOURCE_DIR}/../build/assets/complete.stamp"
    DEPENDS ArcsecAssets "${CMAKE_SOURCE_DIR}/../assets/arcsec.svg"
    COMMENT "Generating application icons")
add_custom_target(ArcsecIcons DEPENDS "${ARCSEC_ICON}" "${CMAKE_SOURCE_DIR}/../build/assets/complete.stamp")
add_library(ArcsecEngine STATIC
    src/app.cpp
    src/input/file_drop_receiver.cpp
    src/ui/profile.cpp
    src/security/device_token.cpp
    src/security/secrets_env.cpp
    src/session/options.cpp
    src/session/utilities.cpp
    src/session/files_proxy.cpp
    src/audio/audio_player.cpp
    src/video/video_player.cpp
    src/video/frame_presenter.cpp
    src/video/performance.cpp
    src/video/renderer.cpp
    src/transport/connection.cpp
    src/transport/datagram_link.cpp
    src/transport/tls_channel.cpp
    src/transport/host_status.cpp
    src/input/input_sender.cpp
    src/input/cursor_display.cpp
    src/input/input_controller.cpp
    src/input/keyboard_map.cpp)
target_compile_features(ArcsecEngine PUBLIC cxx_std_20)
target_compile_definitions(ArcsecEngine PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(ArcsecEngine PUBLIC /W4 /EHsc /utf-8 /MP4)
target_link_libraries(ArcsecEngine PUBLIC mfplat mf mfuuid wmcodecdspuuid d3d11 dxgi dxguid ole32 ws2_32 user32 gdi32 shell32 comctl32 secur32 crypt32 bcrypt)
target_link_libraries(ArcsecEngine PUBLIC ArcsecDatagram)
add_subdirectory(native)
include(CTest)
if(BUILD_TESTING)
    add_executable(ArcsecDatagramTests ../shared/DatagramTransport/Tests/transport_tests.cpp)
    target_link_libraries(ArcsecDatagramTests PRIVATE ArcsecDatagram)
    add_test(NAME ArcsecDatagramTests COMMAND ArcsecDatagramTests)
    add_executable(ArcsecNativeTests native/tests/native_tests.cpp native/platform/process.cpp native/platform/json.cpp native/platform/text.cpp native/services/files.cpp native/services/transfer_manifest.cpp native/services/drag_cache.cpp native/services/remote_stream.cpp native/services/virtual_data.cpp native/ui/canvas.cpp native/ui/stream_view.cpp "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
    target_sources(ArcsecNativeTests PRIVATE native/services/direct_transfers.cpp native/services/window_catalog.cpp native/ui/panel_window.cpp native/ui/notifications.cpp)
    target_include_directories(ArcsecNativeTests PRIVATE native src)
    target_link_libraries(ArcsecNativeTests PRIVATE ArcsecEngine windowsapp d2d1 dwrite windowscodecs dwmapi)
    add_dependencies(ArcsecNativeTests ArcsecIcons)
    add_test(NAME ArcsecNativeTests COMMAND ArcsecNativeTests)
    add_executable(ArcsecCursorTests tests/cursor_tests.cpp src/input/cursor_display.cpp)
    target_compile_features(ArcsecCursorTests PRIVATE cxx_std_20)
    target_compile_definitions(ArcsecCursorTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(ArcsecCursorTests PRIVATE /W4 /EHsc /utf-8)
    target_link_libraries(ArcsecCursorTests PRIVATE user32 gdi32)
    add_test(NAME ArcsecCursorTests COMMAND ArcsecCursorTests)
    add_executable(ArcsecCoreTests tests/core_tests.cpp src/input/keyboard_map.cpp src/input/input_sender.cpp src/transport/connection.cpp src/transport/datagram_link.cpp src/transport/tls_channel.cpp src/transport/host_status.cpp src/video/performance.cpp)
    target_compile_features(ArcsecCoreTests PRIVATE cxx_std_20)
    target_compile_definitions(ArcsecCoreTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(ArcsecCoreTests PRIVATE /W4 /EHsc /utf-8)
    target_link_libraries(ArcsecCoreTests PRIVATE ws2_32 secur32 crypt32 bcrypt)
    target_link_libraries(ArcsecCoreTests PRIVATE ArcsecDatagram)
    add_test(NAME ArcsecCoreTests COMMAND ArcsecCoreTests)
    add_executable(ArcsecSecretsTests tests/secrets_tests.cpp src/security/secrets_env.cpp src/security/device_token.cpp src/ui/profile.cpp)
    target_compile_features(ArcsecSecretsTests PRIVATE cxx_std_20)
    target_compile_definitions(ArcsecSecretsTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(ArcsecSecretsTests PRIVATE /W4 /EHsc /utf-8)
    target_link_libraries(ArcsecSecretsTests PRIVATE user32 gdi32 crypt32 bcrypt)
    add_test(NAME ArcsecSecretsTests COMMAND ArcsecSecretsTests)
endif()
