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
#   The stage 3 main uses the v3 dispatcher/session and the trusted capture boundary. It gives the inner Live View session its folder
#        and encoder. The Live View lanes still contain no direct camera send. The repository headers of the main are listed below.
#   Blindness  each check is run again on copies with one change made on purpose (a word, a second send, a gate by pointer ...) and must
#        fail on every copy; copies of the preprocessed files and of the header are written to a temporary folder and removed afterwards.
#
# -DSOURCE_ROOT=<repo> -DAGENT_PP=<file> -DUNIT_PP_LIST=<files> -DUNIT_COUNT=<number of the other units on the allowlists>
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
        GetEnvironmentStrings _wenviron _environ RegOpenKey RegGetValue RegQueryValue GetProcAddress LoadLibrary)
    a0_forbid("${word}" "${word}" "void injected_${word}(){${word}(0)@SC@}")
endforeach()
# The estimate of the live C and its entrance (the window's): in none of the Agent's translation units.
foreach(word EstimateLiveRegistration ConnectedLiveEstimatorEntrance LiveEstimateDetail)
    a0_forbid("${word}" "${word}" "void injected_${word}(){${word}(0)@SC@}")
endforeach()
# Stage 4 (the one-button recalibration) is open: the flow, the job, the confirmation, the reader of the mark and the v4 session and
# dispatcher are named only in their own headers, in the desk, the v4 session and dispatcher and the sinks of the recalibration (and the v4
# session and dispatcher in the main, which a0_check_stage4_main counts). Checked below on the main unit, section by section.
set(stage4_words RecalibrationFlowApply RunRecalibrationJobCore RunRecalibrationConfirmCore ReadRecalibrationMark WpdCameraAgentV4)
set(stage4_headers "/(recalibration_flow|recalibration_job_core|recalibration_confirm_core|recalibration_mark|recalibration_mark_reader|recalibration_text|wpd_agent_recalibration_desk|wpd_agent_recalibration_sinks|wpd_agent_product_recalibration|wpd_camera_agent_v4_session|wpd_camera_agent_v4_dispatcher|wpd_camera_agent_protocol_v4|wpd_camera_agent_v4_press_judge|wpd_camera_agent_v4_text)[.]hpp$")
a0_forbid("identifier ending in _override" "[A-Za-z0-9]_override" "int injected_override@SC@")
a0_forbid("->Delete(" "-[ \t\n]*>[ \t\n]*Delete[ \t\n]*[(]" "void injected_delete(Object* object){object->Delete(0)@SC@}")
a0_forbid("SetValues(" "SetValues[ \t\n]*[(]" "void injected_values(Object* object){object->SetValues(0)@SC@}")
a0_forbid("Resources(" "Resources[ \t\n]*[(]" "void injected_resources(Object* object){object->Resources(0)@SC@}")
foreach(opcode 9205 9204 90c1 1016 9207 90c2 90cb)
    a0_forbid("opcode 0x${opcode}" "0x${opcode}" "const unsigned injected_opcode=0X${opcode}@SC@")
endforeach()
# The Agent uses the v3 schema, codec, text and press checks. Only the pipe client reads the responses.
# Includes that must not be read by the Agent's translation unit: the card deletion and the development map; the reader of the answers; the
# estimate of the live C; the development tool of a condition (v1 to v3 and its command line), the made-up S and the made-up pair of the tests,
# and the job of a recalibration; the parts of the development window (its preview, settings and recalibration files, the controls of the
# placement and the record of the live frames).
set(forbidden_includes "/phase0/phase0.hpp" "/phase0/wpd_transport.hpp"
    "/experimental/wpd_camera_agent_v2_response_reader.hpp" "/experimental/wpd_camera_agent_v3_response_reader.hpp"
    "/experimental/wpd_still_capture.hpp" "/record_store/caller_paths.hpp" "/record_root_test_seam"
    "/live_registration_estimate.hpp" "/fixed_composite_tool" "/synthetic_live_view_maps.hpp" "/pair_review_synthetic.hpp"
    "/recalibration_job.hpp" "/experimental/wpd_dual_preview_" "/experimental/wpd_settings_" "/experimental/wpd_recalibration_"
    "/live_placement_controls_ui.hpp" "/live_frame_record.hpp")
