cmake_minimum_required(VERSION 3.25)
project(FarCry3 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(REXGLUE_RECOMP_OPTIMIZATION O3 CACHE STRING "Optimization for recompiled game code")
find_package(rexglue 0.13.1 EXACT REQUIRED CONFIG)
rexglue_project(FarCry3 OUTPUT_DIR generated/default)
# The entrypoint uses kPPCImageConfig directly.
set_source_files_properties(generated/default/FarCry3_register.cpp PROPERTIES HEADER_FILE_ONLY TRUE)
add_executable(FarCry3 MACOSX_BUNDLE src/main.cpp src/physical_memory.cpp src/opening_audio.cpp)
target_link_libraries(FarCry3 PRIVATE SDL3::SDL3-shared)
find_program(FC3_FFMPEG ffmpeg REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(profile_dir "${CMAKE_CURRENT_BINARY_DIR}/performance-archives")
foreach(archive IN ITEMS startup common common_2)
  foreach(ext IN ITEMS fat dat)
    list(APPEND profile_inputs "${CMAKE_CURRENT_SOURCE_DIR}/assets/${archive}.${ext}")
    list(APPEND profile_outputs "${profile_dir}/${archive}.${ext}")
  endforeach()
endforeach()
add_custom_command(OUTPUT ${profile_outputs}
  COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/prepare-render-profile.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets" "${profile_dir}"
  DEPENDS tools/prepare-render-profile.py ${profile_inputs} VERBATIM)
add_custom_target(FarCry3_render_profile DEPENDS ${profile_outputs})
add_dependencies(FarCry3 FarCry3_render_profile)
set_property(TARGET FarCry3 APPEND PROPERTY LINK_DEPENDS "${profile_outputs}")

set(opening_mix "${CMAKE_CURRENT_BINARY_DIR}/opening-en.pcm")
set(story_archive "${CMAKE_CURRENT_SOURCE_DIR}/assets/worlds/fc3_main/fc3_main.dat")
add_custom_command(OUTPUT "${opening_mix}"
  COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/prepare-opening-audio.py"
    "${story_archive}" "${opening_mix}" "${FC3_FFMPEG}"
  DEPENDS tools/prepare-opening-audio.py "${story_archive}" VERBATIM)
set_source_files_properties("${opening_mix}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
target_sources(FarCry3 PRIVATE "${opening_mix}")
file(GLOB resources CONFIGURE_DEPENDS resources/*)
set_source_files_properties(${resources} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
target_sources(FarCry3 PRIVATE ${resources})
set_target_properties(FarCry3 PROPERTIES
  MACOSX_BUNDLE_BUNDLE_NAME "Far Cry 3"
  MACOSX_BUNDLE_GUI_IDENTIFIER "local.srishantkumar.farcry3"
  MACOSX_BUNDLE_ICON_FILE "FarCry3.icns"
  MACOSX_BUNDLE_COPYRIGHT "Mac port by Srishant Kumar"
  MACOSX_BUNDLE_BUNDLE_VERSION "1"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "0.1"
  BUILD_WITH_INSTALL_RPATH TRUE
  INSTALL_RPATH "@executable_path")
rexglue_setup_target(FarCry3)
# The title streams assets with explicit and current-position reads.
# This v0.13.1 kernel includes tools/rexglue-0.13.1-file-offsets.patch.
set(fc3_kernel "${CMAKE_CURRENT_SOURCE_DIR}/runtime/mac-arm64/librexkernel.dylib")
set(fc3_gpu "${CMAKE_CURRENT_SOURCE_DIR}/runtime/mac-arm64/librexgpu-xenos-vulkan.dylib")
set_property(TARGET FarCry3 APPEND PROPERTY LINK_DEPENDS "${fc3_kernel}" "${fc3_gpu}")
add_custom_command(TARGET FarCry3 POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${fc3_kernel}" "${fc3_gpu}"
    "$<TARGET_FILE_DIR:FarCry3>"
  COMMAND "${CMAKE_COMMAND}" "-DGAME_ROOT=${CMAKE_CURRENT_SOURCE_DIR}/assets"
    "-DPROFILE_DIR=${profile_dir}" "-DRESOURCES=$<TARGET_BUNDLE_DIR:FarCry3>/Contents/Resources" -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/stage-game.cmake"
  COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
    "${rexglue_DIR}/../../../licenses" "$<TARGET_BUNDLE_DIR:FarCry3>/Contents/Resources/licenses"
  VERBATIM)
