# Xcode 负责描述文件和最终签名。Ninja 只生成本机验证包。
set(RHINE_MAC_TEAM "" CACHE STRING "Apple development team")
set(RHINE_MAC_PROFILE "" CACHE STRING "Mac provisioning profile name for the MusicKit App ID")
set(RHINE_MAC_BUILD_NUMBER "1" CACHE STRING "Mac App Store build number")
set(RHINE_MAC_BUNDLE_VERSION "${RHINE_MAC_BUILD_NUMBER}")
set_target_properties(RhineCore RhineMusicDatabase PROPERTIES XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC YES)
# 与 iOS 商店版对齐：保留调试符号并在 Release/Archive 输出独立 dSYM 到 Organizer 采集目录。
foreach(target RhineMusicDatabase RhineCore RhineAudioOutput RhineApplePlayback RhineMusicKit)
    if(TARGET ${target})
        set_property(TARGET ${target} PROPERTY XCODE_ATTRIBUTE_GCC_GENERATE_DEBUGGING_SYMBOLS YES)
    endif()
endforeach()
if(TARGET RhineMusicKit)
    set_target_properties(RhineMusicKit PROPERTIES
        XCODE_ATTRIBUTE_SWIFT_OPTIMIZATION_LEVEL "$<IF:$<CONFIG:Debug>,-Onone,-O>"
        XCODE_ATTRIBUTE_SWIFT_COMPILATION_MODE "$<IF:$<CONFIG:Debug>,singlefile,wholemodule>")
endif()
set_target_properties(RhineMusicDatabase PROPERTIES
    XCODE_GENERATE_SCHEME ON
    XCODE_SCHEME_LAUNCH_CONFIGURATION Release
    XCODE_ATTRIBUTE_SKIP_INSTALL NO
    XCODE_ATTRIBUTE_DEBUG_INFORMATION_FORMAT "$<IF:$<CONFIG:Debug>,dwarf,dwarf-with-dsym>"
    XCODE_ATTRIBUTE_DWARF_DSYM_FOLDER_PATH "$(BUILD_DIR)/$(CONFIGURATION)$(EFFECTIVE_PLATFORM_NAME)"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${RHINE_APPLICATION_ID}"
    XCODE_ATTRIBUTE_ENABLE_APP_SANDBOX YES
    XCODE_ATTRIBUTE_CODE_SIGN_ENTITLEMENTS "${CMAKE_SOURCE_DIR}/packaging/macos/appstore.entitlements"
    XCODE_ATTRIBUTE_MARKETING_VERSION "${PROJECT_VERSION}"
    XCODE_ATTRIBUTE_CURRENT_PROJECT_VERSION "${RHINE_MAC_BUILD_NUMBER}")
if(RHINE_MAC_PROFILE AND NOT RHINE_MAC_TEAM)
    message(FATAL_ERROR "RHINE_MAC_PROFILE requires RHINE_MAC_TEAM")
endif()
if(RHINE_MAC_TEAM)
    if(NOT CMAKE_GENERATOR STREQUAL "Xcode")
        message(FATAL_ERROR "Use Xcode for Mac App Store provisioning")
    endif()
    set_target_properties(RhineMusicDatabase PROPERTIES
        XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${RHINE_MAC_TEAM}"
        XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic)
    if(RHINE_MAC_PROFILE)
        set_target_properties(RhineMusicDatabase PROPERTIES
            XCODE_ATTRIBUTE_CODE_SIGN_STYLE Manual
            XCODE_ATTRIBUTE_PROVISIONING_PROFILE_SPECIFIER "${RHINE_MAC_PROFILE}")
    endif()
else()
    set_target_properties(RhineMusicDatabase PROPERTIES XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED NO)
endif()
