if(MSVC)
    add_compile_options(/utf-8 /bigobj)
endif()
add_library(
    RhineAppleMusicCore STATIC
    AppleSource.cpp
    AppleSource.h
    CacheDiagnostics.h
    ResponseStore.h
    Catalog.cpp
    Catalog.h
    CatalogRules.h
    Lyrics.cpp
    Lyrics.h
    Recording.cpp
    Recording.h
    SongInfo.cpp
    SongInfo.h
    SongDetails.cpp
    SongDetails.h)
set_target_properties(RhineAppleMusicCore PROPERTIES AUTOMOC OFF)
target_include_directories(RhineAppleMusicCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(RhineAppleMusicCore PUBLIC Qt6::Core Qt6::Network)
if(APPLE)
    target_link_libraries(RhineAppleMusicCore PRIVATE "-framework CoreFoundation")
elseif(WIN32)
    target_link_libraries(RhineAppleMusicCore PRIVATE icu)
endif()
target_link_libraries(${RHINE_SYSTEM_CORE} PRIVATE RhineAppleMusicCore)

if(TARGET RhineMusicWebHost
   OR (TARGET RhineMusicKit
       AND NOT USE_MUSICKIT_LOCAL
       AND NOT USE_MUSICKIT_MOCK))
    target_compile_definitions(${RHINE_SYSTEM_CORE} PUBLIC RHINE_APPLE_MUSIC_LIVE=1)
    target_sources(
        RhineAppleMusicCore
        PRIVATE PlaylistOut.cpp
                PlaylistOut.h
                PlaylistImport.cpp
                PlaylistImport.h
                ImportJob.cpp
                ImportJob.h
                ImportWrites.cpp
                Mutation.cpp
                Mutation.h)
    if(IOS)
        target_sources(RhineAppleMusicCore PRIVATE PlaylistEdit.cpp PlaylistEdit.h)
    endif()
    target_sources(RhineCore PRIVATE ../src/AppleImportSession.cpp ../src/AppleImportSession.h)
endif()

if(TARGET RhineMusicWebHost)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    include("${PROJECT_SOURCE_DIR}/cmake/RhineTesting.cmake")
    add_executable(RhineAppleMusicChecks ../tests/apple-music/CoreChecks.cpp)
    target_link_libraries(RhineAppleMusicChecks PRIVATE RhineAppleMusicCore)
    add_executable(RhineAppleCatalogChecks ../tests/apple-music/CatalogChecks.cpp)
    target_link_libraries(RhineAppleCatalogChecks PRIVATE RhineAppleMusicCore)
    rhine_add_test(
        apple_music_catalog
        apple_music.common.catalog
        integration
        "两版资料库身份、歌单分页、专辑和分享链接"
        ISOLATED
        COMMAND
        RhineAppleCatalogChecks)
    add_executable(RhineAppleMutationChecks ../tests/apple-music/MutationChecks.cpp PlaylistEdit.cpp)
    target_link_libraries(RhineAppleMutationChecks PRIVATE RhineAppleMusicCore Qt6::Test)
    rhine_add_test(
        apple_music_write
        apple_music.common.write
        integration
        "收藏受理与确认、附加入库、原生歌单删除和排序"
        ISOLATED
        COMMAND
        RhineAppleMutationChecks)
    add_executable(RhineAppleImportChecks ../tests/apple-music/ImportChecks.cpp)
    target_link_libraries(RhineAppleImportChecks PRIVATE RhineAppleMusicCore Qt6::Test)
    rhine_add_test(
        apple_music_import
        apple_music.common.import
        integration
        "两版外部歌单解析、批量匹配、手动补录和取消"
        ISOLATED
        COMMAND
        RhineAppleImportChecks)
    add_executable(RhineAppleSongInfoChecks ../tests/apple-music/SongInfoChecks.cpp)
    target_link_libraries(RhineAppleSongInfoChecks PRIVATE RhineAppleMusicCore)
    rhine_add_test(
        apple_music_song_info
        apple_music.common.song_info
        integration
        "两版歌曲资料请求、回退、取消和限流"
        ISOLATED
        COMMAND
        RhineAppleSongInfoChecks)
    rhine_add_test(
        apple_music_core
        apple_music.common.contract
        unit
        "两版 Apple Music 公共功能与平台边界"
        ISOLATED
        COMMAND
        RhineAppleMusicChecks
        "${PROJECT_SOURCE_DIR}/Qt/tests/apple-music/MatchCases.json")
endif()
