# Clean developer/CI defaults. Use with cmake -C release/profiles/generic.cmake
# in a NEW build directory. This never selects an official release.
set(Launcher_MSA_CLIENT_ID "" CACHE STRING "Developer public App ID" FORCE)
set(DEEP_FREEZE_SHIP_PUBLIC_MSA_ID OFF CACHE BOOL "Approved public ID opt-in" FORCE)
set(Launcher_CURSEFORGE_API_KEY "" CACHE STRING "Not distributed" FORCE)
set(Launcher_IMGUR_CLIENT_ID "" CACHE STRING "Not distributed" FORCE)
set(Launcher_BUILD_ARTIFACT "" CACHE STRING "No inherited update service" FORCE)
set(Launcher_UPDATER_GITHUB_REPO "" CACHE STRING "No inherited update repository" FORCE)
set(Launcher_NEWS_RSS_URL "" CACHE STRING "No inherited feed" FORCE)
set(Launcher_NEWS_OPEN_URL "" CACHE STRING "No inherited web route" FORCE)
set(Launcher_TRANSLATION_FILES_URL "" CACHE STRING "No automatic upstream translations feed" FORCE)
set(Launcher_LOGIN_CALLBACK_URL "" CACHE STRING "Device-code flow does not use a callback" FORCE)
set(Launcher_DEEP_FREEZE_PACK_SHA256 "" CACHE STRING "No optional pack pin in generic builds" FORCE)
set(DEEP_FREEZE_BUILD_QA OFF CACHE BOOL "Separate QA profile only" FORCE)
