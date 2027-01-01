# 此目录只属于 macOS 社区版。不要让其他渠道通过缓存开关引入 WebKit、网页或辅助进程。
if(NOT RHINE_DISTRIBUTION STREQUAL "community" OR NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin"
   OR RHINE_IN_PROCESS_PLAYBACK OR NOT TARGET RhinePlaybackCore)
    message(FATAL_ERROR "MusicKit JS requires the macOS community playback service")
endif()

target_sources(RhineCore PRIVATE WebMusicLogin.mm)
target_sources(RhinePlaybackCore PRIVATE
    WebResponseCache.cpp WebResponseCache.h
    WebMusic.cpp WebMusic.h WebMusicProvider.cpp WebMusicPlayback.cpp WebMusicDiagnostics.h
    WebSongInfo.h WebSongInfo.cpp WebSongLabels.h)
target_include_directories(RhinePlaybackCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(RhinePlaybackCore PUBLIC RHINE_COMMUNITY_MUSICKIT_JS=1)

find_program(RHINE_MUSIC_JS_NODE node REQUIRED)
set(page "${CMAKE_CURRENT_BINARY_DIR}/player.html")
add_custom_command(
    OUTPUT "${page}"
    COMMAND "${RHINE_MUSIC_JS_NODE}" build-page.mjs "${page}"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    DEPENDS build-page.mjs web/index.html web/bridge.mjs web/catalog.mjs web/player.mjs web/sdk.mjs
    VERBATIM)
set_source_files_properties("${page}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
add_executable(RhineMusicWebHost MACOSX_BUNDLE WebMusicHost.mm WebMusicFrame.h "${page}")
set_target_properties(
    RhineMusicWebHost
    PROPERTIES AUTOMOC OFF
               MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
               RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:RhineMusicDatabase>/../Helpers")
target_compile_options(RhineMusicWebHost PRIVATE -fobjc-arc)
target_link_libraries(RhineMusicWebHost PRIVATE "-framework Cocoa" "-framework WebKit")
add_dependencies(RhinePlaybackService RhineMusicWebHost)

# 测试自带一个没有 WebKit、网络或音频能力的进程。目录关系与正式包相同，文件互不覆盖。
enable_testing()
include("${PROJECT_SOURCE_DIR}/cmake/RhineTesting.cmake")
find_package(Qt6 REQUIRED COMPONENTS Test)
set(test_root "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
add_executable(RhineWebMusicFixture tests/ServiceFixture.cpp)
set_target_properties(RhineWebMusicFixture PROPERTIES
    OUTPUT_NAME RhineMusicWebHost
    RUNTIME_OUTPUT_DIRECTORY "${test_root}/RhineMusicWebHost.app/Contents/MacOS")
target_link_libraries(RhineWebMusicFixture PRIVATE Qt6::Core)

add_executable(RhineWebMusicChecks tests/ServiceChecks.cpp tests/FrameChecks.mm
    "${PROJECT_SOURCE_DIR}/Qt/src/PlaybackService.cpp" "${PROJECT_SOURCE_DIR}/Qt/src/PlaybackService.h"
    "${PROJECT_SOURCE_DIR}/Qt/src/InterfaceSession.cpp" "${PROJECT_SOURCE_DIR}/Qt/src/InterfaceSession.h")
set_target_properties(RhineWebMusicChecks PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${test_root}/TestService.app/Contents/MacOS")
set_source_files_properties(tests/FrameChecks.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(RhineWebMusicChecks PRIVATE RhineCore Qt6::Test "-framework Foundation")
add_dependencies(RhineWebMusicChecks RhineWebMusicFixture)
add_executable(RhineWebSongChecks tests/SongChecks.cpp)
target_link_libraries(RhineWebSongChecks PRIVATE RhinePlaybackCore)
rhine_add_test(community_web_song_info community.apple_music.song_information unit
               "Apple Music 歌词、评论、录音匹配与诊断" ISOLATED COMMAND RhineWebSongChecks)
rhine_add_test(qt_community_web_music community.apple_music.use_builtin_source integration
               "社区版内置 Apple Music 账号、播放控制与资料库" ISOLATED COMMAND RhineWebMusicChecks)
rhine_add_test(
    qt_community_web_import_index
    community.apple_music.import_index
    integration
    "社区版 Apple Music 导入后资料库检索"
    ISOLATED
    COMMAND
    RhineWebMusicChecks
    --import-index)
set_tests_properties(
    qt_community_web_music qt_community_web_import_index
    PROPERTIES
        TIMEOUT
        60
        ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;RHINE_DISABLE_PLATFORM_CREDENTIALS=1;RHINE_RESOURCES=${PROJECT_SOURCE_DIR}/output/resources"
)
rhine_add_test(community_musickit_js community.apple_music.use_web_sdk unit
               "MusicKit JS 授权、资料库与队列行为" ISOLATED
               COMMAND "${RHINE_MUSIC_JS_NODE}" --test
                       "${CMAKE_CURRENT_SOURCE_DIR}/tests/bridge.test.mjs"
                       "${CMAKE_CURRENT_SOURCE_DIR}/tests/catalog.test.mjs"
                       "${CMAKE_CURRENT_SOURCE_DIR}/tests/player.test.mjs"
                       "${PROJECT_SOURCE_DIR}/tools/musickit-js-lab/tests/kit.test.mjs"
                       "${PROJECT_SOURCE_DIR}/tools/musickit-js-lab/tests/edgeone.test.mjs")
set_tests_properties(community_musickit_js PROPERTIES TIMEOUT 45)

rhine_add_test(community_musickit_js_session community.apple_music.restore_web_session integration
               "社区版 Apple Music 立即重启、授权恢复与档案隔离" ISOLATED
               COMMAND "${RHINE_MUSIC_JS_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/session.mjs"
                       "$<TARGET_BUNDLE_DIR:RhineMusicWebHost>")
set_tests_properties(community_musickit_js_session PROPERTIES TIMEOUT 60)
