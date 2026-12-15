######## Configure the file with build properties ########

configure_file("${CMAKE_CURRENT_SOURCE_DIR}/BuildConfig.cpp.in" "${CMAKE_CURRENT_BINARY_DIR}/BuildConfig.cpp")

add_library(BuildConfig STATIC
    BuildConfig.h
    ${CMAKE_CURRENT_BINARY_DIR}/BuildConfig.cpp
)

target_link_libraries(BuildConfig Qt${QT_VERSION_MAJOR}::Core)
target_include_directories(BuildConfig PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

# File-link only needs branding/version/path metadata. On Windows this
# optional helper can be elevated; do not copy connected-service identities
# or provider/API credentials into it.
if(WIN32 OR (DEFINED Launcher_BUILD_FILELINKER AND Launcher_BUILD_FILELINKER))
    function(configure_filelink_build_config)
        set(Launcher_MSA_CLIENT_ID "")
        set(Launcher_IMGUR_CLIENT_ID "")
        set(Launcher_CURSEFORGE_API_KEY "")
        set(Launcher_LOGIN_CALLBACK_URL "")
        configure_file("${CMAKE_CURRENT_SOURCE_DIR}/BuildConfig.cpp.in"
                       "${CMAKE_CURRENT_BINARY_DIR}/FileLinkBuildConfig.cpp")
        add_library(FileLinkBuildConfig STATIC BuildConfig.h "${CMAKE_CURRENT_BINARY_DIR}/FileLinkBuildConfig.cpp")
        target_link_libraries(FileLinkBuildConfig Qt${QT_VERSION_MAJOR}::Core)
        target_include_directories(FileLinkBuildConfig PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
    endfunction()
    configure_filelink_build_config()
endif()
