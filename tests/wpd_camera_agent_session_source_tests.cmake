# Source check of the Agent's session (the code that runs the Live View of the product camera pair for the Agent). Reads files only.
#
# The functions that send to the camera (Control, WaitReady, ReadPreviewProperty) run on the worker thread of each camera and nowhere else.
# The session is driven from the pipe thread and from a timer tick; it must start and stop the workers through the pair functions and may
# call CancelStalled from the tick, but it must not call a function that sends. So the session's source holds no call of the three.
#
# The session source must exist: when no file of that name is in the tree the check fails (it never passes by having nothing to read). The
# check is also run on copies to show that it sees a call.
#
# The estimate of the live C (#351, #437) runs in the Agent on frames that the session already received, and sends nothing. The files of its
# path (the estimate itself, the runtime that runs it, the stage 2 composite that starts its worker, and the frame, hand lane, placement and
# stage 2 hand headers and the freshness rule of a pair that these include) call none of the functions above and
# name no send port, no camera or device type, no gate or admission, no WPD name and no operation code of a camera (0x1nnn or 0x9nnn).
# These files must exist as well, and the check is run on copies of them with one word added.
#
# The hold of a camera's open session for a still capture (#426 stage 4, ADR-0044; LiveLoanHold of the cameras of the focus builds) reads the
# Live View state once and then parks the worker. Only the camera's own worker calls it, at its frame boundary: the session asks for the hold
# through the word of the loan and never calls it, so its name stands with the functions that send.
#
# -DSOURCE_ROOT=<repo> -DWORK_DIR=<temporary folder>
foreach(required SOURCE_ROOT WORK_DIR)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "wpd camera agent session check: ${required} is not given")
    endif()
endforeach()
set(sending_regex "(^|[^A-Za-z0-9_])(Control|WaitReady|ReadPreviewProperty|SendCommand|RunReserved|AdmitFocus|BeginFrame|TransferEnded|EndFrame|FrameDecoded|FocusDrive|FocusReady|FocusMode|BuildLiveFocusRequest|AdmitAfArea|BuildLiveAfAreaRequest|RunLiveAfArea|LiveLoanHold)[ \t\n]*[(]")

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

# The words that reach a camera, for the files of the estimate's path: every identifier that contains one of them (the match is the whole
# identifier), and the operation codes of a camera written in hexadecimal.
set(estimate_send_regex "[A-Za-z0-9_]*(SendCommand|PortableDevice|ProductLive|CoInitialize|Admit|gate_|WPD_|Wpd|wpd_|Dispatch)[A-Za-z0-9_]*")
set(estimate_opcode_regex "(^|[^A-Za-z0-9_.'])(0[xX]0*[19][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F])[uUlL]*([^0-9A-Za-z_.']|$)")
set(estimate_sources
    src/phase0/include/a0/phase0/experimental/live_registration_estimate.hpp
    src/phase0/include/a0/phase0/experimental/live_registration_runtime.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_composite.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_hand.hpp
    src/phase0/include/a0/phase0/experimental/live_composite_frame.hpp
    src/phase0/include/a0/phase0/experimental/live_composite_point.hpp
    src/phase0/include/a0/phase0/experimental/live_hand_lane.hpp
    src/phase0/include/a0/phase0/experimental/live_placement.hpp
    src/phase0/include/a0/phase0/experimental/preview_pair_fresh.hpp)

function(a0_estimate_violations file out)
    file(READ "${file}" raw)
    a0_strip_comments("${raw}" text)
    set(violations "")
    string(LENGTH "${text}" length)
    if(length LESS 200)
        list(APPEND violations "the estimate source is too short (${length} characters): the check may be blind")
    endif()
    if("${text}" MATCHES "${sending_regex}")
        list(APPEND violations "the estimate source calls ${CMAKE_MATCH_2}, a function that sends to the camera")
    endif()
    if("${text}" MATCHES "${estimate_send_regex}")
        list(APPEND violations "the estimate source names ${CMAKE_MATCH_0}, a word of the way to the camera")
    endif()
    if("${text}" MATCHES "${estimate_opcode_regex}")
        list(APPEND violations "the estimate source holds ${CMAKE_MATCH_2}, an operation code of a camera")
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
        BuildLiveFocusRequest AdmitAfArea BuildLiveAfAreaRequest RunLiveAfArea LiveLoanHold)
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
# The estimate's path: a copy with each word added is reported; the unchanged text (the filler, the shape of an estimate with its control,
# characters and a count written in hexadecimal that are not operation codes) and a word or a code in a comment are not.
set(estimate_clean_text "${filler}inline LiveEstimateOutcome EstimateOnce(const LiveEstimatorInputs& in){RegistrationControl control{};return {};}\n")
string(APPEND estimate_clean_text "const unsigned char low=0x20, high=0x7f;\nconst int readmitted_rows=0x0f00, items=0x90;\n")
string(APPEND estimate_clean_text "// SendCommand(0,request), gate_.Admit and 0x9205 in a comment\n/* IPortableDevice* device; */\n")
file(WRITE "${WORK_DIR}/estimate_clean.hpp" "${estimate_clean_text}")
a0_estimate_violations("${WORK_DIR}/estimate_clean.hpp" estimate_clean)
if(estimate_clean)
    list(APPEND failures "the estimate check reports a source without a word of the way to the camera: ${estimate_clean}")
