cmake_minimum_required(VERSION 3.24)
# 正式版本在构建前注入；开发版仅保留系统资源所需的数字占位。
set(RHINE_VERSION
    "0.0.0"
    CACHE STRING "Application release version")
option(RHINE_RELEASE_BUILD "Build a versioned public release" OFF)
if(NOT RHINE_VERSION MATCHES "^(0|[1-9][0-9]*)[.](0|[1-9][0-9]*)[.](0|[1-9][0-9]*)$")
    message(FATAL_ERROR "RHINE_VERSION must use major.minor.patch")
endif()
project(
    RhineMusicDatabase
    VERSION ${RHINE_VERSION}
    # C is required by the vendored glslang/SPIRV-Tools that compiles the FidelityFX shader permutations at
    # build time.
    LANGUAGES CXX C)
set(RHINE_APPLICATION_ID "rhine.music.database")
# 移动端（iOS / Android）共用一个判定：两者都没有独立的播放服务进程、都不构建桌面回归。 平台专有的差异（框架、包格式、入口）仍在下面对应分支里单独处理。
if(ANDROID OR IOS)
    set(RHINE_MOBILE_PLATFORM TRUE)
else()
    set(RHINE_MOBILE_PLATFORM FALSE)
endif()
find_package(Git QUIET)
set(RHINE_COMMIT_SHA "unknown")
set(RHINE_COMMIT_TITLE "未知提交")
if(GIT_FOUND)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" log -1 --format=%h --abbrev=12
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE commitSha
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -c i18n.logOutputEncoding=UTF-8 log -1 --format=%s
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE commitTitle
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET ENCODING UTF-8)
    if(commitSha AND commitTitle)
        set(RHINE_COMMIT_SHA "${commitSha}")
        set(RHINE_COMMIT_TITLE "${commitTitle}")
    endif()
endif()
# 提交标题可能包含引号和反斜杠，写入生成头文件前先转义 C++ 字符串。
string(REPLACE "\\" "\\\\" RHINE_COMMIT_TITLE "${RHINE_COMMIT_TITLE}")
string(REPLACE "\"" "\\\"" RHINE_COMMIT_TITLE "${RHINE_COMMIT_TITLE}")
configure_file(Qt/BuildIdentity.h.in "${CMAKE_CURRENT_BINARY_DIR}/BuildIdentity.h" @ONLY)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(
    Qt6 6.12 REQUIRED
    COMPONENTS Core
               Gui
               Qml
               Quick
               Network
               Concurrent
               ShaderTools
               Multimedia)
if(NOT TARGET Qt6::GuiPrivate)
    find_package(Qt6GuiPrivate REQUIRED)
endif()
if(NOT TARGET Qt6::MultimediaPrivate)
    find_package(Qt6MultimediaPrivate REQUIRED)
endif()
option(RHINE_ENABLE_SQL_CACHE "Enable the QSQLITE disk cache when available" ON)
if(RHINE_ENABLE_SQL_CACHE)
    find_package(Qt6Sql 6.12 QUIET)
endif()
set(RHINE_SQL_CACHE OFF)
if(RHINE_ENABLE_SQL_CACHE AND TARGET Qt6::Sql AND TARGET Qt6::QSQLiteDriverPlugin)
    set(RHINE_SQL_CACHE ON)
endif()
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)
# 标签读取
include(FetchContent)
set(BUILD_TESTING
    OFF
    CACHE BOOL "" FORCE)
set(BUILD_BINDINGS
    OFF
    CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS
    OFF
    CACHE BOOL "" FORCE)
FetchContent_Declare(
    utfcpp
    URL "${CMAKE_CURRENT_SOURCE_DIR}/vendor/utfcpp/utfcpp-4.0.6.tar.gz"
    URL_HASH SHA256=6920a6a5d6a04b9a89b2a89af7132f8acefd46e0c2a7b190350539e9213816c0)
FetchContent_MakeAvailable(utfcpp)
set(utf8cpp_INCLUDE_DIR
    "${utfcpp_SOURCE_DIR}/source"
    CACHE PATH "" FORCE)
