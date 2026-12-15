# SPDX-License-Identifier: GPL-3.0-only
# Standalone target; NEVER installed, used as an updater, or built by ALL.
if(NOT WIN32)
    message(FATAL_ERROR "The private Qt smoke target is Windows-only.")
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
if(NOT TARGET Qt6::Test)
    find_package(Qt6 REQUIRED COMPONENTS Test)
endif()

set(qa_launcher "${CMAKE_SOURCE_DIR}/launcher")
set(qa_shadow "${CMAKE_CURRENT_BINARY_DIR}/ApplicationQa.cpp")
set(qa_settings "${CMAKE_CURRENT_BINARY_DIR}/QaSettings.inc")
set(qa_cli "${CMAKE_CURRENT_BINARY_DIR}/QaCommandline.inc")
add_custom_command(
    OUTPUT "${qa_shadow}" "${qa_settings}" "${qa_cli}"
    COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/shadow_application.py"
        "${qa_launcher}/Application.cpp" "${qa_shadow}"
    DEPENDS "${qa_launcher}/Application.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/shadow_application.py"
    VERBATIM
)
add_executable(deep-freeze-qt-qa EXCLUDE_FROM_ALL
    "${qa_launcher}/main.cpp" "${qa_shadow}" "${qa_settings}" "${qa_cli}" Smoke.cpp
)
# Application's real moc and Qt resources belong to Launcher_logic. The
# archive is not force-included: the shadow object supplies Application.
set_target_properties(deep-freeze-qt-qa PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_include_directories(deep-freeze-qt-qa PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(deep-freeze-qt-qa PRIVATE DEEP_FREEZE_QA_STARTUP QT_FORCE_ASSERTS)
target_link_libraries(deep-freeze-qt-qa PRIVATE Launcher_logic Qt6::Test)

option(DEEP_FREEZE_QA_EXTENDED "Enable separately audited synthetic FTB and interaction checks" OFF)
if(DEEP_FREEZE_QA_EXTENDED)
    set(ftb_source "${qa_launcher}/ui/pages/modplatform/import_ftb/ListModel.cpp")
    set(ftb_shadow "${CMAKE_CURRENT_BINARY_DIR}/ListModelQa.cpp")
    add_custom_command(
        OUTPUT "${ftb_shadow}"
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/shadow_ftb.py"
            "${ftb_source}" "${ftb_shadow}"
        DEPENDS "${ftb_source}" "${CMAKE_CURRENT_SOURCE_DIR}/shadow_ftb.py"
        VERBATIM
    )
    target_sources(deep-freeze-qt-qa PRIVATE "${ftb_shadow}" QaFtbFixture.cpp)
    target_include_directories(deep-freeze-qt-qa PRIVATE "${qa_launcher}/ui/pages/modplatform/import_ftb")
    target_compile_definitions(deep-freeze-qt-qa PRIVATE DEEP_FREEZE_QA_EXTENDED)
endif()

option(DEEP_FREEZE_QA_ACCOUNTS "Exercise native Accounts, safe entry validation and signed-out launch" OFF)
if(DEEP_FREEZE_QA_ACCOUNTS)
    target_sources(deep-freeze-qt-qa PRIVATE AuthPolicySmoke.cpp LoaderPairSmoke.cpp)
    target_compile_definitions(deep-freeze-qt-qa PRIVATE DEEP_FREEZE_QA_ACCOUNTS)
endif()

option(DEEP_FREEZE_QA_PROTECTED_STORAGE "Exercise isolated protected storage with a fake codec, never native DPAPI" OFF)
if(DEEP_FREEZE_QA_PROTECTED_STORAGE)
    if(NOT DEEP_FREEZE_QA_ACCOUNTS)
        message(FATAL_ERROR "Protected storage inspection requires the separately opted-in Accounts QA target.")
    endif()
    target_sources(deep-freeze-qt-qa PRIVATE QaVaultSmoke.cpp)
    target_compile_definitions(deep-freeze-qt-qa PRIVATE DEEP_FREEZE_QA_PROTECTED_STORAGE)
endif()

option(DEEP_FREEZE_QA_NATIVE_DPAPI "Exercise native Windows same-user DPAPI on explicitly approved synthetic scratch data" OFF)
if(DEEP_FREEZE_QA_NATIVE_DPAPI)
    if(NOT WIN32 OR NOT DEEP_FREEZE_QA_PROTECTED_STORAGE)
        message(FATAL_ERROR "Native DPAPI requires Windows and the opted-in protected-storage shadow QA target.")
    endif()
    target_compile_definitions(deep-freeze-qt-qa PRIVATE DEEP_FREEZE_QA_NATIVE_DPAPI)
endif()

option(DEEP_FREEZE_QA_PACK_SEED "Test only the preinstall installer against synthetic private scratch roots" OFF)
if(DEEP_FREEZE_QA_PACK_SEED)
    target_sources(deep-freeze-qt-qa PRIVATE QaPackSeedSmoke.cpp)
    target_compile_definitions(deep-freeze-qt-qa PRIVATE DEEP_FREEZE_QA_PACK_SEED)
endif()
