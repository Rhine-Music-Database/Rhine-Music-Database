# 将应用的 QML 扫描限定在 Qt 源码目录，避免遍历部署包和 Node 依赖。 资源、平台依赖和打包钩子由根目录配置完成后再统一结束目标初始化。
qt_add_executable(RhineMusicDatabase MANUAL_FINALIZATION ${RHINE_APP_SOURCES})
include("${CMAKE_SOURCE_DIR}/cmake/CrashDiagnostics.cmake")
target_sources(RhineMusicDatabase PRIVATE src/Gamepad.cpp src/Gamepad.h)
set_target_properties(RhineMusicDatabase PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set_source_files_properties(qml/Scene3D.qml PROPERTIES QT_RESOURCE_ALIAS Scene3D.qml)
qt_add_qml_module(
    RhineMusicDatabase
    URI
    RhineMusic
    VERSION
    1.0
    OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/RhineMusic"
    QML_FILES
    qml/Scene3D.qml)
if(ANDROID)
    # Flutter 把 Qt 场景挂在宿主窗口上，只有 Android 产物需要内嵌入口。
    target_sources(RhineMusicDatabase PRIVATE src/EmbeddedSceneHost.cpp src/EmbeddedSceneHost.h)
    set_source_files_properties(qml/Embedded.qml PROPERTIES QT_RESOURCE_ALIAS Embedded.qml)
    qt_target_qml_sources(RhineMusicDatabase QML_FILES qml/Embedded.qml)
endif()
