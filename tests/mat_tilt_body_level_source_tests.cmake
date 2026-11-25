# A tilt measured against the mat is marked old when the body says near horizontal (#440). The Live view worker of each camera
# reports the level header of every frame it decoded through MatTiltNoteBodyLevel, after the frame was taken in; a worker that
# does not (the call removed, or in a comment, or before the frame is stored) leaves an old value shown as current. The
# worker loop needs a camera, so this reads the source; the function itself is checked in --level-ui-smoke.
# -DSOURCE=<wpd_dual_preview_main.cpp>. Reads the file only; runs nothing.
if(NOT DEFINED SOURCE OR NOT EXISTS "${SOURCE}")
    message(FATAL_ERROR "mat tilt body level source check: missing SOURCE")
endif()
file(READ "${SOURCE}" text)
set(call "MatTiltNoteBodyLevel(alias,next_level);")
set(stored "level=next_level;")
string(FIND "${text}" "${call}" call_at)
string(FIND "${text}" "${stored}" stored_at)
if(call_at EQUAL -1)
    message(FATAL_ERROR "mat tilt body level source check: the worker no longer calls ${call}")
endif()
if(stored_at EQUAL -1 OR call_at LESS stored_at)
    message(FATAL_ERROR "mat tilt body level source check: the call is not after the frame's level is stored (${stored})")
endif()
string(SUBSTRING "${text}" 0 ${call_at} before)
string(FIND "${before}" "\n" line_start REVERSE)
math(EXPR from "${line_start} + 1")
string(SUBSTRING "${before}" ${from} -1 same_line)
if(same_line MATCHES "//")
    message(FATAL_ERROR "mat tilt body level source check: the call is in a comment")
endif()
message(STATUS "mat tilt body level source check: call found after the level is stored")