FetchContent_Declare(
    taglib
    URL "${CMAKE_CURRENT_SOURCE_DIR}/vendor/taglib/taglib-2.1.1.tar.gz"
    URL_HASH SHA256=bd57924496a272322d6f9252502da4e620b6ab9777992e8934779ebd64babd6e)
FetchContent_MakeAvailable(taglib)
# AMD FidelityFX（FSR3 组件 + Vulkan 后端）。 SDK 目标由 RhineMusicDatabase 链接，见文件末尾的
# FidelityFX::SDK 段。
if(ANDROID)
    # FSR3 与帧生成都依赖 Vulkan/D3D12 呈现路径，而 Android 侧只烘了 GLSL ES 300 （见 qt_add_shaders），没有任何 SPIR-V 产物可以喂给
    # Vulkan。这里默认关闭， 免得把 glslang/SPIRV-Tools 与整棵 FidelityFX 源码编进 APK 却永远走不到。 显式 -DRHINE_ENABLE_FIDELITYFX=ON
    # 仍然可以覆盖（给将来的 Vulkan 端口留门）。
    set(RHINE_ENABLE_FIDELITYFX
        OFF
        CACHE BOOL "Build the vendored FidelityFX SDK (FSR3 host components and backends)")
endif()
include(cmake/FidelityFX.cmake)
# 自维护源码和锁定的二维码库构成独立应用目标。
set(RHINE_APP_SOURCES
    Qt/src/AppUpdater.cpp
    Qt/src/AppUpdater.h
    Qt/src/AudioPlayer.cpp
    Qt/src/AudioPlayer.h
    Qt/src/AudioSpectrum.cpp
    Qt/src/AudioSpectrum.h
    Qt/src/HttpAudioStream.cpp
    Qt/src/HttpAudioStream.h
    Qt/src/PlaybackDiagnostics.cpp
    Qt/src/PlaybackDiagnostics.h
    Qt/src/AppStorage.cpp
    Qt/src/AppStorage.h
    Qt/src/DiscGeometry.cpp
    Qt/src/DiscGeometry.h
    Qt/src/FrameProfiler.cpp
    Qt/src/FrameProfiler.h
    Qt/src/ProcessMetrics.cpp
    Qt/src/ProcessMetrics.h
    Qt/src/NativeCards.cpp
    Qt/src/NativeCards.h
    Qt/src/NativePicking.cpp
    Qt/src/NativePicking.h
    Qt/src/UiMotion.cpp
    Qt/src/UiMotion.h
    Qt/tests/NativeHostChecks.cpp
    Qt/tests/NativeMusicChecks.cpp
    Qt/tests/SessionChecks.cpp
    Qt/src/Icon.cpp
    Qt/src/main.cpp
    Qt/src/PlaybackConnection.cpp
    Qt/src/PlaybackConnection.h
    Qt/src/Host.cpp
    Qt/src/Host.h
    Qt/src/MusicApi.cpp
    Qt/src/MusicApi.h
    Qt/src/ProviderRegistry.cpp
    Qt/src/ProviderRegistry.h
    Qt/src/HostPlugins.cpp
    Qt/src/PluginInstaller.cpp
    Qt/src/PluginInstaller.h
    Qt/src/CommentsController.cpp
    Qt/src/CommentsController.h
    Qt/src/LyricsController.cpp
    Qt/src/LyricsController.h
    Qt/src/MusicSession.cpp
    Qt/src/MusicPlayer.cpp
    Qt/src/MusicPlayer.h
    Qt/src/PlaybackQueue.cpp
    Qt/src/PlaybackQueue.h
    Qt/src/storage/StorageCoordinator.cpp
    Qt/src/storage/StorageCoordinator.h
    Qt/src/storage/CacheManager.cpp
    Qt/src/storage/CacheManager.h
    Qt/src/storage/CacheDatabase.cpp
    Qt/src/storage/CacheDatabase.h
    Qt/src/storage/RenderCacheStorage.cpp
    Qt/src/storage/RenderCacheStorage.h
    Qt/src/MusicData.cpp
    Qt/src/MusicData.h
    Qt/src/LocalMusicLibrary.cpp
    Qt/src/LocalMusicLibrary.h
    Qt/src/LocalCollections.cpp
    Qt/src/LocalCollections.h
    Qt/src/MusicLocal.cpp
    Qt/src/MusicSiren.cpp
    Qt/src/NativeHudLocal.cpp
    Qt/src/MusicLibrary.cpp
    Qt/src/MusicLibrary.h
    Qt/src/NativeHud.h
    Qt/src/ResponsiveHudCanvas.cpp
    Qt/src/ResponsiveHudCanvas.h
    Qt/src/ResponsiveLyrics.cpp
    Qt/src/ResponsiveComments.cpp
    Qt/src/ResponsiveHudPages.cpp
    Qt/src/ResponsiveHudContent.cpp
    Qt/src/ResponsiveHudContent.h
    Qt/src/ResponsiveHudLayout.cpp
    Qt/src/ResponsiveHudLayout.h
    Qt/src/NativeHud.cpp
    Qt/src/NativeHudController.cpp
    Qt/src/UiSoundFeedback.cpp
    Qt/src/UiSoundFeedback.h
    Qt/src/NativeHudMusic.cpp
    Qt/src/NativeHudInput.cpp
    Qt/src/NativeHudDetail.cpp
    Qt/src/NativeHudComments.cpp
    Qt/src/SongDetailCard.cpp
    Qt/src/CollectionDetailCard.cpp
    Qt/src/NativeHudPlayer.cpp
    Qt/src/PlayerBar.h
    Qt/src/PlaybackQueueCard.h
    Qt/src/PlaybackQueueCard.cpp
    Qt/src/PlayerBar.cpp
    Qt/src/NativeHudLibrary.cpp
    Qt/src/NativeHudSearch.cpp
    Qt/src/NativeHudDiscover.cpp
    Qt/src/SettingsSchema.cpp
    Qt/src/SettingsSchema.h
    Qt/src/SettingsCard.cpp
    Qt/src/SettingsCard.h
    Qt/src/NativeHudSettings.cpp
    Qt/src/NativeHudDesktopLyrics.cpp
    Qt/src/DesktopLyricsLayout.cpp
    Qt/src/DesktopLyricsLayout.h
    Qt/src/DesktopLyricsAppearance.cpp
    Qt/src/DesktopLyricsAppearance.h
    Qt/src/DesktopLyricsSettingsPage.cpp
    Qt/src/DesktopLyricsSettingsPage.h
    Qt/src/GlobalShortcuts.cpp
    Qt/src/GlobalShortcuts.h
    Qt/src/NativeHudShortcuts.cpp
    Qt/src/HudScroll.h
    Qt/src/DiscoverMusicCard.cpp
    Qt/src/DiscoverArtwork.cpp
    Qt/src/NativeHudModal.cpp
    Qt/src/NativeHudBoot.cpp
    Qt/src/SceneTypes.h
    Qt/src/SceneAppearance.h
    Qt/src/SceneAppearance.cpp
    Qt/src/NativeApplication.h
    Qt/src/NativeApplication.cpp
    Qt/src/NativeScene.h
    Qt/src/NativeScene.cpp
    Qt/src/NativeSceneUpdate.cpp
    Qt/src/NativeSceneCamera.cpp
    Qt/src/NativeSceneFrame.cpp
    Qt/src/NativeSceneInput.cpp
    Qt/src/NativeViewer.h
    Qt/src/NativeViewer.cpp
    Qt/src/SceneMath.h
    Qt/src/SceneMath.cpp
    Qt/src/SceneDrag.h
    Qt/src/SceneDrag.cpp
    Qt/src/SceneMotion.h
    Qt/src/SceneMotion.cpp
    Qt/src/BootTimeline.cpp
    Qt/src/MusicDirectory.cpp
    Qt/src/MusicAccount.cpp
    Qt/src/MusicMutation.cpp
    Qt/src/MusicDiscover.cpp
    Qt/src/MusicDiscover.h
    Qt/src/Platform.cpp
    Qt/src/Engine.cpp
    Qt/src/Engine.h
    Qt/src/DeferredWindowTransition.cpp
    Qt/src/DeferredWindowTransition.h
    Qt/src/Hud.cpp
    Qt/src/Hud.h
    Qt/src/LyricsBackdrop.cpp
    Qt/src/LyricsBackdrop.h
    Qt/src/RhiScene.cpp
    Qt/src/RhiScene.h
    Qt/src/render/MotionPass.cpp
    Qt/src/render/MotionPass.h
    Qt/src/render/RenderModePolicy.h
    Qt/src/render/ScenePostProcess.cpp
    Qt/src/render/ScenePostProcess.h
    Qt/src/fsr/Fsr3Backend.cpp
    Qt/src/fsr/Fsr3Backend.h
    Qt/src/render/SceneLayerHost.cpp
    Qt/src/render/SceneLayerHost.h
    Qt/src/render/PresentationWindow.cpp
    Qt/src/render/PresentationWindow.h
    Qt/src/fg/FgBackend.cpp
    Qt/src/fg/FgBackend.h
    Qt/src/fg/FgConfig.h
    Qt/src/render/PresentationBackend.h
    Qt/src/render/RhiPresentationBackend.cpp
    Qt/src/render/PresentationShell.cpp
    Qt/src/render/PresentationShell.h
    Qt/src/Glyphs.cpp
    Qt/src/Glyphs.h
    vendor/qrcodegen/qrcodegen.cpp)
