# A tilt measured against the mat is marked old when the body says near horizontal (#440). The Live view worker of each camera
# reports the level header of every frame it decoded through MatTiltNoteBodyLevel, after the frame was taken in; a worker that
# does not (the call removed, put behind a comment or a condition on its line, or before the frame is stored) leaves an old value
# shown as current, so the call must stand at the start of its own line. The
# worker loop needs a camera, so this reads the source; the function itself is checked in --level-ui-smoke.
# -DSOURCE=<wpd_dual_preview_camera.hpp>. Reads the file only; runs nothing.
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
if(NOT same_line MATCHES "^[ \t]*$")
    message(FATAL_ERROR "mat tilt body level source check: the call does not start its line (after '${same_line}')")
endif()
message(STATUS "mat tilt body level source check: call found after the level is stored")
