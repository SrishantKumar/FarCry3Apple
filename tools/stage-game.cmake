# The console dashboard updater is separate from the title.
file(COPY "${GAME_ROOT}/" DESTINATION "${RESOURCES}/game"
  PATTERN "$SystemUpdate" EXCLUDE
  PATTERN ".DS_Store" EXCLUDE)

set(performance_dir "${RESOURCES}/game-performance")
file(MAKE_DIRECTORY "${performance_dir}")
file(COPY "${PROFILE_DIR}/" DESTINATION "${performance_dir}")
file(GLOB game_entries RELATIVE "${RESOURCES}/game" "${RESOURCES}/game/*")
foreach(entry IN LISTS game_entries)
  if(NOT entry STREQUAL ".DS_Store" AND NOT EXISTS "${PROFILE_DIR}/${entry}" AND NOT IS_SYMLINK "${performance_dir}/${entry}")
    file(CREATE_LINK "../game/${entry}" "${performance_dir}/${entry}" SYMBOLIC)
  endif()
endforeach()