list(TRANSFORM RHINE_APP_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
# PCM output is shared by the playback service and hardware-independent regressions.
add_library(
    RhineAudioOutput STATIC Qt/src/AudioOutputFormat.cpp Qt/src/AudioOutputFormat.h Qt/src/AudioResampler.cpp
                            Qt/src/AudioResampler.h Qt/src/AudioPcmOutput.cpp Qt/src/AudioPcmOutput.h)
target_include_directories(RhineAudioOutput PUBLIC Qt/src)
target_link_libraries(RhineAudioOutput PUBLIC Qt6::Core Qt6::Multimedia)
# 原生业务和场景由应用与独立回归共用，测试不需要复制整套源码目标。 FSR 与 FG 后端只被渲染器使用，跟 RhiScene 一起留在应用目标里，避免把 FidelityFX 与 Vulkan
# 链接进每个回归测试。过滤条件必须同时覆盖 /fsr/ 与 /fg/：这两处的实现依赖 Qt6::Quick 与 GuiPrivate，而 RhineCore 只链
# Core/Gui/Network/Concurrent/Multimedia。
set(RHINE_CORE_SOURCES ${RHINE_APP_SOURCES})
list(FILTER RHINE_CORE_SOURCES EXCLUDE REGEX
     "/(main|Engine|Icon|RhiScene|Hud|LyricsBackdrop|FrameProfiler)\\.(cpp|h)$|/tests/|/fsr/|/fg/|/render/")
list(REMOVE_ITEM RHINE_APP_SOURCES ${RHINE_CORE_SOURCES})
# 场景、字形、资料库与 HUD 由主应用目标直接链接。
set(RHINE_SYSTEM_CORE RhineCore)
add_library(RhineCore STATIC ${RHINE_CORE_SOURCES})
target_include_directories(
    RhineCore
    PUBLIC Qt/src
    PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" vendor/qrcodegen "${taglib_SOURCE_DIR}/taglib"
            "${taglib_SOURCE_DIR}/taglib/toolkit" "${taglib_BINARY_DIR}")
target_compile_definitions(
    RhineCore PUBLIC RHINE_APPLICATION_ID="${RHINE_APPLICATION_ID}" RHINE_VERSION="${PROJECT_VERSION}"
                     RHINE_RELEASE_BUILD=$<BOOL:${RHINE_RELEASE_BUILD}>)
target_link_libraries(
    RhineCore
    PUBLIC RhineAudioOutput Qt6::Core Qt6::Gui Qt6::Network Qt6::Concurrent Qt6::Multimedia
    PRIVATE Qt6::MultimediaPrivate tag)
target_compile_definitions(${RHINE_SYSTEM_CORE} PUBLIC RHINE_SQL_CACHE=$<BOOL:${RHINE_SQL_CACHE}>)
if(RHINE_SQL_CACHE)
    target_link_libraries(${RHINE_SYSTEM_CORE} PRIVATE Qt6::Sql)
endif()
add_subdirectory(Qt)
target_link_libraries(RhineMusicDatabase PRIVATE RhineCore)
# 体积优化：随包的 97 个库都是 Qt 与发行版的 strip 二进制，编译参数无从下手，能自定义的只有这两个 目标。Release 开 LTO，让链接期做跨翻译单元内联与死代码消除。 刻意不加
# -fvisibility=hidden：可执行文件本来就不导出符号，省不到 50 KB，却可能挡住 dlsym 一类的自省路径，收益与风险倒挂。
#
# LTO 要三样东西同时在位：编译器插件（GCC 的 liblto_plugin.so）、带插件的归档器 （gcc-ar/gcc-ranlib——RhineCore 是静态库，CMake
# 建库时会强制换成这两个），以及能加载插件的 链接器。缺任一项 check_ipo_supported 只返回 NO，产物悄悄大 1.5 MB 而构建照常成功，因此这里
# 默认打警告把降级暴露出来；RHINE_REQUIRE_LTO=1 把它升级为配置期错误，CI 的 Linux 任务用这个开关。
set(RHINE_REQUIRE_LTO OFF)
if(DEFINED ENV{RHINE_REQUIRE_LTO} AND "$ENV{RHINE_REQUIRE_LTO}" MATCHES
                                      "^(1|[Oo][Nn]|[Tt][Rr][Uu][Ee]|[Yy][Ee][Ss])$")
    set(RHINE_REQUIRE_LTO ON)
endif()
include(CheckIPOSupported)
check_ipo_supported(
    RESULT RHINE_IPO_SUPPORTED
    OUTPUT RHINE_IPO_ERROR
    LANGUAGES CXX)
if(RHINE_IPO_SUPPORTED)
    set_target_properties(RhineCore RhineMusicDatabase PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    message(STATUS "IPO/LTO enabled for Release (${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION})")
elseif(RHINE_REQUIRE_LTO)
    message(
        FATAL_ERROR
            "RHINE_REQUIRE_LTO is set but IPO/LTO is unavailable.\n"
            "Install a plugin-capable toolchain (GCC: gcc/g++/binutils provide liblto_plugin.so and"
            " gcc-ar), or unset RHINE_REQUIRE_LTO to accept a larger Release binary.\n${RHINE_IPO_ERROR}")
else()
    message(WARNING "IPO/LTO unavailable, Release builds are not optimized across translation units"
                    " (expect ~1.5 MB larger binaries).\n${RHINE_IPO_ERROR}")
endif()
# Linux 再按函数/数据切段，配合 --gc-sections 回收主程序里真正到不了的部分。
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_compile_options(RhineCore PRIVATE -ffunction-sections -fdata-sections)
    target_compile_options(RhineMusicDatabase PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(RhineMusicDatabase PRIVATE -Wl,--gc-sections)
endif()
# FSR 只挂在应用目标上：设置页要按编译期能力置灰，所以把可用性也传成宏。 FSR1 是纯着色器（EASU+RCAS），任何后端都能用；FSR3 需要 Vulkan 或 D3D12。
if(TARGET FidelityFX::SDK)
    target_link_libraries(RhineMusicDatabase PRIVATE FidelityFX::SDK)
endif()
if(RHINE_FFX_VK_AVAILABLE AND RHINE_FFX_SHADER_BLOBS_AVAILABLE)
    target_compile_definitions(RhineMusicDatabase PRIVATE RHINE_FSR3_VULKAN=1)
    # 设置页编在 RhineCore 里，只凭"后端名"猜不出构建是否真编进了 FSR3：同一个后端 在不同构建配置下可能可用也可能不可用。把能力宏一并传给 RhineCore，让置灰逻辑
    # 按实际编译结果判断。这里只传宏，不链接 FidelityFX。
    target_compile_definitions(RhineCore PRIVATE RHINE_FSR3_VULKAN=1)
    # 保持 Vulkan 呈现原有的构建门控，只把设备/交换链操作移入适配器。
    target_compile_definitions(RhineMusicDatabase PRIVATE RHINE_VULKAN_PRESENTATION=1)
    target_sources(RhineMusicDatabase PRIVATE Qt/src/fg/VulkanPresenter.cpp Qt/src/fg/VulkanPresenter.h
                                              Qt/src/render/VulkanPresentationBackend.cpp)
endif()
set_source_files_properties(Qt/qml/Main.qml TARGET_DIRECTORY RhineMusicDatabase PROPERTIES QT_RESOURCE_ALIAS
                                                                                           Main.qml)
target_include_directories(RhineMusicDatabase PRIVATE vendor/qrcodegen Qt/src)
qt_add_resources(
    RhineMusicDatabase
    "rhine_animation"
    PREFIX
    "/animation"
    BASE
    "Assets/animation"
    FILES
    Assets/animation/boot-tracks.json)
qt_add_resources(
    RhineMusicDatabase
    "rhine_icons"
    PREFIX
    "/icons"
    BASE
    "Assets/icons"
    FILES
    Assets/icons/icon-16.png
    Assets/icons/icon-32.png
    Assets/icons/icon-64.png
    Assets/icons/icon-128.png
    Assets/icons/icon-256.png
    Assets/icons/icon-512.png
    Assets/icons/icon-1024.png
    Assets/icons/menubar-infinity.png
    Assets/icons/menubar-infinity.svg)
# 着色器按原通道顺序打包，所有后端使用同一份公式。 GLSL 130 兼容软件 OpenGL，其他后端仍保留原有版本。
qt_add_shaders(
    RhineMusicDatabase
    "rhine_shaders"
    PREFIX
    "/shaders"
    BASE
    "Qt/shaders"
    GLSL
    "130,150,300es"
    HLSL
    50
    MSL
    12
    FILES
    Qt/shaders/quad.vert
    Qt/shaders/copyColor.frag
    Qt/shaders/lyricsBackdrop.vert
    Qt/shaders/lyricsBackdrop.frag
    Qt/shaders/aaFragment.frag
    Qt/shaders/taa.frag
    Qt/shaders/motion.vert
    Qt/shaders/velocity.frag
    Qt/shaders/fsr1_easu.frag
    Qt/shaders/fsr1_rcas.frag
    Qt/shaders/fgComposite.vert
    Qt/shaders/fgComposite.frag)
# 唯一场景的烘焙材质与最终合成着色器
set(RHINE_OPTICAL_SHADER_DEFINES)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND RHINE_OPTICAL_SHADER_DEFINES RHINE_SINGLE_PASS_MOTION=1)
endif()
# Android 合成层轻量化：最终合成的 3x3 二项柔化在采样半径 k==1 时折叠成四次半纹素 双线性采样（9 -> 4 次纹理读取）。DEFINES 是 CMake 配置期参数，Android 与桌面/iOS
# 是 各自独立的构建树，因此这个宏只会进入 Android 的 qsb 烘焙，其它平台的着色器产物 与改动前逐字节相同，无需另起 /opticalMobile 变体、也不用在运行期切换 qrc 路径。 关掉只需
# -DRHINE_ANDROID_QUAD_FOLD=OFF 重新配置（不改源码、不动其它平台）。
if(ANDROID)
    option(RHINE_ANDROID_QUAD_FOLD "Fold the 3x3 final blur into four bilinear taps on Android" ON)
    if(RHINE_ANDROID_QUAD_FOLD)
        list(APPEND RHINE_OPTICAL_SHADER_DEFINES RHINE_OPTICAL_QUAD_FOLD=1)
    endif()
    # 法线响应在 Android 上烘焙成 8 位 UNORM（RHINE_BAKE_NORMAL_RGBA8=1），逐像素带宽 减半——夜间要采两次，等于每片元省 8 B。着色器解码由运行时
    # Globals.normalParams 决定，不再依赖这个宏；option/define 保留为 Android 构建标记。
    option(RHINE_ANDROID_NORMAL_RGBA8 "Bake the normal response atlas as RGBA8 on Android" ON)
    if(RHINE_ANDROID_NORMAL_RGBA8)
        list(APPEND RHINE_OPTICAL_SHADER_DEFINES RHINE_NORMAL_RGBA8=1)
    endif()
endif()
# E05a：紧凑实例（80 字节）的第二套着色器烘焙放在独立子目录： qt_add_shaders 把 .qsb 写到当前二进制目录的 .qsb/ 下，同一目录对同一份源码烘两次会撞规则。
add_subdirectory(Qt/shaders/compact)
qt_add_shaders(
    RhineMusicDatabase
    "rhine_enhancement_shaders"
    PREFIX
    "/optical"
    BASE
    "Qt/shaders/enhancement"
    DEFINES
    ${RHINE_OPTICAL_SHADER_DEFINES}
    GLSL
    "130,150,300es"
    HLSL
    50
    MSL
    12
    FILES
    Qt/shaders/enhancement/opticalGeometry.vert
    Qt/shaders/enhancement/opticalQuad.vert
    Qt/shaders/enhancement/opticalSurface.frag
    Qt/shaders/enhancement/opticalFinalFragment.frag
    Qt/shaders/enhancement/opticalWarp.frag
    Qt/shaders/enhancement/opticalWarpEarly.frag
    Qt/shaders/enhancement/opticalWarpLate.frag
    Qt/shaders/enhancement/opticalWarpDebug.frag
    Qt/shaders/enhancement/opticalSurfaceNoMrt.frag)

target_compile_definitions(RhineMusicDatabase PRIVATE RHINE_APPLICATION_ID="${RHINE_APPLICATION_ID}"
                                                      $<$<CONFIG:Debug>:QT_QML_DEBUG>)
target_link_libraries(
    RhineMusicDatabase
    PRIVATE Qt6::Core
            Qt6::Gui
            Qt6::GuiPrivate
            Qt6::Qml
            Qt6::Quick
            Qt6::Network
            Qt6::Concurrent
            Qt6::Multimedia)
if(ANDROID)
    # 平台源码、Node 运行时、包元数据与内嵌资源都在 Qt/Android.cmake 里装配。 放在 APPLE/UNIX 之前：Android 同时满足 UNIX，走错分支会把
    # PlatformLinux.cpp 编进来（它按桌面目录查找 orpheus:// 处理器）。
    include(Qt/Android.cmake)
    # 段错误诊断链的 logd 通道：liblog 的写路径无内存分配，崩溃处理器内可用。
    target_link_libraries(RhineMusicDatabase PRIVATE log)
elseif(APPLE)
    message(FATAL_ERROR "macOS desktop Qt builds are no longer supported")
elseif(UNIX)
    message(FATAL_ERROR "Linux desktop Qt builds are no longer supported")
else()
    message(FATAL_ERROR "Only Android Qt builds are supported")
endif()
if(ANDROID AND RHINE_FLUTTER_HOST_ONLY)
    # Qt 6.12 的 finalizer 在根目录执行，但 _qt_internal_expose_android_package_source_dir_to_ide
    # 会把包源目录相对 target SOURCE_DIR（Qt/）求成 `android/...`；这个相对路径从根目录
    # 解析不到（根下 android/ 是 Flutter 工程），generate 阶段直接报
    # "Cannot find source file: android/AndroidManifest.xml"。
    # 该函数只把 Android 包源文件挂到 IDE target，不参与 androiddeployqt；这里用绝对路径重写。
    function(_qt_internal_expose_android_package_source_dir_to_ide target)
        get_target_property(android_package_source_dir ${target} QT_ANDROID_PACKAGE_SOURCE_DIR)
        if(NOT android_package_source_dir OR NOT EXISTS "${android_package_source_dir}")
            return()
        endif()
        file(GLOB_RECURSE android_package_sources ABSOLUTE "${android_package_source_dir}/*")
        foreach(android_package_source IN LISTS android_package_sources)
            _qt_internal_expose_source_file_to_ide(${target} "${android_package_source}")
        endforeach()
    endfunction()
endif()
qt_finalize_executable(RhineMusicDatabase)
# Android（FLUTTER-ONLY-ANDROID-20261117）：Android 包只由 Flutter 工程产出，Qt 侧只编 native。
# RHINE_FLUTTER_HOST_ONLY=ON 时终结器仍会建出 ${target}_make_apk / _make_aab 等打包 target，
# 这里给它们挂必定失败的依赖——native 目标照常构建，纯 Qt 打包 target 直接停（见 Qt/Android.cmake）。
if(ANDROID AND RHINE_FLUTTER_HOST_ONLY)
    rhine_android_forbid_pure_qt_package_targets()
endif()
# Android 只构建正式应用目标，不再装配任何非 Android Qt 构建入口。
if(RHINE_MOBILE_PLATFORM)
    return()
endif()
