# iOS 构建
target_sources(RhineMusicDatabase PRIVATE "${CMAKE_SOURCE_DIR}/Qt/src/IOSWindow.mm")
if(RHINE_DISTRIBUTION STREQUAL "appstore")
    set(iosOutput "${CMAKE_SOURCE_DIR}/output/appstore")
    set(iosProduct EchoMusicDatabase)
    set(iosName "Echo Music Database")
    set(iosAssets EchoAssets)
    set_target_properties(RhineMusicDatabase PROPERTIES OUTPUT_NAME "${iosProduct}")
else()
    set(iosOutput "${CMAKE_SOURCE_DIR}/output")
    set(iosProduct RhineMusicDatabase)
    set(iosName "RHINE MUSIC DATABASE")
    set(iosAssets RhineAssets)
endif()
set(RHINE_IOS_RESOURCES
    "${iosOutput}/ios-resources"
    CACHE PATH "Prepared iOS resources")
if(RHINE_DISTRIBUTION STREQUAL "appstore")
    target_sources(RhineCore PRIVATE Qt/src/BridgeProcessDisabled.cpp)
    set(RHINE_COMMUNITY_PLIST "")
    if(NOT RHINE_ECHO_SIREN_TEST)
        target_compile_definitions(RhineCore PUBLIC RHINE_MUSICKIT=1)
        enable_language(Swift)
        target_sources(RhineCore PRIVATE Qt/appstore/MusicKit/AppleMusic.cpp)
        target_include_directories(RhineCore PRIVATE Qt/appstore/MusicKit)
        # Keep Qt's C++ include flags and definitions away from the Swift driver.
        add_library(RhineMusicKit STATIC
            Qt/appstore/MusicKit/LyricFormats.swift
            Qt/appstore/MusicKit/LyricSources.swift
            Qt/appstore/MusicKit/LyricTranslation.swift
            Qt/appstore/MusicKit/Resources.swift
            Qt/appstore/MusicKit/Catalog.swift
            Qt/appstore/MusicKit/LibraryWrites.swift
            Qt/appstore/MusicKit/PlaybackState.swift
            Qt/appstore/MusicKit/Playback.swift
            Qt/appstore/MusicKit/Bridge.swift)
        set_target_properties(RhineMusicKit PROPERTIES XCODE_ATTRIBUTE_SWIFT_VERSION 5.0 AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
        target_link_libraries(RhineCore PRIVATE RhineMusicKit "-framework MusicKit" "-framework Translation"
            "-framework SwiftUI" "-framework NaturalLanguage")
        target_link_options(RhineMusicDatabase PRIVATE "-L$(SDKROOT)/usr/lib/swift" "-L$(TOOLCHAIN_DIR)/usr/lib/swift/$(PLATFORM_NAME)")
        set(RHINE_MUSICKIT_PLIST [=[
            <key>NSAppleMusicUsageDescription</key>
            <string>连接 Apple Music，以便搜索、播放音乐、读取资料库并按你的操作管理歌单和收藏。播放时用歌曲目录 ID 查询 AMLL 社区镜像及原仓库，未命中时用歌名和歌手查询 LRCLIB。翻译在设备上完成。</string>
            <key>UIBackgroundModes</key><array><string>audio</string></array>]=])
    endif()
    set(RHINE_PRIVACY_URL "" CACHE STRING "App Store privacy policy HTTPS URL")
    if(RHINE_PRIVACY_URL MATCHES "^https://[A-Za-z0-9.-]+/[A-Za-z0-9_/%.~-]*$")
        target_compile_definitions(RhineCore PRIVATE RHINE_PRIVACY_URL="${RHINE_PRIVACY_URL}")
    elseif(RHINE_RELEASE_BUILD OR RHINE_PRIVACY_URL)
        message(FATAL_ERROR "Set RHINE_PRIVACY_URL to an HTTPS privacy policy page")
    endif()
    set(privacy "${CMAKE_SOURCE_DIR}/Qt/appstore/PrivacyInfo.xcprivacy")
    set_source_files_properties("${privacy}" TARGET_DIRECTORY RhineMusicDatabase PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(RhineMusicDatabase PRIVATE "${privacy}")
else()
    target_sources(RhineCore PRIVATE Qt/src/IOSServerTrust.mm Qt/src/BridgeProcessIOS.cpp)
    target_sources(RhineMusicDatabase PRIVATE Qt/tests/IOSBridgeChecks.cpp)
    set(RHINE_NODE_MOBILE_ROOT
        ""
        CACHE PATH "Extracted nodejs-mobile iOS release")
    if(CMAKE_OSX_SYSROOT MATCHES "simulator")
        set(nodePlatform "ios-arm64_x86_64-simulator")
    else()
        set(nodePlatform "ios-arm64")
    endif()
    set(nodeFramework "${RHINE_NODE_MOBILE_ROOT}/NodeMobile.xcframework/${nodePlatform}/NodeMobile.framework")
    if(NOT EXISTS "${nodeFramework}/NodeMobile")
        message(FATAL_ERROR "NodeMobile.framework not found: ${nodeFramework}; run npm run build:ios")
    endif()
    target_link_libraries(RhineCore PRIVATE "${nodeFramework}")
    set_property(
        TARGET RhineMusicDatabase
        APPEND
        PROPERTY XCODE_EMBED_FRAMEWORKS "${nodeFramework}")
    file(READ "${CMAKE_SOURCE_DIR}/Qt/CommunityIOS.plist.in" documents)
    string(CONFIGURE "${documents}" RHINE_COMMUNITY_PLIST @ONLY)
endif()
set_target_properties(
    RhineMusicDatabase
    PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/Qt/InfoIOS.plist.in"
               MACOSX_BUNDLE_GUI_IDENTIFIER "${RHINE_APPLICATION_ID}"
               XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
               XCODE_ATTRIBUTE_ENABLE_BITCODE "NO"
               XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO"
               XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${RHINE_APPLICATION_ID}")
set_property(TARGET RhineMusicDatabase PROPERTY XCODE_EMBED_FRAMEWORKS_CODE_SIGN_ON_COPY OFF)
set(QT_NO_FFMPEG_XCODE_EMBED_FRAMEWORKS_CODE_SIGN_ON_COPY ON)
set(RHINE_IOS_FFMPEG_ROOT
    ""
    CACHE PATH "Matching FFmpeg frameworks for arm64 simulator")
if(CMAKE_OSX_SYSROOT MATCHES "simulator" AND RHINE_IOS_FFMPEG_ROOT)
    foreach(component avcodec avformat avutil swresample swscale)
        set(framework "${RHINE_IOS_FFMPEG_ROOT}/lib${component}.framework")
        if(NOT EXISTS "${framework}/lib${component}")
            message(FATAL_ERROR "Missing arm64 simulator FFmpeg framework: ${framework}")
        endif()
        target_link_libraries(RhineMusicDatabase PRIVATE "${framework}")
        set_property(
            TARGET RhineMusicDatabase
            APPEND
            PROPERTY XCODE_EMBED_FRAMEWORKS "${framework}")
    endforeach()
    set_property(
        TARGET RhineMusicDatabase
        APPEND
        PROPERTY XCODE_ATTRIBUTE_LD_RUNPATH_SEARCH_PATHS "@executable_path/Frameworks")
else()
    qt_add_ios_ffmpeg_libraries(RhineMusicDatabase)
endif()
if(NOT EXISTS "${RHINE_IOS_RESOURCES}/slots.json")
    message(FATAL_ERROR "iOS resources missing; run npm run build:ios")
endif()
file(GLOB_RECURSE iosResources CONFIGURE_DEPENDS "${RHINE_IOS_RESOURCES}/*")
# Finder 元数据可能进入暂存区，不把它登记为 Xcode 应用资源。
list(FILTER iosResources EXCLUDE REGEX "/[.]DS_Store$")
foreach(resource IN LISTS iosResources)
    file(RELATIVE_PATH resourcePath "${RHINE_IOS_RESOURCES}" "${resource}")
    get_filename_component(resourceDirectory "${resourcePath}" DIRECTORY)
    set_source_files_properties("${resource}" TARGET_DIRECTORY RhineMusicDatabase
                                PROPERTIES MACOSX_PACKAGE_LOCATION "${iosAssets}/${resourceDirectory}")
endforeach()

if(RHINE_DISTRIBUTION STREQUAL "appstore")
    # 同时防止从旧版暂存区引入协议代码和插件。
    list(FILTER iosResources EXCLUDE REGEX "/(MusicBridge|third-party/(nodejs-mobile|ios-fetch))/")
    set(catalog "${CMAKE_CURRENT_BINARY_DIR}/Assets.xcassets")
    set(icons "${catalog}/AppIcon.appiconset")
    file(MAKE_DIRECTORY "${icons}")
    # 独立的不透明原图，避免直接剥离 Community 透明通道后露出黑边。
    configure_file("${CMAKE_SOURCE_DIR}/Assets/appstore/AppIcon.png" "${icons}/AppIcon.png" COPYONLY)
    file(WRITE "${icons}/Contents.json" [=[
{
  "images": [{"filename":"AppIcon.png","idiom":"universal","platform":"ios","size":"1024x1024"}],
  "info": {"author":"xcode","version":1}
}
]=])
    set_source_files_properties("${catalog}" TARGET_DIRECTORY RhineMusicDatabase PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(RhineMusicDatabase PRIVATE "${catalog}")
    set_property(TARGET RhineMusicDatabase PROPERTY XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon)
else()
    # 图标使用 iOS 原生尺寸
    file(GLOB iosIcons "${CMAKE_SOURCE_DIR}/output/ios-icons/*.png")
    set_source_files_properties(${iosIcons} TARGET_DIRECTORY RhineMusicDatabase PROPERTIES MACOSX_PACKAGE_LOCATION
                                                                                           Resources)
    target_sources(RhineMusicDatabase PRIVATE ${iosIcons})
endif()
target_sources(RhineMusicDatabase PRIVATE ${iosResources})
