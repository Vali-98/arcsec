add_executable(ArcsecClient WIN32
    app.cpp
    platform/text.cpp
    platform/process.cpp
    platform/json.cpp
    platform/instance.cpp
    platform/tray.cpp
    model/settings.cpp
    services/files.cpp
    services/desktop.cpp
    services/direct_transfers.cpp
    services/drop_target.cpp
    services/transfer_manifest.cpp
    services/drag_cache.cpp
    services/remote_stream.cpp
    services/virtual_data.cpp
    services/drag_worker.cpp
    services/mac_export.cpp
    services/window_catalog.cpp
    services/switcher.cpp
    ui/canvas.cpp
    ui/dark_choice.cpp
    ui/launcher.cpp
    ui/launcher_view.cpp
    ui/launcher_fields.cpp
    ui/launcher_session.cpp
    ui/launcher_messages.cpp
    ui/launcher_files.cpp
    ui/launcher_integrations.cpp
    ui/performance_view.cpp
    ui/stream_view.cpp
    ui/panel_window.cpp
    ui/notifications.cpp
    ui/latency_badge.cpp
    ui/switcher_view.cpp
    "${CMAKE_BINARY_DIR}/app.rc"
    ../src/app.manifest)
target_link_libraries(ArcsecClient PRIVATE ArcsecEngine d2d1 dwrite windowscodecs dwmapi comdlg32 advapi32 uxtheme windowsapp urlmon oleaut32)
target_include_directories(ArcsecClient PRIVATE . ../src)
if(ARCSEC_DEVELOPMENT_UI)
    target_compile_definitions(ArcsecClient PRIVATE ARCSEC_DEVELOPMENT_UI=1)
endif()
add_dependencies(ArcsecClient ArcsecIcons)
set_target_properties(ArcsecClient PROPERTIES RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_SOURCE_DIR}/../build/client")
