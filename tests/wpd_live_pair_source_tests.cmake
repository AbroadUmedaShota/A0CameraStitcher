# The progress of a pair of cameras through one Live session lives in a header with no window (wpd_live_pair.hpp), so that the development
# preview and the product camera agent use the same functions. This reads the sources and runs nothing:
#   1. the header names no window, no way to send a command to a camera, no environment variable, no test replacement and no
#      function slot (every line is read, the comments too);
#   2. the header holds the pieces (so the check is not blind), starts a worker in two places only, has one guard that ends in a
#      rethrow, and never starts a camera again by itself (no loop around a start, no sleep);
#   3. the window code calls the header and no longer holds what moved;
#   4. the same checks fail on a copy of the header with one forbidden word added (a check that sees nothing is caught).
# -DSOURCE_DIR=<src/phase0/experimental> -DPAIR=<wpd_live_pair.hpp>. Reads the files only.
if(NOT DEFINED SOURCE_DIR OR NOT IS_DIRECTORY "${SOURCE_DIR}" OR NOT DEFINED PAIR OR NOT EXISTS "${PAIR}")
    message(FATAL_ERROR "live pair source check: missing SOURCE_DIR or PAIR")
endif()
set(window_file "${SOURCE_DIR}/wpd_dual_preview_ui.hpp")
set(main_file "${SOURCE_DIR}/wpd_dual_preview_main.cpp")
foreach(file "${window_file}" "${main_file}")
    if(NOT EXISTS "${file}")
        message(FATAL_ERROR "live pair source check: missing ${file}")
    endif()
endforeach()

set(forbidden
    "HWND" "HDC" "HMENU" "EnableWindow" "SetWindowText" "SendMessage" "PostMessage" "InvalidateRect" "DestroyWindow" "CreateWindow"
    "SetTimer" "user32" "windows.h"
    "SendCommand" "Dispatch" "IPortableDevice" "AllowedD810PreviewRequest" "AdmitD810PreviewDispatch"
    "GetEnvironmentVariable" "getenv" "_wgetenv" "_dupenv" "_override" "tamper" "settings_backend"
    "std::function" "sleep_for" "Sleep(" "retry" "Retry")

# The names a text holds out of the forbidden list; empty when none.
function(a0_live_pair_forbidden_in text result)
    set(found "")
    foreach(word IN LISTS forbidden)
        string(FIND "${text}" "${word}" at)
        if(NOT at EQUAL -1)
            list(APPEND found "${word}")
        endif()
    endforeach()
    set(${result} "${found}" PARENT_SCOPE)
endfunction()

file(READ "${PAIR}" pair_text)
file(READ "${window_file}" window_text)
file(READ "${main_file}" main_text)

# 1. What the header must not name.
a0_live_pair_forbidden_in("${pair_text}" names)
if(names)
    message(FATAL_ERROR "live pair source check: the header names ${names}")
endif()
string(REGEX MATCHALL "\n" newlines "${pair_text}")
list(LENGTH newlines line_count)
if(line_count LESS 80)
    message(FATAL_ERROR "live pair source check: the header is shorter than expected (${line_count} lines); the check may be blind")
endif()

