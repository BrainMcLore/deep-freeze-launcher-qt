# SPDX-License-Identifier: GPL-3.0-only
# Only a public Application (client) ID belongs in the build. Its format
# says nothing about registration, ownership or Minecraft Java API approval.
function(deep_freeze_normalize_client_id out value)
    string(STRIP "${value}" value)
    if(value STREQUAL "")
        set("${out}" "" PARENT_SCOPE)
        return()
    endif()

    string(TOLOWER "${value}" value)
    set(h "[0-9a-f]")
    set(h4 "${h}${h}${h}${h}")
    if(NOT value MATCHES "^${h4}${h4}-${h4}-${h4}-${h4}-${h4}${h4}${h4}$"
       OR value STREQUAL "00000000-0000-0000-0000-000000000000")
        message(FATAL_ERROR
            "Launcher_MSA_CLIENT_ID must be empty or a single nonzero Microsoft Application (client) ID in UUID form. Do not supply a client secret.")
    endif()
    set("${out}" "${value}" PARENT_SCOPE)
endfunction()
