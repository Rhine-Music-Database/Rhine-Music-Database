# 只在 Windows 社区版启用。固定 SDK 与哈希，静态链接加载器，运行时使用系统 WebView2。
include(FetchContent)
FetchContent_Declare(
    rhine_webview2
    URL https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.3537.50/microsoft.web.webview2.1.0.3537.50.nupkg
    URL_HASH SHA256=5ea526bbd728adda0da4d31219267e96460494a427e4894c4e09d9f320f4b9aa
    DOWNLOAD_NAME webview2.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(rhine_webview2)
set(sdk "${rhine_webview2_SOURCE_DIR}/build/native")
if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "ARM64"
   OR (NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$"))
    set(loader arm64)
elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(loader x64)
else()
    set(loader x86)
endif()

set(host_dir "${CMAKE_BINARY_DIR}/MusicKitJS")
file(MAKE_DIRECTORY "${host_dir}")
configure_file("${rhine_webview2_SOURCE_DIR}/LICENSE.txt" "${host_dir}/LICENSE.txt" COPYONLY)
configure_file("${rhine_webview2_SOURCE_DIR}/NOTICE.txt" "${host_dir}/NOTICE.txt" COPYONLY)
add_custom_command(OUTPUT "${host_dir}/player.html"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${page}" "${host_dir}/player.html"
    DEPENDS "${page}" VERBATIM)
add_executable(RhineMusicWebHost WIN32 WindowsHost.cpp WindowsFrames.h "${host_dir}/player.html")
set_target_properties(RhineMusicWebHost PROPERTIES AUTOMOC OFF RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_include_directories(RhineMusicWebHost SYSTEM PRIVATE "${sdk}/include")
target_compile_definitions(RhineMusicWebHost PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(RhineMusicWebHost PRIVATE Qt6::Gui
    "${sdk}/${loader}/WebView2LoaderStatic.lib" ole32 user32 shlwapi version advapi32)
