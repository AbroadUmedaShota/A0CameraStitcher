# The presses and the button states of the development preview's session live in a header that has no window (wpd_dual_preview_session.hpp),
# so that a host without a window can use the same code. This reads the sources and runs nothing:
#   1. the session header names no window, no drawing call, no message to a window, no way to send a command to a camera, no environment
#      variable and none of the host's test replacements (every line is read, the comments too);
#   2. the session header holds the pieces that were moved (so the check is not blind), and the window procedure no longer holds them;
#   3. the window code includes the header, and the restart that the header asks the host for is defined by the host.
# -DSOURCE_DIR=<src/phase0/experimental>. Reads the files only.
if(NOT DEFINED SOURCE_DIR OR NOT IS_DIRECTORY "${SOURCE_DIR}")
    message(FATAL_ERROR "preview session source check: missing SOURCE_DIR")
endif()
set(session_header "${SOURCE_DIR}/wpd_dual_preview_session.hpp")
set(window_file "${SOURCE_DIR}/wpd_dual_preview_ui.hpp")
foreach(file "${session_header}" "${window_file}")
    if(NOT EXISTS "${file}")
        message(FATAL_ERROR "preview session source check: missing ${file}")
    endif()
endforeach()

# 1. What the header must not name.
set(forbidden
    "HWND" "HDC" "HMENU" "EnableWindow" "SetWindowText" "GetWindowText" "SendMessage" "PostMessage" "InvalidateRect" "DestroyWindow"
    "CreateWindow" "ShowWindow" "MoveWindow" "SetTimer"
    "SendCommand" "IPortableDevice" "GetEnvironmentVariable" "getenv" "_dupenv_s"
    "_override" "tamper")
file(READ "${session_header}" session_text)
foreach(word IN LISTS forbidden)
    string(FIND "${session_text}" "${word}" at)
    if(NOT at EQUAL -1)
        string(SUBSTRING "${session_text}" ${at} 60 around)
        message(FATAL_ERROR "preview session source check: the session header names '${word}': ${around}")
    endif()
endforeach()
string(REGEX MATCHALL "\n" newlines "${session_text}")
list(LENGTH newlines line_count)
if(line_count LESS 50)
    message(FATAL_ERROR "preview session source check: the session header is shorter than expected (${line_count} lines); the check may be blind")
endif()

# 2. The moved pieces are in the header and no longer in the window procedure.
file(READ "${window_file}" window_text)
foreach(piece
    "void PressLiveSession(const std::function<void()>& restart)" "void PressMergeButton(int id)" "bool PressReviewToggle()" "void SetSeamLineShown(bool shown)"
    "CameraButtonStates CurrentCameraButtons()" "ResultButtonStates CurrentResultButtons()" "SessionButtonState CurrentSessionButton()"
    "MergeButtonStates CurrentMergeButtons()" "manual_preview_restart=1" "merged.overlap_pixels=" "C ui_seam_line=")
    string(FIND "${session_text}" "${piece}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "preview session source check: the session header lacks '${piece}'")
    endif()
endforeach()
string(FIND "${window_text}" "LRESULT CALLBACK WindowProc(" proc_begin)
string(FIND "${window_text}" "bool CheckButtonLayoutAt(" proc_end)
if(proc_begin EQUAL -1 OR proc_end EQUAL -1 OR proc_end LESS proc_begin)
    message(FATAL_ERROR "preview session source check: the window procedure was not found")
endif()
math(EXPR proc_length "${proc_end} - ${proc_begin}")
string(SUBSTRING "${window_text}" ${proc_begin} ${proc_length} procedure)
foreach(moved "manual_preview_restart=1" "manual_preview_restart_failed" "manual_preview_stop=1" "merged.overlap_pixels=" "merged.vertical_pixels="
    "C ui_seam_line=" "C ui_manual_adjustment=" "C ui_auto_alignment=1")
    string(FIND "${procedure}" "${moved}" at)
    if(NOT at EQUAL -1)
        message(FATAL_ERROR "preview session source check: the window procedure still holds '${moved}'")
    endif()
endforeach()
# The window keeps the match of the clicked button and calls the presses.
foreach(call "PressLiveSession([" "PressMergeButton(id)" "PressReviewToggle()" "SetSeamLineShown(" "CurrentCameraButtons()" "CurrentResultButtons()"
    "CurrentSessionButton()" "CurrentMergeButtons()")
    string(FIND "${procedure}" "${call}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "preview session source check: the window procedure does not call '${call}'")
    endif()
endforeach()

# 3. The include, the restart that the host gives, and the host's own definition of it (the replacement is chosen in the window code).
string(FIND "${window_text}" "#include \"wpd_dual_preview_session.hpp\"" include_at)
if(include_at EQUAL -1)
    message(FATAL_ERROR "preview session source check: the window code does not include the session header")
endif()
string(FIND "${window_text}" "void DefaultLiveRestart(){" definition_at)
if(definition_at EQUAL -1)
    message(FATAL_ERROR "preview session source check: the host does not define the restart it gives to PressLiveSession")
endif()
string(FIND "${session_text}" "void PressLiveSession(const std::function<void()>& restart){" signature_at)
if(signature_at EQUAL -1)
    message(FATAL_ERROR "preview session source check: PressLiveSession does not take the restart as an argument")
endif()
string(FIND "${session_text}" "restart();" call_at)
if(call_at EQUAL -1)
    message(FATAL_ERROR "preview session source check: PressLiveSession does not call the restart it is given")
endif()
message(STATUS "preview session source check: header ${line_count} lines, no forbidden name, moved pieces only in the header")
