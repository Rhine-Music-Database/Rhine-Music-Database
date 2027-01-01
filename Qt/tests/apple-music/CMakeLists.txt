find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(RhineAppleBaseline MACOSX_BUNDLE EXCLUDE_FROM_ALL NativeChecks.cpp MockLibrary.json)
set_source_files_properties(MockLibrary.json PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
set_target_properties(
    RhineAppleBaseline
    PROPERTIES LINKER_LANGUAGE CXX
               MACOSX_BUNDLE_GUI_IDENTIFIER "org.rhine.tests.applebaseline"
               RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_link_directories(RhineAppleBaseline PRIVATE "${swiftLib}" "${macSdk}/usr/lib/swift")
target_sources(RhineAppleBaseline PRIVATE ../../appstore/MusicKit/NativeSongRequests.cpp)
target_include_directories(RhineAppleBaseline PRIVATE ../../appstore/MusicKit)
target_link_libraries(RhineAppleBaseline PRIVATE RhineCore RhineAppleMusicCore Qt6::Test)
