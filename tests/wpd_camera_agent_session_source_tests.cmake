# Source check of the Agent's session (the code that runs the Live View of the product camera pair for the Agent). Reads files only.
#
# The functions that send to the camera (Control, WaitReady, ReadPreviewProperty) run on the worker thread of each camera and nowhere else.
# The session is driven from the pipe thread and from a timer tick; it must start and stop the workers through the pair functions and may
# call CancelStalled from the tick, but it must not call a function that sends. So the session's source holds no call of the three.
#
# The session source must exist: when no file of that name is in the tree the check fails (it never passes by having nothing to read). The
# check is also run on copies to show that it sees a call.
#
# -DSOURCE_ROOT=<repo> -DWORK_DIR=<temporary folder>
foreach(required SOURCE_ROOT WORK_DIR)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "wpd camera agent session check: ${required} is not given")
    endif()
endforeach()
set(sending_regex "(^|[^A-Za-z0-9_])(Control|WaitReady|ReadPreviewProperty|SendCommand|RunReserved|AdmitFocus|BeginFrame|TransferEnded|EndFrame|FrameDecoded|FocusDrive|FocusReady|FocusMode|BuildLiveFocusRequest)[ \t\n]*[(]")

function(a0_strip_comments text out)
    string(REGEX REPLACE "/[*]([^*]|[*]+[^*/])*[*]+/" "" text "${text}")
    string(REGEX REPLACE "//[^\n]*" "" text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

function(a0_session_violations file out)
    file(READ "${file}" raw)
    a0_strip_comments("${raw}" text)
    set(violations "")
    string(LENGTH "${text}" length)
    if(length LESS 200)
        list(APPEND violations "the session source is too short (${length} characters): the check may be blind")
    endif()
    if("${text}" MATCHES "${sending_regex}")
        list(APPEND violations "the session source calls ${CMAKE_MATCH_2}, a function that sends to the camera")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Blindness: a copy that calls each sending function is reported; a copy that calls CancelStalled only is not.
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(failures "")
set(filler "")
foreach(i RANGE 1 20)
    string(APPEND filler "const int a_line_of_the_copy_number_${i}=${i};\n")
endforeach()
string(APPEND filler "void Tick(Pair& pair){pair.CancelStalled();}\n")
file(WRITE "${WORK_DIR}/clean.hpp" "${filler}")
a0_session_violations("${WORK_DIR}/clean.hpp" clean_violations)
if(clean_violations)
    list(APPEND failures "the check reports a session that calls CancelStalled only: ${clean_violations}")
endif()
foreach(name Control WaitReady ReadPreviewProperty SendCommand RunReserved AdmitFocus BeginFrame TransferEnded EndFrame FrameDecoded FocusDrive FocusReady FocusMode
        BuildLiveFocusRequest)
    file(WRITE "${WORK_DIR}/with_${name}.hpp" "${filler}void OnPipe(Camera& camera){camera.${name}(1);}\nvoid Padding(){int padding=0;(void)padding;(void)padding;(void)padding;(void)padding;}\n")
    a0_session_violations("${WORK_DIR}/with_${name}.hpp" copy_violations)
    list(JOIN copy_violations "\n" joined)
    if(NOT joined MATCHES "calls ${name}")
        list(APPEND failures "blind: the check does not see a call of ${name}")
    endif()
endforeach()
file(WRITE "${WORK_DIR}/commented.hpp" "${filler}// camera.Control(1) is written here only as a comment\n/* camera.WaitReady(2); */\n")
a0_session_violations("${WORK_DIR}/commented.hpp" commented_violations)
if(commented_violations)
    list(APPEND failures "the check counts a call that is in a comment")
endif()
file(REMOVE_RECURSE "${WORK_DIR}")

set(session_sources "")
# The focus entrance of the session reserves and reads a camera's turn only; the camera's own worker sends.
foreach(name wpd_camera_agent_session wpd_camera_agent_v2_session wpd_camera_agent_v3_session wpd_product_live_focus_session)
    set(file "${SOURCE_ROOT}/src/phase0/include/a0/phase0/experimental/${name}.hpp")
    if(NOT EXISTS "${file}")
        list(APPEND failures "the session source ${name} is missing")
        continue()
    endif()
    list(APPEND session_sources "${file}")
endforeach()
foreach(file IN LISTS session_sources)
    a0_session_violations("${file}" violations)
    foreach(violation IN LISTS violations)
        list(APPEND failures "${violation} (${file})")
    endforeach()
endforeach()

if(failures)
    list(REMOVE_DUPLICATES failures)
    string(REPLACE ";" "\n  " shown "${failures}")
    message(FATAL_ERROR "wpd camera agent session check failed:\n  ${shown}")
endif()
if(session_sources)
    message(STATUS "wpd camera agent session check: the session sources call none of the functions that send or run a focus press; the check also saw them in copies")
endif()