endif()
set(index 0)
foreach(added
        "camera.Control(1)|calls Control" "device->SendCommand(0,request,&results)|names SendCommand" "IPortableDeviceValues* request=nullptr|names IPortableDeviceValues"
        "WpdProductLiveGate* gate=nullptr|names WpdProductLiveGate" "ProductLiveCamera* camera=nullptr|names ProductLiveCamera"
        "CoInitializeEx(nullptr,0)|names CoInitializeEx" "gate_.Admit(request)|names gate_" "bool ok=Admit(request)|names Admit"
        "auto key=WPD_PROPERTY_MTP_EXT_OPERATION_CODE|names WPD_PROPERTY_MTP_EXT_OPERATION_CODE" "auto request=BuildWpdLiveViewOperation(0)|names BuildWpdLiveViewOperation"
        "auto reply=channel.Dispatch(request)|names Dispatch" "constexpr unsigned code=0x9205|holds 0x9205" "constexpr unsigned code=0X90C1u|holds 0X90C1"
        "constexpr unsigned code=0x1016|holds 0x1016" "constexpr unsigned code=0x009204|holds 0x009204" "focus.RunReserved(0)|calls RunReserved")
    math(EXPR index "${index}+1")
    string(REPLACE "|" ";" fields "${added}")
    list(GET fields 0 line)
    list(GET fields 1 expected)
    file(WRITE "${WORK_DIR}/estimate_with_${index}.hpp" "${estimate_clean_text}void Injected(){${line};}\n")
    a0_estimate_violations("${WORK_DIR}/estimate_with_${index}.hpp" copy_violations)
    list(JOIN copy_violations "\n" joined)
    if(NOT joined MATCHES "${expected}")
        list(APPEND failures "blind: the estimate check does not see '${line}' (expected '${expected}')")
    endif()
endforeach()
file(REMOVE_RECURSE "${WORK_DIR}")

set(session_sources "")
# The focus entrance of the session reserves and reads a camera's turn only; the camera's own worker sends. The entrance of the merged picture
# (#442) reserves through the same turns and sends nothing: no call of any function above.
set(joined_session_names wpd_product_live_af_area_joined_session)
foreach(name wpd_camera_agent_session wpd_camera_agent_v2_session wpd_camera_agent_v3_session wpd_product_live_focus_session wpd_product_live_af_area_session
        ${joined_session_names})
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
# Blindness on the real files of the merged picture: the text of each file with one call of each function that sends added is reported
# (the files themselves are read above and are not).
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
foreach(name IN LISTS joined_session_names)
    set(real_file "${SOURCE_ROOT}/src/phase0/include/a0/phase0/experimental/${name}.hpp")
    if(NOT EXISTS "${real_file}")
        continue()
    endif()
    file(READ "${real_file}" real_text)
    foreach(word SendCommand AdmitAfArea BuildLiveAfAreaRequest RunLiveAfArea RunReserved AdmitFocus BuildLiveFocusRequest LiveLoanHold)
        file(WRITE "${WORK_DIR}/${name}_with_${word}.hpp" "${real_text}\nvoid Injected(Camera& camera){camera.${word}(1);}\n")
        a0_session_violations("${WORK_DIR}/${name}_with_${word}.hpp" copy_violations)
        list(JOIN copy_violations "\n" joined)
        if(NOT joined MATCHES "calls ${word}")
            list(APPEND failures "blind: the check does not see a call of ${word} added to ${name}")
        endif()
    endforeach()
endforeach()
file(REMOVE_RECURSE "${WORK_DIR}")
set(estimate_checked "")
foreach(source IN LISTS estimate_sources)
    set(file "${SOURCE_ROOT}/${source}")
    if(NOT EXISTS "${file}")
        list(APPEND failures "the estimate source ${source} is missing")
        continue()
    endif()
    list(APPEND estimate_checked "${file}")
    a0_estimate_violations("${file}" violations)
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
if(estimate_checked)
    message(STATUS "wpd camera agent session check: the files of the estimate's path name nothing of the way to the camera; the check also saw each word in copies")
endif()
