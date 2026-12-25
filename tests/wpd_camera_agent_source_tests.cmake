cmake_minimum_required(VERSION 3.25)

# Source checks of the production WPD Camera Agent (the isolation of the Live View path). Reads files only; runs no camera and no
# Agent. The Agent must not carry any development send port, any development allowlist, any way to change what it sends from outside, and its
# one send port must sit behind the product Live View gate, in a fixed order.
#
# What is read:
#   AGENT_PP       the Agent's main translation unit, preprocessed with the definitions and include paths of the Agent target
#   UNIT_PP_LIST   the other translation units of the Agent, separated by "|": the other sources of the executable and the sources of the
#                  static libraries it links (the lists are in cmake/a0_wpd_camera_agent_isolation.cmake, which also stops configure when
#                  the Agent has a source that is not on them), preprocessed the same way. None of them may hold a send port, the gate or the
#                  product camera; the forbidden words and the #if rule apply to them as well
#   PRODUCT_PP     tests/wpd_camera_agent_product_path_probe.cpp, preprocessed the same way: the product camera, its core, its gate and
#                  everything they include, as a host of the product camera sees them (the Agent's main does not include the product
#                  camera in every state of the tree, and this keeps the check on it either way)
#   CAMERA_HEADER  the product camera header itself (comments removed before it is read)
# Only the lines that come from files of this repository are read (the #line directives of the preprocessed text say where a line comes
# from), so a word in a system header is not counted and a comment does not count either.
#
#   Forbidden words  a forbidden word is in none of them (development gates, AF and focus drive, probe, settings, still capture, environment,
#        registry and dynamic-loading reads, test replacements, camera deletion, forbidden opcodes); no file that the translation unit reads
#        contains an #if of any kind, except the one exact line of the one file named by allowed_conditional_file / allowed_conditional_line
#        (once); the translation unit reads neither phase0.hpp nor wpd_transport.hpp. When the product camera is in a translation unit, the gate type
#        must be seen in it (a check that sees nothing is not accepted).
#   One send port  SendCommand is called in one place only: in ProductLiveCamera::Send, after the I/O lock and the gate's Admit and the send guard,
#        in that order. Admit is called with the request alone and the guard follows it at once. Observe and TransportFailed are called
#        once each.
#   Gate held by value  the gate type appears as one by-value member only (outside the gate's own header); the member is used for Admit, Observe and
#        TransportFailed only; every call of Admit has one argument.
#   Names allowed in one file  the entrance of the estimate on a grid and the writers of a condition are declared in the headers of the
#        estimator and of the condition, which the Agent reads for their types; such a name may stand there once and nowhere else. The
#        functions that write, move or delete a file stand only in the files that are allowed them, at most as often as they do now.
#   The estimate of the live C  the Agent runs the development preview's estimate through one entrance that the main gives the stage 2
#        session. The names of the estimate stand only at fixed paths, exactly as often as listed, the estimate header is read by the main
#        unit alone and included by the main file alone, and the main's ProductBoundaries is a fixed text (see "The estimate of the live C").
#   The stage 3 main uses the v3 dispatcher/session and the trusted capture boundary. It gives the inner Live View session its folder
#        and encoder. The Live View lanes still contain no direct camera send. The repository headers of the main are listed below.
#   The compose of the calibration's drawing pair  the main gives MakeWpdAgentRecalibration the named function ComposeDecidedCalibrationPair of the
#        capture header as its last argument (and names it once, and holds no copy of its body), and the source of the recalibration unit
#        (read as a file in both builds) hands that compose to its desk. The tests of the desk give the same function.
#   Blindness  each check is run again on copies with one change made on purpose (a word, a second send, a gate by pointer ...) and must
#        fail on every copy; copies of the preprocessed files and of the header are written to a temporary folder and removed afterwards.
#
#   The focus press  in the standard build the two focus operation codes are forbidden everywhere (above). In the build with the focus press
#        (-DLIVE_FOCUS_ENABLED=ON) they are allowed in the whole bodies of two fixed functions only. In both builds every other spelling of
#        their values (decimal, octal, binary, leading zeros, suffixes, other upper bits) is refused in every unit (see "The focus press" below).
# -DSOURCE_ROOT=<repo> -DAGENT_PP=<file> -DUNIT_PP_LIST=<files> -DUNIT_COUNT=<number of the other units on the allowlists>
#
#   The camera settings write  in the standard build the Agent has the disabled unit and nothing of the shared write path: the words of that
#        path (WpdSettings..., D810SettingsWrite..., kSetDevicePropValue) and the operation code 0x1016 (in any spelling: 4118 as well) are
#        forbidden everywhere. In the build with the settings write (-DSETTINGS_WRITE_ENABLED=ON) one unit may hold them, in a fixed set of
#        files, at fixed counts and in fixed whole functions (tests/wpd_camera_agent_settings_write_source.cmake). Both builds read those
#        files and the copies that are changed on purpose (tests/wpd_camera_agent_settings_write_blind.cmake).
#
#   The one-button recalibration  the v4 session and dispatcher are forbidden in every build. In the standard build the Agent has the disabled
#        unit, and the words of the calibration's parts (recalibration_words) and its headers (recalibration_includes) are forbidden
#        everywhere. In the build with the calibration (-DRECALIBRATION_ENABLED=ON) the unit of the option reads those headers and holds those
#        words in them and in its own source only; the main, the product path and every other unit hold none of them.
#
#   The capture with Live View open  (#426 stage 4, ADR-0044) is one of two folders of src/phase0/agent_live_capture on the Agent's include
#        path, each with one header of the same name, and no source and no definition. The main unit reads the header of the folder off, or
#        with -DLIVE_OPEN_CAPTURE_ENABLED=ON (which needs -DLIVE_FOCUS_ENABLED=ON) the header of the folder on, and never both (the list of
#        the headers of the main unit). Both headers are read as files in every build and each is its fixed text: an empty function in the
#        folder off, one call of InstallWpdAgentLiveOpenCapture in the folder on. The main calls the function of the folder once and names
#        neither the function behind it nor a boundary of the hold, so that no build gets the hold past its option.
# -DRECORDING_DESTINATION_ENABLED, -DLIVE_FOCUS_ENABLED, -DSETTINGS_WRITE_ENABLED, -DRECALIBRATION_ENABLED: the four opt-in parts of the
# dedicated Agent build
# -DLIVE_OPEN_CAPTURE_ENABLED: the capture with Live View open, a fifth opt-in part that stands on the focus press
# -DBINARY_ROOT=<the build folder> -DPRODUCT_PP=<file> -DCAMERA_HEADER=<file> -DWORK_DIR=<temporary folder>
foreach(required SOURCE_ROOT AGENT_PP UNIT_PP_LIST UNIT_COUNT BINARY_ROOT PRODUCT_PP CAMERA_HEADER WORK_DIR)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "wpd camera agent source check: ${required} is not given")
    endif()
endforeach()
foreach(input AGENT_PP PRODUCT_PP CAMERA_HEADER)
    if(NOT EXISTS "${${input}}")
        message(FATAL_ERROR "wpd camera agent source check: ${input} does not exist (${${input}}); build the Agent's check target first")
    endif()
endforeach()
string(REPLACE "|" ";" unit_pp_files "${UNIT_PP_LIST}")
foreach(unit_file IN LISTS unit_pp_files)
    if(NOT EXISTS "${unit_file}")
        message(FATAL_ERROR "wpd camera agent source check: ${unit_file} does not exist; build the Agent's check target first")
    endif()
endforeach()
file(TO_CMAKE_PATH "${SOURCE_ROOT}" root_path)
string(TOLOWER "${root_path}" root_lower)
string(REGEX REPLACE "/+$" "" root_lower "${root_lower}")

# ---------------------------------------------------------------------------------------------------------------------------
# What is forbidden. Parallel lists: label, regular expression, a line that contains it. Words are case sensitive; the opcodes are
# matched on the lower case text.
set(forbidden_label "")
set(forbidden_regex "")
set(forbidden_sample "")
macro(a0_forbid label regex sample)
    list(APPEND forbidden_label "${label}")
    list(APPEND forbidden_regex "${regex}")
    list(APPEND forbidden_sample "${sample}")
endmacro()
foreach(word AllowedD810PreviewRequest AdmitD810PreviewDispatch DispatchAfPoint ApplyAfPoint PreviewFocusMailbox BuildPreviewFocusRequest
        AllowedWpdStillRequest PreviewSessionOwner LiveCaptureProbe WpdSettings DeleteRecoveredObject DefaultIdentityMapPath
        GetEnvironmentVariable getenv _wgetenv dupenv EnvironmentValue RealEnvironmentVariable ApplyTimeoutEnvironmentOverrides
        ExpandEnvironmentStrings EnumObjects CreateObjectWithPropertiesAndData
        GetEnvironmentStrings _wenviron _environ RegOpenKey RegGetValue RegQueryValue GetProcAddress LoadLibrary
        D810SettingsWrite kSetDevicePropValue
        AllowedPreviewAfPointRequest AdmitPreviewAfPointDispatch BuildPreviewAfPointRequest RunPreviewAfPoint)
    a0_forbid("${word}" "${word}" "void injected_${word}(){${word}(0)@SC@}")
endforeach()
# The estimate of the live C and its entrance are not forbidden words: they are allowed at fixed paths and counts only (estimate_names
# below), which refuses them in every other file of every unit.
# The one-button recalibration (#351, #439; -DRECALIBRATION_ENABLED, from A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION). The v4 session and
# dispatcher are gone and stay forbidden in every build. The words of the calibration's parts (the flow, the job, the confirmation, the reader
# of the mark, the desk, its sinks, the product's boundaries of the desk and the layer of the boundary over the desk) are forbidden everywhere
# in the standard build. In the build with the calibration they stand in the unit of the option only, and there only in the files of
# recalibration_unit_files ("The one-button recalibration" below).
if(NOT DEFINED RECALIBRATION_ENABLED)
    set(RECALIBRATION_ENABLED OFF)
endif()
set(recalibration_words RecalibrationFlowApply RunRecalibrationJobCore RunRecalibrationConfirmCore ReadRecalibrationMark
    WpdAgentRecalibrationDesk WpdAgentRecalibrationOver WpdAgentRecalibrationRecordSink WpdAgentRecalibrationConfirmSink
    MakeWpdAgentProductRecalibrationBoundaries)
a0_forbid("WpdCameraAgentV4" "WpdCameraAgentV4" "void injected_WpdCameraAgentV4(){WpdCameraAgentV4(0)@SC@}")
if(NOT RECALIBRATION_ENABLED)
    foreach(word IN LISTS recalibration_words)
        a0_forbid("${word}" "${word}" "void injected_${word}(){${word}(0)@SC@}")
    endforeach()
endif()
a0_forbid("identifier ending in _override" "[A-Za-z0-9]_override" "int injected_override@SC@")
a0_forbid("->Delete(" "-[ \t\n]*>[ \t\n]*Delete[ \t\n]*[(]" "void injected_delete(Object* object){object->Delete(0)@SC@}")
a0_forbid("SetValues(" "SetValues[ \t\n]*[(]" "void injected_values(Object* object){object->SetValues(0)@SC@}")
a0_forbid("Resources(" "Resources[ \t\n]*[(]" "void injected_resources(Object* object){object->Resources(0)@SC@}")
foreach(opcode 9205 9204 90c1 1016 9207 90c2 90cb)
    a0_forbid("opcode 0x${opcode}" "0x${opcode}" "const unsigned injected_opcode=0X${opcode}@SC@")
endforeach()
# D810SettingsWrite (the screen, controller, gate and the hatch of the camera settings write, ADR-0038) and kSetDevicePropValue (its operation
# code) are forbidden like WpdSettings above; the unit of the settings write option holds them at fixed files and counts only
# (tests/wpd_camera_agent_settings_write_source.cmake), and the opcode 0x1016 stands once there.
# The Agent uses the v3 schema, codec, text and press checks. Only the pipe client reads the responses.
# Includes that must not be read by the Agent's translation unit: the card deletion and the development map; the reader of the answers; the
# estimate of the live C (except by the main unit, at its one exact path: ${prefix}_ALLOWED_READS of a0_check_files); the development tool of a condition (v1 to v3 and its command line), the made-up S and the made-up pair of the tests,
# and the job of a recalibration; the parts of the development window (its preview, settings and recalibration files, the controls of the
# placement, the record of the live frames, and its focus send port and press, which the tests share with it).
set(forbidden_includes "/phase0/phase0.hpp" "/phase0/wpd_transport.hpp"
    "/experimental/wpd_camera_agent_v2_response_reader.hpp" "/experimental/wpd_camera_agent_v3_response_reader.hpp"
    "/experimental/wpd_still_capture.hpp" "/record_store/caller_paths.hpp" "/record_root_test_seam"
    "/live_registration_estimate.hpp" "/fixed_composite_tool" "/synthetic_live_view_maps.hpp" "/pair_review_synthetic.hpp"
    "/recalibration_job.hpp" "/experimental/wpd_dual_preview_" "/experimental/wpd_settings_" "/experimental/wpd_recalibration_"
    "/live_placement_controls_ui.hpp" "/live_frame_record.hpp" "/experimental/preview_live_focus_camera.hpp")
# The headers of the one-button recalibration: read by no unit of the standard build, and in the build with the calibration by the unit of
# the option alone (${prefix}_ALLOWED_READS of that unit).
set(recalibration_includes
    "/experimental/recalibration_flow.hpp" "/experimental/recalibration_job_core.hpp" "/experimental/recalibration_confirm_core.hpp"
    "/experimental/recalibration_mark_reader.hpp" "/experimental/wpd_agent_recalibration_desk.hpp"
    "/experimental/wpd_agent_recalibration_sinks.hpp" "/experimental/wpd_agent_product_recalibration.hpp"
    "/experimental/wpd_agent_recalibration_over.hpp")
list(APPEND forbidden_includes ${recalibration_includes})
# Restricted names have exact repository path and count pairs (label|regex|path|maximum...). Encode regex alternation as @OR@ to leave
# the field delimiter unambiguous. The condition writers may be declared by the condition headers, and the link map checks their absence.
set(a0_name_boundary_start "(^|[^A-Za-z0-9_])")
set(a0_name_boundary_end "([^A-Za-z0-9_]|$)")
set(allowed_once
    "EstimateRegistrationOnGrid|EstimateRegistrationOnGrid|src/m2/include/a0/m2/experimental/content_registration.hpp|1|src/m2/content_registration.cpp|1|src/phase0/include/a0/phase0/experimental/live_registration_estimate.hpp|1"
    "0x90c0|0[xX]0*90[cC]0[uUlL]*|src/phase0/include/a0/phase0/experimental/wpd_product_capture_gate.hpp|1"
    "SendCommand|SendCommand|src/phase0/include/a0/phase0/experimental/wpd_product_live_camera.hpp|1|src/phase0/include/a0/phase0/experimental/wpd_agent_product_still.hpp|1"
    "SHGetKnownFolderPath|SHGetKnownFolderPath|src/phase0/include/a0/phase0/experimental/wpd_agent_paths.hpp|1|src/phase0/hardware_process_lease.cpp|1"
    "freeze_calibration_capture|freeze_calibration_capture|src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp|3|src/phase0/include/a0/phase0/experimental/wpd_agent_product_still.hpp|1"
    "WriteFixedCompositeCondition|WriteFixedCompositeCondition|src/m2/include/a0/m2/experimental/fixed_composite_condition.hpp|1"
    "WriteFixedCompositeConditionV2|WriteFixedCompositeConditionV2|src/m2/include/a0/m2/experimental/fixed_composite_condition_v2.hpp|1"
    "CopyFixedCompositeProfile|CopyFixedCompositeProfile|src/m2/include/a0/m2/experimental/fixed_composite_condition_v2.hpp|1"
    "WriteFixedCompositeConditionV3|WriteFixedCompositeConditionV3|src/m2/include/a0/m2/experimental/fixed_composite_condition_v3.hpp|1"
    "CreateFile|CreateFile(A@OR@W@OR@2@OR@TransactedA@OR@TransactedW)?|src/phase0/hardware_process_lease.cpp|10|src/phase0/record_store/record_write.cpp|2|src/phase0/record_store/agent_records.cpp|2|src/phase0/record_store/transport_retire.cpp|1|src/m2/review_io.cpp|5|src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp|1|src/phase0/include/a0/phase0/experimental/wpd_capture_registration_digest.hpp|2"
    "ReadFile|ReadFile(Ex@OR@Scatter)?|src/phase0/hardware_process_lease.cpp|3|src/phase0/include/a0/phase0/agent_pipe_server_loop.hpp|1|src/phase0/record_store/agent_records.cpp|2|src/phase0/record_store/transport_retire.cpp|1|src/m2/review_io.cpp|2|src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp|1|src/phase0/include/a0/phase0/experimental/wpd_capture_registration_digest.hpp|1"
    "WriteFile|WriteFile(Ex@OR@Gather)?|src/phase0/hardware_process_lease.cpp|4|src/phase0/include/a0/phase0/agent_pipe_server_loop.hpp|1|src/phase0/record_store/record_write.cpp|2|src/m2/review_io.cpp|2"
    "FlushFileBuffers|FlushFileBuffers|src/phase0/hardware_process_lease.cpp|3|src/phase0/include/a0/phase0/agent_pipe_server_loop.hpp|1|src/phase0/record_store/record_write.cpp|2|src/m2/review_io.cpp|2"
    "DeleteFile|DeleteFile[AW]?|src/phase0/hardware_process_lease.cpp|2"
    "CreateDirectory|CreateDirectory(Ex@OR@Transacted)?[AW]?|src/phase0/hardware_process_lease.cpp|2|src/phase0/record_store/record_paths.cpp|1"
    "SetEndOfFile|SetEndOfFile|src/phase0/hardware_process_lease.cpp|2|src/m2/review_io.cpp|1"
    "SetFileInformationByHandle|SetFileInformationByHandle|src/m2/review_io.cpp|1|src/phase0/record_store/transport_retire.cpp|1"
    "ifstream|ifstream|src/phase0/wpd_identity.cpp|1|src/phase0/record_store/original_persist.cpp|1|src/m2/fixed_composite_condition_v2_io.hpp|1|src/m2/fixed_composite_condition_v3.cpp|1|src/m2/include/a0/m2/experimental/fixed_composite_condition.hpp|1|src/phase0/include/a0/phase0/experimental/preview_mount_settings.hpp|1"
    "ofstream|ofstream|<none>|0"
    "MoveFile|MoveFile(Ex@OR@WithProgress@OR@Transacted)?[AW]?|src/phase0/record_store/record_write.cpp|1"
    "fs::remove|(filesystem@OR@fs)::remove(_all)?|src/m2/review_io.cpp|1"
    "fs::create_directories|(filesystem@OR@fs)::create_directories|src/phase0/record_store/record_paths.cpp|1"
    "filesystem mutation|(filesystem@OR@fs)::(rename@OR@create_directory@OR@copy@OR@copy_file@OR@copy_symlink@OR@create_hard_link@OR@create_symlink@OR@create_directory_symlink@OR@resize_file@OR@permissions@OR@last_write_time)[ \t]*[(]|<none>|0"
    "other file API|(CopyFile(Ex@OR@2@OR@Transacted)?@OR@ReplaceFile@OR@RemoveDirectory(Transacted)?@OR@SetFileAttributes@OR@CreateHardLink@OR@CreateSymbolicLink)[AW]?|<none>|0"
    "low-level file API|DeviceIoControl|<none>|0"
    "NT file API|(NtCreateFile@OR@ZwCreateFile@OR@NtSetInformationFile@OR@ZwSetInformationFile)|<none>|0"
    "CRT file API|(fopen@OR@_wfopen@OR@fopen_s@OR@_wfopen_s@OR@freopen@OR@_wfreopen@OR@freopen_s@OR@_wfreopen_s@OR@_open@OR@_wopen@OR@_sopen_s@OR@_wsopen_s@OR@_creat@OR@_wcreat@OR@_wremove@OR@_wunlink@OR@_wrename@OR@_chmod@OR@_wchmod@OR@_utime@OR@_wutime)|<none>|0"
    "std::fstream|std::fstream|<none>|0")
# The one preprocessor conditional that may be in a file the Agent reads: this exact line, once, in this file (relative to the repository
# root). Its only effect is to refuse more when the Nikon SDK definition is present, and the isolation stops configure when it is.
set(allowed_conditional_file "src/phase0/hardware_process_lease.cpp")
set(allowed_conditional_line "#if defined(A0_NIKON_SDK_AVAILABLE)")
# What follows the start of a line in a line marker or a hidden directive (a0_check_files): # or %:, then line, a digit, a comment or a
# backslash. No file that a unit reads has one.
set(line_marker_tail "[ \t]*(#|%:)[ \t]*(line([^A-Za-z0-9_]|$)|[0-9]|/|\\\\)")

# ---------------------------------------------------------------------------------------------------------------------------
# The estimate of the live C (#351, #437; ADR-0050 (c)). The Agent runs the development preview's estimate inside the camera agent, through
# one entrance that the main gives the stage 2 session (WpdAgentStage2Boundaries::live_estimate); nothing else of the Agent reaches the
# estimate, and the estimate sends nothing (tests/wpd_camera_agent_session_source_tests.cmake reads the estimate path for that).
#   Names     each name of estimate_names may stand only at the paths listed with it and exactly as often as listed there: a listed file
#             that the unit reads holds the name exactly that often, and every other file of every unit holds it not at all. Scope main:
#             only the Agent's main unit is allowed the paths (no other unit and not the product path); scope all: any unit.
#   Counting  every identifier of the text that contains a name is read whole (a run of letters, digits and _, not a part of one): the
#             identifier that is the name is counted, and one that only contains it (a character added before or after the name) is
#             refused wherever it stands. A name in a string literal is counted like any other word (the check does not parse strings, so a
#             string is not a place to hide a name); a name in a comment is not counted, because the preprocessed text has no comments and
#             the files that are read as files are read with their comments removed: a comment is not compiled.
#   Reads     the estimate header is a forbidden include for every unit, except for the main unit at its one exact path; it is on the
#             list of the main's headers; among the files that the main unit reads, it is included once, by wpd_camera_agent_main.cpp,
#             and no file that the main unit reads includes a name that is not written in quotes or angle brackets.
#   The main  ProductBoundaries is the fixed text main_boundaries_body (token by token, a0_focus_canonical), which gives the entrance once;
#             the main file names the entrance once (there) and names no other name of estimate_names.
set(estimate_header src/phase0/include/a0/phase0/experimental/live_registration_estimate.hpp)
set(estimate_main src/phase0/wpd_camera_agent_main.cpp)
# name|scope|path|count|path|count...
set(estimate_names
    "EstimateLiveRegistration|main|${estimate_header}|2"
    "LiveEstimateDetail|main|${estimate_header}|2"
    "ConnectedLiveEstimatorEntrance|main|${estimate_header}|1|${estimate_main}|1"
    "EstimateRegistrationOnGrid|all|src/m2/include/a0/m2/experimental/content_registration.hpp|1|src/m2/content_registration.cpp|1|${estimate_header}|1")
set(main_boundaries_signature "WpdAgentStage2Boundaries ProductBoundaries() {")
set(main_boundaries_body [==[
    WpdAgentStage2Boundaries boundaries;
    boundaries.settings_folder = AgentSettingsFolder();
    boundaries.encoder = [](const LiveFramePixels& frame) { return AgentCompositeJpegOnLaneThread(frame); };
    boundaries.live_estimate = ConnectedLiveEstimatorEntrance();
    boundaries.live_worker_run = MakeWpdAgentLiveWorkerRun();
    return boundaries;
]==])

# ---------------------------------------------------------------------------------------------------------------------------
# The focus press (LIVE_FOCUS_ENABLED, from A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS). In the standard build the two focus operation codes stay
# forbidden everywhere by the list above, every integer literal is read as a number and must not be either code (the literal check below),
# and two more checks hold (the product camera's BetweenFrames is empty and the gate's focus entrance is declared and never called or
# defined).
# In the focus build the two codes are allowed in exactly two fixed functions and nowhere else, and only after every part below holds:
#   generation  live_focus_operation.hpp, BuildLiveFocusRequest: defined once, and its whole body is the fixed text focus_build_body (the
#               one choice between the two codes, the one direction, near 1 and far 2, the one step and exactly two arguments added);
#               the step constant is fixed at 10;
#   comparison  wpd_product_live_focus.hpp, WpdProductLiveGate::AdmitFocus: defined once, and its whole body is the fixed text
#               focus_admit_body (the one comparison of each code with its argument count, the expected direction and step, four fields
#               and two arguments read);
#   send port   the product camera calls AdmitFocus once, in Send, in the same statement as the ordinary Admit and before the send guard and
#               the one SendCommand; the turn is made with the camera's gate once; BetweenFrames is the one call of the shared worker step;
#               RunReserved stands only in wpd_product_live_focus.hpp.
# The two bodies are compared token by token (a0_focus_canonical), not expression by expression: a word put before an allowed comparison
# or a number put after it changes the body and is refused. The two whole definitions (and the send port's texts) are then replaced by
# neutral words, and every check above (forbidden words with the two codes, one send port, gate held by value, Admit with one argument)
# runs unchanged on what remains. On top of that, every integer literal of every unit of the focus build is read as a number
# (hexadecimal, decimal, octal and binary, any case, leading zeros, digit separators and suffixes) and its low 32 bits must not be either
# code: a code written another way, or with other upper bits, is refused anywhere. A value that is computed (0x9203+1) is not a literal
# and is not seen by that part; the last guard against it is the comparison at the send port.
# What the fixed bodies stand on is not fixed here: the functions they call (ProductLiveUnsigned32 and ProductLiveGuid of
# wpd_product_live_gate.hpp, BuildWpdLiveViewOperation of wpd_live_view_codec.cpp) and the != of two GUIDs (guiddef.h of the SDK). A change
# there changes what the two bodies do without changing their text. Those functions are not replaced by neutral words, so the forbidden
# words and the literal check still read them, and the tests run the two bodies with them (tests/wpd_product_live_gate_tests.cpp and
# tests/wpd_product_live_focus_camera_tests.cpp).
if(NOT DEFINED LIVE_FOCUS_ENABLED)
    set(LIVE_FOCUS_ENABLED OFF)
