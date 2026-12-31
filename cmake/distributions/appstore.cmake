if(NOT RHINE_PLATFORM MATCHES "^(iOS|macOS)$")
    message(FATAL_ERROR "appstore requires iOS, iPadOS or macOS")
endif()
set(RHINE_CHANNEL_FEATURES SQL_CACHE)
# MusicKit 使用系统播放器，只有独立的 iOS 塞壬测试模式走本地调音链路。
if(RHINE_PLATFORM STREQUAL "iOS" AND RHINE_ECHO_SIREN_TEST)
    list(APPEND RHINE_CHANNEL_FEATURES DSP)
endif()
