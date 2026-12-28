if(NOT RHINE_PLATFORM MATCHES "^(iOS|macOS)$")
    message(FATAL_ERROR "appstore requires iOS, iPadOS or macOS")
endif()
set(RHINE_CHANNEL_FEATURES DSP SQL_CACHE)