# 2. The pieces, and the shape of the starts.
foreach(piece "void StartLiveCameras(" "void StopLiveStartedWorkers(" "void JoinLiveCameras(" "bool LiveCamerasDone(" "bool LiveCamerasSummary("
    "bool LiveCamerasStoppedAndClosed(" "std::string LiveCamerasFailureText(" "PreviewRestartAllowed(" "MissingWorker()"
    "bool LiveCamerasDonePresent(" "bool LiveCamerasSummaryPresent(" "bool LiveCamerasStoppedAndClosedPresent(")
    string(FIND "${pair_text}" "${piece}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "live pair source check: the header lacks '${piece}'")
    endif()
endforeach()
# The versions for a pair in which a body was not found leave an empty slot (a null pointer) out, and the versions for a full pair are
# still there beside them, unchanged (a camera is read through a pointer that is checked only in the new ones).
# (The pieces hold no semicolon, which would split a CMake list element.)
foreach(piece "if(camera && !camera->done)return false" "for(const auto& camera:cameras)if(camera){" "++i)if(cameras[i]){const auto& c=*cameras[i]"
    "for(const auto& camera:cameras)if(!camera->done)return false" "++i){const auto& c=*cameras[i]")
    string(FIND "${pair_text}" "${piece}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "live pair source check: the header lacks '${piece}'")
    endif()
endforeach()
string(REGEX MATCHALL "static_assert\\(N==2" pair_asserts "${pair_text}")
list(LENGTH pair_asserts pair_assert_count)
if(NOT pair_assert_count EQUAL 2)
    message(FATAL_ERROR "live pair source check: expected two functions that decide for a pair (static_assert N==2), found ${pair_assert_count}")
endif()
string(REGEX MATCHALL "[>.]Run\\(\\)" runs "${pair_text}")
list(LENGTH runs run_count)
if(NOT run_count EQUAL 2)
    message(FATAL_ERROR "live pair source check: expected the worker to be started in two places (the first, and the later ones), found ${run_count}")
endif()
string(REGEX MATCHALL "catch\\(" catches "${pair_text}")
list(LENGTH catches catch_count)
string(REGEX MATCHALL "throw" throws "${pair_text}")
list(LENGTH throws throw_count)
if(NOT catch_count EQUAL 1 OR NOT throw_count EQUAL 1)
    message(FATAL_ERROR "live pair source check: expected one guard that ends in a rethrow, found ${catch_count} guard(s) and ${throw_count} rethrow(s)")
endif()
# The one guard stops what started and goes on with the exception; it holds no start.
string(FIND "${pair_text}" "catch(...){" guard_at)
string(SUBSTRING "${pair_text}" ${guard_at} 160 guard)
string(FIND "${guard}" "std::jthread" guard_start_at)
string(FIND "${guard}" "StopLiveStartedWorkers(workers,started,stopping,shutdown);" guard_stop_at)
if(NOT guard_start_at EQUAL -1 OR guard_stop_at EQUAL -1)
    message(FATAL_ERROR "live pair source check: the guard of the start must stop what started and must not start a worker")
endif()
# No `while`/`for` around a start other than the one loop that starts each worker once.
string(REGEX MATCHALL "while *\\(" whiles "${pair_text}")
if(whiles)
    message(FATAL_ERROR "live pair source check: the header has a while loop")
endif()

# 3. The window calls the header and no longer holds what moved.
foreach(call "StartLiveCameras(cameras,camera_workers,registered_ids,aliases,stopping,shutdown_stages," "JoinLiveCameras(camera_workers)"
    "LiveCamerasSummary(cameras," "LiveCamerasStoppedAndClosed(cameras," "LiveCamerasFailureText(cameras)" "LiveCamerasDone(cameras)")
    string(FIND "${window_text}" "${call}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "live pair source check: the window code does not call '${call}'")
    endif()
endforeach()
foreach(moved "camera_workers[0]=std::jthread" "camera_workers[1]=std::jthread" "MissingWorker" "\"simultaneous_overlap_seconds=" "PreviewRestartAllowed("
    "alias==\"CAM-A\"" "std::make_unique<Camera>();cameras[i]->id")
    string(FIND "${window_text}" "${moved}" at)
    if(NOT at EQUAL -1)
        message(FATAL_ERROR "live pair source check: the window code still holds '${moved}'")
    endif()
endforeach()
string(FIND "${main_text}" "#include \"a0/phase0/experimental/wpd_live_pair.hpp\"" include_at)
if(include_at EQUAL -1)
    message(FATAL_ERROR "live pair source check: the preview's main does not include the header")
endif()

# 4. The check of 1 sees a forbidden word when one is added.
foreach(word "SendCommand" "getenv" "HWND" "std::function" "my_override" "retry")
    a0_live_pair_forbidden_in("${pair_text}\nvoid f(){${word}(0);}\n" names)
    if(NOT names)
        message(FATAL_ERROR "live pair source check: the check does not see '${word}' added to a copy of the header; it may be blind")
    endif()
endforeach()
message(STATUS "live pair source check: header ${line_count} lines, no forbidden name, two worker starts, one guard, the window calls it")
