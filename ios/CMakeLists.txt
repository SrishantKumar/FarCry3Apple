cmake_minimum_required(VERSION 3.25)
project(FarCry3Mobile LANGUAGES C CXX OBJC OBJCXX)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  message(FATAL_ERROR "Configure with -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos")
endif()
set(CMAKE_CXX_STANDARD 23)
set(REXGLUE_ENABLE_TRACY OFF CACHE BOOL "")
set(REXGLUE_BUILD_TESTS OFF CACHE BOOL "")
set(root "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(FC3_SDK "${root}/build/ios-sdk-source" CACHE PATH "Patched ReXGlue v0.13.1 source")
add_subdirectory("${FC3_SDK}" sdk EXCLUDE_FROM_ALL)
include("${root}/generated/default/sources.cmake")
list(FILTER GENERATED_SOURCES EXCLUDE REGEX "FarCry3_register[.]cpp$")
add_executable(FarCry3Mobile MACOSX_BUNDLE "${root}/src/main.cpp" "${root}/src/opening_audio.cpp"
  "${root}/src/physical_memory.cpp" "${FC3_SDK}/cmake/rexglue_host_alloc_stub.cpp" ${GENERATED_SOURCES})
target_include_directories(FarCry3Mobile PRIVATE "${root}" "${root}/generated/default")
target_link_libraries(FarCry3Mobile PRIVATE rexapp rexxam rexxbdm rexxenos rexkernel rexppc rexbase SDL3::SDL3-shared)
add_dependencies(FarCry3Mobile rexfilesystem rexapu rexhid rexui rexgpu-xenos-vulkan rexui-sdl3 rexapu-sdl3 rexhid-sdl3)
set_target_properties(FarCry3Mobile PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER local.srishantkumar.farcry3
  MACOSX_BUNDLE_BUNDLE_NAME "Far Cry 3" MACOSX_BUNDLE_BUNDLE_VERSION 1
  MACOSX_BUNDLE_SHORT_VERSION_STRING 0.1 XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
  BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "@executable_path/Frameworks")
set_property(TARGET FarCry3Mobile PROPERTY MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist")
