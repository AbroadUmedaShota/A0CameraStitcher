# Whether the built WPD Camera Agent carries the camera settings write (#351, #416; ADR-0038).
# -DBINARY=<the Agent exe> -DEXPECT=absent|present
# The standard build (A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE=OFF) must carry none of the narrow strings of the write channel; the opt-in
# build must carry each of them, so that the check is seen to find them. The strings of the development preview's own settings write (its
# smoke arguments and its start-up lines) must be in neither build: the Agent has no screen of the window. Reads the file only; runs nothing.
#
# Not used: the prefix of the journal line (a0sw1). It stands in d810_capture_block_reader.hpp, which the standard Agent may link as well.
if(NOT DEFINED BINARY OR NOT EXISTS "${BINARY}")
    message(FATAL_ERROR "wpd camera agent settings write binary check: missing BINARY")
endif()
if(NOT EXPECT STREQUAL "absent" AND NOT EXPECT STREQUAL "present")
    message(FATAL_ERROR "wpd camera agent settings write binary check: EXPECT must be absent or present")
endif()

# The narrow texts of the write channel: the error of a write that did not begin (wpd_settings_write.hpp), the error of a cancelled session
# and the line of the watchdog (wpd_settings_write_camera_access.hpp).
set(channel_strings "settings write begin" "settings session cancelled" "settings write watchdog cancelling stalled")
set(failures "")
set(total 0)
foreach(text IN LISTS channel_strings)
    file(STRINGS "${BINARY}" hits REGEX "${text}")
    list(LENGTH hits count)
    math(EXPR total "${total}+${count}")
    if(EXPECT STREQUAL "absent" AND count GREATER 0)
        list(APPEND failures "the standard build carries the string '${text}' (${count} times)")
    endif()
    if(EXPECT STREQUAL "present" AND count EQUAL 0)
        list(APPEND failures "the opt-in build does not carry the string '${text}': the check may be blind")
    endif()
endforeach()

# The development preview's strings: its smoke arguments, its start-up lines and the folder names of its smokes.
file(STRINGS "${BINARY}" preview_hits REGEX "settings-write-ui-smoke|settings_write_build=|settings-write-confirm-smoke|settings-write-chosen-smoke|af-point-panel-smoke|settings_write_test_build=|settings_write_confirm_smoke=|settings_write_chosen_smoke=")
list(LENGTH preview_hits preview_count)
if(preview_count GREATER 0)
    list(APPEND failures "the Agent carries ${preview_count} strings of the development preview's settings write")
endif()

if(failures)
    string(REPLACE ";" "\n  " shown "${failures}")
    message(FATAL_ERROR "wpd camera agent settings write binary check failed:\n  ${shown}")
endif()
message(STATUS "wpd camera agent settings write binary check: expect=${EXPECT} channel_strings=${total} preview_strings=${preview_count}")
