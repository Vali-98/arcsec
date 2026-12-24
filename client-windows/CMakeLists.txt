cmake_minimum_required(VERSION 3.24)
project(ArcsecClient LANGUAGES CXX RC)
set(ARCSEC_ICON "${CMAKE_CURRENT_SOURCE_DIR}/../build/assets/arcsec.ico")
configure_file(src/app.rc.in "${CMAKE_CURRENT_BINARY_DIR}/app.rc" @ONLY)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_executable(ArcsecClient WIN32
    "${CMAKE_CURRENT_BINARY_DIR}/app.rc"
    src/app.cpp
    src/input/file_drop_receiver.cpp
    src/app.manifest
    src/ui/profile.cpp
    src/security/device_token.cpp
    src/security/secrets_env.cpp
    src/session/options.cpp
    src/session/utilities.cpp
    src/session/files_proxy.cpp
    src/audio/audio_player.cpp
    src/video/video_player.cpp
    src/video/frame_presenter.cpp
    src/video/renderer.cpp
    src/transport/connection.cpp
    src/transport/tls_channel.cpp
    src/transport/host_status.cpp
    src/input/input_sender.cpp
    src/input/cursor_display.cpp
    src/input/input_controller.cpp
    src/input/keyboard_map.cpp)
target_compile_features(ArcsecClient PRIVATE cxx_std_20)
target_compile_definitions(ArcsecClient PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(ArcsecClient PRIVATE /W4 /EHsc /utf-8)
target_link_options(ArcsecClient PRIVATE /ENTRY:mainCRTStartup)
set_target_properties(ArcsecClient PROPERTIES OUTPUT_NAME ArcsecStream)
target_link_libraries(ArcsecClient PRIVATE mfplat mf mfuuid wmcodecdspuuid d3d11 dxgi dxguid ole32 ws2_32 user32 gdi32 shell32 comctl32 secur32 crypt32 bcrypt)
include(CTest)
if(BUILD_TESTING)
    add_executable(ArcsecCursorTests tests/cursor_tests.cpp src/input/cursor_display.cpp)
    target_compile_features(ArcsecCursorTests PRIVATE cxx_std_20)
    target_compile_definitions(ArcsecCursorTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(ArcsecCursorTests PRIVATE /W4 /EHsc /utf-8)
    target_link_libraries(ArcsecCursorTests PRIVATE user32 gdi32)
    add_test(NAME ArcsecCursorTests COMMAND ArcsecCursorTests)
    add_executable(ArcsecCoreTests tests/core_tests.cpp src/input/keyboard_map.cpp src/input/input_sender.cpp src/transport/connection.cpp src/transport/tls_channel.cpp src/transport/host_status.cpp)
    target_compile_features(ArcsecCoreTests PRIVATE cxx_std_20)
    target_compile_definitions(ArcsecCoreTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(ArcsecCoreTests PRIVATE /W4 /EHsc /utf-8)
    target_link_libraries(ArcsecCoreTests PRIVATE ws2_32 secur32 crypt32 bcrypt)
    add_test(NAME ArcsecCoreTests COMMAND ArcsecCoreTests)
    add_executable(ArcsecSecretsTests tests/secrets_tests.cpp src/security/secrets_env.cpp src/security/device_token.cpp src/ui/profile.cpp)
    target_compile_features(ArcsecSecretsTests PRIVATE cxx_std_20)
    target_compile_definitions(ArcsecSecretsTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(ArcsecSecretsTests PRIVATE /W4 /EHsc /utf-8)
    target_link_libraries(ArcsecSecretsTests PRIVATE user32 gdi32 crypt32 bcrypt)
    add_test(NAME ArcsecSecretsTests COMMAND ArcsecSecretsTests)
endif()
