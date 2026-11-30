# Android 使用空实现；非 Android 桌面构建入口已移除，不再装配 Crashpad。
target_sources(RhineMusicDatabase
               PRIVATE "${CMAKE_SOURCE_DIR}/Qt/src/CrashDiagnostics.cpp"
                       "${CMAKE_SOURCE_DIR}/Qt/src/CrashDiagnostics.h")
