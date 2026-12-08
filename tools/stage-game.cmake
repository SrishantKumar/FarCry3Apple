# The console dashboard updater is separate from the title.
file(COPY "${GAME_ROOT}/" DESTINATION "${RESOURCES}/game" PATTERN "$SystemUpdate" EXCLUDE)
