# A tilt measured against the mat is marked old when the body says near horizontal (#440). The Live view worker of each camera
# reports the level header of every frame it decoded through MatTiltNoteBodyLevel, after the frame was taken in; a worker that
# does not (the call removed, put behind a comment or a condition on its line, or before the frame is stored) leaves an old value
# shown as current, so the call must stand at the start of its own line. The worker is the common core of the camera, which hands the
# stored frame's level to the camera's OnFrameStored; the development camera's OnFrameStored makes the call. The
# worker loop needs a camera, so this reads the source; the function itself is checked in --level-ui-smoke.
# -DSOURCE=<wpd_dual_preview_camera.hpp> -DCORE=<wpd_live_camera_core.hpp>. Reads the files only; runs nothing.
if(NOT DEFINED SOURCE OR NOT EXISTS "${SOURCE}" OR NOT DEFINED CORE OR NOT EXISTS "${CORE}")
    message(FATAL_ERROR "mat tilt body level source check: missing SOURCE or CORE")
endif()

# 1. The core hands the level on after the frame's level is stored, and the call starts its line.
file(READ "${CORE}" core_text)
set(core_call "Self().OnFrameStored(next_level);")
set(stored "level=next_level;")
string(FIND "${core_text}" "${core_call}" call_at)
string(FIND "${core_text}" "${stored}" stored_at)
if(call_at EQUAL -1)
    message(FATAL_ERROR "mat tilt body level source check: the worker no longer calls ${core_call}")
endif()
if(stored_at EQUAL -1 OR call_at LESS stored_at)
    message(FATAL_ERROR "mat tilt body level source check: the call is not after the frame's level is stored (${stored})")
endif()
string(SUBSTRING "${core_text}" 0 ${call_at} before)
string(FIND "${before}" "\n" line_start REVERSE)
math(EXPR from "${line_start} + 1")
string(SUBSTRING "${before}" ${from} -1 same_line)
if(NOT same_line MATCHES "^[ \t]*$")
    message(FATAL_ERROR "mat tilt body level source check: the call does not start its line (after '${same_line}')")
endif()

# 2. The development camera's OnFrameStored makes the one call of the mat tilt, and the call starts its line.
file(READ "${SOURCE}" text)
set(call "MatTiltNoteBodyLevel(alias,next_level);")
set(hook "void OnFrameStored(const std::optional<D810LevelSample>& next_level){")
string(FIND "${text}" "${hook}" hook_at)
string(FIND "${text}" "${call}" dev_call_at)
if(hook_at EQUAL -1)
    message(FATAL_ERROR "mat tilt body level source check: the camera no longer has ${hook}")
endif()
if(dev_call_at EQUAL -1 OR dev_call_at LESS hook_at)
    message(FATAL_ERROR "mat tilt body level source check: OnFrameStored no longer calls ${call}")
endif()
string(SUBSTRING "${text}" 0 ${dev_call_at} dev_before)
string(FIND "${dev_before}" "\n" dev_line_start REVERSE)
math(EXPR dev_from "${dev_line_start} + 1")
string(SUBSTRING "${dev_before}" ${dev_from} -1 dev_same_line)
if(NOT dev_same_line MATCHES "^[ \t]*$")
    message(FATAL_ERROR "mat tilt body level source check: the call does not start its line (after '${dev_same_line}')")
endif()
message(STATUS "mat tilt body level source check: the core hands the level on after it is stored, and the camera makes the call")