# Restricted names have exact repository path and count pairs (label|regex|path|maximum...). Encode regex alternation as @OR@ to leave
# the field delimiter unambiguous. The condition writers may be declared by the condition headers, and the link map checks their absence.
set(a0_name_boundary_start "(^|[^A-Za-z0-9_])")
set(a0_name_boundary_end "([^A-Za-z0-9_]|$)")
set(allowed_once
    "EstimateRegistrationOnGrid|EstimateRegistrationOnGrid|src/m2/include/a0/m2/experimental/content_registration.hpp|1|src/m2/content_registration.cpp|1"
    "0x90c0|0[xX]0*90[cC]0[uUlL]*|src/phase0/include/a0/phase0/experimental/wpd_product_capture_gate.hpp|1"
    "SendCommand|SendCommand|src/phase0/include/a0/phase0/experimental/wpd_product_live_camera.hpp|1|src/phase0/include/a0/phase0/experimental/wpd_agent_product_still.hpp|1"
    "SHGetKnownFolderPath|SHGetKnownFolderPath|src/phase0/include/a0/phase0/experimental/wpd_agent_paths.hpp|1|src/phase0/hardware_process_lease.cpp|1"
    "WriteFixedCompositeCondition|WriteFixedCompositeCondition|src/m2/include/a0/m2/experimental/fixed_composite_condition.hpp|1"
    "WriteFixedCompositeConditionV2|WriteFixedCompositeConditionV2|src/m2/include/a0/m2/experimental/fixed_composite_condition_v2.hpp|1"
    "CopyFixedCompositeProfile|CopyFixedCompositeProfile|src/m2/include/a0/m2/experimental/fixed_composite_condition_v2.hpp|1"
    "WriteFixedCompositeConditionV3|WriteFixedCompositeConditionV3|src/m2/include/a0/m2/experimental/fixed_composite_condition_v3.hpp|1"
    "CreateFile|CreateFile(A@OR@W@OR@2@OR@TransactedA@OR@TransactedW)?|src/phase0/hardware_process_lease.cpp|10|src/phase0/record_store/record_write.cpp|2|src/phase0/record_store/agent_records.cpp|2|src/m2/review_io.cpp|5|src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp|1|src/phase0/include/a0/phase0/experimental/wpd_capture_registration_digest.hpp|2"
    "ReadFile|ReadFile(Ex@OR@Scatter)?|src/phase0/hardware_process_lease.cpp|3|src/phase0/include/a0/phase0/agent_pipe_server_loop.hpp|1|src/phase0/record_store/agent_records.cpp|2|src/m2/review_io.cpp|2|src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp|1|src/phase0/include/a0/phase0/experimental/wpd_capture_registration_digest.hpp|1"
    "WriteFile|WriteFile(Ex@OR@Gather)?|src/phase0/hardware_process_lease.cpp|4|src/phase0/include/a0/phase0/agent_pipe_server_loop.hpp|1|src/phase0/record_store/record_write.cpp|2|src/m2/review_io.cpp|2"
    "FlushFileBuffers|FlushFileBuffers|src/phase0/hardware_process_lease.cpp|3|src/phase0/include/a0/phase0/agent_pipe_server_loop.hpp|1|src/phase0/record_store/record_write.cpp|2|src/m2/review_io.cpp|2"
    "DeleteFile|DeleteFile[AW]?|src/phase0/hardware_process_lease.cpp|2"
    "CreateDirectory|CreateDirectory(Ex@OR@Transacted)?[AW]?|src/phase0/hardware_process_lease.cpp|2|src/phase0/record_store/record_paths.cpp|1"
    "SetEndOfFile|SetEndOfFile|src/phase0/hardware_process_lease.cpp|2|src/m2/review_io.cpp|1"
    "SetFileInformationByHandle|SetFileInformationByHandle|src/m2/review_io.cpp|1"
    "ifstream|ifstream|src/phase0/wpd_identity.cpp|1|src/phase0/record_store/original_persist.cpp|1|src/m2/fixed_composite_condition_v2_io.hpp|1|src/m2/fixed_composite_condition_v3.cpp|1|src/m2/include/a0/m2/experimental/fixed_composite_condition.hpp|1|src/phase0/include/a0/phase0/experimental/preview_mount_settings.hpp|1|src/phase0/include/a0/phase0/experimental/recalibration_job_core.hpp|1|src/phase0/include/a0/phase0/experimental/recalibration_mark_reader.hpp|1"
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

# The text of the bracket that opens just before `start` in `text`: up to its matching close. String literals are skipped.
function(a0_balanced text start open close out)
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
                return()
            endif()
        endif()
        math(EXPR i "${i}+1")
    endwhile()
    set(${out} "" PARENT_SCOPE)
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
# outside cannot change it), and none of the forbidden includes is read.
function(a0_check_files prefix out)
    set(violations "")
    a0_section_files(${prefix} files)
    set(index 0)
    foreach(file IN LISTS files)
        math(EXPR index "${index}+1")
        string(TOLOWER "${file}" lower_file)
        foreach(include IN LISTS forbidden_includes)
            string(FIND "${lower_file}" "${include}" at)
            if(NOT at EQUAL -1)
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

# Private record paths and provider hooks are visible to the record store alone.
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
        if(store_path EQUAL 0 OR path STREQUAL "${root_lower}/src/phase0/include/a0/phase0/record_store/agent_records.hpp")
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
# The violations of the main's text.
function(a0_check_stage4_main text out)
    set(violations "")
    a0_count("${text}" "WpdCameraAgentV4Dispatcher[ \t\n]*<" v4_dispatchers)
    a0_count("${text}" "WpdCameraAgentV4Session[ \t\n]*<" v4_sessions)
    a0_count("${text}" "WpdCameraAgent(V2|V3)?Dispatcher[ \t\n]*<" old_dispatchers)
    if(NOT v4_dispatchers EQUAL 1 OR NOT v4_sessions EQUAL 1 OR NOT old_dispatchers EQUAL 0)
        list(APPEND violations "the main names the stage 4 dispatcher ${v4_dispatchers} and the stage 4 session ${v4_sessions} times (each once, no older dispatcher)")
    endif()
    foreach(binding MakeWpdAgentProductStillBoundaries MakeWpdAgentProductRecalibrationBoundaries TrustedRecordRoot::ForKnownFolder
            RunWpdCameraAgentNamedPipeServer)
        a0_count("${text}" "${binding}[ \t\n]*[<(]" count)
        if(NOT count EQUAL 1)
            list(APPEND violations "the main names ${binding} ${count} times (once)")
        endif()
    endforeach()
    a0_count("${text}" "WpdAgentStage2Boundaries[ \t\n]+[A-Za-z_][A-Za-z0-9_]*[ \t\n]*[;{=]" made)
    if(NOT made EQUAL 1)
        list(APPEND violations "the boundaries of the stage 2 session are made ${made} times (once)")
    endif()
    foreach(member view_maps hash composite_period check_hold)
        a0_count("${text}" "[.>][ \t\n]*${member}${a0_name_boundary_end}" given)
        if(given GREATER 0)
            list(APPEND violations "the main gives the stage 2 session ${member}")
        endif()
    endforeach()
    foreach(call ApplyCapture BeginCapture)
        a0_count("${text}" "${a0_name_boundary_start}${call}${a0_name_boundary_end}" calls)
        if(calls GREATER 0)
            list(APPEND violations "the main names ${call}")
        endif()
    endforeach()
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
    src/m2/include/a0/m2/experimental/registration_gate.hpp
    src/m2/include/a0/m2/experimental/registration_mapping.hpp
    src/m2/include/a0/m2/experimental/registration_pose.hpp
    src/m2/include/a0/m2/experimental/review_alignment.hpp
    src/m2/include/a0/m2/experimental/review_viewport.hpp
    src/m2/include/a0/m2/experimental/seam_blend.hpp
    src/m2/include/a0/m2/experimental/seam_gate_line.hpp
    src/m2/include/a0/m2/experimental/still_review.hpp
    src/m2/include/a0/m2/experimental/still_to_live_mapping.hpp
    src/m2/include/a0/m2/optical_planner.hpp
    src/m2/include/a0/m2/render.hpp
    src/m2/include/a0/m2/seam_gate.hpp
    src/phase0/include/a0/phase0/agent_host_lifetime.hpp
    src/phase0/include/a0/phase0/agent_pipe_server_loop.hpp
    src/phase0/include/a0/phase0/agent_pipe_timing.hpp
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
    src/phase0/include/a0/phase0/experimental/live_hand_lane.hpp
    src/phase0/include/a0/phase0/experimental/live_placement.hpp
    src/phase0/include/a0/phase0/experimental/live_registration_display.hpp
    src/phase0/include/a0/phase0/experimental/live_registration_runtime.hpp
    src/phase0/include/a0/phase0/experimental/live_registration_tracker.hpp
    src/phase0/include/a0/phase0/experimental/live_view_frame_map.hpp
    src/phase0/include/a0/phase0/experimental/mat_tilt_board.hpp
    src/phase0/include/a0/phase0/experimental/pair_review_registration.hpp
    src/phase0/include/a0/phase0/experimental/preview_lifecycle.hpp
    src/phase0/include/a0/phase0/experimental/preview_mount_settings.hpp
    src/phase0/include/a0/phase0/experimental/preview_pair_fresh.hpp
    src/phase0/include/a0/phase0/experimental/preview_shutdown.hpp
    src/phase0/include/a0/phase0/experimental/still_pair.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_log_line.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_paths.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_product_still.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_dispatcher.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v2.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_session.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_session.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_text.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_capture.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_capture_job.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_press_judge.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_text.hpp
    src/m2/include/a0/m2/experimental/fixed_composite_recalibration.hpp
    src/m2/include/a0/m2/experimental/recalibration_mat.hpp
    src/m2/include/a0/m2/experimental/seam_crops.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_confirm_core.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_flow.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_job_core.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_mark.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_mark_reader.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_text.hpp
    src/phase0/include/a0/phase0/experimental/seam_crops_encode.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_product_recalibration.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_recalibration_desk.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_recalibration_sinks.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v4.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v4_dispatcher.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v4_press_judge.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v4_session.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v4_text.hpp
    src/phase0/include/a0/phase0/record_store/agent_settings.hpp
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
foreach(unit_file IN LISTS unit_pp_files)
    math(EXPR unit_index "${unit_index}+1")
    get_filename_component(unit_name "${unit_file}" NAME_WE)
    string(REGEX REPLACE "^unit_" "" unit_name "${unit_name}")
    list(APPEND unit_names "${unit_name}")
    a0_load_sections("${unit_file}" unit_${unit_index})
    a0_join_sections(unit_${unit_index} ".*" "<none>" unit_${unit_index}_all)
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
list(LENGTH unit_names unit_total)
if(unit_total LESS 1)
    message(FATAL_ERROR "wpd camera agent source check: no other translation unit of the Agent is given; the check may be blind")
endif()
set(gate_header "/wpd_product_live_gate[.]hpp$")
set(camera_header "/wpd_product_live_camera[.]hpp$")
set(still_headers "/(wpd_agent_product_still|wpd_still_pair|wpd_product_capture_gate)[.]hpp$")
a0_join_sections(agent ".*" "<none>" agent_all)
a0_join_sections(agent ".*" "${still_headers}" agent_live)
a0_join_sections(agent ".*" "${gate_header}|${still_headers}" agent_nongate)
a0_join_sections(agent "${camera_header}" "<none>" agent_camera)
a0_join_sections(product ".*" "<none>" product_all)
a0_join_sections(product ".*" "${gate_header}" product_nongate)
a0_join_sections(product "${camera_header}" "<none>" product_camera)
file(READ "${CAMERA_HEADER}" header_raw)
a0_strip_comments("${header_raw}" header_text)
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
# The words of stage 4 outside their own headers and the main (the main's own names are counted by a0_check_stage4_main).
a0_join_sections(agent ".*" "${stage4_headers}|/wpd_camera_agent_main[.]cpp$" agent_outside_stage4)
foreach(word IN LISTS stage4_words)
    if("${agent_outside_stage4}" MATCHES "${word}")
        list(APPEND agent_forbidden_violations "the stage 4 word ${word} is outside the headers of stage 4")
    endif()
endforeach()
a0_join_sections(agent "/wpd_camera_agent_main[.]cpp$" "<none>" agent_main_section)
foreach(word RecalibrationFlowApply RunRecalibrationJobCore RunRecalibrationConfirmCore ReadRecalibrationMark)
    if("${agent_main_section}" MATCHES "${word}")
        list(APPEND agent_forbidden_violations "the main names the stage 4 word ${word}")
    endif()
endforeach()
a0_check_still_channel(agent agent_still_violations)
a0_check_snapshot_opens(agent_snapshot_violations)
a0_check_files(agent agent_file_violations)
a0_check_files(product product_file_violations)
foreach(entry agent product header agent_file product_file agent_forbidden agent_still agent_snapshot)
    foreach(violation IN LISTS ${entry}_violations)
        list(APPEND failures "[${entry}] ${violation}")
    endforeach()
endforeach()
set(unit_index 0)
foreach(unit_name IN LISTS unit_names)
    math(EXPR unit_index "${unit_index}+1")
    a0_check_model(unit "${unit_${unit_index}_all}" "" "" unit_violations unit_engaged)
    a0_check_files(unit_${unit_index} unit_file_violations)
    a0_check_allowed_once(unit_${unit_index} unit_once_violations)
    a0_check_record_boundary(unit_${unit_index} unit_record_violations)
    foreach(violation IN LISTS unit_violations unit_file_violations unit_once_violations unit_record_violations)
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
a0_check_stage4_main("${main_text}" main_violations)
foreach(violation IN LISTS main_violations)
    list(APPEND failures "[main] ${violation}")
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

foreach(change
        "v3_dispatcher|WpdCameraAgentV4Dispatcher<ProductSession>|WpdCameraAgentV3Dispatcher<ProductSession>|names the stage 4 dispatcher 0"
        "second_session|using ProductSession =|using OtherSession = WpdCameraAgentV4Session<int>@SC@\nusing ProductSession =|the stage 4 session 2"
        "view_maps|boundaries.encoder =|boundaries.view_maps = {}@SC@\n    boundaries.encoder =|gives the stage 2 session view_maps"
        "check_hold|boundaries.encoder =|boundaries.check_hold = {}@SC@\n    boundaries.encoder =|gives the stage 2 session check_hold"
        "second_boundaries|WpdAgentStage2Boundaries boundaries@SC@|WpdAgentStage2Boundaries boundaries@SC@\n    WpdAgentStage2Boundaries other@SC@|made 2 times"
        "capture|return boundaries@SC@|session.ApplyCapture()@SC@\n    return boundaries@SC@|names ApplyCapture")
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
    a0_check_stage4_main("${changed}" changed_violations)
    a0_expect("main: ${name}" changed_violations "${expected}")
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

file(REMOVE_RECURSE "${WORK_DIR}")
if(failures)
    list(REMOVE_DUPLICATES failures)
    string(REPLACE ";" "\n  " shown "${failures}")
    message(FATAL_ERROR "wpd camera agent source check failed:\n  ${shown}")
endif()
a0_note("no forbidden word, no #if (but the one allowed line), one send port, one by-value gate; the checks also failed on every copy that was changed on purpose")