endif()
set(focus_build_signature "inline WpdValues BuildLiveFocusRequest(LiveFocusAction action){")
set(focus_generation "action==LiveFocusAction::AutoFocus?0x90c1:0x9204")
set(focus_direction "value.ulVal=action==LiveFocusAction::Near?1:2;")
set(focus_step "value.ulVal=LiveFineFocusSteps;")
set(focus_step_constant "inline constexpr DWORD LiveFineFocusSteps=10;")
set(focus_opcode_set "SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,")
set(focus_admit_signature "inline bool WpdProductLiveGate::AdmitFocus(ProductLiveFocusTurn& turn, IPortableDeviceValues* request, Clock::time_point now) {")
set(focus_compare_af "opcode != 0x90c1 || count != 0")
set(focus_compare_fine "opcode != 0x9204 || count != 2")
set(focus_expected "const DWORD expected[]{turn.action_ == LiveFocusAction::Near ? 1U : 2U, LiveFineFocusSteps};")
set(focus_fields "fields != 4")
set(focus_argument_loop "for (DWORD i = 0; i < 2; ++i)")
# The whole bodies of the two functions, as the compiler sees them (the text between the braces of the definition). They are compared
# in the canonical form of a0_focus_canonical: a change of any token (a word put before a comparison, a number added after it, an
# offset added to the generation) is refused, a change of the spaces only is not. The two bodies use no macro on purpose (HRESULT{} is
# S_OK), so the text after the preprocessor is the text of the source. Change a body, its source and this text together.
set(focus_build_body [==[
    if(!ValidLiveFocusAction(action))throw std::invalid_argument("invalid focus action");
    auto request=BuildWpdLiveViewOperation(WpdLiveViewOperation::Start);
    if(request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,
        action==LiveFocusAction::AutoFocus?0x90c1:0x9204)!=HRESULT{})throw std::runtime_error("focus opcode");
    if(action!=LiveFocusAction::AutoFocus){
        Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
        if(request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&args)!=HRESULT{})throw std::runtime_error("focus args");
        PROPVARIANT value{};value.vt=VT_UI4;value.ulVal=action==LiveFocusAction::Near?1:2;
        if(args->Add(&value)!=HRESULT{})throw std::runtime_error("focus direction");
        value.ulVal=LiveFineFocusSteps;if(args->Add(&value)!=HRESULT{})throw std::runtime_error("focus step");
    }
    return request;
]==])
set(focus_admit_body [==[
    const auto refuse = [this] { ++rejected_; return false; };
    std::lock_guard lock(turn.mutex_);
    if (&turn.gate_ != this || turn.phase_ != ProductLiveFocusTurn::Phase::Armed ||
        turn.worker_ != std::this_thread::get_id()) return refuse();
    turn.phase_ = ProductLiveFocusTurn::Phase::Consumed;
    if (state_ != State::Idle || !started_ || stopped_ || failed_ || now >= turn.deadline_ || !request) return refuse();
    DWORD fields{}, id{}, opcode{}, count{};
    GUID category{};
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
    if (request->GetCount(&fields) != HRESULT{} || fields != 4 ||
        !ProductLiveGuid(request, WPD_PROPERTY_COMMON_COMMAND_CATEGORY, category) ||
        !ProductLiveUnsigned32(request, WPD_PROPERTY_COMMON_COMMAND_ID, id) ||
        category != WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE.fmtid ||
        id != WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE.pid ||
        !ProductLiveUnsigned32(request, WPD_PROPERTY_MTP_EXT_OPERATION_CODE, opcode) ||
        request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &args) != HRESULT{} ||
        !args || args->GetCount(&count) != HRESULT{}) return refuse();
    if (turn.action_ == LiveFocusAction::AutoFocus) {
        if (opcode != 0x90c1 || count != 0) return refuse();
    } else {
        if (opcode != 0x9204 || count != 2) return refuse();
        const DWORD expected[]{turn.action_ == LiveFocusAction::Near ? 1U : 2U, LiveFineFocusSteps};
        for (DWORD i = 0; i < 2; ++i) {
            PROPVARIANT arg{};
            const bool ok = args->GetAt(i, &arg) == HRESULT{} && arg.vt == VT_UI4 && arg.ulVal == expected[i];
            PropVariantClear(&arg);
            if (!ok) return refuse();
        }
    }
    ++admitted_;
    state_ = State::ExecutePending;
    return true;
]==])
set(focus_camera_admission "gate_.AdmitFocus(*focus,request,Clock::now())")
set(focus_camera_turn "ProductLiveFocusTurn focus_turn_{gate_};")
set(focus_camera_between "void BetweenFrames(){(void)ProductLiveFocusBetweenFrames(focus_turn_,*this);}")
set(focus_camera_drive "reply=Send(request.Get(),&focus_turn_);")
# The move of the AF frame (LIVE_AF_AREA_ENABLED, from A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA; #426). It stands on the focus build and nothing else of this
# file is loosened for it. In every other build the AF frame's operation code stays forbidden everywhere (the list above and the literal check) and
# tests/wpd_camera_agent_isolation_strict.cmake refuses its names. In the build with the move the code is allowed in the whole bodies of two fixed
# functions of wpd_product_live_af_area.hpp and nowhere else, only after every part below holds:
#   generation  BuildLiveAfAreaRequest: defined once, its whole body is the fixed text af_build_body (the code, two arguments added);
#   comparison  WpdProductLiveGate::AdmitAfArea: defined once, its whole body is the fixed text af_admit_body (the code and two arguments, the
#               position of the armed reservation, four fields);
#   send port   the camera calls AdmitAfArea once, in the one statement of Send that holds the three admissions (af_camera_statement), before
#               the send guard and the one SendCommand; the move is sent through the one statement af_camera_drive; the worker step is af_camera_between.
# The comparison with the fixed bodies, the masks and the literal check are those of the focus press (a0_focus_canonical, a0_focus_mask): the
# two definitions are replaced by neutral words and every other check, the literal check included, runs on what remains.
if(NOT DEFINED LIVE_AF_AREA_ENABLED)
    set(LIVE_AF_AREA_ENABLED OFF)
endif()
if(LIVE_AF_AREA_ENABLED AND NOT LIVE_FOCUS_ENABLED)
    message(FATAL_ERROR "wpd camera agent source check: LIVE_AF_AREA_ENABLED needs LIVE_FOCUS_ENABLED")
endif()
# The merged-picture move (LIVE_AF_AREA_JOINED_ENABLED, from A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED; #442). It adds no operation code
# and no send statement: the joined session only reserves. What it adds is read below: the headers its build reads and the names of the
# joined session. The second press of a double click on that picture (one AF after the move; its build option, its chain flag, its deadline
# and its function) was withdrawn in #444 and removed in #456: no build holds any name of it.
if(NOT DEFINED LIVE_AF_AREA_JOINED_ENABLED)
    set(LIVE_AF_AREA_JOINED_ENABLED OFF)
endif()
if(LIVE_AF_AREA_JOINED_ENABLED AND NOT LIVE_AF_AREA_ENABLED)
    message(FATAL_ERROR "wpd camera agent source check: LIVE_AF_AREA_JOINED_ENABLED needs LIVE_AF_AREA_ENABLED")
endif()
# The capture with Live View open (LIVE_OPEN_CAPTURE_ENABLED, from A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE; #426 stage 4, ADR-0044). It adds
# no operation code, no send statement and no header of the product path: the cameras of the focus builds can lend their open session in
# every focus build (wpd_product_live_loan.hpp), and the stage 3 session asks for the hold only when its four boundaries are installed. What
# the option changes is the one header of its folder, whose two texts are fixed here (compared as a0_focus_canonical compares a body).
if(NOT DEFINED LIVE_OPEN_CAPTURE_ENABLED)
    set(LIVE_OPEN_CAPTURE_ENABLED OFF)
endif()
if(LIVE_OPEN_CAPTURE_ENABLED AND NOT LIVE_FOCUS_ENABLED)
    message(FATAL_ERROR "wpd camera agent source check: LIVE_OPEN_CAPTURE_ENABLED needs LIVE_FOCUS_ENABLED")
endif()
set(capture_folder_header a0/phase0/agent_live_capture/wpd_agent_live_open_capture.hpp)
set(capture_off_text "template<class Boundaries> void InstallAgentLiveOpenCapture(Boundaries&){}")
set(capture_on_text
    "template<class Boundaries> void InstallAgentLiveOpenCapture(Boundaries& boundaries){ InstallWpdAgentLiveOpenCapture(boundaries); }")
# The names with which the hold of the Live View sessions could be installed past the folder of the option: the function behind the folder,
# the four boundaries of the stage 3 session and the three functions of the stage 2 session that they call.
set(capture_hold_names InstallWpdAgentLiveOpenCapture capture_hold_begin capture_hold_cancel capture_loan_end capture_loan_abort
    BeginStillHold EndStillLoan AbortStillLoan)
set(af_build_signature "inline WpdValues BuildLiveAfAreaRequest(DWORD x, DWORD y) {")
set(af_admit_signature "inline bool WpdProductLiveGate::AdmitAfArea(ProductLiveFocusTurn& turn, IPortableDeviceValues* request, Clock::time_point now) {")
set(af_build_body [==[
    auto request = BuildWpdLiveViewOperation(WpdLiveViewOperation::Start);
    if (request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, 0x9205) != HRESULT{}) throw std::runtime_error("af area opcode");
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
    if (request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &args) != HRESULT{}) throw std::runtime_error("af area args");
    PROPVARIANT value{};
    value.vt = VT_UI4;
    value.ulVal = x;
    if (args->Add(&value) != HRESULT{}) throw std::runtime_error("af area x");
    value.ulVal = y;
    if (args->Add(&value) != HRESULT{}) throw std::runtime_error("af area y");
    return request;
]==])
set(af_admit_body [==[
    const auto refuse = [this] { ++rejected_; return false; };
    std::lock_guard lock(turn.mutex_);
    if (&turn.gate_ != this || turn.phase_ != ProductLiveFocusTurn::Phase::ArmedAfArea ||
        turn.worker_ != std::this_thread::get_id()) return refuse();
    turn.phase_ = ProductLiveFocusTurn::Phase::Consumed;
    if (state_ != State::Idle || !started_ || stopped_ || failed_ || now >= turn.deadline_ || !request) return refuse();
    if (turn.spot_.width < 1 || turn.spot_.height < 1 || turn.spot_.x >= turn.spot_.width || turn.spot_.y >= turn.spot_.height) return refuse();
    DWORD fields{}, id{}, opcode{}, count{};
    GUID category{};
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
    if (request->GetCount(&fields) != HRESULT{} || fields != 4 ||
        !ProductLiveGuid(request, WPD_PROPERTY_COMMON_COMMAND_CATEGORY, category) ||
        !ProductLiveUnsigned32(request, WPD_PROPERTY_COMMON_COMMAND_ID, id) ||
        category != WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE.fmtid ||
        id != WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE.pid ||
        !ProductLiveUnsigned32(request, WPD_PROPERTY_MTP_EXT_OPERATION_CODE, opcode) ||
        request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &args) != HRESULT{} ||
        !args || args->GetCount(&count) != HRESULT{}) return refuse();
    if (opcode != 0x9205 || count != 2) return refuse();
    const DWORD expected[]{turn.spot_.x, turn.spot_.y};
    for (DWORD i = 0; i < 2; ++i) {
        PROPVARIANT arg{};
        const bool ok = args->GetAt(i, &arg) == HRESULT{} && arg.vt == VT_UI4 && arg.ulVal == expected[i];
        PropVariantClear(&arg);
        if (!ok) return refuse();
    }
    ++admitted_;
    state_ = State::ExecutePending;
    return true;
]==])
set(af_operation_code "0x9205")
set(af_camera_admission "gate_.AdmitAfArea(*focus,request,Clock::now())")
set(af_camera_statement "if(drive?(af_area?!gate_.AdmitAfArea(*focus,request,Clock::now()):!gate_.AdmitFocus(*focus,request,Clock::now())):!gate_.Admit(request))")
set(af_camera_drive "reply=Send(request,&focus_turn_,true);")
set(af_camera_between "void AfAreaBetweenFrames(){(void)ProductLiveAfAreaStep(focus_turn_,*this);}")
# The files of the merged picture: the session that reserves, the writer of its answer and the pure geometry,
# and the writer of the answer of the marks of the AF frames (afAreaMarks, read in every build with the move of the AF frame): none of them sends.
set(af_joined_files_regex "/(wpd_product_live_af_area_joined_session|wpd_camera_agent_v3_af_area_joined|wpd_camera_agent_v3_af_area_marks|live_composite_point)[.]hpp$")
# What none of those files holds: a send, an admission, a request builder, the gate or the product camera.
set(af_joined_forbidden_regex "SendCommand|AdmitAfArea|AdmitFocus|BuildLiveAfAreaRequest|BuildLiveFocusRequest|RunLiveAfArea|RunReserved|WpdProductLiveGate|ProductLiveCamera|[.>]Admit[ \t\n]*[(]|(^|[^A-Za-z0-9_])gate_([^A-Za-z0-9_]|$)")
# 0x90C1 and 0x9204 (the focus codes) and 0x9205 (the move of the AF frame) as decimal numbers.
set(focus_opcode_values 37057 37380 37381)
# 0x1016 (SetDevicePropValue, the operation code of the camera settings write) as a decimal number. The word check sees the hexadecimal
# spelling only; this one reads every integer literal of every unit, so no other spelling of the code stands anywhere.
set(settings_opcode_values 4118)
if(NOT DEFINED SETTINGS_WRITE_ENABLED)
    set(SETTINGS_WRITE_ENABLED OFF)
endif()

# How often `literal` stands in `text` (no regular expression).
function(a0_count_literal text literal out)
    set(number 0)
    string(LENGTH "${literal}" length)
    while(TRUE)
        string(FIND "${text}" "${literal}" at)
        if(at EQUAL -1)
            break()
        endif()
        math(EXPR number "${number}+1")
        math(EXPR next "${at}+${length}")
        string(SUBSTRING "${text}" ${next} -1 text)
    endwhile()
    set(${out} ${number} PARENT_SCOPE)
endfunction()

# The body of the function whose definition starts with `signature` (empty when it is not found).
function(a0_body_of text signature out)
    string(FIND "${text}" "${signature}" at)
    if(at EQUAL -1)
        set(${out} "" PARENT_SCOPE)
        return()
    endif()
    string(LENGTH "${signature}" length)
    math(EXPR start "${at}+${length}")
    a0_balanced("${text}" ${start} "{" "}" body)
    set(${out} "${body}" PARENT_SCOPE)
endfunction()

# Appends to the caller's `violations` unless `literal` stands exactly `expected` times in `text`. (A function, not a macro: the texts hold
# backslashes and quotes that a macro would read again.)
function(a0_focus_expect_count text literal expected label)
    a0_count_literal("${text}" "${literal}" number)
    if(NOT number EQUAL ${expected})
        set(updated "${violations}")
        list(APPEND updated "${label} stands ${number} times (${expected} allowed)")
        set(violations "${updated}" PARENT_SCOPE)
    endif()
endfunction()

# The low 32 bits of a C++ integer literal (lower case), or empty when it is not one.
function(a0_literal_low32 token out)
    string(REPLACE "'" "" digits "${token}")
    string(REGEX REPLACE "[ulz]+$" "" digits "${digits}")
    set(base 10)
    if(digits MATCHES "^0x")
        set(base 16)
        string(SUBSTRING "${digits}" 2 -1 digits)
    elseif(digits MATCHES "^0b")
        set(base 2)
        string(SUBSTRING "${digits}" 2 -1 digits)
    elseif(digits MATCHES "^0[0-9]")
        set(base 8)
        string(SUBSTRING "${digits}" 1 -1 digits)
    endif()
    string(LENGTH "${digits}" length)
    if(length EQUAL 0)
        set(${out} "" PARENT_SCOPE)
        return()
    endif()
    set(value 0)
    set(index 0)
    while(index LESS length)
        string(SUBSTRING "${digits}" ${index} 1 character)
        string(FIND "0123456789abcdef" "${character}" digit)
        if(digit EQUAL -1 OR NOT digit LESS base)
            set(${out} "" PARENT_SCOPE)
            return()
        endif()
        math(EXPR value "(${value}*${base}+${digit})%4294967296")
        math(EXPR index "${index}+1")
    endwhile()
    set(${out} ${value} PARENT_SCOPE)
endfunction()

# Every integer literal of `text` whose low 32 bits are one of the two focus codes or the code of the move of the AF frame.
function(a0_focus_opcode_literals text out)
    string(TOLOWER "${text}" lower)
    # The match keeps the one character before the number. A CMake list reads `[` and `]` as a bracket that holds the separators up to its
    # close, and `;` and `\` as list syntax: a token such as `[6` would swallow every later token into one element, and the numbers after it
    # would not be read. The four characters are none of the characters of a number and all of them stand before one only as that one
    # character, so a space in their place gives the same tokens.
    string(REPLACE "[" " " lower "${lower}")
    string(REPLACE "]" " " lower "${lower}")
    string(REPLACE ";" " " lower "${lower}")
    string(REPLACE "\\" " " lower "${lower}")
    string(REGEX MATCHALL "(^|[^0-9a-z_.'])(0x[0-9a-f']+|0b[01']+|[0-9][0-9']*)[ulz]*" tokens "${lower}")
    list(TRANSFORM tokens REPLACE "^[^0-9]" "")
    list(REMOVE_DUPLICATES tokens)
    set(violations "")
    foreach(token IN LISTS tokens)
        string(REGEX REPLACE "^(0x|0b)" "" significant "${token}")
        string(REGEX REPLACE "['ulz]" "" significant "${significant}")
        string(LENGTH "${significant}" significant_length)
        # 0x90C1, 0x9204 and 0x9205 need at least four hexadecimal, five decimal, six octal or sixteen binary digits.
        if(significant_length LESS 4)
            continue()
        endif()
        a0_literal_low32("${token}" value)
        if(NOT "${value}" STREQUAL "" AND "${value}" IN_LIST focus_opcode_values)
            list(APPEND violations "an integer literal (${token}) has the value of a focus operation code")
        endif()
        if(NOT "${value}" STREQUAL "" AND "${value}" IN_LIST settings_opcode_values)
            list(APPEND violations "an integer literal (${token}) has the value of the settings write operation code")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The canonical form of a text for the whole-body comparison. Every run of white space becomes one space; the space then stays only
# between two characters of words (letters, digits, _) or between two characters of operators, where taking it away would join two
# tokens into another one (`+ +i` is not `++i`), and is taken away everywhere else. Two texts with the same canonical form have the same
# tokens in the same order.
function(a0_focus_canonical text out)
    string(REGEX REPLACE "[ \t\r\n]+" " " text "${text}")
    string(STRIP "${text}" text)
    # Two passes: a match takes the character after the space, so the next space of `a b c` is only seen by the second pass.
    foreach(pass 1 2)
        string(REGEX REPLACE "([A-Za-z0-9_]) ([A-Za-z0-9_])" "\\1@KEEP@\\2" text "${text}")
        string(REGEX REPLACE "([-+*/%^&|<>=!:.~?]) ([-+*/%^&|<>=!:.~?])" "\\1@KEEP@\\2" text "${text}")
    endforeach()
    string(REPLACE " " "" text "${text}")
    string(REPLACE "@KEEP@" " " text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# The whole definition (the signature, the body and its closing brace) of the function whose definition starts with `signature` in
# `text`, and whether its body has the canonical form of `fixed`. The definition is empty when the signature is not in the text.
function(a0_focus_definition text signature fixed out_definition out_matches)
    set(${out_definition} "" PARENT_SCOPE)
    set(${out_matches} FALSE PARENT_SCOPE)
    string(FIND "${text}" "${signature}" at)
    if(at EQUAL -1)
        return()
    endif()
    a0_body_of("${text}" "${signature}" body)
    set(${out_definition} "${signature}${body}}" PARENT_SCOPE)
    if("${body}" STREQUAL "")
        return()
    endif()
    a0_focus_canonical("${body}" seen)
    a0_focus_canonical("${fixed}" wanted)
    if("${seen}" STREQUAL "${wanted}")
        set(${out_matches} TRUE PARENT_SCOPE)
    endif()
endfunction()

# The two places and the send port, replaced by neutral words. The two places are replaced as whole definitions, and only when their
# bodies are the fixed ones: nothing written next to an allowed expression can hide behind the replacement, and a body that was changed
# stays in the text, where the forbidden codes and the literal check see it.
function(a0_focus_mask text out)
    foreach(kind build admit)
        a0_focus_definition("${text}" "${focus_${kind}_signature}" "${focus_${kind}_body}" definition matches)
        if(matches)
            string(REPLACE "${definition}" "permitted_focus_${kind}_definition" text "${text}")
        endif()
    endforeach()
    string(REPLACE "${focus_camera_admission}" "permitted_focus_admission(*focus,request,Clock::now())" text "${text}")
    string(REPLACE "${focus_camera_turn}" "ProductLiveFocusTurn focus_turn_{permitted_focus_gate};" text "${text}")
    if(LIVE_AF_AREA_ENABLED)
        foreach(kind build admit)
            a0_focus_definition("${text}" "${af_${kind}_signature}" "${af_${kind}_body}" definition matches)
            if(matches)
                string(REPLACE "${definition}" "permitted_af_${kind}_definition" text "${text}")
            endif()
        endforeach()
        string(REPLACE "${af_camera_admission}" "permitted_af_admission(*focus,request,Clock::now())" text "${text}")
    endif()
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# The two places and the send port of the focus build. operation: the text of live_focus_operation.hpp; gate: the text of
# wpd_product_live_focus.hpp; camera: the text of the product camera; all: every repository line of the unit.
function(a0_focus_site_violations operation gate camera all out)
    set(violations "")
    a0_body_of("${operation}" "${focus_build_signature}" build)
    a0_body_of("${gate}" "${focus_admit_signature}" admit)
    if("${build}" STREQUAL "" OR "${admit}" STREQUAL "")
        list(APPEND violations "BuildLiveFocusRequest or WpdProductLiveGate::AdmitFocus is not found: the check may be blind")
    endif()
    # The unit of permission is the whole function: each of the two is defined once, and its body is the fixed one, token by token.
    a0_focus_expect_count("${all}" "${focus_build_signature}" 1 "the definition of BuildLiveFocusRequest in the unit")
    a0_focus_expect_count("${all}" "${focus_admit_signature}" 1 "the definition of WpdProductLiveGate::AdmitFocus in the unit")
    a0_focus_definition("${operation}" "${focus_build_signature}" "${focus_build_body}" build_definition build_fixed)
    a0_focus_definition("${gate}" "${focus_admit_signature}" "${focus_admit_body}" admit_definition admit_fixed)
    if(NOT build_fixed)
        list(APPEND violations "the body of BuildLiveFocusRequest is not the fixed one (tests/wpd_camera_agent_source_tests.cmake focus_build_body)")
    endif()
    if(NOT admit_fixed)
        list(APPEND violations "the body of WpdProductLiveGate::AdmitFocus is not the fixed one (tests/wpd_camera_agent_source_tests.cmake focus_admit_body)")
    endif()
    # Generation: one choice, one direction, one step, two arguments, all inside BuildLiveFocusRequest.
    a0_focus_expect_count("${all}" "${focus_generation}" 1 "the focus generation in the unit")
    a0_focus_expect_count("${build}" "${focus_generation}" 1 "the focus generation in BuildLiveFocusRequest")
    a0_focus_expect_count("${all}" "${focus_direction}" 1 "the focus direction in the unit")
    a0_focus_expect_count("${build}" "${focus_direction}" 1 "the focus direction in BuildLiveFocusRequest")
    a0_focus_expect_count("${all}" "${focus_step}" 1 "the focus step in the unit")
    a0_focus_expect_count("${build}" "${focus_step}" 1 "the focus step in BuildLiveFocusRequest")
    a0_focus_expect_count("${all}" "${focus_step_constant}" 1 "the fixed focus step of 10")
    a0_focus_expect_count("${build}" "${focus_opcode_set}" 1 "the operation code set in BuildLiveFocusRequest")
    a0_count("${build}" "args->Add[ \t\n]*[(]" added)
    a0_count("${operation}" "->Add[ \t\n]*[(]" added_in_file)
    if(NOT added EQUAL 2 OR NOT added_in_file EQUAL 2)
        list(APPEND violations "BuildLiveFocusRequest adds ${added} arguments (${added_in_file} in its file); two are allowed")
    endif()
    # Comparison: one of each code, inside AdmitFocus, with the expected direction and step and the shape of the request.
    a0_focus_expect_count("${all}" "${focus_compare_af}" 1 "the AF comparison in the unit")
    a0_focus_expect_count("${admit}" "${focus_compare_af}" 1 "the AF comparison in AdmitFocus")
    a0_focus_expect_count("${all}" "${focus_compare_fine}" 1 "the fine drive comparison in the unit")
    a0_focus_expect_count("${admit}" "${focus_compare_fine}" 1 "the fine drive comparison in AdmitFocus")
    a0_focus_expect_count("${admit}" "${focus_expected}" 1 "the expected direction and step in AdmitFocus")
    a0_focus_expect_count("${admit}" "${focus_fields}" 1 "the four fields of the request in AdmitFocus")
    a0_focus_expect_count("${admit}" "${focus_argument_loop}" 1 "the two arguments read in AdmitFocus")
    # The send port: AdmitFocus is declared by the gate, defined beside the turn and called once, by the camera's Send.
    a0_count("${all}" "AdmitFocus[ \t\n]*[(]" admissions)
    if(NOT admissions EQUAL 3)
        list(APPEND violations "AdmitFocus stands ${admissions} times (its declaration, its definition and one call)")
    endif()
    a0_focus_expect_count("${camera}" "${focus_camera_admission}" 1 "the camera's focus admission")
    a0_focus_expect_count("${all}" "${focus_camera_admission}" 1 "the focus admission in the unit")
    a0_focus_expect_count("${camera}" "${focus_camera_turn}" 1 "the camera's turn")
    a0_focus_expect_count("${all}" "focus_turn_{gate_}" 1 "a turn made with the gate")
    # One turn in the unit, whatever its name: the type followed by a name stands for the head of the class (`ProductLiveFocusTurn final`) and
    # the camera's turn only; the type followed by a bracket for the two constructors of the class only (a turn made without a name); and the
    # type is no template argument (a turn made by make_unique, optional or a container).
    a0_count("${all}" "ProductLiveFocusTurn[ \t\n]+[A-Za-z_][A-Za-z0-9_]*" turn_declarations)
    if(NOT turn_declarations EQUAL 2)
        list(APPEND violations "the turn type is followed by a name ${turn_declarations} times (the class and the camera's turn only)")
    endif()
    a0_count("${all}" "ProductLiveFocusTurn[ \t\n]*[{(]" turn_constructions)
    if(NOT turn_constructions EQUAL 2)
        list(APPEND violations "the turn type is followed by a bracket ${turn_constructions} times (the two constructors of the class only)")
    endif()
    a0_count("${all}" "[<,][ \t\n]*ProductLiveFocusTurn[ \t\n]*[>,]" turn_arguments)
    if(NOT turn_arguments EQUAL 0)
        list(APPEND violations "the turn type is a template argument ${turn_arguments} times (none allowed)")
    endif()
    a0_focus_expect_count("${camera}" "${focus_camera_between}" 1 "BetweenFrames as the shared worker step")
    a0_focus_expect_count("${camera}" "${focus_camera_drive}" 1 "the drive through the one send port")
    a0_count("${all}" "RunReserved[ \t\n]*[(]" runs)
    a0_count("${gate}" "RunReserved[ \t\n]*[(]" runs_in_turn)
    if(NOT runs EQUAL 2 OR NOT runs_in_turn EQUAL 2)
        list(APPEND violations "RunReserved stands ${runs} times (${runs_in_turn} in wpd_product_live_focus.hpp); its definition and the shared worker step only")
    endif()
    a0_count("${all}" "ProductLiveFocusBetweenFrames[ \t\n]*[(]" steps)
    if(NOT steps EQUAL 2)
        list(APPEND violations "ProductLiveFocusBetweenFrames stands ${steps} times (its definition and BetweenFrames)")
    endif()
    # The admission of a press, the ordinary admission, the send guard and the send, in this order; the two admissions in one statement.
    string(REGEX MATCH "WpdLiveViewExchange[ \t]+Send[ \t]*[(][^)]*[)][ \t\n]*[{]" signature "${camera}")
    set(send "")
    if(NOT "${signature}" STREQUAL "")
        a0_body_of("${camera}" "${signature}" send)
    endif()
    string(FIND "${send}" "${focus_camera_admission}" at_focus)
    string(FIND "${send}" "gate_.Admit(request)" at_admit)
    string(FIND "${send}" "ProductLiveSendGuard guard{" at_guard)
    a0_position("${send}" "SendCommand[ \t\n]*[(]" at_send)
    if(at_focus EQUAL -1 OR at_admit EQUAL -1 OR NOT at_focus LESS at_admit OR NOT at_admit LESS at_guard OR NOT at_guard LESS at_send)
        list(APPEND violations "the focus admission is not in Send before the ordinary Admit, the send guard and the one SendCommand")
    else()
        math(EXPR between_length "${at_admit}-${at_focus}")
        string(SUBSTRING "${send}" ${at_focus} ${between_length} between)
        string(FIND "${between}" ";" statement_end)
        if(NOT statement_end EQUAL -1)
            list(APPEND violations "the focus admission and the ordinary Admit are not one statement")
        endif()
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The two places and the send port of the move of the AF frame (the build with it only). afgate: the text of wpd_product_live_af_area.hpp;
# camera: the text of the product camera; all: every repository line of the unit.
function(a0_af_site_violations afgate camera all out)
    set(violations "")
    a0_body_of("${afgate}" "${af_build_signature}" build)
    a0_body_of("${afgate}" "${af_admit_signature}" admit)
    if("${build}" STREQUAL "" OR "${admit}" STREQUAL "")
        list(APPEND violations "BuildLiveAfAreaRequest or WpdProductLiveGate::AdmitAfArea is not found: the check may be blind")
    endif()
    a0_focus_expect_count("${all}" "${af_build_signature}" 1 "the definition of BuildLiveAfAreaRequest in the unit")
    a0_focus_expect_count("${all}" "${af_admit_signature}" 1 "the definition of WpdProductLiveGate::AdmitAfArea in the unit")
    a0_focus_definition("${afgate}" "${af_build_signature}" "${af_build_body}" build_definition build_fixed)
    a0_focus_definition("${afgate}" "${af_admit_signature}" "${af_admit_body}" admit_definition admit_fixed)
    if(NOT build_fixed)
        list(APPEND violations "the body of BuildLiveAfAreaRequest is not the fixed one (tests/wpd_camera_agent_source_tests.cmake af_build_body)")
    endif()
    if(NOT admit_fixed)
        list(APPEND violations "the body of WpdProductLiveGate::AdmitAfArea is not the fixed one (tests/wpd_camera_agent_source_tests.cmake af_admit_body)")
    endif()
    # The operation code of the move stands twice in the unit: once in each of the two functions.
    a0_focus_expect_count("${all}" "${af_operation_code}" 2 "the operation code of the move of the AF frame in the unit")
    a0_focus_expect_count("${build}" "${af_operation_code}" 1 "the operation code of the move in BuildLiveAfAreaRequest")
    a0_focus_expect_count("${admit}" "${af_operation_code}" 1 "the operation code of the move in AdmitAfArea")
    a0_count("${build}" "args->Add[ \t\n]*[(]" added)
    if(NOT added EQUAL 2)
        list(APPEND violations "BuildLiveAfAreaRequest adds ${added} arguments; two are allowed")
    endif()
    # The request is built in one place and admitted in one place: BuildLiveAfAreaRequest stands as its definition and one call (the hook of the
    # worker step), AdmitAfArea as its declaration, its definition and one call (the camera's Send).
    a0_count("${all}" "BuildLiveAfAreaRequest[ \t\n]*[(]" builds)
    if(NOT builds EQUAL 2)
        list(APPEND violations "BuildLiveAfAreaRequest stands ${builds} times (its definition and one call)")
    endif()
    a0_count("${all}" "AdmitAfArea[ \t\n]*[(]" admissions)
    if(NOT admissions EQUAL 3)
        list(APPEND violations "AdmitAfArea stands ${admissions} times (its declaration, its definition and one call)")
    endif()
    a0_focus_expect_count("${camera}" "${af_camera_admission}" 1 "the camera's admission of the move")
    a0_focus_expect_count("${all}" "${af_camera_admission}" 1 "the admission of the move in the unit")
    a0_focus_expect_count("${camera}" "${af_camera_statement}" 1 "the camera's one statement of the three admissions")
    a0_focus_expect_count("${camera}" "${af_camera_drive}" 1 "the move sent through the one send port")
    a0_focus_expect_count("${camera}" "${af_camera_between}" 1 "the worker step of the move")
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Appends to the caller's `violations` unless the regular expression `regex` matches exactly `expected` times in `text`.
function(a0_chain_expect_regex text regex expected label)
    a0_count("${text}" "${regex}" number)
    if(NOT number EQUAL ${expected})
        set(updated "${violations}")
        list(APPEND updated "${label} stands ${number} times (${expected} allowed)")
        set(violations "${updated}" PARENT_SCOPE)
    endif()
endfunction()

# The merged picture (#442), read in every build with the focus press; and the names of its removed second press (the chain of the double
# click: a flag that carried the AF after the move, its deadline, the function that raised it, its time and its entrance), which no build holds.
# all: every repository line of the unit; afgate: the text of wpd_product_live_af_area.hpp (empty without the move of the AF frame); joined:
# the text of the files of the merged picture (af_joined_files_regex).
function(a0_af_chain_violations afgate all joined out)
    set(violations "")
    # The removed second press: none of its names stands in the unit, whichever build it is.
    a0_chain_expect_regex("${all}" "af_then_focus_" 0 "the name af_then_focus_")
    a0_chain_expect_regex("${all}" "follow_deadline_" 0 "the name follow_deadline_")
    a0_chain_expect_regex("${all}" "FollowAfAreaWithFocus|ProductLiveAfAreaFollow" 0 "a name of the second press (FollowAfAreaWithFocus, ProductLiveAfAreaFollow)")
    a0_chain_expect_regex("${all}" "kProductLiveAfAreaFollowWindow" 0 "the name kProductLiveAfAreaFollowWindow")
    a0_chain_expect_regex("${all}" "AfAreaJoinedFollow|FollowProductLiveAfAreaJoined" 0 "a name of the entrance of the second press")
    a0_chain_expect_regex("${all}" "FocusAfterJoinedMove|af_area_follow_press" 0 "a name of the removed press or its boundary")
    # The marks of the AF frames (afAreaMarks): the boundary that answers them is assigned once, by InstallProductLiveAfArea, and only in a build
    # with the move of the AF frame (the declaration of the boundary and its calls are no assignment).
    if(LIVE_AF_AREA_ENABLED)
        set(marks_assigned 1)
    else()
        set(marks_assigned 0)
    endif()
    a0_chain_expect_regex("${all}" "af_area_marks_answer[ \t\n]*=[^=]" ${marks_assigned} "an assignment of af_area_marks_answer")
    # The names of the merged picture stand in the build with it only.
    if(NOT LIVE_AF_AREA_JOINED_ENABLED)
        a0_chain_expect_regex("${all}" "ProductLiveAfAreaJoined|WpdAgentV3AfAreaJoined|WpdAgentV3AfClick|wpd_agent_v3_af_area_joined_detail" 0 "a name of the merged picture in a build without it")
    endif()
    # The files of the merged picture: read in the build with it, never a send word in them.
    if(LIVE_AF_AREA_JOINED_ENABLED)
        if(NOT "${joined}" MATCHES "ReserveProductLiveAfAreaJoined")
            list(APPEND violations "the session of the merged picture is not seen: the check may be blind")
        endif()
    endif()
    if("${joined}" MATCHES "${af_joined_forbidden_regex}")
        list(APPEND violations "a file of the merged picture holds a send, an admission, a request builder, the gate or the product camera")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Everything the focus build asks of one unit's text: the two places, then the unchanged forbidden words and the literals on what remains.
# afgate: the text of wpd_product_live_af_area.hpp (read in the build with the move of the AF frame only); joined: see
# a0_af_chain_violations.
function(a0_focus_all_violations operation gate camera all afgate joined out)
    a0_focus_site_violations("${operation}" "${gate}" "${camera}" "${all}" violations)
    if(LIVE_AF_AREA_ENABLED)
        a0_af_site_violations("${afgate}" "${camera}" "${all}" af_violations)
        list(APPEND violations ${af_violations})
    endif()
    a0_af_chain_violations("${afgate}" "${all}" "${joined}" chain_violations)
    list(APPEND violations ${chain_violations})
    a0_focus_mask("${all}" masked)
    a0_check_forbidden("${masked}" forbidden)
    a0_focus_opcode_literals("${masked}" literals)
    list(APPEND violations ${forbidden} ${literals})
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# ---------------------------------------------------------------------------------------------------------------------------
function(a0_count text regex out)
    # Mark matches before serializing them to a CMake list. A raw match may
    # contain a semicolon, bracket or backslash with list syntax.
    string(ASCII 31 marker)
    string(FIND "${text}" "${marker}" marker_in_source)
    if(NOT marker_in_source EQUAL -1)
        message(FATAL_ERROR "camera agent source check: unexpected control character in source text")
    endif()
    string(REGEX REPLACE "${regex}" "${marker}" marked "${text}")
    string(REGEX MATCHALL "${marker}" found "${marked}")
    list(LENGTH found number)
    set(${out} ${number} PARENT_SCOPE)
endfunction()

# Returns the position of the first match of `regex` in `text`, or -1.
function(a0_position text regex out)
    string(REGEX MATCH "${regex}" found "${text}")
    if("${found}" STREQUAL "")
        set(${out} -1 PARENT_SCOPE)
    else()
        string(FIND "${text}" "${found}" at)
        set(${out} ${at} PARENT_SCOPE)
    endif()
endfunction()

# The text of the bracket that opens just before `start` in `text`: up to its matching close. String literals are skipped. out_found is FALSE (and
# out empty) when no close is found within 12000 characters: a body that is not closed, or one too long to be read here.
function(a0_balanced_search text start open close out out_found)
    string(LENGTH "${text}" total)
    math(EXPR remaining "${total}-${start}")
    if(remaining GREATER 12000)
        set(remaining 12000)
    endif()
    string(SUBSTRING "${text}" ${start} ${remaining} tail)
    string(LENGTH "${tail}" n)
    set(depth 1)
    set(in_string FALSE)
    set(i 0)
    while(i LESS n)
        string(SUBSTRING "${tail}" ${i} 1 c)
        if(in_string)
            if(c STREQUAL "\\")
                math(EXPR i "${i}+1")
            elseif(c STREQUAL "\"")
                set(in_string FALSE)
            endif()
        elseif(c STREQUAL "\"")
            set(in_string TRUE)
        elseif(c STREQUAL "${open}")
            math(EXPR depth "${depth}+1")
        elseif(c STREQUAL "${close}")
            math(EXPR depth "${depth}-1")
            if(depth EQUAL 0)
                string(SUBSTRING "${tail}" 0 ${i} inside)
                set(${out} "${inside}" PARENT_SCOPE)
                set(${out_found} TRUE PARENT_SCOPE)
                return()
            endif()
        endif()
        math(EXPR i "${i}+1")
    endwhile()
    set(${out} "" PARENT_SCOPE)
    set(${out_found} FALSE PARENT_SCOPE)
endfunction()

# The text of the bracket that opens just before `start`: as a0_balanced_search, and a bracket that does not close is a fault of the check, not an empty
# text (an empty text would pass every check of the kind "the body holds no call of ..." without reading anything).
function(a0_balanced text start open close out)
    a0_balanced_search("${text}" ${start} "${open}" "${close}" inside found)
    if(NOT found)
        message(FATAL_ERROR "wpd camera agent source check: the '${open}' that opens at ${start} has no matching '${close}' within 12000 characters "
            "(a text that is not closed, or one too long to be read): the check cannot read it")
    endif()
    set(${out} "${inside}" PARENT_SCOPE)
endfunction()

# TRUE when the text has a comma that is not inside any bracket.
function(a0_has_top_level_comma text out)
    string(LENGTH "${text}" n)
    set(depth 0)
    set(in_string FALSE)
    set(i 0)
    while(i LESS n)
        string(SUBSTRING "${text}" ${i} 1 c)
        if(in_string)
            if(c STREQUAL "\\")
                math(EXPR i "${i}+1")
            elseif(c STREQUAL "\"")
                set(in_string FALSE)
            endif()
        elseif(c STREQUAL "\"")
            set(in_string TRUE)
        elseif(c STREQUAL "(" OR c STREQUAL "{")
            math(EXPR depth "${depth}+1")
        elseif(c STREQUAL ")" OR c STREQUAL "}")
            math(EXPR depth "${depth}-1")
        elseif(c STREQUAL "," AND depth EQUAL 0)
            set(${out} TRUE PARENT_SCOPE)
            return()
        endif()
        math(EXPR i "${i}+1")
    endwhile()
    set(${out} FALSE PARENT_SCOPE)
endfunction()

function(a0_strip_comments text out)
    string(REGEX REPLACE "/[*]([^*]|[*]+[^*/])*[*]+/" "" text "${text}")
    string(REGEX REPLACE "//[^\n]*" "" text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# Reads a preprocessed file and keeps the sections that come from files under the repository. Sets, in the caller's scope:
#   ${prefix}_COUNT, ${prefix}_PATH_<i> (lower case, forward slashes), ${prefix}_RAW_<i> (as written in the #line), ${prefix}_TEXT_<i>
function(a0_load_sections file prefix)
    file(READ "${file}" raw)
    string(REPLACE "\r\n" "\n" raw "${raw}")
    string(REPLACE ";" "@SC@" raw "${raw}")
    string(REPLACE "[" "@LB@" raw "${raw}")
    string(REPLACE "]" "@RB@" raw "${raw}")
    string(REPLACE "\n#line " ";" parts "\n${raw}")
    set(count 0)
    set(in_repo FALSE)
    set(path "")
    set(raw_path "")
    foreach(part IN LISTS parts)
        if(part MATCHES "^[0-9]+ \"([^\"]*)\"[^\n]*\n?(.*)$")
            set(raw_path "${CMAKE_MATCH_1}")
            set(body "${CMAKE_MATCH_2}")
            string(REPLACE "\\\\" "/" path "${raw_path}")
            string(REPLACE "\\" "/" path "${path}")
            string(REGEX REPLACE "/+" "/" path "${path}")
            string(TOLOWER "${path}" path)
            string(FIND "${path}" "${root_lower}/" at)
            if(at EQUAL 0)
                set(in_repo TRUE)
            else()
                set(in_repo FALSE)
            endif()
        elseif(part MATCHES "^[0-9]+[^\n]*\n?(.*)$")
            set(body "${CMAKE_MATCH_1}")
        else()
            continue()
        endif()
        if(in_repo)
            string(REPLACE "@SC@" ";" body "${body}")
            string(REPLACE "@LB@" "[" body "${body}")
            string(REPLACE "@RB@" "]" body "${body}")
            math(EXPR count "${count}+1")
            string(REPLACE "\\\\" "/" original "${raw_path}")
            string(REPLACE "\\" "/" original "${original}")
            string(REGEX REPLACE "([^:])/+" "\\1/" original "${original}")
            set(${prefix}_PATH_${count} "${path}" PARENT_SCOPE)
            set(${prefix}_RAW_${count} "${original}" PARENT_SCOPE)
            set(${prefix}_TEXT_${count} "${body}" PARENT_SCOPE)
        endif()
    endforeach()
    set(${prefix}_COUNT ${count} PARENT_SCOPE)
endfunction()

# The text of the sections whose path matches `include` and does not match `exclude` (`<none>` excludes nothing).
function(a0_join_sections prefix include exclude out)
    set(joined "")
    if(${prefix}_COUNT GREATER 0)
        foreach(i RANGE 1 ${${prefix}_COUNT})
            set(path "${${prefix}_PATH_${i}}")
            if(path MATCHES "${include}" AND NOT path MATCHES "${exclude}")
                string(APPEND joined "\n${${prefix}_TEXT_${i}}")
            endif()
        endforeach()
    endif()
    set(${out} "${joined}" PARENT_SCOPE)
endfunction()

# Only the opt-in unit may contain the fixed recording-destination opcode and
# its native exchange. Check both by exact source path and count before masking
# those two tokens for the unchanged checks on every other part of the unit.
function(a0_check_recording_destination_unit prefix out out_violations)
    set(body "")
    set(opcodes 0)
    set(sends 0)
    set(properties 0)
    set(fixed_write "BuildPropertyCommand(WpdLiveViewOperation::Start, 0x1016, kRecordingDestination)")
    set(owned_send "device_->SendCommand(0, request, &reply.results)")
    foreach(section RANGE 1 ${${prefix}_COUNT})
        set(path "${${prefix}_PATH_${section}}")
        set(content "${${prefix}_TEXT_${section}}")
        if(path STREQUAL "${root_lower}/src/phase0/include/a0/phase0/experimental/wpd_recording_destination_port.hpp")
            a0_count("${content}" "BuildPropertyCommand[(]WpdLiveViewOperation::Start, 0x1016, kRecordingDestination[)]" hits)
            math(EXPR opcodes "${opcodes}+${hits}")
            a0_count("${content}" "kRecordingDestination = 0xd10b[ \t]*[;]" hits)
            math(EXPR properties "${properties}+${hits}")
            string(REPLACE "${fixed_write}" "permitted_recording_destination_write" content "${content}")
        elseif(path STREQUAL "${root_lower}/src/phase0/include/a0/phase0/experimental/wpd_recording_destination_camera_access.hpp")
            a0_count("${content}" "device_->SendCommand[(]0, request, &reply[.]results[)]" hits)
            math(EXPR sends "${sends}+${hits}")
            string(REPLACE "${owned_send}" "permitted_recording_destination_send" content "${content}")
        endif()
        string(APPEND body "\n${content}")
    endforeach()
    set(violations "")
    if(NOT opcodes EQUAL 1 OR NOT sends EQUAL 1 OR NOT properties EQUAL 1)
        list(APPEND violations "the recording destination unit must contain one fixed opcode and one dedicated send at their allowed paths")
    endif()
    set(${out} "${body}" PARENT_SCOPE)
    set(${out_violations} "${violations}" PARENT_SCOPE)
endfunction()

# The recording destination source that the Agent compiles is the one of its option (cmake/a0_wpd_camera_agent_isolation.cmake): the
# opt-in build has the enabled unit and not the disabled one, the standard build the disabled unit and not the enabled one. names: the
# names of the other units; enabled: RECORDING_DESTINATION_ENABLED.
function(a0_check_recording_destination_choice names enabled out)
    if(enabled)
        set(wanted wpd_agent_recording_destination)
        set(unwanted wpd_agent_recording_destination_disabled)
    else()
        set(wanted wpd_agent_recording_destination_disabled)
        set(unwanted wpd_agent_recording_destination)
    endif()
    set(violations "")
    if(NOT "${wanted}" IN_LIST names OR "${unwanted}" IN_LIST names)
        list(APPEND violations "the Agent does not compile exactly the recording destination source of its option (${wanted}.cpp)")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Distinct repository paths of the sections (as written), one per entry.
function(a0_section_files prefix out)
    set(files "")
    if(${prefix}_COUNT GREATER 0)
        foreach(i RANGE 1 ${${prefix}_COUNT})
            list(APPEND files "${${prefix}_RAW_${i}}")
        endforeach()
    endif()
    list(REMOVE_DUPLICATES files)
    set(${out} "${files}" PARENT_SCOPE)
endfunction()

# ---------------------------------------------------------------------------------------------------------------------------
# Forbidden words, on the text.
function(a0_check_forbidden text out)
    string(TOLOWER "${text}" lower)
    set(violations "")
    list(LENGTH forbidden_label total)
    math(EXPR last "${total}-1")
    foreach(index RANGE 0 ${last})
        list(GET forbidden_label ${index} label)
        list(GET forbidden_regex ${index} regex)
        if(label MATCHES "^opcode")
            if("${lower}" MATCHES "${regex}")
                list(APPEND violations "forbidden ${label}")
            endif()
        elseif("${text}" MATCHES "${regex}")
            list(APPEND violations "forbidden ${label}")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# One send port, on the text of the product camera.
function(a0_check_send_body camera out)
    set(violations "")
    set(signature "")
    string(REGEX MATCH "WpdLiveViewExchange[ \t]+Send[ \t]*[(][^)]*[)][ \t\n]*[{]" signature "${camera}")
    if("${signature}" STREQUAL "")
        set(${out} "ProductLiveCamera::Send is not found" PARENT_SCOPE)
        return()
    endif()
    string(FIND "${camera}" "${signature}" at)
    string(LENGTH "${signature}" signature_length)
    math(EXPR body_start "${at}+${signature_length}")
    a0_balanced("${camera}" ${body_start} "{" "}" body)
    if("${body}" STREQUAL "")
        set(${out} "the body of ProductLiveCamera::Send is not found" PARENT_SCOPE)
        return()
    endif()
    a0_count("${body}" "SendCommand[ \t\n]*[(]" sends)
    a0_count("${body}" "gate_[.]Admit[ \t\n]*[(]" admits)
    a0_count("${body}" "lock_guard[^;]*wpd_io_mutex" locks)
    a0_count("${body}" "ProductLiveSendGuard[ \t]+[A-Za-z_]+[ \t]*[{(]" guards)
    if(NOT sends EQUAL 1 OR NOT admits EQUAL 1 OR NOT locks EQUAL 1 OR NOT guards EQUAL 1)
        list(APPEND violations "Send holds ${sends} SendCommand, ${admits} Admit, ${locks} I/O lock, ${guards} guard (each must be 1)")
    else()
        a0_position("${body}" "lock_guard[^;]*wpd_io_mutex" at_lock)
        a0_position("${body}" "gate_[.]Admit[ \t\n]*[(]" at_admit)
        a0_position("${body}" "ProductLiveSendGuard[ \t]+[A-Za-z_]+[ \t]*[{(]" at_guard)
        a0_position("${body}" "SendCommand[ \t\n]*[(]" at_send)
        a0_position("${body}" "[A-Za-z_]+[.]Answered[ \t\n]*[(]" at_answered)
        if(NOT at_lock LESS at_admit OR NOT at_admit LESS at_guard OR NOT at_guard LESS at_send)
            list(APPEND violations "Send does not run in the order I/O lock, Admit, guard, SendCommand")
        endif()
        if(at_answered EQUAL -1 OR NOT at_send LESS at_answered)
            list(APPEND violations "the reply is not handed to the guard after SendCommand")
        endif()
        # Admit is the last check and the guard follows it at once: only the statement of Admit lies between them.
        math(EXPR between_length "${at_guard}-${at_admit}")
        if(between_length GREATER 0)
            string(SUBSTRING "${body}" ${at_admit} ${between_length} between)
            if(NOT between MATCHES "^[^;]*;[ \t\n]*$")
                list(APPEND violations "something other than the statement of Admit lies between Admit and the guard")
            endif()
        endif()
        # Admit has the request alone.
        string(FIND "${body}" "gate_.Admit" at_name)
        string(SUBSTRING "${body}" ${at_name} 400 admit_text)
        string(FIND "${admit_text}" "(" at_open)
        math(EXPR args_start "${at_open}+1")
        a0_balanced("${admit_text}" ${args_start} "(" ")" admit_args)
        a0_has_top_level_comma("${admit_args}" comma)
        if(comma OR "${admit_args}" STREQUAL "")
            list(APPEND violations "Admit is not called with exactly one argument")
        endif()
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Forbidden words, one send port and gate held by value, on a model: all = every repository line, nongate = all but the gate's own header, camera = the product
# camera's header. mode: product (the camera must be there) or agent (the camera may not be there yet). Sets ${out_engaged} to TRUE when
# the product camera or a send port is in the text.
function(a0_check_model mode all nongate camera out out_engaged)
    set(violations "")
    a0_check_forbidden("${all}" forbidden_hits)
    list(APPEND violations ${forbidden_hits})

    # A translation unit other than the Agent's main: the one send port, the gate and the product camera are in the main unit only.
    if(mode STREQUAL "unit")
        if("${all}" MATCHES "SendCommand[ \t\n]*[(]|WpdProductLiveGate|ProductLiveCamera")
            list(APPEND violations "a source other than the Agent's main holds a send port, the gate or the product camera")
        endif()
        set(${out} "${violations}" PARENT_SCOPE)
        set(${out_engaged} FALSE PARENT_SCOPE)
        return()
    endif()

    set(engaged FALSE)
    if("${all}" MATCHES "WpdProductLiveGate|ProductLiveCamera|SendCommand")
        set(engaged TRUE)
    endif()
    if(mode STREQUAL "product" OR engaged)
        if(NOT "${all}" MATCHES "WpdProductLiveGate" OR NOT "${camera}" MATCHES "struct ProductLiveCamera")
            list(APPEND violations "the product camera or the gate type is not seen: the check may be blind")
        endif()
    endif()

    # One send port.
    a0_count("${all}" "SendCommand[ \t\n]*[(]" sends)
    if(mode STREQUAL "product" AND NOT sends EQUAL 1)
        list(APPEND violations "SendCommand is called ${sends} times, not once")
    elseif(sends GREATER 1)
        list(APPEND violations "SendCommand is called ${sends} times, not once")
    endif()
    if(sends GREATER 0 AND NOT "${camera}" MATCHES "struct ProductLiveCamera")
        list(APPEND violations "SendCommand is called outside the product camera")
    endif()
    if(sends GREATER 0 OR mode STREQUAL "product")
        a0_check_send_body("${camera}" send_violations)
        list(APPEND violations ${send_violations})
        a0_count("${camera}" "gate_[.]Observe[ \t\n]*[(]" observes)
        a0_count("${camera}" "gate_[.]TransportFailed[ \t\n]*[(]" failures)
        if(NOT observes EQUAL 1 OR NOT failures EQUAL 1)
            list(APPEND violations "Observe is called ${observes} times and TransportFailed ${failures} times (each must be once)")
        endif()
    endif()

    # Gate held by value: the gate is held by value, used for three calls only, and Admit has one argument.
    set(rest "${nongate}")
    string(REGEX REPLACE "WpdProductLiveGate[ \t]+gate_[ \t]*;" "" rest "${rest}")
    if("${rest}" MATCHES "WpdProductLiveGate")
        list(APPEND violations "the gate type is used in another way than the by-value member gate_")
    endif()
    a0_count("${nongate}" "WpdProductLiveGate[ \t]+gate_" members)
    if(mode STREQUAL "product" AND NOT members EQUAL 1)
        list(APPEND violations "the gate member is declared ${members} times, not once")
    elseif(members GREATER 1)
        list(APPEND violations "the gate member is declared ${members} times")
    endif()
    string(REGEX REPLACE "gate_[.](Admit|Observe|TransportFailed)[ \t\n]*[(]" "" rest "${rest}")
    if("${rest}" MATCHES "(^|[^A-Za-z0-9_])gate_([^A-Za-z0-9_]|$)")
        list(APPEND violations "gate_ is used for something other than Admit, Observe and TransportFailed")
    endif()
    if("${camera}" MATCHES "std::function|shared_ptr|unique_ptr|weak_ptr")
        list(APPEND violations "the product camera holds a function object or a smart pointer")
    endif()
    set(scan "${nongate}")
    set(admit_total 0)
    while("${scan}" MATCHES "[.>]Admit[ \t\n]*[(]")
        string(REGEX MATCH "[.>]Admit[ \t\n]*[(]" call "${scan}")
        string(FIND "${scan}" "${call}" at)
        string(LENGTH "${call}" call_length)
        math(EXPR args_start "${at}+${call_length}")
        a0_balanced("${scan}" ${args_start} "(" ")" args)
        a0_has_top_level_comma("${args}" comma)
        if(comma OR "${args}" STREQUAL "")
            list(APPEND violations "a call of Admit does not have exactly one argument")
        endif()
        math(EXPR admit_total "${admit_total}+1")
        math(EXPR next "${at}+${call_length}")
        string(SUBSTRING "${scan}" ${next} -1 scan)
    endwhile()
    if(mode STREQUAL "product" AND NOT admit_total EQUAL 1)
        list(APPEND violations "Admit is called ${admit_total} times, not once")
    elseif(admit_total GREATER 1)
        list(APPEND violations "Admit is called ${admit_total} times, not once")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
    set(${out_engaged} ${engaged} PARENT_SCOPE)
endfunction()

# No file that the translation unit reads has an #if of any kind (the product side is written without them, so a definition added from
# outside cannot change it), and none of the forbidden includes is read. ${prefix}_ALLOWED_READS: the exact lower-case paths that this
# unit may read although they match a forbidden include (the main unit: the estimate header at its one path; no other unit has any).
function(a0_check_files prefix out)
    set(violations "")
    a0_section_files(${prefix} files)
    set(index 0)
    foreach(file IN LISTS files)
        math(EXPR index "${index}+1")
        string(TOLOWER "${file}" lower_file)
        foreach(include IN LISTS forbidden_includes)
            string(FIND "${lower_file}" "${include}" at)
            if(NOT at EQUAL -1 AND NOT lower_file IN_LIST ${prefix}_ALLOWED_READS)
                list(APPEND violations "the translation unit reads ${include}")
            endif()
        endforeach()
        set(read_file "${file}")
        if(DEFINED ${prefix}_READ_FILE_${index})
            set(read_file "${${prefix}_READ_FILE_${index}}")
        endif()
        if(EXISTS "${read_file}")
            file(STRINGS "${read_file}" found_conditionals REGEX "^[ \t]*#[ \t]*(if|ifdef|ifndef|elif|elifdef|elifndef)([^A-Za-z0-9_]|$)")
            # The one allowed line of the one allowed file is taken out (once); anything else counts.
            set(allowance 0)
            if("${lower_file}" STREQUAL "${root_lower}/${allowed_conditional_file}")
                set(allowance 1)
            endif()
            set(conditionals "")
            foreach(conditional IN LISTS found_conditionals)
                string(STRIP "${conditional}" conditional)
                if(allowance GREATER 0 AND "${conditional}" STREQUAL "${allowed_conditional_line}")
                    set(allowance 0)
                else()
                    list(APPEND conditionals "${conditional}")
                endif()
            endforeach()
            list(LENGTH conditionals number)
            if(number GREATER 0)
                get_filename_component(name "${file}" NAME)
                list(APPEND violations "${name} has ${number} preprocessor conditional(s)")
            endif()
            # A line marker written by hand (#line, or # and a number as a preprocessor writes it) would make the lines after it look like
            # lines of another file, which a0_load_sections leaves unread although they are compiled. None is allowed in a file that the unit
            # reads, and neither is a directive whose name is hidden behind a comment or a line continuation, or spelled with the digraph %:.
            # The whole file is read (file(STRINGS) reads strings of ASCII and may start a new one after a byte that is not ASCII, so that the
            # # of a Japanese sentence such as "(#309)" would look like the start of a line); only a # at the start of a line counts, and on
            # the first line also after bytes that are not printable ASCII (a byte order mark).
            file(READ "${read_file}" whole_file)
            # A carriage return ends a line as well (a lone one too); an empty line more changes nothing here.
            string(REPLACE "\r" "\n" whole_file "${whole_file}")
            if("\n${whole_file}" MATCHES "\n${line_marker_tail}" OR "${whole_file}" MATCHES "^[^ -~\t\n]+${line_marker_tail}")
                get_filename_component(name "${file}" NAME)
                list(APPEND violations "${name} has a line marker or a hidden directive written by hand (#line, # and a number, a comment or a line continuation after #, %:)")
            endif()
        else()
            list(APPEND violations "a file that the translation unit reads cannot be opened for the #if check")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Count each restricted name per repository file, including all its sections. A different file or an excess count is a violation.
# Only the file's name is printed.
function(a0_check_allowed_once prefix out)
    set(violations "")
    foreach(entry IN LISTS allowed_once)
        string(REPLACE "|" ";" fields "${entry}")
        list(GET fields 0 label)
        list(GET fields 1 regex)
        string(REPLACE "@OR@" "|" regex "${regex}")
        list(LENGTH fields field_count)
        math(EXPR last "${field_count}-2")
        set(allowed_paths "")
        set(allowed_limits "")
        foreach(index RANGE 2 ${last} 2)
            math(EXPR limit_index "${index}+1")
            list(GET fields ${index} allowed_file)
            list(GET fields ${limit_index} most)
            string(TOLOWER "${root_lower}/${allowed_file}" allowed_path)
            list(APPEND allowed_paths "${allowed_path}")
            list(APPEND allowed_limits "${most}")
        endforeach()
        set(paths "")
        if(${prefix}_COUNT GREATER 0)
            foreach(i RANGE 1 ${${prefix}_COUNT})
                a0_count("${${prefix}_TEXT_${i}}" "${a0_name_boundary_start}${regex}${a0_name_boundary_end}" hits)
                if(hits GREATER 0)
                    set(path "${${prefix}_PATH_${i}}")
                    string(MAKE_C_IDENTIFIER "${path}" key)
                    if(NOT DEFINED total_${key})
                        set(total_${key} 0)
                        list(APPEND paths "${path}")
                    endif()
                    math(EXPR total_${key} "${total_${key}}+${hits}")
                endif()
            endforeach()
        endif()
        foreach(path IN LISTS paths)
            string(MAKE_C_IDENTIFIER "${path}" key)
            get_filename_component(name "${path}" NAME)
            list(FIND allowed_paths "${path}" allowed_index)
            if(allowed_index LESS 0)
                list(APPEND violations "${label} stands in ${name}, which is not allowed it")
                unset(total_${key})
                continue()
            endif()
            list(GET allowed_limits ${allowed_index} limit)
            if(total_${key} GREATER limit)
                list(APPEND violations "${label} stands ${total_${key}} times in ${name} (at most ${limit})")
            endif()
            unset(total_${key})
        endforeach()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The identifiers of `text` that contain `name`, each read whole: out_exact is how many of them are the name itself, out_other the list of
# the others (the name with something added before or after it). The match holds letters, digits and _ only, so the list is safe to read.
function(a0_identifiers_with text name out_exact out_other)
    set(exact 0)
    set(other "")
    string(FIND "${text}" "${name}" at)
    if(NOT at EQUAL -1)
        string(REGEX MATCHALL "[A-Za-z0-9_]*${name}[A-Za-z0-9_]*" identifiers "${text}")
        foreach(identifier IN LISTS identifiers)
            if(identifier STREQUAL name)
                math(EXPR exact "${exact}+1")
            else()
                list(APPEND other "${identifier}")
            endif()
        endforeach()
    endif()
    set(${out_exact} ${exact} PARENT_SCOPE)
    set(${out_other} "${other}" PARENT_SCOPE)
endfunction()

# The names of the estimate in the sections of `prefix` (estimate_names). main_unit: TRUE for the Agent's main unit, the only unit that is
# allowed the paths of the names of scope main. Each file is counted over all its sections. Only the file's name is printed.
function(a0_check_estimate_names prefix main_unit out)
    set(violations "")
    foreach(entry IN LISTS estimate_names)
        string(REPLACE "|" ";" fields "${entry}")
        list(GET fields 0 name)
        list(GET fields 1 scope)
        list(LENGTH fields field_count)
        set(allowed_paths "")
        set(allowed_counts "")
        if(scope STREQUAL "all" OR main_unit)
            math(EXPR last "${field_count}-2")
            foreach(index RANGE 2 ${last} 2)
                math(EXPR count_index "${index}+1")
                list(GET fields ${index} allowed_file)
                list(GET fields ${count_index} wanted)
                string(TOLOWER "${root_lower}/${allowed_file}" allowed_path)
                list(APPEND allowed_paths "${allowed_path}")
                list(APPEND allowed_counts "${wanted}")
            endforeach()
        endif()
        # Every file that holds the name or is on the list, with its count (0 for a listed file that the unit reads without the name).
        set(paths "")
        if(${prefix}_COUNT GREATER 0)
            foreach(i RANGE 1 ${${prefix}_COUNT})
                set(path "${${prefix}_PATH_${i}}")
                string(MAKE_C_IDENTIFIER "${path}" key)
                a0_identifiers_with("${${prefix}_TEXT_${i}}" "${name}" hits others)
                list(FIND allowed_paths "${path}" listed)
                get_filename_component(file_name "${path}" NAME)
                foreach(identifier IN LISTS others)
                    list(APPEND violations "${identifier} in ${file_name} contains the name ${name} of the estimate (only the name itself, where it is allowed)")
                endforeach()
                if(hits GREATER 0 OR NOT listed EQUAL -1)
                    if(NOT DEFINED estimate_${key})
                        set(estimate_${key} 0)
                        list(APPEND paths "${path}")
                    endif()
                    math(EXPR estimate_${key} "${estimate_${key}}+${hits}")
                endif()
            endforeach()
        endif()
        foreach(path IN LISTS paths)
            string(MAKE_C_IDENTIFIER "${path}" key)
            get_filename_component(file_name "${path}" NAME)
            list(FIND allowed_paths "${path}" listed)
            if(listed EQUAL -1)
                list(APPEND violations "${name} stands ${estimate_${key}} times in ${file_name}, which is not allowed it")
            else()
                list(GET allowed_counts ${listed} wanted)
                if(NOT estimate_${key} EQUAL wanted)
                    list(APPEND violations "${name} stands ${estimate_${key}} times in ${file_name} (exactly ${wanted})")
                endif()
            endif()
            unset(estimate_${key})
        endforeach()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The include directives of `text` (a whole file): out_estimate is how many name the estimate header, out_computed how many do not write
# their name in quotes or angle brackets. A directive counts at the start of a line only, so one behind // is not counted (one inside a
# block comment is, which only refuses more). The characters of the list syntax of CMake are taken out before the lines are listed.
function(a0_include_directives text out_estimate out_computed)
    string(REPLACE "\r" "\n" text "${text}")
    string(REPLACE "[" " " text "${text}")
    string(REPLACE "]" " " text "${text}")
    string(REPLACE ";" " " text "${text}")
    string(REPLACE "\\" "/" text "${text}")
    string(REGEX MATCHALL "\n[ \t]*(#|%:)[ \t]*include[^\n]*" directives "\n${text}")
    set(estimate 0)
    set(computed 0)
    foreach(directive IN LISTS directives)
        string(REGEX REPLACE "//.*$" "" directive "${directive}")
        # The file names are matched whatever the letters are: the file system of the build does not tell them apart.
        string(TOLOWER "${directive}" lowered)
        if(NOT directive MATCHES "^\n[ \t]*(#|%:)[ \t]*include[ \t]*[<\"]")
            math(EXPR computed "${computed}+1")
        elseif(lowered MATCHES "[</\"]live_registration_estimate[.]hpp[ \t]*[>\"]")
            math(EXPR estimate "${estimate}+1")
        endif()
    endforeach()
    set(${out_estimate} ${estimate} PARENT_SCOPE)
    set(${out_computed} ${computed} PARENT_SCOPE)
endfunction()

# The files that the unit of `prefix` reads (as files; ${prefix}_READ_FILE_<i> reads a copy in place of the i-th file): the estimate header
# is included once, by the main file, and no directive includes a computed name.
function(a0_check_estimate_reads prefix out)
    set(violations "")
    a0_section_files(${prefix} files)
    set(index 0)
    set(total 0)
    set(by_main 0)
    foreach(file IN LISTS files)
        math(EXPR index "${index}+1")
        set(read_file "${file}")
        if(DEFINED ${prefix}_READ_FILE_${index})
            set(read_file "${${prefix}_READ_FILE_${index}}")
        endif()
        get_filename_component(name "${file}" NAME)
        if(NOT EXISTS "${read_file}")
            list(APPEND violations "${name} cannot be opened for the include check of the estimate")
            continue()
        endif()
        file(READ "${read_file}" whole_file)
        a0_include_directives("${whole_file}" estimate computed)
        if(computed GREATER 0)
            list(APPEND violations "${name} includes a name that is not written in quotes or angle brackets (${computed} times)")
        endif()
        math(EXPR total "${total}+${estimate}")
        string(TOLOWER "${file}" lower_file)
        if(lower_file STREQUAL "${root_lower}/${estimate_main}")
            math(EXPR by_main "${by_main}+${estimate}")
        elseif(estimate GREATER 0)
            list(APPEND violations "${name} includes the estimate header (only wpd_camera_agent_main.cpp may)")
        endif()
    endforeach()
    if(NOT total EQUAL 1 OR NOT by_main EQUAL 1)
        list(APPEND violations "the estimate header is included ${total} times in the unit and ${by_main} times by wpd_camera_agent_main.cpp (once, by it)")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Private record paths and provider hooks are visible to the record store alone. ${prefix}_PUBLIC_RECORD_HEADERS: the exact lower-case paths
# of the public headers of the record store, besides agent_records.hpp, that this unit may read (the unit of the recalibration: the
# settings entrance agent_settings.hpp; and, in that build only, the two units of that entrance, settings_root and settings_publish; no other
# unit has any).
function(a0_check_record_boundary prefix out)
    set(violations "")
    set(store_prefix "${root_lower}/src/phase0/record_store/")
    set(store_unit FALSE)
    foreach(i RANGE 1 ${${prefix}_COUNT})
        set(path "${${prefix}_PATH_${i}}")
        string(FIND "${path}" "${store_prefix}" store_path)
        if(store_path EQUAL 0 AND path MATCHES "[.]cpp$")
            set(store_unit TRUE)
        endif()
    endforeach()
    foreach(i RANGE 1 ${${prefix}_COUNT})
        set(path "${${prefix}_PATH_${i}}")
        string(FIND "${path}" "${store_prefix}" store_path)
        if(store_path EQUAL 0 AND NOT store_unit)
            list(APPEND violations "the translation unit reads a private record store header")
        endif()
        if(store_path EQUAL 0 OR path STREQUAL "${root_lower}/src/phase0/include/a0/phase0/record_store/agent_records.hpp" OR
                path IN_LIST ${prefix}_PUBLIC_RECORD_HEADERS)
            continue()
        endif()
        set(private_names "record_store[ \t\n]*::[ \t\n]*(caller|detail|test_seam)|namespace[ \t\n]+(a0[ \t\n]*::[ \t\n]*phase0[ \t\n]*::[ \t\n]*)?record_store|caller_paths|path_ops|record_root_test_seam|KnownFolderBase|DriveTypeOf")
        if("${${prefix}_TEXT_${i}}" MATCHES "${private_names}")
            list(APPEND violations "the translation unit names a private record store entry")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The settings and registration snapshots open existing files for read only.
function(a0_check_snapshot_opens out)
    set(violations "")
    foreach(row "wpd_camera_agent_v3_session|1" "wpd_capture_registration_digest|2")
        string(REPLACE "|" ";" fields "${row}")
        list(GET fields 0 header)
        list(GET fields 1 expected)
        file(READ "${root_path}/src/phase0/include/a0/phase0/experimental/${header}.hpp" raw)
        a0_strip_comments("${raw}" content)
        a0_count("${content}" "CreateFileW[ \t\n]*[(][^,]+,[ \t\n]*(GENERIC_READ|FILE_READ_ATTRIBUTES),[ \t\n]*FILE_SHARE_READ,[ \t\n]*nullptr,[ \t\n]*OPEN_EXISTING," reads)
        if(NOT reads EQUAL expected)
            list(APPEND violations "${header} must only use its existing read-only opens")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# ---------------------------------------------------------------------------------------------------------------------------
# The one-button recalibration (#351, #439). The files of the unit of the option that may hold the words of the calibration: the headers of
# the calibration and the unit's own source (paths relative to the repository root). The headers among them that are forbidden includes are
# the reads that unit is allowed (recalibration_allowed_reads, exact lower-case paths).
set(recalibration_unit_files
    src/phase0/include/a0/phase0/experimental/recalibration_flow.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_mark.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_text.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_job_core.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_confirm_core.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_mark_reader.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_recalibration_desk.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_recalibration_sinks.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_product_recalibration.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_recalibration_over.hpp
    src/phase0/wpd_agent_recalibration.cpp)
set(recalibration_unit_paths "")
set(recalibration_allowed_reads "")
foreach(relative IN LISTS recalibration_unit_files)
    string(TOLOWER "${root_lower}/${relative}" full)
    list(APPEND recalibration_unit_paths "${full}")
    foreach(include IN LISTS recalibration_includes)
        string(FIND "${full}" "${include}" at)
        if(NOT at EQUAL -1)
            list(APPEND recalibration_allowed_reads "${full}")
        endif()
    endforeach()
endforeach()
list(REMOVE_DUPLICATES recalibration_allowed_reads)
set(recalibration_enabled_unit wpd_agent_recalibration)
set(recalibration_disabled_unit wpd_agent_recalibration_disabled)
# The two units of the entrance into the settings folder (a0_phase0_record_store_settings, ADR-0050 (d)): they are in the Agent in the opt-in
# build only, they are units of the record store, and each implements the settings entrance header (agent_settings.hpp, the one public record
# store header besides agent_records.hpp that they read). In that build only, that header is no private entry for them.
set(recalibration_settings_units settings_root settings_publish)

# The words of the calibration that stand in `text`, one violation each.
function(a0_recalibration_word_hits text where out)
    set(hits "")
    foreach(word IN LISTS recalibration_words)
        if("${text}" MATCHES "${word}")
            list(APPEND hits "${where} holds ${word}, a word of the one-button recalibration")
        endif()
    endforeach()
    set(${out} "${hits}" PARENT_SCOPE)
endfunction()

# The unit of the recalibration option: the words of the calibration stand in the files of recalibration_unit_files only, and they are seen
# there (the desk and the product's boundaries of it: a unit that shows neither is not the unit of the calibration and the check may be blind).
function(a0_recalibration_unit_violations prefix out)
    set(inside "")
    set(outside "")
    if(${prefix}_COUNT GREATER 0)
        foreach(i RANGE 1 ${${prefix}_COUNT})
            if("${${prefix}_PATH_${i}}" IN_LIST recalibration_unit_paths)
                string(APPEND inside "\n${${prefix}_TEXT_${i}}")
            else()
                string(APPEND outside "\n${${prefix}_TEXT_${i}}")
            endif()
        endforeach()
    endif()
    a0_recalibration_word_hits("${outside}" "a file outside the headers of the calibration" violations)
    if(NOT "${inside}" MATCHES "WpdAgentRecalibrationDesk" OR NOT "${inside}" MATCHES "MakeWpdAgentProductRecalibrationBoundaries")
        list(APPEND violations "the unit of the recalibration shows neither the desk nor the product's boundaries of it: the check may be blind")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The recalibration source that the Agent compiles is the one of its option (cmake/a0_wpd_camera_agent_isolation.cmake): the opt-in build has
# the enabled unit and not the disabled one, the standard build the disabled unit and not the enabled one.
function(a0_recalibration_choice names enabled out)
    if(enabled)
        set(wanted "${recalibration_enabled_unit}")
        set(unwanted "${recalibration_disabled_unit}")
    else()
        set(wanted "${recalibration_disabled_unit}")
        set(unwanted "${recalibration_enabled_unit}")
    endif()
    set(violations "")
    if(NOT "${wanted}" IN_LIST names OR "${unwanted}" IN_LIST names)
        list(APPEND violations "the Agent does not compile exactly the recalibration source of its option (${wanted}.cpp)")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The typed still channel admits its request before the guarded native exchange.
function(a0_check_still_channel prefix out)
    a0_join_sections(${prefix} "/wpd_agent_product_still[.]hpp$" "<none>" port)
    a0_join_sections(${prefix} "/wpd_still_pair[.]hpp$" "<none>" channel)
    a0_join_sections(${prefix} "/wpd_product_capture_gate[.]hpp$" "<none>" gate)
    set(violations "")
    a0_count("${port}" "SendCommand[ \t\n]*[(]" sends)
    a0_count("${gate}" "0[xX]0*90[cC]0[uUlL]*" shutters)
    a0_count("${channel}" "WpdProductCaptureGate[ \t]+gate_[ \t]*[;]" gates)
    if(NOT sends EQUAL 1 OR NOT shutters EQUAL 1 OR NOT gates EQUAL 1)
        list(APPEND violations "the still port, gate member and shutter literal must appear exactly once")
    endif()
    a0_position("${channel}" "gate_[.]Admit[ \t\n]*[(][ \t\n]*request," admission)
    a0_position("${channel}" "exchange_[ \t\n]*[(][ \t\n]*request[ \t\n]*[)]" exchange)
    a0_position("${channel}" "gate_[.]Observe[ \t\n]*[(][ \t\n]*reply[ \t\n]*[)]" reply)
    a0_count("${channel}" "exchange_[ \t\n]*[(][ \t\n]*request[ \t\n]*[)]" exchanges)
    if(admission LESS 0 OR NOT admission LESS exchange OR NOT exchange LESS reply OR NOT exchanges EQUAL 1)
        list(APPEND violations "the still channel must admit the command before its sole exchange and observe the reply")
    endif()
    string(REGEX MATCH "WpdLiveViewExchange[ \t]+Exchange[ \t]*[(][^)]*[)][ \t\n]*[{]" signature "${port}")
    if(signature STREQUAL "")
        list(APPEND violations "the native still port Exchange is absent")
    else()
        string(FIND "${port}" "${signature}" at)
        string(LENGTH "${signature}" length)
        math(EXPR start "${at}+${length}")
        a0_balanced("${port}" ${start} "{" "}" body)
        a0_count("${body}" "SendCommand[ \t\n]*[(]" body_sends)
        a0_position("${body}" "Busy call[(][*]this, end[)]" busy)
        a0_position("${body}" "if [(]!Owns[(][)]" owns)
        a0_position("${body}" "device_->SendCommand[(]" send)
        if(NOT body_sends EQUAL 1 OR owns LESS 0 OR NOT owns LESS busy OR NOT busy LESS send)
            list(APPEND violations "the native still port must check ownership and hold its busy guard before its send")
        endif()
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The Live View lane sources are read with comments removed.
set(stage2_parts
    src/phase0/include/a0/phase0/experimental/agent_stage2_condition.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_composite.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_hand.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_level.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_dispatcher.hpp)
# The violations of the header of one folder of the capture with Live View open (`state`: off or on; `raw`: the text of the file): without
# its comments, the whole file is the fixed text of that folder.
function(a0_check_capture_folder state raw out)
    set(violations "")
    a0_strip_comments("${raw}" text)
    a0_focus_canonical("${text}" seen)
    a0_focus_canonical("${capture_${state}_text}" wanted)
    if(NOT "${seen}" STREQUAL "${wanted}")
        list(APPEND violations "the header of the folder ${state} of the capture with Live View open is not the fixed one (tests/wpd_camera_agent_source_tests.cmake capture_${state}_text)")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()
# The violations of the main's text.
function(a0_check_stage3_main text out)
    set(violations "")
    # The capture with Live View open: the main installs it by one call of the function of the option's folder (an empty function in the
    # folder off) and names that function nowhere else. It names neither the function behind the folder nor a boundary of the hold nor a
    # function of the stage 2 session that a boundary calls: any of them in the main would give the hold to a build without the option.
    a0_count("${text}" "${a0_name_boundary_start}InstallAgentLiveOpenCapture[ \t\n]*[(]" capture_installs)
    a0_count("${text}" "${a0_name_boundary_start}InstallAgentLiveOpenCapture${a0_name_boundary_end}" capture_install_names)
    if(NOT capture_installs EQUAL 1 OR NOT capture_install_names EQUAL 1)
        list(APPEND violations "the main calls InstallAgentLiveOpenCapture ${capture_installs} times and names it ${capture_install_names} times (once, in that call)")
    endif()
    foreach(hold_name IN LISTS capture_hold_names)
        a0_count("${text}" "${a0_name_boundary_start}${hold_name}${a0_name_boundary_end}" hold_hits)
        if(hold_hits GREATER 0)
            list(APPEND violations "the main names ${hold_name}: the hold of the Live View sessions is installed past the folder of its option")
        endif()
    endforeach()
    a0_count("${text}" "agent_live_capture/" capture_folder_includes)
    a0_count("${text}" "#[ \t]*include[ \t]*\"${capture_folder_header}\"" capture_folder_header_includes)
    if(NOT capture_folder_includes EQUAL 1 OR NOT capture_folder_header_includes EQUAL 1)
        list(APPEND violations "the main reads a file of the folder of the capture with Live View open ${capture_folder_includes} times (once, ${capture_folder_header} by its name alone)")
    endif()
    a0_count("${text}" "WpdCameraAgentV3Dispatcher[ \t\n]*<" v3_dispatchers)
    a0_count("${text}" "WpdCameraAgentV3Session[ \t\n]*<" v3_sessions)
    a0_count("${text}" "WpdCameraAgent(V2)?Dispatcher[ \t\n]*<" old_dispatchers)
    if(NOT v3_dispatchers EQUAL 1 OR NOT v3_sessions EQUAL 1 OR NOT old_dispatchers EQUAL 0)
        list(APPEND violations "the main names the stage 3 dispatcher ${v3_dispatchers} and the stage 3 session ${v3_sessions} times (each once, no older dispatcher)")
    endif()
    foreach(binding MakeWpdAgentProductStillBoundaries TrustedRecordRoot::ForKnownFolder RunWpdCameraAgentNamedPipeServer)
        a0_count("${text}" "${binding}[ \t\n]*[<(]" count)
        if(NOT count EQUAL 1)
            list(APPEND violations "the main names ${binding} ${count} times (once)")
        endif()
    endforeach()
    a0_count("${text}" "WpdAgentStage2Boundaries[ \t\n]+[A-Za-z_][A-Za-z0-9_]*[ \t\n]*[;{=]" made)
    if(NOT made EQUAL 1)
        list(APPEND violations "the boundaries of the stage 2 session are made ${made} times (once)")
    endif()
    foreach(member view_maps hash composite_period check_hold overlap_of)
        a0_count("${text}" "[.>][ \t\n]*${member}${a0_name_boundary_end}" given)
        if(given GREATER 0)
            list(APPEND violations "the main gives the stage 2 session ${member}")
        endif()
    endforeach()
    # The members above are seen by their names (`.member`, `->member`). An initializer with something between its braces gives members by
    # their position, with no name to see: the boundaries are made empty and filled member by member, and nowhere made with contents.
    a0_count("${text}" "WpdAgentStage2Boundaries([ \t\n]+[A-Za-z_][A-Za-z0-9_]*)?[ \t\n]*(=[ \t\n]*)?[{][ \t\n]*[^} \t\n]" by_position)
    if(by_position GREATER 0)
        list(APPEND violations "the main gives the stage 2 session members by position ${by_position} times (an initializer with contents)")
    endif()
    foreach(call ApplyCapture BeginCapture)
        a0_count("${text}" "${a0_name_boundary_start}${call}${a0_name_boundary_end}" calls)
        if(calls GREATER 0)
            list(APPEND violations "the main names ${call}")
        endif()
    endforeach()
    # The Agent serves only while it holds the camera-control lease that it took itself: a lease taken over from an owner that ended while
    # it held it ends the Agent before it serves. The focus entrance relies on this (HeldByThisProcess is then true for the whole Serve, and
    # the development window's settings write, which runs only under the same lease, cannot run or be half way).
    a0_position("${text}" "lease->RecoveredAbandonedOwner[(][)]" at_abandoned)
    a0_position("${text}" "EndWithoutReleasingLease[(]kExitLeaseFailed[)]" at_end)
    a0_position("${text}" "return Serve[(]" at_serve)
    if(at_abandoned EQUAL -1 OR at_end EQUAL -1 OR at_serve EQUAL -1 OR NOT at_abandoned LESS at_end OR NOT at_end LESS at_serve)
        list(APPEND violations "the main does not end before it serves when the lease was taken over from an abandoned owner")
    endif()
    # The estimate of the live C: ProductBoundaries is defined once and its whole body is the fixed one; the main names the entrance once
    # (in that body), names no other name of the estimate, and includes the estimate header once.
    a0_count_literal("${text}" "${main_boundaries_signature}" boundaries_definitions)
    a0_focus_definition("${text}" "${main_boundaries_signature}" "${main_boundaries_body}" boundaries_definition boundaries_fixed)
    if(NOT boundaries_definitions EQUAL 1 OR NOT boundaries_fixed)
        list(APPEND violations "the main defines ProductBoundaries ${boundaries_definitions} times or its body is not the fixed one (tests/wpd_camera_agent_source_tests.cmake main_boundaries_body)")
    endif()
    foreach(entry IN LISTS estimate_names)
        string(REGEX REPLACE "[|].*$" "" name "${entry}")
        a0_identifiers_with("${text}" "${name}" hits others)
        set(wanted 0)
        if(name STREQUAL "ConnectedLiveEstimatorEntrance")
            set(wanted 1)
        endif()
        list(LENGTH others other_count)
        if(NOT hits EQUAL wanted OR other_count GREATER 0)
            list(APPEND violations "the main names ${name} ${hits} times and ${other_count} other identifiers that contain it (${wanted} and none)")
        endif()
    endforeach()
    a0_include_directives("${text}" estimate_includes computed_includes)
    if(NOT estimate_includes EQUAL 1 OR computed_includes GREATER 0)
        list(APPEND violations "the main includes the estimate header ${estimate_includes} times and ${computed_includes} computed names (once and none)")
    endif()
    # The compose of the calibration's drawing pair: the main gives MakeWpdAgentRecalibration the one named function of the capture header
    # (ComposeDecidedCalibrationPair) as its last argument and holds no copy of what that function does. The tests of the desk give the same
    # function, so the compose they run is the compose the Agent runs.
    a0_count("${text}" "${a0_name_boundary_start}MakeWpdAgentRecalibration[ \t\n]*[(]" recalibration_calls)
    if(NOT recalibration_calls EQUAL 1)
        list(APPEND violations "the main calls MakeWpdAgentRecalibration ${recalibration_calls} times (once)")
    else()
        string(REGEX MATCH "MakeWpdAgentRecalibration[ \t\n]*[(]" recalibration_open "${text}")
        string(FIND "${text}" "${recalibration_open}" recalibration_at)
        string(LENGTH "${recalibration_open}" recalibration_open_length)
        math(EXPR recalibration_args_start "${recalibration_at}+${recalibration_open_length}")
        a0_balanced("${text}" ${recalibration_args_start} "(" ")" recalibration_args)
        if(NOT "${recalibration_args}" MATCHES ",[ \t\n]*ComposeDecidedCalibrationPair[ \t\n]*$")
            list(APPEND violations "the main does not give MakeWpdAgentRecalibration ComposeDecidedCalibrationPair as its last argument")
        endif()
    endif()
    a0_count("${text}" "${a0_name_boundary_start}ComposeDecidedCalibrationPair${a0_name_boundary_end}" compose_named)
    if(NOT compose_named EQUAL 1)
        list(APPEND violations "the main names ComposeDecidedCalibrationPair ${compose_named} times (once)")
    endif()
    foreach(copy_word ComposeCalibrationPair DecidedComposeSetup)
        a0_count("${text}" "${a0_name_boundary_start}${copy_word}${a0_name_boundary_end}" copy_hits)
        if(copy_hits GREATER 0)
            list(APPEND violations "the main names ${copy_word}: a copy of the compose of the drawing's pair stands in the main")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()
# The violations of the source of the recalibration unit: it gives its desk the compose that it was given (the one place where the desk gets
# it in the Agent). The source is read as a file in both builds; the standard build compiles the disabled unit instead and this file stays
# in the tree.
function(a0_check_recalibration_unit_compose text out)
    set(violations "")
    a0_count("${text}" "[.]compose_pair[ \t\n]*=[ \t\n]*std::move[ \t\n]*[(][ \t\n]*compose_pair[ \t\n]*[)][ \t\n]*;" compose_assigned)
    if(NOT compose_assigned EQUAL 1)
        list(APPEND violations "the unit of the recalibration gives its desk the compose it was given ${compose_assigned} times (once)")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()
# The violations of the text of one part of the stage 2 lanes.
function(a0_check_stage2_part text out)
    set(violations "")
    foreach(word ProductLiveCamera WpdProductLiveGate IPortableDevice CoInitialize SendCommand ApplyCapture BeginCapture)
        a0_count("${text}" "${word}" hits)
        if(hits GREATER 0)
            list(APPEND violations "names ${word}")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The repository headers that the Agent's main unit reads (from its #line directives, relative to the repository root). A header added to
# the Agent is a decision; this list is changed with it.
set(expected_main_headers
    src/common/include/a0/common/protocol_json.hpp
    src/m2/include/a0/m2/document_render.hpp
    src/m2/include/a0/m2/experimental/capture_registration.hpp
    src/m2/include/a0/m2/experimental/confirmed_position.hpp
    src/m2/include/a0/m2/experimental/confirmed_position_check.hpp
    src/m2/include/a0/m2/experimental/content_registration.hpp
    src/m2/include/a0/m2/experimental/fast_seam_measurer.hpp
    src/m2/include/a0/m2/experimental/fixed_composite_condition.hpp
    src/m2/include/a0/m2/experimental/fixed_composite_condition_v2.hpp
    src/m2/include/a0/m2/experimental/fixed_composite_condition_v3.hpp
    src/m2/include/a0/m2/experimental/fixed_composite_creation_v3.hpp
    src/m2/include/a0/m2/experimental/fixed_composite_profile_common.hpp
    src/m2/include/a0/m2/experimental/fixed_composite_selection.hpp
    src/m2/include/a0/m2/experimental/fixed_scale_correction.hpp
    src/m2/include/a0/m2/experimental/grid_sheet_tilt.hpp
    src/m2/include/a0/m2/experimental/grid_sheet_tilt_display.hpp
    src/m2/include/a0/m2/experimental/mount_orientation.hpp
    src/m2/include/a0/m2/experimental/overlap_estimation.hpp
    src/m2/include/a0/m2/experimental/parallax_correction.hpp
    src/m2/include/a0/m2/experimental/photo_correction.hpp
    src/m2/include/a0/m2/experimental/quarter_turn.hpp
    src/m2/include/a0/m2/experimental/registration_gate.hpp
    src/m2/include/a0/m2/experimental/registration_mapping.hpp
    src/m2/include/a0/m2/experimental/registration_pose.hpp
    src/m2/include/a0/m2/experimental/review_alignment.hpp
    src/m2/include/a0/m2/experimental/review_viewport.hpp
    src/m2/include/a0/m2/experimental/rig_placement.hpp
    src/m2/include/a0/m2/experimental/seam_blend.hpp
    src/m2/include/a0/m2/experimental/seam_crops.hpp
    src/m2/include/a0/m2/experimental/seam_gate_line.hpp
    src/m2/include/a0/m2/experimental/still_review.hpp
    src/m2/include/a0/m2/experimental/still_to_live_mapping.hpp
    src/m2/include/a0/m2/optical_planner.hpp
    src/m2/include/a0/m2/render.hpp
    src/m2/include/a0/m2/seam_gate.hpp
    src/phase0/include/a0/phase0/agent_host_lifetime.hpp
    src/phase0/include/a0/phase0/agent_pipe_server_loop.hpp
    src/phase0/include/a0/phase0/agent_pipe_timing.hpp
    src/phase0/include/a0/phase0/experimental/agent_rig_layout_parts.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_composite.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_condition.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_hand.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_jpeg.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_level.hpp
    src/phase0/include/a0/phase0/experimental/camera_hold.hpp
    src/phase0/include/a0/phase0/experimental/capture_hold_signals.hpp
    src/phase0/include/a0/phase0/experimental/capture_stage_text.hpp
    src/phase0/include/a0/phase0/experimental/d810_capture_block_reader.hpp
    src/phase0/include/a0/phase0/experimental/d810_level_average.hpp
    src/phase0/include/a0/phase0/experimental/d810_level_text.hpp
    src/phase0/include/a0/phase0/experimental/d810_live_frame.hpp
    src/phase0/include/a0/phase0/experimental/d810_settings.hpp
    src/phase0/include/a0/phase0/experimental/fixed_composite_preview.hpp
    src/phase0/include/a0/phase0/experimental/fixed_composite_registration_text.hpp
    src/phase0/include/a0/phase0/experimental/live_capture_handoff.hpp
    src/phase0/include/a0/phase0/experimental/live_composite_frame.hpp
    src/phase0/include/a0/phase0/experimental/live_composite_point.hpp
    src/phase0/include/a0/phase0/experimental/live_hand_lane.hpp
    src/phase0/include/a0/phase0/experimental/live_placement.hpp
    src/phase0/include/a0/phase0/experimental/live_registration_display.hpp
    src/phase0/include/a0/phase0/experimental/live_registration_estimate.hpp
    src/phase0/include/a0/phase0/experimental/live_registration_runtime.hpp
    src/phase0/include/a0/phase0/experimental/live_registration_tracker.hpp
    src/phase0/include/a0/phase0/experimental/live_view_frame_map.hpp
    src/phase0/include/a0/phase0/experimental/mat_tilt_board.hpp
    src/phase0/include/a0/phase0/experimental/pair_review_registration.hpp
    src/phase0/include/a0/phase0/experimental/preview_lifecycle.hpp
    src/phase0/include/a0/phase0/experimental/preview_mount_settings.hpp
    src/phase0/include/a0/phase0/experimental/recording_destination_preparation.hpp
    src/phase0/include/a0/phase0/experimental/rig_layout_text.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_recording_destination.hpp
    src/phase0/include/a0/phase0/experimental/preview_pair_fresh.hpp
    src/phase0/include/a0/phase0/experimental/preview_shutdown.hpp
    src/phase0/include/a0/phase0/experimental/seam_view.hpp
    src/phase0/include/a0/phase0/experimental/seam_view_text.hpp
    src/phase0/include/a0/phase0/experimental/still_pair.hpp
    src/phase0/include/a0/phase0/experimental/still_preflight_text.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_log_line.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_paths.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_product_still.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_product_still_host.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_recalibration.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_rig_layout_press.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_settings_write.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_dispatcher.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v2.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_session.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_session.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_text.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_calibration.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_capture.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_capture_job.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_capture_room.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_composite_overlap.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_one_camera.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_press_judge.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_result_adjust.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_result_originals.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_result_preview.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_rig_layout.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_text.hpp
    src/phase0/include/a0/phase0/experimental/wpd_capture_registration_digest.hpp
    src/phase0/include/a0/phase0/experimental/wpd_live_camera_core.hpp
    src/phase0/include/a0/phase0/experimental/wpd_live_pair.hpp
    src/phase0/include/a0/phase0/experimental/wpd_live_view_codec.hpp
    src/phase0/include/a0/phase0/experimental/wpd_live_view_transfer.hpp
    src/phase0/include/a0/phase0/experimental/wpd_product_capture_gate.hpp
    src/phase0/include/a0/phase0/experimental/wpd_product_live_camera.hpp
    src/phase0/include/a0/phase0/experimental/wpd_product_live_gate.hpp
    src/phase0/include/a0/phase0/experimental/wpd_still_core.hpp
    src/phase0/include/a0/phase0/experimental/wpd_still_pair.hpp
    src/phase0/include/a0/phase0/experimental/wpd_still_persist.hpp
    src/phase0/include/a0/phase0/hardware_process_lease.hpp
    src/phase0/include/a0/phase0/record_store/agent_records.hpp
    src/phase0/include/a0/phase0/sha256_hex.hpp
    src/phase0/include/a0/phase0/transport_error.hpp
    src/phase0/include/a0/phase0/wpd_identity.hpp
    src/phase0/wpd_camera_agent_main.cpp)
# The two headers of the focus folder of the build, and in the focus build the focus turn, its operation, the session's focus entrance and the
# camera with its turn in place of the standard camera.
if(LIVE_FOCUS_ENABLED)
    set(focus_folder on)
    list(REMOVE_ITEM expected_main_headers src/phase0/include/a0/phase0/experimental/wpd_product_live_camera.hpp)
    # wpd_product_live_loan.hpp (#426 stage 4): the word with which a camera lends its open session to a still capture. The focus turn reads
    # it, so every focus build has it, with or without the capture with Live View open; the standard build does not read it.
    list(APPEND expected_main_headers
        src/phase0/include/a0/phase0/experimental/live_focus_operation.hpp
        src/phase0/include/a0/phase0/experimental/wpd_product_live_focus.hpp
        src/phase0/include/a0/phase0/experimental/wpd_product_live_focus_camera.hpp
        src/phase0/include/a0/phase0/experimental/wpd_product_live_focus_session.hpp
        src/phase0/include/a0/phase0/experimental/wpd_product_live_loan.hpp)
    # The move of the AF frame: its camera takes the place of the focus camera, and its own headers, the writer of its answer of the protocol
    # layer and its folder join the table. The standard build and the focus build read none of them.
    if(LIVE_AF_AREA_ENABLED)
        set(focus_folder on_af)
        list(REMOVE_ITEM expected_main_headers src/phase0/include/a0/phase0/experimental/wpd_product_live_focus_camera.hpp)
        list(APPEND expected_main_headers
            src/phase0/include/a0/phase0/experimental/live_af_area.hpp
            src/phase0/include/a0/phase0/experimental/live_af_area_operation.hpp
            src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_af_area.hpp
            src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_af_area_marks.hpp
            src/phase0/include/a0/phase0/experimental/wpd_product_live_af_area.hpp
            src/phase0/include/a0/phase0/experimental/wpd_product_live_af_area_camera.hpp
            src/phase0/include/a0/phase0/experimental/wpd_product_live_af_area_session.hpp)
        # The move on the merged picture (#442): the writer of its answer and the session that only reserves. A build without them reads
        # neither.
        if(LIVE_AF_AREA_JOINED_ENABLED)
            set(focus_folder on_af_joined)
            list(APPEND expected_main_headers
                src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_af_area_joined.hpp
                src/phase0/include/a0/phase0/experimental/wpd_product_live_af_area_joined_session.hpp)
        endif()
    endif()
else()
    set(focus_folder off)
endif()
list(APPEND expected_main_headers
    src/phase0/agent_live_focus/${focus_folder}/a0/phase0/agent_live_focus/wpd_agent_live_focus_camera.hpp
    src/phase0/agent_live_focus/${focus_folder}/a0/phase0/agent_live_focus/wpd_agent_live_focus_scope.hpp)
# The one header of the folder of the capture with Live View open: the folder on with its option, the folder off in every other build. The
# header of the other folder is not on the list, so a unit that reads it (a second folder on the include path, or the wrong one) is refused.
if(LIVE_OPEN_CAPTURE_ENABLED)
    set(capture_folder on)
else()
    set(capture_folder off)
endif()
list(APPEND expected_main_headers src/phase0/agent_live_capture/${capture_folder}/${capture_folder_header})

# The camera settings write: the data and the functions of its checks (both units, the words, the masks, the whole functions).
include("${CMAKE_CURRENT_LIST_DIR}/wpd_camera_agent_settings_write_source.cmake")

# ---------------------------------------------------------------------------------------------------------------------------
set(failures "")
function(a0_note text)
    message(STATUS "wpd camera agent source check: ${text}")
endfunction()

a0_load_sections("${AGENT_PP}" agent)
a0_load_sections("${PRODUCT_PP}" product)
foreach(prefix agent product)
    if(${prefix}_COUNT LESS 1)
        message(FATAL_ERROR "wpd camera agent source check: the ${prefix} translation unit has no line of this repository; the check may be blind")
    endif()
endforeach()
# The other translation units of the Agent: the sections of each, and the text of the repository lines of each.
set(unit_names "")
set(unit_index 0)
if(RECORDING_DESTINATION_ENABLED)
    list(TRANSFORM allowed_once APPEND "|src/phase0/include/a0/phase0/experimental/wpd_recording_destination_camera_access.hpp|1"
        REGEX "^SendCommand[|]")
endif()
# In the recalibration build the job reads the two originals and the reader of the mark reads the mark and the earlier confirmation records
# (read only, with limits): one ifstream each, in the unit of the option (the files that hold them are read by that unit alone).
if(RECALIBRATION_ENABLED)
    list(TRANSFORM allowed_once APPEND "|src/phase0/include/a0/phase0/experimental/recalibration_job_core.hpp|1|src/phase0/include/a0/phase0/experimental/recalibration_mark_reader.hpp|1"
        REGEX "^ifstream[|]")
endif()
# In the focus build the one send port of the product camera stands in the camera with its turn.
if(LIVE_AF_AREA_ENABLED)
    list(TRANSFORM allowed_once REPLACE "^(SendCommand[|]SendCommand[|])src/phase0/include/a0/phase0/experimental/wpd_product_live_camera[.]hpp"
        "\\1src/phase0/include/a0/phase0/experimental/wpd_product_live_af_area_camera.hpp")
elseif(LIVE_FOCUS_ENABLED)
    list(TRANSFORM allowed_once REPLACE "^(SendCommand[|]SendCommand[|])src/phase0/include/a0/phase0/experimental/wpd_product_live_camera[.]hpp"
        "\\1src/phase0/include/a0/phase0/experimental/wpd_product_live_focus_camera.hpp")
endif()
foreach(unit_file IN LISTS unit_pp_files)
    math(EXPR unit_index "${unit_index}+1")
    get_filename_component(unit_name "${unit_file}" NAME_WE)
    string(REGEX REPLACE "^unit_" "" unit_name "${unit_name}")
    list(APPEND unit_names "${unit_name}")
    a0_load_sections("${unit_file}" unit_${unit_index})
    if(RECORDING_DESTINATION_ENABLED AND unit_name STREQUAL "wpd_agent_recording_destination")
        a0_check_recording_destination_unit(unit_${unit_index} unit_${unit_index}_all recording_destination_violations)
        list(APPEND failures ${recording_destination_violations})
    elseif(SETTINGS_WRITE_ENABLED AND unit_name STREQUAL settings_write_enabled_unit)
        # The text of the unit of the settings write option as the other units' checks read it: the one operation code statement and the one
        # send are counted at their files and replaced, and so are the words of the shared write path (the counts are reported below).
        a0_settings_write_mask(unit_${unit_index} unit_${unit_index}_all settings_mask_violations)
    else()
        a0_join_sections(unit_${unit_index} ".*" "<none>" unit_${unit_index}_all)
    endif()
    # The unit must have read its own source: the section of the file that was compiled is there.
    set(unit_own FALSE)
    foreach(section RANGE 1 ${unit_${unit_index}_COUNT})
        if("${unit_${unit_index}_PATH_${section}}" MATCHES "/${unit_name}[.]cpp$")
            set(unit_own TRUE)
        endif()
    endforeach()
    if(NOT unit_own)
        message(FATAL_ERROR "wpd camera agent source check: the translation unit ${unit_name} does not contain ${unit_name}.cpp; the check may be blind")
    endif()
endforeach()
if(RECORDING_DESTINATION_ENABLED AND NOT "wpd_agent_recording_destination" IN_LIST unit_names)
    list(APPEND failures "the opt-in recording destination unit must be preprocessed for the source checks")
endif()
a0_check_recording_destination_choice("${unit_names}" "${RECORDING_DESTINATION_ENABLED}" choice_violations)
list(APPEND failures ${choice_violations})
# The settings write source that the Agent compiles is the one of its option (cmake/a0_wpd_camera_agent_isolation.cmake).
a0_settings_write_choice("${unit_names}" "${SETTINGS_WRITE_ENABLED}" settings_choice_violations)
list(APPEND failures ${settings_choice_violations})
# The recalibration source that the Agent compiles is the one of its option.
a0_recalibration_choice("${unit_names}" "${RECALIBRATION_ENABLED}" recalibration_choice_violations)
list(APPEND failures ${recalibration_choice_violations})
list(LENGTH unit_names unit_total)
if(unit_total LESS 1)
    message(FATAL_ERROR "wpd camera agent source check: no other translation unit of the Agent is given; the check may be blind")
endif()
if(LIVE_AF_AREA_ENABLED)
    # The header of the move defines the gate's entrance of the move (WpdProductLiveGate::AdmitAfArea) as well: a part of the gate too.
    set(gate_header "/wpd_product_live_(gate|focus|af_area)[.]hpp$")
    set(camera_header "/wpd_product_live_af_area_camera[.]hpp$")
elseif(LIVE_FOCUS_ENABLED)
    # The focus turn's header defines the gate's focus entrance (WpdProductLiveGate::AdmitFocus): it is read as a part of the gate.
    set(gate_header "/wpd_product_live_(gate|focus)[.]hpp$")
    set(camera_header "/wpd_product_live_focus_camera[.]hpp$")
else()
    set(gate_header "/wpd_product_live_gate[.]hpp$")
    set(camera_header "/wpd_product_live_camera[.]hpp$")
endif()
set(still_headers "/(wpd_agent_product_still|wpd_still_pair|wpd_product_capture_gate)[.]hpp$")
a0_join_sections(agent ".*" "<none>" agent_all)
a0_join_sections(agent ".*" "${still_headers}" agent_live)
a0_join_sections(agent ".*" "${gate_header}|${still_headers}" agent_nongate)
a0_join_sections(agent "${camera_header}" "<none>" agent_camera)
a0_join_sections(product ".*" "<none>" product_all)
if(LIVE_AF_AREA_ENABLED)
    # The scope header of the AF frame build reads the session chain, which reads the still headers: they hold the capture gate's own Admit
    # and gate_, as in the Agent unit above. Only this build leaves them out of the product path's non-gate text; the other builds read it whole.
    a0_join_sections(product ".*" "${gate_header}|${still_headers}" product_nongate)
else()
    a0_join_sections(product ".*" "${gate_header}" product_nongate)
endif()
a0_join_sections(product "${camera_header}" "<none>" product_camera)
file(READ "${CAMERA_HEADER}" header_raw)
a0_strip_comments("${header_raw}" header_text)
# The focus press. Focus build: the two places and the send port are checked, their exact texts are replaced by neutral words for every
# check below, and the literals of what remains are read as numbers. Standard build: no focus turn, no worker step and no call of the
# gate's focus entrance, and the product camera does nothing between frames.
if(LIVE_FOCUS_ENABLED)
    foreach(prefix agent product)
        a0_join_sections(${prefix} "/live_focus_operation[.]hpp$" "<none>" focus_operation_text)
        a0_join_sections(${prefix} "/wpd_product_live_focus[.]hpp$" "<none>" focus_gate_text)
        a0_focus_site_violations("${focus_operation_text}" "${focus_gate_text}" "${${prefix}_camera}" "${${prefix}_all}" focus_violations)
        foreach(violation IN LISTS focus_violations)
            list(APPEND failures "[${prefix} focus] ${violation}")
        endforeach()
        if(LIVE_AF_AREA_ENABLED)
            a0_join_sections(${prefix} "/wpd_product_live_af_area[.]hpp$" "<none>" af_gate_text)
            a0_af_site_violations("${af_gate_text}" "${${prefix}_camera}" "${${prefix}_all}" af_violations)
            foreach(violation IN LISTS af_violations)
                list(APPEND failures "[${prefix} AF frame] ${violation}")
            endforeach()
        endif()
        # The merged picture (#442) and the names of its removed second press: counts of the names.
        set(chain_gate_text "")
        if(LIVE_AF_AREA_ENABLED)
            a0_join_sections(${prefix} "/wpd_product_live_af_area[.]hpp$" "<none>" chain_gate_text)
        endif()
        a0_join_sections(${prefix} "${af_joined_files_regex}" "<none>" chain_joined_text)
        a0_af_chain_violations("${chain_gate_text}" "${${prefix}_all}" "${chain_joined_text}" chain_violations)
        foreach(violation IN LISTS chain_violations)
            list(APPEND failures "[${prefix} AF chain] ${violation}")
        endforeach()
    endforeach()
    set(agent_af_gate "")
    set(agent_af_joined "")
    if(LIVE_AF_AREA_ENABLED)
        a0_join_sections(agent "/wpd_product_live_af_area[.]hpp$" "<none>" agent_af_gate)
    endif()
    a0_join_sections(agent "${af_joined_files_regex}" "<none>" agent_af_joined)
    a0_join_sections(agent "/live_focus_operation[.]hpp$" "<none>" agent_focus_operation)
    a0_join_sections(agent "/wpd_product_live_focus[.]hpp$" "<none>" agent_focus_gate)
    set(agent_focus_camera "${agent_camera}")
    set(agent_focus_all "${agent_all}")
    foreach(text agent_all agent_live agent_nongate agent_camera product_all product_nongate product_camera header_text)
        a0_focus_mask("${${text}}" ${text})
    endforeach()
else()
    if(NOT "${header_text}" MATCHES "void BetweenFrames[(][)][{][}]")
        list(APPEND failures "[header] the product camera of the standard build does something between frames")
    endif()
    a0_count("${agent_all}" "AdmitFocus[ \t\n]*[(]" standard_admissions)
    a0_join_sections(agent "${gate_header}" "<none>" standard_gate)
    a0_count("${standard_gate}" "AdmitFocus[ \t\n]*[(]" standard_declarations)
    if(NOT standard_admissions EQUAL 1 OR NOT standard_declarations EQUAL 1)
        list(APPEND failures "[agent] the gate's focus entrance stands ${standard_admissions} times in the standard build (its declaration only)")
    endif()
    if("${agent_all}" MATCHES "ProductLiveFocusTurn[ \t]+[A-Za-z_]+[ \t]*[{(;]|RunReserved|BuildLiveFocusRequest|ProductLiveFocusBetweenFrames")
        list(APPEND failures "[agent] the standard build holds a focus turn or the focus worker step")
    endif()
endif()
# Every integer literal is read as a number in both builds: a focus code in another spelling (decimal, octal, binary, leading zeros,
# suffixes, other upper bits) is refused in the standard build as well, where the forbidden words see only the hexadecimal spelling. In the
# focus build this runs on the texts after the two permitted definitions were replaced.
foreach(text agent_all product_all header_text)
    a0_focus_opcode_literals("${${text}}" literal_violations)
    foreach(violation IN LISTS literal_violations)
        list(APPEND failures "[${text}] ${violation}")
    endforeach()
endforeach()
string(LENGTH "${agent_all}" agent_length)
string(LENGTH "${product_all}" product_length)
a0_note("read ${agent_COUNT} repository sections of the Agent unit (${agent_length} characters), ${product_COUNT} of the product path (${product_length}) and the ${unit_total} other units of the Agent (${unit_names})")

# The anchors that prove the check reads what it should.
if(NOT "${agent_all}" MATCHES "wmain[ \t]*[(]")
    list(APPEND failures "the Agent unit does not contain its entry function wmain: the check may be blind")
endif()
if(NOT "${product_all}" MATCHES "struct LiveCameraCore")
    list(APPEND failures "the product path does not contain the common core: the check may be blind")
endif()

# Inspect the live and still ports and their own gates from the preprocessed main unit.
a0_check_model(product "${agent_live}" "${agent_nongate}" "${agent_camera}" agent_violations agent_engaged)
a0_check_model(product "${product_all}" "${product_nongate}" "${product_camera}" product_violations product_engaged)
a0_check_model(product "${header_text}" "${header_text}" "${header_text}" header_violations header_engaged)
a0_check_forbidden("${agent_all}" agent_forbidden_violations)
a0_check_still_channel(agent agent_still_violations)
a0_check_snapshot_opens(agent_snapshot_violations)
# The main unit alone may read the estimate header, at its one exact path.
set(agent_ALLOWED_READS "${root_lower}/${estimate_header}")
a0_check_files(agent agent_file_violations)
a0_check_files(product product_file_violations)
# The allowance stands for that one check and no further: a later check of the main unit's sections must not inherit it (the probe below).
unset(agent_ALLOWED_READS)
# The names of the estimate: the main unit at their fixed paths and counts, the product path not at all (but EstimateRegistrationOnGrid at
# its own); who includes the estimate header, among the files of the main unit.
a0_check_estimate_names(agent TRUE agent_estimate_violations)
a0_check_estimate_names(product FALSE product_estimate_violations)
a0_check_estimate_reads(agent agent_estimate_reads_violations)
# The recalibration build: the main and the product path hold no word of the calibration (in the standard build the forbidden words say so).
set(agent_recalibration_violations "")
set(product_recalibration_violations "")
if(RECALIBRATION_ENABLED)
    a0_recalibration_word_hits("${agent_all}" "the main unit" agent_recalibration_violations)
    a0_recalibration_word_hits("${product_all}" "the product path" product_recalibration_violations)
endif()
foreach(entry agent product header agent_file product_file agent_forbidden agent_still agent_snapshot agent_estimate product_estimate
        agent_estimate_reads agent_recalibration product_recalibration)
    foreach(violation IN LISTS ${entry}_violations)
        list(APPEND failures "[${entry}] ${violation}")
    endforeach()
endforeach()
set(unit_index 0)
foreach(unit_name IN LISTS unit_names)
    math(EXPR unit_index "${unit_index}+1")
    if(SETTINGS_WRITE_ENABLED AND unit_name STREQUAL settings_write_enabled_unit)
        # The unit of the settings write option: its files, its words, and the checks below on its text, in one place (a0_settings_write_on_violations).
        a0_settings_write_on_violations(unit_${unit_index} "${settings_write_all_parts}" settings_unit_violations)
        foreach(violation IN LISTS settings_unit_violations)
            list(APPEND failures "[unit ${unit_name}] ${violation}")
        endforeach()
        continue()
    endif()
    if(unit_name STREQUAL settings_write_disabled_unit)
        a0_settings_write_off_violations(unit_${unit_index} "files" settings_unit_violations)
        foreach(violation IN LISTS settings_unit_violations)
            list(APPEND failures "[unit ${unit_name}] ${violation}")
        endforeach()
    endif()
    # The recalibration build: the unit of the option may read the headers of the calibration and the settings entrance, and holds the words
    # of the calibration in those files only; every other unit holds none of them.
    set(unit_recalibration_violations "")
    if(RECALIBRATION_ENABLED)
        if(unit_name STREQUAL recalibration_enabled_unit)
            set(unit_${unit_index}_ALLOWED_READS ${recalibration_allowed_reads})
            set(unit_${unit_index}_PUBLIC_RECORD_HEADERS "${root_lower}/src/phase0/include/a0/phase0/record_store/agent_settings.hpp")
            a0_recalibration_unit_violations(unit_${unit_index} unit_recalibration_violations)
        else()
            if(unit_name IN_LIST recalibration_settings_units)
                set(unit_${unit_index}_PUBLIC_RECORD_HEADERS "${root_lower}/src/phase0/include/a0/phase0/record_store/agent_settings.hpp")
            endif()
            a0_recalibration_word_hits("${unit_${unit_index}_all}" "the unit" unit_recalibration_violations)
        endif()
    endif()
    a0_check_model(unit "${unit_${unit_index}_all}" "" "" unit_violations unit_engaged)
    list(APPEND unit_violations ${unit_recalibration_violations})
    # Both builds: no other unit may hold a focus code in any spelling.
    a0_focus_opcode_literals("${unit_${unit_index}_all}" unit_literal_violations)
    list(APPEND unit_violations ${unit_literal_violations})
    a0_check_files(unit_${unit_index} unit_file_violations)
    a0_check_allowed_once(unit_${unit_index} unit_once_violations)
    a0_check_record_boundary(unit_${unit_index} unit_record_violations)
    # No other unit is allowed the paths of the estimate (EstimateRegistrationOnGrid stays allowed at its own two files).
    a0_check_estimate_names(unit_${unit_index} FALSE unit_estimate_violations)
    foreach(violation IN LISTS unit_violations unit_file_violations unit_once_violations unit_record_violations unit_estimate_violations)
        list(APPEND failures "[unit ${unit_name}] ${violation}")
    endforeach()
endforeach()
# The other units are the sources of the executable and of its libraries but the main, as many as the allowlists of
# cmake/a0_wpd_camera_agent_isolation.cmake name (UNIT_COUNT, from those lists).
if(NOT unit_total EQUAL UNIT_COUNT)
    list(APPEND failures "the Agent has ${unit_total} other translation units, not ${UNIT_COUNT}: the lists of the isolation and this check disagree")
endif()
foreach(prefix agent product)
    a0_check_allowed_once(${prefix} once_violations)
    a0_check_record_boundary(${prefix} record_violations)
    foreach(violation IN LISTS once_violations record_violations)
        list(APPEND failures "[${prefix}] ${violation}")
    endforeach()
endforeach()

# The stage 3 main and the Live View lanes, read as files.
file(READ "${root_path}/src/phase0/wpd_camera_agent_main.cpp" main_raw)
a0_strip_comments("${main_raw}" main_text)
a0_check_stage3_main("${main_text}" main_violations)
foreach(violation IN LISTS main_violations)
    list(APPEND failures "[main] ${violation}")
endforeach()
# The two headers of the capture with Live View open, read as files in every build (the unit reads one of them; both stay in the tree).
foreach(state off on)
    set(capture_folder_file "${root_path}/src/phase0/agent_live_capture/${state}/${capture_folder_header}")
    if(NOT EXISTS "${capture_folder_file}")
        list(APPEND failures "[capture folder ${state}] the header of the folder is missing")
        continue()
    endif()
    file(READ "${capture_folder_file}" capture_${state}_raw)
    a0_check_capture_folder(${state} "${capture_${state}_raw}" capture_folder_violations)
    foreach(violation IN LISTS capture_folder_violations)
        list(APPEND failures "[capture folder ${state}] ${violation}")
    endforeach()
endforeach()
# The source of the recalibration unit, read as a file in both builds: it gives its desk the compose that the main passes.
file(READ "${root_path}/src/phase0/wpd_agent_recalibration.cpp" recalibration_unit_raw)
a0_strip_comments("${recalibration_unit_raw}" recalibration_unit_text)
a0_check_recalibration_unit_compose("${recalibration_unit_text}" recalibration_unit_violations)
foreach(violation IN LISTS recalibration_unit_violations)
    list(APPEND failures "[recalibration unit] ${violation}")
endforeach()
# The camera settings write, read as files in both builds: the one statement of the main that builds its boundary, the files of the unit of
# the option (their call expressions, #define lines and the whole functions of its source), the disabled unit and the boundary header.
a0_settings_write_main("${main_text}" settings_main_violations)
a0_settings_write_raw_violations(swp_on settings_raw_violations)
a0_settings_write_off_raw_violations(swp_off settings_off_raw_violations)
# What the Agent shares of the settings write (the entrance, the extras, the capture hold read, the camera discovery, the derived classes) over all of src,
# and the factory in the sources of the tests.
a0_settings_write_mention_counts(swm_src "${settings_write_entrance_families}" settings_write_entrance_rows settings_entrance_violations)
a0_settings_write_derived(swm_src settings_derived_violations)
a0_settings_write_tests_violations(swm_tests settings_tests_violations)
foreach(entry settings_main settings_raw settings_off_raw settings_entrance settings_derived settings_tests)
    foreach(violation IN LISTS ${entry}_violations)
        list(APPEND failures "[${entry}] ${violation}")
    endforeach()
endforeach()
foreach(part IN LISTS stage2_parts)
    file(READ "${root_path}/${part}" part_raw)
    a0_strip_comments("${part_raw}" part_text)
    a0_check_stage2_part("${part_text}" part_violations)
    get_filename_component(part_name "${part}" NAME)
    foreach(violation IN LISTS part_violations)
        list(APPEND failures "[${part_name}] ${violation}")
    endforeach()
endforeach()

# The repository headers of the main unit against the fixed list. A file of the build folder (the generated header of S, when the build folder
# is inside the source tree) is not a file of the repository and is left out; its name is compared, its content is not read here.
file(TO_CMAKE_PATH "${BINARY_ROOT}" binary_lower)
string(TOLOWER "${binary_lower}" binary_lower)
string(REGEX REPLACE "/+$" "" binary_lower "${binary_lower}")
set(main_headers "")
a0_section_files(agent agent_files)
foreach(file IN LISTS agent_files)
    string(TOLOWER "${file}" lower_file)
    string(FIND "${lower_file}" "${binary_lower}/" in_build)
    if(in_build EQUAL 0)
        continue()
    endif()
    string(LENGTH "${root_lower}/" root_length)
    string(SUBSTRING "${lower_file}" ${root_length} -1 relative)
    list(APPEND main_headers "${relative}")
endforeach()
list(REMOVE_DUPLICATES main_headers)
list(SORT main_headers)
set(expected_sorted ${expected_main_headers})
list(SORT expected_sorted)
foreach(header IN LISTS main_headers)
    if(NOT "${header}" IN_LIST expected_sorted)
        list(APPEND failures "the main unit reads a repository file that is not on the list: ${header}")
    endif()
endforeach()
foreach(header IN LISTS expected_sorted)
    if(NOT "${header}" IN_LIST main_headers)
        list(APPEND failures "the main unit no longer reads a file of the list: ${header} (change the list with the Agent)")
    endif()
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# Blindness: every check must fail on a copy with one change made on purpose.
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")


# The violations of the three models of one preprocessed copy (read through the same path as the real files).
function(a0_violations_of_copy file mode out)
    a0_load_sections("${file}" copy)
    a0_join_sections(copy ".*" "${still_headers}" copy_all)
    a0_join_sections(copy ".*" "${gate_header}|${still_headers}" copy_nongate)
    a0_join_sections(copy "${camera_header}" "<none>" copy_camera)
    if(LIVE_FOCUS_ENABLED)
        foreach(text copy_all copy_nongate copy_camera)
            a0_focus_mask("${${text}}" ${text})
        endforeach()
    endif()
    a0_check_model(${mode} "${copy_all}" "${copy_nongate}" "${copy_camera}" copy_violations copy_engaged)
    set(${out} "${copy_violations}" PARENT_SCOPE)
endfunction()

# Appends a failure to the caller's list when `violations` does not match `pattern`.
macro(a0_expect copy_name violations pattern)
    set(a0_joined "")
    foreach(a0_item IN LISTS ${violations})
        string(APPEND a0_joined "${a0_item}\n")
    endforeach()
    if(NOT a0_joined MATCHES "${pattern}")
        list(APPEND failures "blind: the check does not see '${copy_name}' (expected '${pattern}')")
    endif()
endmacro()

# 1. Copies of the preprocessed files and of the header, written to the temporary folder. A change in a section of this repository is
#    seen; the same change in a system section is not counted.
foreach(kind agent product)
    if(kind STREQUAL "agent")
        set(source "${AGENT_PP}")
        set(mode product)
    else()
        set(source "${PRODUCT_PP}")
        set(mode product)
    endif()
    file(READ "${source}" original)
    string(REPLACE "\r\n" "\n" original "${original}")
    set(repo_section "\n#line 1 \"${root_path}/src/phase0/injected_header.hpp\"\n")
    set(system_section "\n#line 1 \"C:\\\\Program Files\\\\system\\\\injected_header.h\"\n")
    file(WRITE "${WORK_DIR}/${kind}_word_in_repo.i" "${original}${repo_section}void injected(){getenv(\"X\");}\n")
    file(WRITE "${WORK_DIR}/${kind}_word_in_system.i" "${original}${system_section}void injected(){getenv(\"X\");}\n")
    file(WRITE "${WORK_DIR}/${kind}_second_send.i" "${original}${repo_section}void injected(IPortableDevice* d){d->SendCommand(0,0,0);}\n")
    a0_violations_of_copy("${WORK_DIR}/${kind}_word_in_repo.i" ${mode} violations)
    a0_expect("${kind}: getenv in a repository section" violations "forbidden getenv")
    a0_violations_of_copy("${WORK_DIR}/${kind}_word_in_system.i" ${mode} violations)
    list(JOIN violations "\n" joined)
    if(joined MATCHES "forbidden getenv")
        list(APPEND failures "the ${kind} check counts a word that comes from a system section")
    endif()
    a0_violations_of_copy("${WORK_DIR}/${kind}_second_send.i" ${mode} violations)
    a0_expect("${kind}: a second SendCommand" violations "SendCommand is called")
endforeach()

# The #if check reads the files themselves.
file(WRITE "${WORK_DIR}/with_conditional.hpp" "#pragma once\n#ifdef A0_ENABLE_WPD_SETTINGS_WRITE\nint x;\n#endif\n")
file(WRITE "${WORK_DIR}/without_conditional.hpp" "#pragma once\nint x;\n")
set(conditional_probe_COUNT 1)
set(conditional_probe_RAW_1 "${WORK_DIR}/with_conditional.hpp")
a0_check_files(conditional_probe conditional_violations)
a0_expect("an #ifdef in a file that the unit reads" conditional_violations "preprocessor conditional")
set(conditional_probe_RAW_1 "${WORK_DIR}/without_conditional.hpp")
a0_check_files(conditional_probe conditional_violations)
if(conditional_violations)
    list(APPEND failures "the #if check reports a file without any #if (${conditional_violations})")
endif()
# The forbidden include: a unit that reads phase0.hpp is reported.
set(conditional_probe_RAW_1 "${root_path}/src/phase0/include/a0/phase0/phase0.hpp")
a0_check_files(conditional_probe conditional_violations)
a0_expect("an include of phase0.hpp" conditional_violations "reads /phase0/phase0.hpp")
# The development window's focus send port and press, shared with the tests: a unit that reads them is reported by their path.
set(conditional_probe_RAW_1 "${root_path}/src/phase0/include/a0/phase0/experimental/preview_live_focus_camera.hpp")
a0_check_files(conditional_probe conditional_violations)
a0_expect("an include of preview_live_focus_camera.hpp" conditional_violations "reads /experimental/preview_live_focus_camera[.]hpp")

# A line marker written by hand: each spelling in a file that the unit reads is reported. The text is written as it is (the first copy of
# the list starts the file with a byte that is not printable ASCII, as a byte order mark would).
function(a0_line_marker_violations name text out)
    file(WRITE "${WORK_DIR}/${name}.hpp" "${text}")
    set(marker_probe_COUNT 1)
    set(marker_probe_RAW_1 "${WORK_DIR}/${name}.hpp")
    a0_check_files(marker_probe result)
    set(${out} "${result}" PARENT_SCOPE)
endfunction()
string(ASCII 1 not_printable)
a0_line_marker_violations(marker_first_line "${not_printable}#line 1 \"C:/outside/injected.hpp\"\nint hidden = 1\n" marker_result)
a0_expect("#line after a byte that is not printable on the first line" marker_result "line marker or a hidden directive")
a0_line_marker_violations(marker_line "int shown = 1\n#line 1 \"C:/outside/injected.hpp\"\nint hidden = 1\n" marker_result)
a0_expect("#line written by hand" marker_result "line marker or a hidden directive")
a0_line_marker_violations(marker_number "int shown = 1\n  #  12 \"C:/outside/injected.hpp\"\nint hidden = 1\n" marker_result)
a0_expect("# and a number written by hand" marker_result "line marker or a hidden directive")
a0_line_marker_violations(marker_comment "int shown = 1\n#/**/line 3\nint hidden = 1\n" marker_result)
a0_expect("#line with a comment after #" marker_result "line marker or a hidden directive")
a0_line_marker_violations(marker_continued "int shown = 1\n#\\\nline 4\nint hidden = 1\n" marker_result)
a0_expect("#line with a line continuation after #" marker_result "line marker or a hidden directive")
a0_line_marker_violations(marker_digraph "int shown = 1\n%:line 5\nint hidden = 1\n" marker_result)
a0_expect("#line spelled with the digraph" marker_result "line marker or a hidden directive")
a0_line_marker_violations(marker_carriage "int shown = 1\r#line 6\rint hidden = 1\r" marker_result)
a0_expect("#line after a lone carriage return" marker_result "line marker or a hidden directive")
# Not a line marker: a # in the middle of a line or in a string, the ordinary directives, and a word that starts with line.
a0_line_marker_violations(marker_none
    "#pragma once\n#include <windows.h>\n#define A0_SAMPLE 1\n#undef A0_SAMPLE\n// A sentence with (#309) and #line 7 in it\nconst char* text = \"# 8\"\nint a = b # 9\n#lineup\n"
    marker_result)
if(marker_result)
    list(APPEND failures "the line marker check reports a file without a line marker (${marker_result})")
endif()

# The one allowed conditional: this exact line, once, in this one file. Copies of that file with one change made on purpose are read
# through the same path (the copy is read; the path that is judged is the one of the real file).
function(a0_conditional_violations judged_path read_text out)
    file(WRITE "${WORK_DIR}/conditional_copy.cpp" "${read_text}")
    set(allowance_probe_COUNT 1)
    set(allowance_probe_RAW_1 "${judged_path}")
    set(allowance_probe_READ_FILE_1 "${WORK_DIR}/conditional_copy.cpp")
    a0_check_files(allowance_probe result)
    set(${out} "${result}" PARENT_SCOPE)
endfunction()
set(allowed_path "${root_path}/${allowed_conditional_file}")
file(READ "${allowed_path}" allowed_text)
string(REPLACE "\r\n" "\n" allowed_text "${allowed_text}")
string(FIND "${allowed_text}" "${allowed_conditional_line}" allowed_at)
if(allowed_at EQUAL -1)
    list(APPEND failures "the allowed line '${allowed_conditional_line}' is not in ${allowed_conditional_file}: the allowance is not exercised")
else()
    a0_conditional_violations("${allowed_path}" "${allowed_text}" allowed_result)
    if(allowed_result)
        list(APPEND failures "the allowed line of ${allowed_conditional_file} is reported (${allowed_result})")
    endif()
    a0_conditional_violations("${allowed_path}" "${allowed_text}\n#ifdef A0_INJECTED\n#endif\n" extra_result)
    a0_expect("a second conditional in the allowed file" extra_result "preprocessor conditional")
    string(REPLACE "${allowed_conditional_line}" "${allowed_conditional_line}\n${allowed_conditional_line}" doubled_text "${allowed_text}")
    a0_conditional_violations("${allowed_path}" "${doubled_text}" doubled_result)
    a0_expect("the allowed line twice" doubled_result "preprocessor conditional")
    string(REPLACE "${allowed_conditional_line}" "${allowed_conditional_line} || defined(A0_INJECTED)" widened_text "${allowed_text}")
    a0_conditional_violations("${allowed_path}" "${widened_text}" widened_result)
    a0_expect("the allowed line with a condition added" widened_result "preprocessor conditional")
    a0_conditional_violations("${root_path}/src/phase0/transport_error.cpp" "${allowed_text}" other_file_result)
    a0_expect("the allowed line in another file" other_file_result "preprocessor conditional")
endif()

# The other translation units of the Agent: each unit's text with one change made on purpose is checked through the same model. (Reading the
# preprocessed file is the same path as for the main unit, which is checked above.)
set(unit_index 0)
foreach(unit_name IN LISTS unit_names)
    math(EXPR unit_index "${unit_index}+1")
    set(unit_base "${unit_${unit_index}_all}")
    list(LENGTH forbidden_label unit_words)
    math(EXPR unit_last "${unit_words}-1")
    foreach(index RANGE 0 ${unit_last})
        list(GET forbidden_label ${index} label)
        list(GET forbidden_sample ${index} sample)
        string(REPLACE "@SC@" ";" sample "${sample}")
        a0_check_forbidden("${unit_base}\n${sample}\n" hits)
        list(JOIN hits "\n" joined)
        string(FIND "${joined}" "forbidden ${label}" found)
        if(found EQUAL -1)
            list(APPEND failures "blind: the check of the unit ${unit_name} does not see '${label}' added")
        endif()
    endforeach()
    set(unit_injections
        "a send port|void injected(IPortableDevice* d){d->SendCommand(0,0,0)@SC@}"
        "the gate type|WpdProductLiveGate injected_gate@SC@"
        "the product camera|struct ProductLiveCamera{}@SC@")
    foreach(injection IN LISTS unit_injections)
        string(REPLACE "|" ";" fields "${injection}")
        list(GET fields 0 label)
        list(GET fields 1 sample)
        string(REPLACE "@SC@" ";" sample "${sample}")
        a0_check_model(unit "${unit_base}\n${sample}\n" "" "" unit_copy_violations unit_copy_engaged)
        list(JOIN unit_copy_violations "\n" joined)
        if(NOT joined MATCHES "source other than the Agent's main")
            list(APPEND failures "blind: the check of the unit ${unit_name} does not see ${label} added")
        endif()
    endforeach()
endforeach()

# The recording destination source of the other option: the list of the units with the enabled unit added to the standard build, or with
# the disabled unit in the opt-in build (in place of the enabled one, and beside it), must be reported.
if(RECORDING_DESTINATION_ENABLED)
    set(choice_copy ${unit_names})
    list(REMOVE_ITEM choice_copy wpd_agent_recording_destination)
    list(APPEND choice_copy wpd_agent_recording_destination_disabled)
    a0_check_recording_destination_choice("${choice_copy}" "${RECORDING_DESTINATION_ENABLED}" choice_result)
    a0_expect("the disabled recording destination in place of the enabled one" choice_result "recording destination source of its option")
    set(choice_copy ${unit_names})
    list(APPEND choice_copy wpd_agent_recording_destination_disabled)
    a0_check_recording_destination_choice("${choice_copy}" "${RECORDING_DESTINATION_ENABLED}" choice_result)
    a0_expect("the disabled recording destination beside the enabled one" choice_result "recording destination source of its option")
else()
    set(choice_copy ${unit_names})
    list(APPEND choice_copy wpd_agent_recording_destination)
    a0_check_recording_destination_choice("${choice_copy}" "${RECORDING_DESTINATION_ENABLED}" choice_result)
    a0_expect("the enabled recording destination in the standard build" choice_result "recording destination source of its option")
    set(choice_copy ${unit_names})
    list(REMOVE_ITEM choice_copy wpd_agent_recording_destination_disabled)
    list(APPEND choice_copy wpd_agent_recording_destination)
    a0_check_recording_destination_choice("${choice_copy}" "${RECORDING_DESTINATION_ENABLED}" choice_result)
    a0_expect("the enabled recording destination in place of the disabled one" choice_result "recording destination source of its option")
endif()

# The recording destination unit: the one fixed write, the one property and the one dedicated send are counted at their paths before they
# are replaced by neutral words, so a second one at the same path is seen by the count only. A copy with one of them doubled or changed must
# be reported. The copies are made of a small unit with the fixed texts at their paths (both builds) and, in the opt-in build, of the real
# unit as well.
set(destination_port "${root_lower}/src/phase0/include/a0/phase0/experimental/wpd_recording_destination_port.hpp")
set(destination_access "${root_lower}/src/phase0/include/a0/phase0/experimental/wpd_recording_destination_camera_access.hpp")
# The sections of `base` with one change made in the first section of the part's file (an empty `from` appends `to`; otherwise `from` is
# replaced by `to`), read by a0_check_recording_destination_unit. out_applied is FALSE when the change found nothing to change.
function(a0_destination_copy_violations base part from to out_applied out_violations)
    set(applied FALSE)
    set(destination_copy_COUNT ${${base}_COUNT})
    foreach(section RANGE 1 ${destination_copy_COUNT})
        set(section_path "${${base}_PATH_${section}}")
        set(section_text "${${base}_TEXT_${section}}")
        if(NOT applied AND "${section_path}" STREQUAL "${destination_${part}}")
            if("${from}" STREQUAL "")
                string(APPEND section_text "\n${to}\n")
                set(applied TRUE)
            else()
                string(REPLACE "${from}" "${to}" changed "${section_text}")
                if(NOT "${changed}" STREQUAL "${section_text}")
                    set(section_text "${changed}")
                    set(applied TRUE)
                endif()
            endif()
        endif()
        set(destination_copy_PATH_${section} "${section_path}")
        set(destination_copy_TEXT_${section} "${section_text}")
    endforeach()
    set(violations "")
    if(applied)
        a0_check_recording_destination_unit(destination_copy copy_body violations)
    endif()
    set(${out_applied} ${applied} PARENT_SCOPE)
    set(${out_violations} "${violations}" PARENT_SCOPE)
endfunction()
set(destination_probe_COUNT 2)
set(destination_probe_PATH_1 "${destination_port}")
set(destination_probe_TEXT_1 "static constexpr std::uint16_t kRecordingDestination = 0xd10b;\nauto request = BuildPropertyCommand(WpdLiveViewOperation::Start, 0x1016, kRecordingDestination);\n")
set(destination_probe_PATH_2 "${destination_access}")
set(destination_probe_TEXT_2 "reply.status = device_->SendCommand(0, request, &reply.results);\n")
a0_check_recording_destination_unit(destination_probe destination_probe_body destination_probe_violations)
if(destination_probe_violations OR destination_probe_body MATCHES "0x1016|SendCommand")
    list(APPEND failures "the recording destination check reports its own fixed texts or leaves them in the text (${destination_probe_violations})")
endif()
set(destination_bases destination_probe)
if(RECORDING_DESTINATION_ENABLED)
    list(FIND unit_names wpd_agent_recording_destination destination_position)
    if(destination_position EQUAL -1)
        list(APPEND failures "blind: the recording destination unit is not there to be changed on purpose")
    else()
        math(EXPR destination_index "${destination_position}+1")
        list(APPEND destination_bases unit_${destination_index})
    endif()
endif()
foreach(destination_base IN LISTS destination_bases)
    # name|part|from|to
    foreach(change
            "a second fixed write in the port|port||auto injected_write = BuildPropertyCommand(WpdLiveViewOperation::Start, 0x1016, kRecordingDestination)@SC@"
            "a second dedicated send in the camera access|access||void injected_send(){reply.status = device_->SendCommand(0, request, &reply.results)@SC@}"
            "another property in the port|port|kRecordingDestination = 0xd10b|kRecordingDestination = 0xd10c")
        string(REPLACE "|" ";" fields "${change}")
        list(GET fields 0 name)
        list(GET fields 1 part)
        list(GET fields 2 from)
        list(GET fields 3 to)
        string(REPLACE "@SC@" ";" to "${to}")
        a0_destination_copy_violations(${destination_base} ${part} "${from}" "${to}" destination_applied destination_violations)
        if(NOT destination_applied)
            list(APPEND failures "the recording destination change '${name}' did not apply to ${destination_base}: the check of it is not exercised")
        else()
            a0_expect("recording destination (${destination_base}): ${name}" destination_violations "one fixed opcode and one dedicated send")
        endif()
    endforeach()
endforeach()

# The camera settings write (#351, #416): copies of its files made wrong on purpose, in both builds.
include("${CMAKE_CURRENT_LIST_DIR}/wpd_camera_agent_settings_write_blind.cmake")

# The allowance of the main unit does not stand any more: the same check of its sections now reports the estimate header that the unit reads. A check that
# reports nothing here would be one that inherited the allowance.
a0_check_files(agent allowance_left_violations)
a0_expect("the allowance of the main unit left standing after its check" allowance_left_violations "the translation unit reads")

# a0_balanced_search: a closed text is found (a string with a bracket in it does not close it), a text that is not closed is not, and neither is a text
# that closes after the 12000 characters that are read. a0_balanced stops with FATAL_ERROR on both (its text is read below: the stop is not a return).
a0_balanced_search("a { b } c } tail" 0 "{" "}" balanced_inside balanced_found)
if(NOT balanced_found OR NOT "${balanced_inside}" STREQUAL "a { b } c ")
    list(APPEND failures "blind: a0_balanced_search does not read a closed text (found ${balanced_found}, text '${balanced_inside}')")
endif()
a0_balanced_search("call(\"}\") } tail" 0 "{" "}" balanced_inside balanced_found)
if(NOT balanced_found OR NOT "${balanced_inside}" STREQUAL "call(\"}\") ")
    list(APPEND failures "blind: a0_balanced_search stops at a bracket inside a string (found ${balanced_found}, text '${balanced_inside}')")
endif()
a0_balanced_search("a { b } c" 0 "{" "}" balanced_inside balanced_found)
if(balanced_found)
    list(APPEND failures "blind: a0_balanced_search finds a close in a text that is not closed (text '${balanced_inside}')")
endif()
string(REPEAT "x" 12100 balanced_long)
a0_balanced_search("${balanced_long} }" 0 "{" "}" balanced_inside balanced_found)
if(balanced_found)
    list(APPEND failures "blind: a0_balanced_search finds a close after the 12000 characters that it reads")
endif()
file(READ "${CMAKE_CURRENT_LIST_FILE}" balanced_self)
string(FIND "${balanced_self}" "function(a0_balanced text start open close out)" balanced_head)
if(balanced_head EQUAL -1)
    list(APPEND failures "a0_balanced is not found in this file: the check of its stop may be blind")
else()
    string(SUBSTRING "${balanced_self}" ${balanced_head} 700 balanced_wrapper)
    string(FIND "${balanced_wrapper}" "endfunction()" balanced_end)
    string(SUBSTRING "${balanced_wrapper}" 0 ${balanced_end} balanced_wrapper)
    if(NOT balanced_wrapper MATCHES "if[(]NOT found[)][^\n]*\n[ \t]*message[(]FATAL_ERROR")
        list(APPEND failures "a0_balanced does not stop with FATAL_ERROR when its search finds no close")
    endif()
endif()

# The header: a copy with a forbidden word is read through the same path.
file(WRITE "${WORK_DIR}/header_with_word.hpp" "${header_raw}\nvoid injected(){getenv(\"X\");}\n")
file(READ "${WORK_DIR}/header_with_word.hpp" copied_header)
a0_strip_comments("${copied_header}" copied_text)
a0_check_model(product "${copied_text}" "${copied_text}" "${copied_text}" copied_violations copied_engaged)
a0_expect("header: getenv" copied_violations "forbidden getenv")

# 2. Changes made in memory, on the product path and on the header: each forbidden word, and changes of the send port and of the gate.
list(LENGTH forbidden_label total_words)
math(EXPR last_word "${total_words}-1")
set(mutations
    "lock_removed|order|Send holds"
    "admit_after_send|order|Send holds"
    "admit_two_args|one argument"
    "admit_not_last|between Admit and the guard"
    "observe_removed|Observe is called"
    "transport_failed_removed|TransportFailed"
    "second_send|SendCommand is called"
    "gate_pointer|another way"
    "gate_reference|another way"
    "gate_shared|another way|smart pointer"
    "gate_function|function object"
    "gate_escape|gate_ is used for something"
    "second_admit|Admit is called")
foreach(model product agent header)
    if(model STREQUAL "product")
        set(base_all "${product_all}")
        set(base_nongate "${product_nongate}")
        set(base_camera "${product_camera}")
    elseif(model STREQUAL "agent")
        set(base_all "${agent_live}")
        set(base_nongate "${agent_nongate}")
        set(base_camera "${agent_camera}")
    else()
        set(base_all "${header_text}")
        set(base_nongate "${header_text}")
        set(base_camera "${header_text}")
    endif()
    foreach(index RANGE 0 ${last_word})
        list(GET forbidden_label ${index} label)
        list(GET forbidden_sample ${index} sample)
        string(REPLACE "@SC@" ";" sample "${sample}")
        a0_check_forbidden("${base_all}\n${sample}\n" hits)
        list(JOIN hits "\n" joined)
        string(FIND "${joined}" "forbidden ${label}" found)
        if(found EQUAL -1)
            list(APPEND failures "blind: the ${model} check does not see '${label}' added")
        endif()
    endforeach()

    foreach(mutation IN LISTS mutations)
        string(REPLACE "|" ";" fields "${mutation}")
        list(POP_FRONT fields name)
        string(REPLACE ";" "|" expected "${fields}")
        foreach(part all nongate camera)
            set(text "${base_${part}}")
            set(changed "${text}")
            if(name STREQUAL "lock_removed")
                string(REGEX REPLACE "std::lock_guard[ \t]+io_lock[(]wpd_io_mutex[)];" "" changed "${text}")
            elseif(name STREQUAL "admit_after_send")
                string(REGEX REPLACE "if[(]![ \t]*gate_[.]Admit[(]request[)][)]Refuse[(][^;]*;" "" changed "${text}")
                string(REPLACE "guard.Answered(reply);" "gate_.Admit(request);guard.Answered(reply);" changed "${changed}")
            elseif(name STREQUAL "admit_two_args")
                string(REPLACE "gate_.Admit(request)" "gate_.Admit(request,Clock::now())" changed "${text}")
            elseif(name STREQUAL "admit_not_last")
                string(REPLACE "ProductLiveSendGuard guard{*this};" "Log(\"x\");ProductLiveSendGuard guard{*this};" changed "${text}")
            elseif(name STREQUAL "observe_removed")
                string(REPLACE "owner_.gate_.Observe(reply)" "(void)reply" changed "${text}")
            elseif(name STREQUAL "transport_failed_removed")
                string(REPLACE "owner_.gate_.TransportFailed();" "" changed "${text}")
            elseif(name STREQUAL "second_send")
                set(changed "${text}\nvoid injected(IPortableDevice* d){d->SendCommand(0,0,0);}\n")
            elseif(name STREQUAL "gate_pointer")
                set(changed "${text}\nWpdProductLiveGate* injected_gate;\n")
            elseif(name STREQUAL "gate_reference")
                set(changed "${text}\nvoid injected(WpdProductLiveGate& gate);\n")
            elseif(name STREQUAL "gate_shared")
                set(changed "${text}\nstd::shared_ptr<WpdProductLiveGate> injected_gate;\n")
            elseif(name STREQUAL "gate_function")
                set(changed "${text}\nstd::function<void()> injected_function;\n")
            elseif(name STREQUAL "gate_escape")
                set(changed "${text}\nauto& injected_alias=gate_;\n")
            elseif(name STREQUAL "second_admit")
                set(changed "${text}\nvoid injected(){gate_.Admit(request);}\n")
            endif()
            if(changed STREQUAL text)
                list(APPEND failures "the ${model} change '${name}' did not apply to the ${part} text: the check of it is not exercised")
            endif()
            set(mutated_${part} "${changed}")
        endforeach()
        a0_check_model(product "${mutated_all}" "${mutated_nongate}" "${mutated_camera}" mutated_violations mutated_engaged)
        a0_expect("${model}: ${name}" mutated_violations "${expected}")
    endforeach()
endforeach()

# 3. The restricted names, stage 3 main, Live View lanes and generated S header, with synthetic changes.
set(once_probe_COUNT 2)
set(once_probe_PATH_1 "${root_lower}/src/phase0/include/a0/phase0/experimental/agent_stage2_composite.hpp")
set(once_probe_TEXT_1 "void injected(){EstimateRegistrationOnGrid(0);}")
set(once_probe_PATH_2 "${root_lower}/src/m2/include/a0/m2/experimental/content_registration.hpp")
set(once_probe_TEXT_2 "GridRegistrationResult EstimateRegistrationOnGrid(int);")
a0_check_allowed_once(once_probe once_copy)
a0_expect("the entrance of the estimate in another file" once_copy "EstimateRegistrationOnGrid stands in agent_stage2_composite[.]hpp")
set(once_probe_COUNT 1)
set(once_probe_PATH_1 "${root_lower}/src/m2/include/a0/m2/experimental/content_registration.hpp")
set(once_probe_TEXT_1 "GridRegistrationResult EstimateRegistrationOnGrid(int);\nauto x=EstimateRegistrationOnGrid(0);")
a0_check_allowed_once(once_probe once_copy)
a0_expect("the entrance of the estimate twice in its header" once_copy "stands 2 times")
set(once_probe_PATH_1 "${root_lower}/src/m2/include/a0/m2/experimental/fixed_composite_condition_v3.hpp")
set(once_probe_TEXT_1 "void WriteFixedCompositeConditionV3(int);")
a0_check_allowed_once(once_probe once_copy)
if(once_copy)
    list(APPEND failures "the declaration of a writer in its own header is reported (${once_copy})")
endif()
set(once_probe_TEXT_1 "void WriteFixedCompositeConditionV3(int);\nvoid injected(){std::ofstream out(\"x\");}")
a0_check_allowed_once(once_probe once_copy)
a0_expect("a file written with ofstream" once_copy "ofstream stands in")
set(once_probe_PATH_1 "${root_lower}/src/phase0/include/a0/phase0/experimental/agent_stage2_condition.hpp")
set(once_probe_TEXT_1 "void injected(){WriteFile(0,0,0,0,0);}")
a0_check_allowed_once(once_probe once_copy)
a0_expect("WriteFile in a file not allowed it" once_copy "WriteFile stands in")
set(once_probe_COUNT 2)
set(once_probe_PATH_1 "${root_lower}/src/phase0/hardware_process_lease.cpp")
set(once_probe_PATH_2 "${root_lower}/src/phase0/include/a0/phase0/agent_pipe_server_loop.hpp")
set(write_call "WriteFile(0,0,0,0,0);\n")
string(REPEAT "${write_call}" 4 once_probe_TEXT_1)
set(once_probe_TEXT_2 "${write_call}")
a0_check_allowed_once(once_probe once_copy)
if(once_copy)
    list(APPEND failures "the two allowed WriteFile sites are reported (${once_copy})")
endif()
string(APPEND once_probe_TEXT_1 "${write_call}")
string(APPEND once_probe_TEXT_2 "${write_call}")
a0_check_allowed_once(once_probe once_copy)
a0_expect("WriteFile exceeds the lease limit" once_copy "WriteFile stands 5 times in hardware_process_lease[.]cpp")
a0_expect("WriteFile exceeds the pipe limit" once_copy "WriteFile stands 2 times in agent_pipe_server_loop[.]hpp")
set(once_probe_COUNT 1)
set(once_probe_PATH_1 "${root_lower}/src/m2/fixed_composite_condition_v2.cpp")
set(once_probe_TEXT_1 "void injected(){CopyFixedCompositeProfile(0,0,0);}")
a0_check_allowed_once(once_probe once_copy)
a0_expect("a writer in a source of the Agent" once_copy "CopyFixedCompositeProfile stands in")

set(once_probe_PATH_1 "${root_lower}/src/phase0/wpd_camera_agent_main.cpp")
set(once_probe_TEXT_1 "void injected(){record_store::detail::OpenExclusiveFile(0);}")
a0_check_record_boundary(once_probe private_record)
a0_expect("private record store entry in the Agent" private_record "private record store entry")
# The settings entrance header (agent_settings.hpp) is no private entry for the units that name it (the recalibration unit and the two units of
# the entrance) and for that header only: a unit given no allowance, and a header the unit is not given, are still reported.
set(once_probe_PATH_1 "${root_lower}/src/phase0/include/a0/phase0/record_store/agent_settings.hpp")
set(once_probe_TEXT_1 "namespace a0::phase0::record_store { struct SettingsRoot; }")
a0_check_record_boundary(once_probe settings_header_no_allowance)
a0_expect("the settings entrance header in a unit given no allowance" settings_header_no_allowance "private record store entry")
set(once_probe_PUBLIC_RECORD_HEADERS "${root_lower}/src/phase0/include/a0/phase0/record_store/agent_settings.hpp")
a0_check_record_boundary(once_probe settings_header_allowed)
if(settings_header_allowed)
    list(APPEND failures "the settings entrance header in a unit given it is reported (${settings_header_allowed})")
endif()
set(once_probe_PATH_1 "${root_lower}/src/phase0/include/a0/phase0/record_store/caller_paths.hpp")
set(once_probe_TEXT_1 "namespace a0::phase0::record_store::caller { struct CallerPaths; }")
a0_check_record_boundary(once_probe other_header_with_allowance)
a0_expect("another record store header in a unit given the settings entrance header" other_header_with_allowance "private record store entry")
unset(once_probe_PUBLIC_RECORD_HEADERS)
set(once_probe_PATH_1 "${root_lower}/src/phase0/include/a0/phase0/experimental/wpd_product_capture_gate.hpp")
set(once_probe_TEXT_1 "constexpr auto kShutterOpcode = 0x90c0u;")
a0_check_allowed_once(once_probe still_opcode)
if(still_opcode)
    list(APPEND failures "the product still gate's shutter opcode is reported")
endif()
set(once_probe_PATH_1 "${root_lower}/src/phase0/wpd_camera_agent_main.cpp")
a0_check_allowed_once(once_probe outside_opcode)
a0_expect("the shutter opcode outside the product still gate" outside_opcode "0x90c0 stands in")
set(once_probe_TEXT_1 "CreateFile2(0);")
a0_check_allowed_once(once_probe outside_create)
a0_expect("an unlisted CreateFile variant" outside_create "CreateFile stands in")
# The second file of the estimate header for EstimateRegistrationOnGrid: once is allowed, twice is not.
set(once_probe_PATH_1 "${root_lower}/${estimate_header}")
set(once_probe_TEXT_1 "const auto result=cr::EstimateRegistrationOnGrid(a,b);")
a0_check_allowed_once(once_probe once_copy)
if(once_copy)
    list(APPEND failures "the one call of the estimate on a grid in the estimate header is reported (${once_copy})")
endif()
set(once_probe_TEXT_1 "const auto result=cr::EstimateRegistrationOnGrid(a,b);\nconst auto again=cr::EstimateRegistrationOnGrid(a,b);")
a0_check_allowed_once(once_probe once_copy)
a0_expect("the estimate on a grid twice in the estimate header" once_copy "EstimateRegistrationOnGrid stands 2 times in live_registration_estimate[.]hpp")

# The names of the estimate (estimate_names), on a small main unit with the fixed texts at their paths. The unchanged probe passes; each
# copy below has one change made on purpose and must fail. The texts are the shapes of the real ones (a definition, a call, the entrance).
set(estimate_header_path "${root_lower}/${estimate_header}")
set(estimate_main_path "${root_lower}/${estimate_main}")
set(estimate_grid_header_path "${root_lower}/src/m2/include/a0/m2/experimental/content_registration.hpp")
set(estimate_composite_path "${root_lower}/src/phase0/include/a0/phase0/experimental/agent_stage2_composite.hpp")
set(estimate_session_path "${root_lower}/src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_session.hpp")
set(estimate_probe_header_text [==[
[[nodiscard]] inline std::string LiveEstimateDetail(const GridRegistrationResult& result,const RegistrationGeometry& geometry){return {};}
[[nodiscard]] inline LiveEstimateOutcome EstimateLiveRegistration(const LiveEstimatorInputs& in,const LiveEstimatorDesign& design){
    const auto result=cr::EstimateRegistrationOnGrid(*in.camera_a,*in.camera_b);
    outcome.detail=LiveEstimateDetail(result,settings.estimator.geometry);
    return outcome;
}
[[nodiscard]] inline LiveEstimatorEntrance ConnectedLiveEstimatorEntrance(){
    return [](const LiveEstimatorInputs& inputs){return EstimateLiveRegistration(inputs,kLiveEstimatorDesignDraft);};
}
]==])
set(estimate_probe_main_text "WpdAgentStage2Boundaries ProductBoundaries() {\n    boundaries.live_estimate = ConnectedLiveEstimatorEntrance();\n}\n")
# Sets estimate_probe_* to the unchanged small main unit: the grid estimator's header, the estimate header (in two sections, as a header
# that includes another one is split), the composite and the session without a name, and the main.
macro(a0_estimate_probe_reset)
    set(estimate_probe_COUNT 6)
    set(estimate_probe_PATH_1 "${estimate_grid_header_path}")
    set(estimate_probe_TEXT_1 "[[nodiscard]] GridRegistrationResult EstimateRegistrationOnGrid(const BgrImage& camera_a,const BgrImage& camera_b);")
    string(FIND "${estimate_probe_header_text}" "\n[[nodiscard]] inline LiveEstimateOutcome" estimate_probe_split)
    set(estimate_probe_PATH_2 "${estimate_header_path}")
    string(SUBSTRING "${estimate_probe_header_text}" 0 ${estimate_probe_split} estimate_probe_TEXT_2)
    set(estimate_probe_PATH_3 "${estimate_header_path}")
    string(SUBSTRING "${estimate_probe_header_text}" ${estimate_probe_split} -1 estimate_probe_TEXT_3)
    set(estimate_probe_PATH_4 "${estimate_composite_path}")
    set(estimate_probe_TEXT_4 "auto estimator=MakeRuntimeLiveEstimator(runtime,entrance,LiveRegistrationRangesOfSource(source));")
    set(estimate_probe_PATH_5 "${estimate_session_path}")
    set(estimate_probe_TEXT_5 "bool AskEstimate(std::uint32_t seen_serial);")
    set(estimate_probe_PATH_6 "${estimate_main_path}")
    set(estimate_probe_TEXT_6 "${estimate_probe_main_text}")
endmacro()
a0_estimate_probe_reset()
string(FIND "${estimate_probe_TEXT_3}" "LiveEstimateOutcome" estimate_split)
string(FIND "${estimate_probe_TEXT_2}" "LiveEstimateOutcome" estimate_split_early)
if(estimate_probe_split LESS 1 OR estimate_split EQUAL -1 OR NOT estimate_split_early EQUAL -1)
    list(APPEND failures "the probe of the estimate header is not split after its first definition: the count over two sections is not exercised")
endif()
a0_check_estimate_names(estimate_probe TRUE estimate_clean)
if(estimate_clean)
    list(APPEND failures "the check of the names of the estimate reports the unchanged probe (${estimate_clean})")
endif()
# name|section|text added to it (an empty section number adds a section at the given path)|expected
foreach(copy
        "the entrance in the composite|4|void injected(){auto e=ConnectedLiveEstimatorEntrance()@SC@}|ConnectedLiveEstimatorEntrance stands 1 times in agent_stage2_composite[.]hpp, which is not allowed it"
        "the estimate called from the session|5|void injected(){EstimateLiveRegistration(in,design)@SC@}|EstimateLiveRegistration stands 1 times in wpd_camera_agent_v2_session[.]hpp, which is not allowed it"
        "the detail in the session, in a string|5|const char* injected=\"LiveEstimateDetail\"@SC@|LiveEstimateDetail stands 1 times in wpd_camera_agent_v2_session[.]hpp"
        "the entrance twice in the main|6|void injected(){boundaries.live_estimate = ConnectedLiveEstimatorEntrance()@SC@}|ConnectedLiveEstimatorEntrance stands 2 times in wpd_camera_agent_main[.]cpp [(]exactly 1[)]"
        "the estimate named in the main|6|void injected(){(void)&EstimateLiveRegistration@SC@}|EstimateLiveRegistration stands 1 times in wpd_camera_agent_main[.]cpp, which is not allowed it"
        "a third call of the estimate in its header|3|inline void injected(){EstimateLiveRegistration(in,design)@SC@}|EstimateLiveRegistration stands 3 times in live_registration_estimate[.]hpp [(]exactly 2[)]"
        "the estimate on a grid twice in the estimate header|2|const auto again=cr::EstimateRegistrationOnGrid(a,b)@SC@|EstimateRegistrationOnGrid stands 2 times in live_registration_estimate[.]hpp [(]exactly 1[)]"
        "the estimate on a grid in the composite|4|void injected(){cr::EstimateRegistrationOnGrid(a,b)@SC@}|EstimateRegistrationOnGrid stands 1 times in agent_stage2_composite[.]hpp, which is not allowed it"
        "a character added after the entrance|4|auto injected=ConnectedLiveEstimatorEntrance2()@SC@|ConnectedLiveEstimatorEntrance2 in agent_stage2_composite[.]hpp contains the name ConnectedLiveEstimatorEntrance"
        "a character added before the estimate|5|auto injected=XEstimateLiveRegistration@SC@|XEstimateLiveRegistration in wpd_camera_agent_v2_session[.]hpp contains the name EstimateLiveRegistration"
        "a character added after the entrance, in the main|6|auto injected=ConnectedLiveEstimatorEntrance_()@SC@|ConnectedLiveEstimatorEntrance_ in wpd_camera_agent_main[.]cpp contains the name"
        "the estimate in a header of another path|7|inline void injected(){EstimateLiveRegistration(in,design)@SC@}|EstimateLiveRegistration stands 1 times in live_registration_estimate_copy[.]hpp, which is not allowed it")
    string(REPLACE "|" ";" fields "${copy}")
    list(GET fields 0 name)
    list(GET fields 1 section)
    list(GET fields 2 added)
    list(GET fields 3 expected)
    string(REPLACE "@SC@" ";" added "${added}")
    a0_estimate_probe_reset()
    if(section GREATER estimate_probe_COUNT)
        set(estimate_probe_COUNT ${section})
        set(estimate_probe_PATH_${section} "${root_lower}/src/phase0/include/a0/phase0/experimental/live_registration_estimate_copy.hpp")
        set(estimate_probe_TEXT_${section} "")
    endif()
    string(APPEND estimate_probe_TEXT_${section} "\n${added}\n")
    a0_check_estimate_names(estimate_probe TRUE estimate_copy)
    a0_expect("the estimate: ${name}" estimate_copy "${expected}")
endforeach()
# Taken away: a listed file that the unit reads holds the name less often than listed.
a0_estimate_probe_reset()
string(REPLACE "outcome.detail=LiveEstimateDetail(result,settings.estimator.geometry);" "" estimate_probe_TEXT_3 "${estimate_probe_TEXT_3}")
a0_check_estimate_names(estimate_probe TRUE estimate_copy)
a0_expect("the estimate: the detail no longer called" estimate_copy "LiveEstimateDetail stands 1 times in live_registration_estimate[.]hpp [(]exactly 2[)]")
a0_estimate_probe_reset()
set(estimate_probe_TEXT_6 "WpdAgentStage2Boundaries ProductBoundaries() {\n}\n")
a0_check_estimate_names(estimate_probe TRUE estimate_copy)
a0_expect("the estimate: the entrance no longer given" estimate_copy "ConnectedLiveEstimatorEntrance stands 0 times in wpd_camera_agent_main[.]cpp [(]exactly 1[)]")
# Another unit and the product path: the unchanged texts of the main unit are refused there (the names of scope main), while the declaration
# of the estimate on a grid in its own header stays allowed.
a0_estimate_probe_reset()
a0_check_estimate_names(estimate_probe FALSE estimate_copy)
a0_expect("the estimate: the estimate header in another unit" estimate_copy "EstimateLiveRegistration stands 2 times in live_registration_estimate[.]hpp, which is not allowed it")
a0_expect("the estimate: the entrance in the main file of another unit" estimate_copy "ConnectedLiveEstimatorEntrance stands 1 times in wpd_camera_agent_main[.]cpp, which is not allowed it")
set(estimate_probe_COUNT 1)
a0_check_estimate_names(estimate_probe FALSE estimate_copy)
if(estimate_copy)
    list(APPEND failures "the declaration of the estimate on a grid in its own header is reported in another unit (${estimate_copy})")
endif()

# The estimate header among the reads: the forbidden include holds for every unit but the main unit at its one exact path.
set(conditional_probe_COUNT 1)
set(conditional_probe_RAW_1 "${root_path}/${estimate_header}")
a0_check_files(conditional_probe conditional_violations)
a0_expect("the estimate header read by another unit" conditional_violations "reads /live_registration_estimate[.]hpp")
set(conditional_probe_ALLOWED_READS "${root_lower}/${estimate_header}")
a0_check_files(conditional_probe conditional_violations)
if(conditional_violations MATCHES "live_registration_estimate")
    list(APPEND failures "the main unit's read of the estimate header at its exact path is reported (${conditional_violations})")
endif()
file(WRITE "${WORK_DIR}/live_registration_estimate.hpp" "#pragma once\n")
set(conditional_probe_RAW_1 "${WORK_DIR}/live_registration_estimate.hpp")
a0_check_files(conditional_probe conditional_violations)
a0_expect("an estimate header at another path, read by the main unit" conditional_violations "reads /live_registration_estimate[.]hpp")
unset(conditional_probe_ALLOWED_READS)

# Who includes the estimate header, among the files of the main unit (copies of the main and of the v2 session, judged by the real paths).
file(READ "${root_path}/${estimate_main}" estimate_main_raw)
file(READ "${root_path}/src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_session.hpp" estimate_session_raw)
set(estimate_include "#include \"a0/phase0/experimental/live_registration_estimate.hpp\"")
# Writes the two copies and returns the violations of a0_check_estimate_reads on them.
function(a0_estimate_reads_of main_text session_text out)
    file(WRITE "${WORK_DIR}/reads_main.cpp" "${main_text}")
    file(WRITE "${WORK_DIR}/reads_session.hpp" "${session_text}")
    set(reads_probe_COUNT 2)
    set(reads_probe_RAW_1 "${root_path}/${estimate_main}")
    set(reads_probe_READ_FILE_1 "${WORK_DIR}/reads_main.cpp")
    set(reads_probe_RAW_2 "${root_path}/src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_session.hpp")
    set(reads_probe_READ_FILE_2 "${WORK_DIR}/reads_session.hpp")
    a0_check_estimate_reads(reads_probe result)
    set(${out} "${result}" PARENT_SCOPE)
endfunction()
string(FIND "${estimate_main_raw}" "${estimate_include}" estimate_include_at)
if(estimate_include_at EQUAL -1)
    list(APPEND failures "the main does not include the estimate header in the form the copies change: the check of who includes it is not exercised")
endif()
a0_estimate_reads_of("${estimate_main_raw}" "${estimate_session_raw}" reads_result)
if(reads_result)
    list(APPEND failures "the check of who includes the estimate header reports the unchanged main and session (${reads_result})")
endif()
a0_estimate_reads_of("${estimate_main_raw}" "${estimate_session_raw}\n// ${estimate_include}\n" reads_result)
if(reads_result)
    list(APPEND failures "the check of who includes the estimate header counts an include behind a comment (${reads_result})")
endif()
a0_estimate_reads_of("${estimate_main_raw}" "${estimate_session_raw}\n${estimate_include}\n" reads_result)
a0_expect("the estimate header included by the v2 session as well" reads_result "wpd_camera_agent_v2_session[.]hpp includes the estimate header")
string(REPLACE "${estimate_include}" "" estimate_main_without "${estimate_main_raw}")
a0_estimate_reads_of("${estimate_main_without}" "${estimate_session_raw}\n${estimate_include}\n" reads_result)
a0_expect("the estimate header included by the v2 session in place of the main" reads_result "included 1 times in the unit and 0 times by wpd_camera_agent_main[.]cpp")
a0_estimate_reads_of("${estimate_main_raw}" "${estimate_session_raw}\n#include A0_INJECTED_HEADER\n" reads_result)
a0_expect("a computed include in the v2 session" reads_result "wpd_camera_agent_v2_session[.]hpp includes a name that is not written in quotes")
a0_estimate_reads_of("${estimate_main_raw}" "${estimate_session_raw}\n  #  include <a0\\phase0\\experimental\\live_registration_estimate.hpp> // [x;y]\n" reads_result)
a0_expect("the estimate header included with backslashes and a comment" reads_result "wpd_camera_agent_v2_session[.]hpp includes the estimate header")
a0_estimate_reads_of("${estimate_main_raw}" "${estimate_session_raw}\n#include \"A0/Phase0/Experimental/Live_Registration_Estimate.HPP\"\n" reads_result)
a0_expect("the estimate header included with other letters" reads_result "wpd_camera_agent_v2_session[.]hpp includes the estimate header")

# A comment in the main changes nothing: the main with the names and the include in comments has the same violations as the real main.
a0_strip_comments("${main_raw}\n// boundaries.live_estimate = ConnectedLiveEstimatorEntrance();\n/* EstimateLiveRegistration(in,design); */\n// ${estimate_include}\n" commented_main)
a0_check_stage3_main("${commented_main}" commented_violations)
if(NOT "${commented_violations}" STREQUAL "${main_violations}")
    list(APPEND failures "the check of the main counts a name or an include behind a comment (${commented_violations})")
endif()

foreach(change
        "v2_dispatcher|WpdCameraAgentV3Dispatcher<ProductSession>|WpdCameraAgentV2Dispatcher<ProductSession>|names the stage 3 dispatcher 0"
        "second_session|using ProductSession =|using OtherSession = WpdCameraAgentV3Session<int>@SC@\nusing ProductSession =|the stage 3 session 2"
        "view_maps|boundaries.encoder =|boundaries.view_maps = {}@SC@\n    boundaries.encoder =|gives the stage 2 session view_maps"
        "check_hold|boundaries.encoder =|boundaries.check_hold = {}@SC@\n    boundaries.encoder =|gives the stage 2 session check_hold"
        "overlap_of|boundaries.encoder =|boundaries.overlap_of = {}@SC@\n    boundaries.encoder =|gives the stage 2 session overlap_of"
        "second_boundaries|WpdAgentStage2Boundaries boundaries@SC@|WpdAgentStage2Boundaries boundaries@SC@\n    WpdAgentStage2Boundaries other@SC@|made 2 times"
        "boundaries_by_position|WpdAgentStage2Boundaries boundaries@SC@|WpdAgentStage2Boundaries boundaries{{}, {}}@SC@|members by position 1 times"
        "boundaries_by_position_assigned|WpdAgentStage2Boundaries boundaries@SC@|WpdAgentStage2Boundaries boundaries = {nullptr}@SC@|members by position 1 times"
        "boundaries_by_position_unnamed|return boundaries@SC@|return WpdAgentStage2Boundaries{nullptr}@SC@|members by position 1 times"
        "capture|return boundaries@SC@|session.ApplyCapture()@SC@\n    return boundaries@SC@|names ApplyCapture"
        "abandoned_served|EndWithoutReleasingLease(kExitLeaseFailed)@SC@|Log(\"lease=abandoned\")@SC@|does not end before it serves"
        "entrance_twice|boundaries.live_estimate = ConnectedLiveEstimatorEntrance()@SC@|boundaries.live_estimate = ConnectedLiveEstimatorEntrance()@SC@\n    boundaries.live_estimate = ConnectedLiveEstimatorEntrance()@SC@|names ConnectedLiveEstimatorEntrance 2 times"
        "entrance_wrapped|boundaries.live_estimate = ConnectedLiveEstimatorEntrance()@SC@|boundaries.live_estimate = WrapEntrance(ConnectedLiveEstimatorEntrance())@SC@|body is not the fixed one"
        "entrance_dropped|boundaries.live_estimate = ConnectedLiveEstimatorEntrance()@SC@|boundaries.live_estimate = {}@SC@|names ConnectedLiveEstimatorEntrance 0 times"
        "entrance_outside|WpdAgentStage2Boundaries ProductBoundaries() {|auto injected_entrance = ConnectedLiveEstimatorEntrance()@SC@\nWpdAgentStage2Boundaries ProductBoundaries() {|names ConnectedLiveEstimatorEntrance 2 times"
        "entrance_lookalike|boundaries.live_estimate = ConnectedLiveEstimatorEntrance()@SC@|boundaries.live_estimate = ConnectedLiveEstimatorEntrance2()@SC@|1 other identifiers that contain it"
        "entrance_in_a_string|return boundaries@SC@|Log(\"ConnectedLiveEstimatorEntrance\")@SC@\n    return boundaries@SC@|names ConnectedLiveEstimatorEntrance 2 times"
        "estimate_named|return boundaries@SC@|(void)&EstimateLiveRegistration@SC@\n    return boundaries@SC@|names EstimateLiveRegistration 1 times"
        "detail_named_with_a_prefix|return boundaries@SC@|(void)&XLiveEstimateDetail@SC@\n    return boundaries@SC@|names LiveEstimateDetail 0 times and 1 other"
        "second_boundaries_function|WpdAgentStage2Boundaries ProductBoundaries() {|WpdAgentStage2Boundaries ProductBoundaries() {}\nWpdAgentStage2Boundaries ProductBoundaries() {|defines ProductBoundaries 2 times"
        "estimate_header_twice|#include \"a0/phase0/experimental/live_registration_estimate.hpp\"|#include \"a0/phase0/experimental/live_registration_estimate.hpp\"\n#include <a0/phase0/experimental/live_registration_estimate.hpp>|includes the estimate header 2 times"
        "estimate_header_computed|#include \"a0/phase0/experimental/live_registration_estimate.hpp\"|#define A0_INJECTED_HEADER \"a0/phase0/experimental/live_registration_estimate.hpp\"\n#include A0_INJECTED_HEADER|includes the estimate header 0 times and 1 computed"
        "compose_lambda|ComposeDecidedCalibrationPair|[](const WpdAgentCalibrationShot& shot, const std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3>& used, WpdAgentStillClock::time_point deadline, std::optional<WpdAgentV3SeamView>& seam_view) { WpdAgentStillCaptureBoundaries io@SC@ return ComposeCalibrationPair(shot, DecidedComposeSetup(shot.setup, used), deadline, io, seam_view)@SC@ }|does not give MakeWpdAgentRecalibration ComposeDecidedCalibrationPair as its last argument"
        "compose_lambda_copy|ComposeDecidedCalibrationPair|[](const WpdAgentCalibrationShot& shot, const std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3>& used, WpdAgentStillClock::time_point deadline, std::optional<WpdAgentV3SeamView>& seam_view) { WpdAgentStillCaptureBoundaries io@SC@ return ComposeCalibrationPair(shot, DecidedComposeSetup(shot.setup, used), deadline, io, seam_view)@SC@ }|names ComposeCalibrationPair: a copy"
        "compose_setup_copy|return boundaries@SC@|(void)&DecidedComposeSetup@SC@\n    return boundaries@SC@|names DecidedComposeSetup: a copy"
        "compose_dropped|ComposeDecidedCalibrationPair|WpdAgentRecalibrationCompose{}|names ComposeDecidedCalibrationPair 0 times"
        "compose_dropped_last|ComposeDecidedCalibrationPair|WpdAgentRecalibrationCompose{}|does not give MakeWpdAgentRecalibration ComposeDecidedCalibrationPair as its last argument"
        "compose_wrapped|ComposeDecidedCalibrationPair|WrapCompose(ComposeDecidedCalibrationPair)|does not give MakeWpdAgentRecalibration ComposeDecidedCalibrationPair as its last argument"
        "compose_not_last|ComposeDecidedCalibrationPair|ComposeDecidedCalibrationPair, WpdAgentRecalibrationCompose{}|does not give MakeWpdAgentRecalibration ComposeDecidedCalibrationPair as its last argument"
        "compose_named_again|return boundaries@SC@|(void)&ComposeDecidedCalibrationPair@SC@\n    return boundaries@SC@|names ComposeDecidedCalibrationPair 2 times"
        "recalibration_twice|boundaries.recalibration = MakeWpdAgentRecalibration(|boundaries.recalibration = MakeWpdAgentRecalibration(lease, root, start, parent_alive, nullptr, ComposeDecidedCalibrationPair)@SC@\n    boundaries.recalibration = MakeWpdAgentRecalibration(|calls MakeWpdAgentRecalibration 2 times"
        "recalibration_dropped|MakeWpdAgentRecalibration(|MakeWpdAgentRecalibrationX(|calls MakeWpdAgentRecalibration 0 times"
        "capture_install_dropped|InstallAgentLiveOpenCapture(boundaries)@SC@|(void)0@SC@|calls InstallAgentLiveOpenCapture 0 times"
        "capture_install_twice|InstallAgentLiveOpenCapture(boundaries)@SC@|InstallAgentLiveOpenCapture(boundaries)@SC@\n    InstallAgentLiveOpenCapture(boundaries)@SC@|calls InstallAgentLiveOpenCapture 2 times"
        "capture_install_on_the_live_boundaries|InstallAgentRigLayout(live_boundaries, boundaries.recalibration.rig_layout)@SC@|InstallAgentRigLayout(live_boundaries, boundaries.recalibration.rig_layout)@SC@\n    InstallAgentLiveOpenCapture(live_boundaries)@SC@|calls InstallAgentLiveOpenCapture 2 times"
        "capture_install_named_again|InstallAgentLiveOpenCapture(boundaries)@SC@|InstallAgentLiveOpenCapture(boundaries)@SC@\n    (void)&InstallAgentLiveOpenCapture<int>@SC@|calls InstallAgentLiveOpenCapture 1 times and names it 2 times"
        "capture_install_lookalike|InstallAgentLiveOpenCapture(boundaries)@SC@|InstallAgentLiveOpenCapture2(boundaries)@SC@|calls InstallAgentLiveOpenCapture 0 times"
        "capture_install_past_the_folder|InstallAgentLiveOpenCapture(boundaries)@SC@|InstallAgentLiveOpenCapture(boundaries)@SC@\n    InstallWpdAgentLiveOpenCapture(boundaries)@SC@|names InstallWpdAgentLiveOpenCapture: the hold"
        "capture_install_in_place_of_the_folder|InstallAgentLiveOpenCapture(boundaries)@SC@|InstallAgentLiveOpenCapture(boundaries)@SC@\n    a0::phase0::experimental::InstallWpdAgentLiveOpenCapture(boundaries)@SC@|names InstallWpdAgentLiveOpenCapture: the hold"
        "capture_hold_by_hand|InstallAgentLiveOpenCapture(boundaries)@SC@|InstallAgentLiveOpenCapture(boundaries)@SC@\n    boundaries.capture_hold_begin = nullptr@SC@|names capture_hold_begin: the hold"
        "capture_hold_cancel_by_hand|InstallAgentLiveOpenCapture(boundaries)@SC@|InstallAgentLiveOpenCapture(boundaries)@SC@\n    boundaries.capture_hold_cancel = nullptr@SC@|names capture_hold_cancel: the hold"
        "capture_loan_end_by_hand|InstallAgentLiveOpenCapture(boundaries)@SC@|InstallAgentLiveOpenCapture(boundaries)@SC@\n    boundaries.capture_loan_end = nullptr@SC@|names capture_loan_end: the hold"
        "capture_loan_abort_by_hand|InstallAgentLiveOpenCapture(boundaries)@SC@|InstallAgentLiveOpenCapture(boundaries)@SC@\n    boundaries.capture_loan_abort = nullptr@SC@|names capture_loan_abort: the hold"
        "capture_hold_asked_by_the_main|return boundaries@SC@|(void)&ProductLiveSession::BeginStillHold@SC@\n    return boundaries@SC@|names BeginStillHold: the hold"
        "capture_loan_ended_by_the_main|return boundaries@SC@|(void)&ProductLiveSession::EndStillLoan@SC@\n    return boundaries@SC@|names EndStillLoan: the hold"
        "capture_loan_aborted_by_the_main|return boundaries@SC@|(void)&ProductLiveSession::AbortStillLoan@SC@\n    return boundaries@SC@|names AbortStillLoan: the hold"
        "capture_folder_header_twice|#include \"a0/phase0/agent_live_capture/wpd_agent_live_open_capture.hpp\"|#include \"a0/phase0/agent_live_capture/wpd_agent_live_open_capture.hpp\"\n#include \"a0/phase0/agent_live_capture/wpd_agent_live_open_capture.hpp\"|of the capture with Live View open 2 times"
        "capture_folder_header_dropped|#include \"a0/phase0/agent_live_capture/wpd_agent_live_open_capture.hpp\"|#include \"a0/phase0/experimental/other.hpp\"|of the capture with Live View open 0 times"
        "capture_folder_named_by_its_state|#include \"a0/phase0/agent_live_capture/wpd_agent_live_open_capture.hpp\"|#include \"../agent_live_capture/on/a0/phase0/agent_live_capture/wpd_agent_live_open_capture.hpp\"|of the capture with Live View open 2 times"
        "capture_folder_other_header|#include \"a0/phase0/agent_live_capture/wpd_agent_live_open_capture.hpp\"|#include \"a0/phase0/agent_live_capture/wpd_agent_live_open_capture.hpp\"\n#include \"a0/phase0/agent_live_capture/other.hpp\"|of the capture with Live View open 2 times")
    string(REPLACE "|" ";" fields "${change}")
    list(GET fields 0 name)
    list(GET fields 1 from)
    list(GET fields 2 to)
    list(GET fields 3 expected)
    string(REPLACE "@SC@" ";" from "${from}")
    string(REPLACE "@SC@" ";" to "${to}")
    string(REPLACE "\\n" "\n" to "${to}")
    string(REPLACE "${from}" "${to}" changed "${main_text}")
    if(changed STREQUAL main_text)
        list(APPEND failures "the main change '${name}' did not apply: the check of it is not exercised")
    endif()
    a0_check_stage3_main("${changed}" changed_violations)
    a0_expect("main: ${name}" changed_violations "${expected}")
endforeach()
# The headers of the two folders of the capture with Live View open with one change made on purpose. The folder off with the call of the
# folder on (the text of the other folder, and the call added behind the empty function), the folder on without its call, a boundary given
# by hand in either, and a second function are each reported; a comment and other white space are not.
foreach(state off on)
    if(NOT DEFINED capture_${state}_raw)
        list(APPEND failures "the header of the folder ${state} of the capture with Live View open was not read: its copies are not exercised")
    endif()
endforeach()
a0_check_capture_folder(off "// a comment\n${capture_off_text}\n/* InstallWpdAgentLiveOpenCapture(boundaries); */\n" capture_copy_violations)
if(capture_copy_violations)
    list(APPEND failures "the check of the folder off reports its fixed text with comments (${capture_copy_violations})")
endif()
a0_check_capture_folder(on "template<class Boundaries>\nvoid InstallAgentLiveOpenCapture(Boundaries& boundaries) {\n    InstallWpdAgentLiveOpenCapture(boundaries);\n}\n" capture_copy_violations)
if(capture_copy_violations)
    list(APPEND failures "the check of the folder on reports its fixed text with other white space (${capture_copy_violations})")
endif()
a0_check_capture_folder(off "${capture_on_raw}" capture_copy_violations)
a0_expect("capture folder: the header of the folder on in the folder off" capture_copy_violations "folder off of the capture with Live View open is not the fixed one")
a0_check_capture_folder(on "${capture_off_raw}" capture_copy_violations)
a0_expect("capture folder: the header of the folder off in the folder on" capture_copy_violations "folder on of the capture with Live View open is not the fixed one")
a0_check_capture_folder(off "${capture_off_raw}\ntemplate<class Boundaries>\nvoid InstallAgentLiveOpenCaptureToo(Boundaries& boundaries){ InstallWpdAgentLiveOpenCapture(boundaries); }\n" capture_copy_violations)
a0_expect("capture folder: a second function that installs, in the folder off" capture_copy_violations "folder off of the capture with Live View open is not the fixed one")
a0_check_capture_folder(off "template<class Boundaries>\nvoid InstallAgentLiveOpenCapture(Boundaries& boundaries){ boundaries.capture_hold_begin = [](auto& stage) { return stage.BeginStillHold(); }; }\n" capture_copy_violations)
a0_expect("capture folder: a boundary given by hand in the folder off" capture_copy_violations "folder off of the capture with Live View open is not the fixed one")
a0_check_capture_folder(off "#include \"../../../../on/a0/phase0/agent_live_capture/wpd_agent_live_open_capture.hpp\"\n" capture_copy_violations)
a0_expect("capture folder: the folder off reads the header of the folder on" capture_copy_violations "folder off of the capture with Live View open is not the fixed one")
a0_check_capture_folder(on "template<class Boundaries>\nvoid InstallAgentLiveOpenCapture(Boundaries& boundaries){ InstallWpdAgentLiveOpenCapture(boundaries); boundaries.capture_closed = nullptr; }\n" capture_copy_violations)
a0_expect("capture folder: a second statement in the folder on" capture_copy_violations "folder on of the capture with Live View open is not the fixed one")
a0_check_capture_folder(on "" capture_copy_violations)
a0_expect("capture folder: an empty header in the folder on" capture_copy_violations "folder on of the capture with Live View open is not the fixed one")
# The source of the recalibration unit with one change made on purpose: the desk is not given the compose, is given another, or is given it twice.
foreach(change
        "compose_unassigned|boundaries.compose_pair = std::move(compose_pair)@SC@|(void)0@SC@|gives its desk the compose it was given 0 times"
        "compose_replaced|boundaries.compose_pair = std::move(compose_pair)@SC@|boundaries.compose_pair = WpdAgentRecalibrationCompose{}@SC@|gives its desk the compose it was given 0 times"
        "compose_assigned_twice|boundaries.compose_pair = std::move(compose_pair)@SC@|boundaries.compose_pair = std::move(compose_pair)@SC@\n    boundaries.compose_pair = std::move(compose_pair)@SC@|gives its desk the compose it was given 2 times")
    string(REPLACE "|" ";" fields "${change}")
    list(GET fields 0 name)
    list(GET fields 1 from)
    list(GET fields 2 to)
    list(GET fields 3 expected)
    string(REPLACE "@SC@" ";" from "${from}")
    string(REPLACE "@SC@" ";" to "${to}")
    string(REPLACE "\\n" "\n" to "${to}")
    string(REPLACE "${from}" "${to}" changed "${recalibration_unit_text}")
    if(changed STREQUAL recalibration_unit_text)
        list(APPEND failures "the recalibration unit change '${name}' did not apply: the check of it is not exercised")
    endif()
    a0_check_recalibration_unit_compose("${changed}" changed_violations)
    a0_expect("recalibration unit: ${name}" changed_violations "${expected}")
endforeach()
foreach(word ProductLiveCamera WpdProductLiveGate IPortableDevice CoInitialize SendCommand ApplyCapture BeginCapture)
    a0_check_stage2_part("void injected(){${word}(0)@SC@}" part_copy)
    a0_expect("a part: ${word}" part_copy "names ${word}")
endforeach()
set(header_copy ${main_headers})
list(APPEND header_copy "src/phase0/include/a0/phase0/experimental/injected.hpp")
foreach(header IN LISTS header_copy)
    if(NOT "${header}" IN_LIST expected_sorted)
        set(header_seen TRUE)
    endif()
endforeach()
if(NOT header_seen)
    list(APPEND failures "blind: the list of the main's headers does not see a header added")
endif()

# The generated header of S (cmake/a0_live_view_map.cmake writes it with #pragma once and #pragma detect_mismatch, and no #if): the #if check
# lets those lines through, and reports the file by its name only when one of its lines is an #if.
file(WRITE "${WORK_DIR}/a0_live_view_map_values.hpp"
    "// sample\n#pragma once\n#pragma detect_mismatch(\"a0_live_view_map\", \"none\")\nnamespace sample { inline constexpr bool kHasValues = false; }\n")
set(conditional_probe_COUNT 1)
set(conditional_probe_RAW_1 "${WORK_DIR}/a0_live_view_map_values.hpp")
a0_check_files(conditional_probe pragma_violations)
if(pragma_violations)
    list(APPEND failures "the #if check reports the pragmas of the generated header (${pragma_violations})")
endif()
file(APPEND "${WORK_DIR}/a0_live_view_map_values.hpp" "#if 1\n#endif\n")
a0_check_files(conditional_probe pragma_violations)
a0_expect("an #if in the generated header" pragma_violations "a0_live_view_map_values[.]hpp has 1 preprocessor conditional")

# 4. The focus press (focus build only). The unchanged unit passes; each copy below has one change made on purpose (a code written
#    elsewhere or in another spelling, the direction or the step changed, an extra argument, a second generation or comparison, the
#    admission taken apart from the send) and must fail.
if(LIVE_FOCUS_ENABLED)
    a0_focus_all_violations("${agent_focus_operation}" "${agent_focus_gate}" "${agent_focus_camera}" "${agent_focus_all}" "${agent_af_gate}" "${agent_af_joined}" focus_clean)
    if(focus_clean)
        list(APPEND failures "the focus check reports the unchanged unit (${focus_clean})")
    endif()
    # part: operation, gate, camera or all. An empty `from` appends `to` to the part (and to the whole unit); otherwise `from` is replaced
    # by `to` in the part and in the whole unit. Sets a0_focus_blind_failure in the caller (empty when the copy was refused).
    function(a0_focus_blind name part from to)
        set(operation "${agent_focus_operation}")
        set(gate "${agent_focus_gate}")
        set(camera "${agent_focus_camera}")
        set(afgate "${agent_af_gate}")
        set(joined "${agent_af_joined}")
        set(all "${agent_focus_all}")
        if("${from}" STREQUAL "")
            if(NOT part STREQUAL "all")
                string(APPEND ${part} "\n${to}\n")
            endif()
            string(APPEND all "\n${to}\n")
        else()
            string(REPLACE "${from}" "${to}" changed "${${part}}")
            string(REPLACE "${from}" "${to}" all "${all}")
            if("${changed}" STREQUAL "${${part}}")
                set(a0_focus_blind_failure "the focus change '${name}' did not apply: the check of it is not exercised" PARENT_SCOPE)
                return()
            endif()
            set(${part} "${changed}")
        endif()
        a0_focus_all_violations("${operation}" "${gate}" "${camera}" "${all}" "${afgate}" "${joined}" violations)
        if(violations)
            set(a0_focus_blind_failure "" PARENT_SCOPE)
        else()
            set(a0_focus_blind_failure "blind: the focus check does not see '${name}'" PARENT_SCOPE)
        endif()
    endfunction()
    if(LIVE_AF_AREA_ENABLED)
        set(focus_send_statement "${af_camera_statement}")
        set(focus_split_statement "if(drive && !(af_area?gate_.AdmitAfArea(*focus,request,Clock::now()):gate_.AdmitFocus(*focus,request,Clock::now())))Refuse(\"x\",drive);if(!drive && !gate_.Admit(request))")
    else()
        set(focus_send_statement "if(drive?!gate_.AdmitFocus(*focus,request,Clock::now()):!gate_.Admit(request))")
        set(focus_split_statement "if(drive && !gate_.AdmitFocus(*focus,request,Clock::now()))Refuse(\"x\",drive);if(!drive && !gate_.Admit(request))")
    endif()
    foreach(copy
            "a code elsewhere|all||const unsigned injected_code=0x9204@SC@"
            "a code with a leading zero and a suffix|all||const unsigned injected_code=0x09204u@SC@"
            "a code in upper case with a suffix|all||const unsigned injected_code=0X90C1UL@SC@"
            "a code in decimal|all||const unsigned injected_code=37380@SC@"
            "a code in octal|all||const unsigned injected_code=0110301@SC@"
            "a code in binary|all||const unsigned injected_code=0b1001001000000100@SC@"
            "a code with a digit separator|all||const unsigned injected_code=0x90'c1@SC@"
            "a code with other upper 32 bits|all||const unsigned long long injected_code=0x100009204ull@SC@"
            "the generation at a second place|camera||auto injected_choice(LiveFocusAction action){return action==LiveFocusAction::AutoFocus?0x90c1:0x9204@SC@}"
            "the generation outside its function|operation||inline auto injected_choice(LiveFocusAction action){return action==LiveFocusAction::AutoFocus?0x90c1:0x9204@SC@}"
            "the direction swapped|operation|value.ulVal=action==LiveFocusAction::Near?1:2@SC@|value.ulVal=action==LiveFocusAction::Near?2:1@SC@"
            "the step changed|operation|inline constexpr DWORD LiveFineFocusSteps=10@SC@|inline constexpr DWORD LiveFineFocusSteps=11@SC@"
            "the step written as a number|operation|value.ulVal=LiveFineFocusSteps@SC@|value.ulVal=10@SC@"
            "an extra argument|operation|value.ulVal=LiveFineFocusSteps@SC@|value.ulVal=LiveFineFocusSteps@SC@args->Add(&value)@SC@"
            "the fine comparison with another count|gate|opcode != 0x9204 @OR@@OR@ count != 2|opcode != 0x9204 @OR@@OR@ count != 3"
            "the AF comparison with other upper bits|gate|opcode != 0x90c1 @OR@@OR@ count != 0|opcode != 0x100090c1 @OR@@OR@ count != 0"
            "the expected direction swapped|gate|Near ? 1U : 2U, LiveFineFocusSteps|Near ? 2U : 1U, LiveFineFocusSteps"
            "a second comparison|gate||inline bool injected_compare(DWORD opcode, DWORD count){return opcode != 0x90c1 @OR@@OR@ count != 0@SC@}"
            "a second focus admission|camera||void injected_admit(){gate_.AdmitFocus(*focus,request,Clock::now())@SC@}"
            "BetweenFrames emptied|camera|void BetweenFrames(){(void)ProductLiveFocusBetweenFrames(focus_turn_,*this)@SC@}|void BetweenFrames(){}"
            "the turn run from the camera|camera||void injected_run(){focus_turn_.RunReserved(0,0,0,0)@SC@}"
            "a second turn on the gate|camera||ProductLiveFocusTurn injected_turn{gate_}@SC@"
            "a turn made without a name|camera||void injected_temporary(){(void)ProductLiveFocusTurn{gate_}@SC@}"
            "a turn made by make_unique|camera||auto injected_owned(){return std::make_unique<ProductLiveFocusTurn>(gate_)@SC@}"
            "the AF comparison switched off by a word before it|gate|if (opcode != 0x90c1|if (false && opcode != 0x90c1"
            "a code hidden right after the AF comparison|gate|count != 0) return refuse()@SC@|count != 0x9204 * 0) return refuse()@SC@"
            "an offset added after the generation|operation|?0x90c1:0x9204)|?0x90c1:0x9204+3)")
        string(REPLACE "|" ";" fields "${copy}")
        list(GET fields 0 name)
        list(GET fields 1 part)
        list(GET fields 2 from)
        list(GET fields 3 to)
        foreach(field from to)
            string(REPLACE "@SC@" ";" ${field} "${${field}}")
            string(REPLACE "@OR@" "|" ${field} "${${field}}")
        endforeach()
        a0_focus_blind("${name}" "${part}" "${from}" "${to}")
        if(a0_focus_blind_failure)
            list(APPEND failures "${a0_focus_blind_failure}")
        endif()
    endforeach()
    a0_focus_blind("the focus admission apart from the ordinary Admit" camera "${focus_send_statement}" "${focus_split_statement}")
    if(a0_focus_blind_failure)
        list(APPEND failures "${a0_focus_blind_failure}")
    endif()
    # The move of the AF frame: the same kind of copies, each with one change made on purpose.
    if(LIVE_AF_AREA_ENABLED)
        foreach(copy
                "the move code elsewhere|all||const unsigned injected_code=0x9205@SC@"
                "the move code with a leading zero and a suffix|all||const unsigned injected_code=0x09205u@SC@"
                "the move code in decimal|all||const unsigned injected_code=37381@SC@"
                "the move code in octal|all||const unsigned injected_code=0111005@SC@"
                "the move code in binary|all||const unsigned injected_code=0b1001001000000101@SC@"
                "the move code with other upper 32 bits|all||const unsigned long long injected_code=0x100009205ull@SC@"
                "the move code at a second place|camera||auto injected_choice(){return 0x9205@SC@}"
                "the move code outside its function|afgate||inline unsigned injected_code(){return 0x9205@SC@}"
                "the comparison with another count|afgate|opcode != 0x9205 @OR@@OR@ count != 2|opcode != 0x9205 @OR@@OR@ count != 3"
                "the comparison switched off by a word before it|afgate|if (opcode != 0x9205|if (false && opcode != 0x9205"
                "a code hidden right after the comparison|afgate|count != 2) return refuse()@SC@|count != 0x9205 * 0) return refuse()@SC@"
                "the second argument changed|afgate|value.ulVal = y@SC@|value.ulVal = y + 1@SC@"
                "an extra argument|afgate|value.ulVal = y@SC@|value.ulVal = y@SC@if (args->Add(&value) != HRESULT{}) throw std::runtime_error(\"x\")@SC@"
                "the expected position swapped|afgate|{turn.spot_.x, turn.spot_.y}|{turn.spot_.y, turn.spot_.x}"
                "a second request builder call|afgate||inline void injected_build(){(void)BuildLiveAfAreaRequest(1, 2)@SC@}"
                "a second admission of the move|camera||void injected_admit(){gate_.AdmitAfArea(*focus,request,Clock::now())@SC@}"
                "the worker step of the move emptied|camera|void AfAreaBetweenFrames(){(void)ProductLiveAfAreaStep(focus_turn_,*this)@SC@}|void AfAreaBetweenFrames(){}"
                "the move sent through another statement|camera|reply=Send(request,&focus_turn_,true)@SC@|reply=Send(request,0,true)@SC@")
            string(REPLACE "|" ";" fields "${copy}")
            list(GET fields 0 name)
            list(GET fields 1 part)
            list(GET fields 2 from)
            list(GET fields 3 to)
            foreach(field from to)
                string(REPLACE "@SC@" ";" ${field} "${${field}}")
                string(REPLACE "@OR@" "|" ${field} "${${field}}")
            endforeach()
            a0_focus_blind("${name}" "${part}" "${from}" "${to}")
            if(a0_focus_blind_failure)
                list(APPEND failures "${a0_focus_blind_failure}")
            endif()
        endforeach()
    endif()
    # The merged picture (#442) and the names of its removed second press: each copy has one change made on purpose and must fail. Parts are
    # the ones of a0_focus_blind and one more: joined (the files of the merged picture).
    function(a0_focus_blind_copy copy)
        string(REPLACE "|" ";" fields "${copy}")
        list(GET fields 0 name)
        list(GET fields 1 part)
        list(GET fields 2 from)
        list(GET fields 3 to)
        foreach(field from to)
            string(REPLACE "@SC@" ";" ${field} "${${field}}")
            string(REPLACE "@OR@" "|" ${field} "${${field}}")
        endforeach()
        a0_focus_blind("${name}" "${part}" "${from}" "${to}")
        if(a0_focus_blind_failure)
            set(updated "${failures}")
            list(APPEND updated "${a0_focus_blind_failure}")
            set(failures "${updated}" PARENT_SCOPE)
        endif()
    endfunction()
    foreach(copy
            "a second raising of the chain flag|all||af_then_focus_ = true@SC@"
            "a compound assignment of the chain flag|all||af_then_focus_ @OR@= true@SC@"
            "the address of the chain flag|all||bool* injected_flag = &af_then_focus_@SC@"
            "a swap of the chain flag|all||std::swap(injected_flag, af_then_focus_)@SC@"
            "an assignment of the chain deadline|all||follow_deadline_ = Clock::now()@SC@"
            "the address of the chain deadline|all||auto* injected_deadline = &follow_deadline_@SC@"
            "a second call of the second press|all||void injected_follow(){turn.FollowAfAreaWithFocus(a,b,c,d)@SC@}"
            "a second use of the time of the second press|all||auto injected_window=kProductLiveAfAreaFollowWindow@SC@"
            "a second assignment of the marks boundary|all||void injected_marks(){boundaries.af_area_marks_answer = nullptr@SC@}")
        a0_focus_blind_copy("${copy}")
    endforeach()
    if(NOT LIVE_AF_AREA_JOINED_ENABLED)
        a0_focus_blind_copy("a name of the merged picture in a build without it|all||ProductLiveAfAreaJoinedRecord injected_record@SC@")
        a0_focus_blind_copy("a name of the answer of the merged picture in a build without it|all||WpdAgentV3AfAreaJoinedAnswer injected_answer@SC@")
    endif()
    foreach(copy
            "a name of the entrance of the second press|all||auto injected_follow=FollowProductLiveAfAreaJoined@SC@"
            "a name of the removed press|all||auto injected_press=WpdAgentV3Press::FocusAfterJoinedMove@SC@"
            "a name of the removed boundary|all||auto injected_boundary=boundaries.af_area_follow_press@SC@")
        a0_focus_blind_copy("${copy}")
    endforeach()
    if(LIVE_AF_AREA_JOINED_ENABLED)
        foreach(copy
                "a send in the merged picture|joined||void injected_send(){device->SendCommand(0,request,0)@SC@}"
                "an admission in the merged picture|joined||void injected_admit(){gate_.AdmitFocus(0,request,0)@SC@}"
                "a request builder in the merged picture|joined||void injected_build(){(void)BuildLiveAfAreaRequest(1,2)@SC@}"
                "a run of the reserved press in the merged picture|joined||void injected_run(){focus_turn_.RunReserved(0,0,0,0)@SC@}")
            a0_focus_blind_copy("${copy}")
        endforeach()
    endif()
    # The canonical form keeps tokens apart and ignores only the amount of white space.
    foreach(pair "if (a  ==  b)@TO@if(a==b)@TO@same" "return a b@TO@return ab@TO@different" "x = + +i@TO@x = ++i@TO@different"
            "count != 0)@TO@count != 0 * 0)@TO@different" "f(a,\n    b)@TO@f(a, b)@TO@same")
        string(REPLACE "@TO@" ";" pair_fields "${pair}")
        list(GET pair_fields 0 first)
        list(GET pair_fields 1 second)
        list(GET pair_fields 2 expected_relation)
        a0_focus_canonical("${first}" first_canonical)
        a0_focus_canonical("${second}" second_canonical)
        if("${first_canonical}" STREQUAL "${second_canonical}")
            set(relation same)
        else()
            set(relation different)
        endif()
        if(NOT relation STREQUAL expected_relation)
            list(APPEND failures "the canonical form of the focus bodies finds '${first}' and '${second}' ${relation}")
        endif()
    endforeach()
endif()
# 5. The literal check of both builds: a code in another spelling in another unit, or in the Agent's unit, is refused, and numbers that are
#    not focus codes are not.
list(GET unit_names 0 first_unit)
a0_focus_opcode_literals("${unit_1_all}\nconst unsigned injected_code=0x0000090C1ul;\n" unit_literal_copy)
if(NOT unit_literal_copy)
    list(APPEND failures "blind: the literal check of the unit ${first_unit} does not see a focus code in another spelling")
endif()
a0_focus_opcode_literals("${agent_all}\nconst unsigned injected_code=37380;\n" agent_literal_copy)
if(NOT agent_literal_copy)
    list(APPEND failures "blind: the literal check of the Agent's unit does not see a focus code in decimal")
endif()
# A short text with the list syntax of CMake before the code: an index in brackets and a backslash. The check reads every number after them.
a0_focus_opcode_literals("int a[6];int b[7]={1,2};const char* c=\"\\\\\";const unsigned injected_code=37380;" bracket_literal_copy)
if(NOT bracket_literal_copy)
    list(APPEND failures "blind: the literal check does not see a focus code after an index in brackets")
endif()
a0_focus_opcode_literals("const unsigned not_a_code=0x9206;const unsigned also_not=37382;" unit_literal_copy)
if(unit_literal_copy)
    list(APPEND failures "the literal check reports numbers that are not focus codes (${unit_literal_copy})")
endif()

# The checks that only tighten: the one-camera shot and the AF frame in a build without it (tests/wpd_camera_agent_isolation_strict.cmake).
include("${CMAKE_CURRENT_LIST_DIR}/wpd_camera_agent_isolation_strict.cmake")

file(REMOVE_RECURSE "${WORK_DIR}")
if(failures)
    list(REMOVE_DUPLICATES failures)
    string(REPLACE ";" "\n  " shown "${failures}")
    message(FATAL_ERROR "wpd camera agent source check failed:\n  ${shown}")
endif()
a0_note("no forbidden word, no #if (but the one allowed line), one send port, one by-value gate; the checks also failed on every copy that was changed on purpose")
