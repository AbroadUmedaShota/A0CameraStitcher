# Isolation checks of the production WPD Camera Agent that only tighten (#351, #426). Included by tests/wpd_camera_agent_source_tests.cmake just
# before that file removes its temporary folder, and read in its scope: it uses the texts (agent_all, product_all, unit_<i>_all), the sections
# (agent_COUNT, agent_PATH_<i>), the build switches, `failures`, the temporary folder and the functions of that file (a0_count, a0_position,
# a0_balanced, a0_strip_comments, a0_focus_canonical, a0_focus_opcode_literals, a0_expect ...).
#
# Nothing here lets a form through that was refused before: every check refuses more than the checks of the main file do, and each one is run on
# copies with one change made on purpose (the copy must be refused) as well as on the real text.
#
#   One camera shot  The one-camera capture (the purpose one_camera) shares the pair's transaction and runner and differs from the pair in what it
#        leaves out. Read from the files (comments removed) and from the preprocessed main unit:
#        - the shared hold runner is called twice, by the pair and by the one-camera function, and the engines and the transaction at the counts
#          that go with them (OC-1)
#        - the one-camera function holds no compose, seam view, tilt, review or pair word, and the pair function holds none of the one-camera
#          words (OC-2)
#        - the one-body engine gives every step the target body and no other (OC-3)
#        - the check of the registration and the settings write hold before the first shutter is tied to "no shutter was sent yet",
#          not to a body index, and the approval record is not read there: it never stops a capture (#458) (OC-4)
#        - the main names no word of the one-camera shot (OC-5)
#        - the mark of the run is written before the runner, and a mark that cannot be written ends the function before any command (OC-6)
#        - the admission of each function says which purpose it takes, and the product still calls the one-camera function by that purpose (OC-7)
#        - the purposes are the five known ones, the five answers are fixed whole (a switch with no default), and no comparison reads "not pair"
#          or "one_camera" by hand (OC-9)
#        - the answer writer of the one-camera screen reads the protocol header and standard headers only and holds no word of a camera or a
#          capture (OC-10)
#        - a body that Live View did not find (#460): the engine skips only a body that is not present and is not the target, and calls no step
#          at all when the target is not present, reading `present` in those two places only (OC-11); the one-camera function refuses an absent
#          target before the run folder, marks and returns the facts of the present bodies only, the pair function holds no `present`, and the
#          product still takes `present` from the frozen view alone and never opens an absent body, nor adopts the Live View session of
#          one (#426): the open and the adopt stand once each, in the one function that makes the port, behind the refusal of an absent
#          body (OC-12)
#   Lent session  (#426 stage 4, ADR-0044) A capture sends through a Live View session that was lent to it in one place only: the preprocessed
#        main unit holds the definition of Adopt and one call of it (LO-1).
#   AF frame  In a build without the AF frame (the standard build and the build with the focus press only) the Agent has the shared declarations of
#        the AF frame and nothing else: the gate's AdmitAfArea stands once, as a declaration, in every translation unit that reads the gate, the
#        turn's two functions stand once, as declarations, only where the focus turn is read, and the names of the AF frame's own headers stand
#        nowhere, nor does a file of those headers (AF-1, AF-2). The AF frame's operation code in any spelling is refused as a number (AF-3).
# The AF frame's own headers are not on the table of headers that the main reads (expected_main_headers), so the table refuses them as well. The
# protocol layer's answer writer of the AF frame (wpd_camera_agent_v3_af_area.hpp) is left to that table: it is not one of the names or files below.

# --- reading -------------------------------------------------------------------------------------------------------------------------

# The text of a file of the repository with its comments removed.
function(a0_strict_read relative out)
    set(path "${root_path}/${relative}")
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "wpd camera agent source check: ${relative} is missing: the strict checks cannot read it")
    endif()
    file(READ "${path}" raw)
    string(REPLACE "\r\n" "\n" raw "${raw}")
    a0_strip_comments("${raw}" text)
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# The text inside the braces of the function whose head (a regular expression that ends with its opening brace) matches; empty when it is not found.
function(a0_strict_body text head_regex out)
    string(REGEX MATCH "${head_regex}" head "${text}")
    if("${head}" STREQUAL "")
        set(${out} "" PARENT_SCOPE)
        return()
    endif()
    string(FIND "${text}" "${head}" at)
    string(LENGTH "${head}" head_length)
    math(EXPR start "${at}+${head_length}")
    a0_balanced("${text}" ${start} "{" "}" body)
    set(${out} "${body}" PARENT_SCOPE)
endfunction()

# The text with `old` replaced by `new`. A copy that changes nothing would pass for the wrong reason, so it is reported as a failure.
function(a0_strict_replaced label original old new out)
    string(FIND "${original}" "${old}" at)
    if(at EQUAL -1)
        set(failures "${failures};blind: the copy '${label}' of the strict checks did not apply (the text it changes is not there)" PARENT_SCOPE)
        set(${out} "${original}" PARENT_SCOPE)
        return()
    endif()
    string(REPLACE "${old}" "${new}" changed "${original}")
    set(${out} "${changed}" PARENT_SCOPE)
endfunction()

# --- the one-camera shot ---------------------------------------------------------------------------------------------------------------

set(strict_cap_file src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_capture.hpp)
set(strict_pair_file src/phase0/include/a0/phase0/experimental/still_pair.hpp)
set(strict_product_still_file src/phase0/include/a0/phase0/experimental/wpd_agent_product_still.hpp)
set(strict_job_file src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_capture_job.hpp)
set(strict_main_file src/phase0/wpd_camera_agent_main.cpp)
set(strict_one_file src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_one_camera.hpp)

set(strict_one_head "inline[ \t\n]+WpdAgentStillCaptureCompletion[ \t\n]+RunWpdAgentStillCaptureOne[ \t\n]*[(][^)]*[)][ \t\n]*[{]")
set(strict_pair_head "inline[ \t\n]+WpdAgentStillCaptureCompletion[ \t\n]+RunWpdAgentStillCapture[ \t\n]*[(][^)]*[)][ \t\n]*[{]")
set(strict_engine_head "inline[ \t\n]+VerifiedStillPair[ \t\n]+CaptureStillOneShutterOnce[ \t\n]*[(][^{]*[{]")
set(strict_shutter_head "steps[.]shutter[ \t\n]*=[ \t\n]*[[][&][]][ \t\n]*[(]int[ \t\n]+i[)][ \t\n]*[{]")

# The five answers about a purpose, each a switch with no default that names every purpose (the canonical form of the body, see a0_focus_canonical).
set(strict_purpose_enum "enum[ \t\n]+class[ \t\n]+WpdAgentCapturePurpose[ \t\n]*[{][ \t\n]*pair,[ \t\n]*calibration_mat,[ \t\n]*calibration_drawing,[ \t\n]*calibration_decided,[ \t\n]*one_camera[ \t\n]*[}]")
set(strict_purpose_helpers ShouldComposeAtCapture ShouldMeasureTilt ShouldApplyVerifiedReview IsCalibrationCapture IsOneCameraCapture)
set(strict_purpose_pair_true [==[
    switch (purpose) {
    case WpdAgentCapturePurpose::pair: return true;
    case WpdAgentCapturePurpose::calibration_mat:
    case WpdAgentCapturePurpose::calibration_drawing:
    case WpdAgentCapturePurpose::calibration_decided:
    case WpdAgentCapturePurpose::one_camera: return false;
    }
    return false;
]==])
set(strict_purpose_body_ShouldComposeAtCapture "${strict_purpose_pair_true}")
set(strict_purpose_body_ShouldMeasureTilt "${strict_purpose_pair_true}")
set(strict_purpose_body_ShouldApplyVerifiedReview "${strict_purpose_pair_true}")
set(strict_purpose_body_IsCalibrationCapture [==[
    switch (purpose) {
    case WpdAgentCapturePurpose::pair:
    case WpdAgentCapturePurpose::one_camera: return false;
    case WpdAgentCapturePurpose::calibration_mat:
    case WpdAgentCapturePurpose::calibration_drawing:
    case WpdAgentCapturePurpose::calibration_decided: return true;
    }
    return true;
]==])
set(strict_purpose_body_IsOneCameraCapture [==[
    switch (purpose) {
    case WpdAgentCapturePurpose::one_camera: return true;
    case WpdAgentCapturePurpose::pair:
    case WpdAgentCapturePurpose::calibration_mat:
    case WpdAgentCapturePurpose::calibration_drawing:
    case WpdAgentCapturePurpose::calibration_decided: return false;
    }
    return false;
]==])

# The two places where the engine of one body reads `present` (#460): the skip of a body that is not present and not the target (its block ends in
# `continue`), and the refusal of a target that is not present (its block ends in `return finished()`). Neither block calls a step.
set(strict_skip_regex "if[ \t\n]*[(][ \t\n]*![ \t\n]*present[[]static_cast<std::size_t>[(]i[)][]][ \t\n]*&&[ \t\n]*i[ \t\n]*![=][ \t\n]*target[ \t\n]*[)][ \t\n]*[{][^}]*continue[^}]*[}]")
set(strict_target_absent_regex "if[ \t\n]*[(][ \t\n]*![ \t\n]*present[[]static_cast<std::size_t>[(]target[)][]][ \t\n]*[)][ \t\n]*[{][^}]*return[ \t\n]+finished[(][)][^}]*[}]")
set(strict_step_call_regex "steps[.](preflight|prepare|shutter|collect|close|rescue)[ \t\n]*[(]")
# The same two places in the one-camera function (its admission of a target that is not present) and the three that carry the present bodies.
set(strict_one_absent_regex "![ \t\n]*request[.]present[[]static_cast<std::size_t>[(]target[)][]][ \t\n]*[)][ \t\n]*[{][^;]*[;][ \t\n]*return[ \t\n]+completion[ \t\n]*[;]")
set(strict_one_marked_regex "if[ \t\n]*[(][ \t\n]*request[.]present[[]i[]][ \t\n]*[)][ \t\n]*marked[.]push_back[(]aliases[[]i[]][)]")
set(strict_one_facts_regex "if[ \t\n]*[(][ \t\n]*request[.]present[[]i[]][ \t\n]*[)][ \t\n]*facts[.]push_back[(]pair[.]holds[[]i[]][)]")
set(strict_one_runner_tail_regex "[}][ \t\n]*,[ \t\n]*[{][}][ \t\n]*,[ \t\n]*marked[ \t\n]*,[ \t\n]*nothing_sent[ \t\n]*,[ \t\n]*[&]quiet_kept[ \t\n]*[)]")

# The words that the one-camera function must not hold: the compose, the seam view, the tilt, the review, the pair's runner and engine.
set(strict_one_forbidden Compose AddComposite MakeSeamView MatTiltSourcesOf verified_review ApplyVerifiedReview ShouldComposeAtCapture
    ShouldMeasureTilt ShouldApplyVerifiedReview CapturePair CaptureStillPairShutterFirstOnce)
# The words that the pair function must not hold: the one-camera function, its engine and its mark.
set(strict_pair_forbidden CaptureOne CaptureStillOneShutterOnce WriteOneCameraRecord RunWpdAgentStillCaptureOne)
# The main names none of the words of the one-camera shot.
set(strict_main_regex "one_camera|OneCamera|OneShutter|StillCaptureOne|CaptureOne|one-camera")
# The answer writer of the one-camera screen holds no word of a camera, a send or a capture.
set(strict_one_writer_forbidden Compose Seam Tilt SendCommand Admit ProductLive RunHeldPairCapture CaptureStill RecordRun CoInitialize PortableDevice)

# Violations of the preprocessed main unit (the text of every repository section of it).
function(a0_strict_one_camera_agent agent out)
    set(violations "")
    # The shared hold runner: its definition and the two callers (the pair and the one-camera function). A third caller is a third way to shoot.
    a0_count("${agent}" "RunHeldPairCapture[ \t\n]*[(]" held_named)
    a0_count("${agent}" "=[ \t\n]*RunHeldPairCapture[ \t\n]*[(]" held_called)
    if(NOT held_named EQUAL 3 OR NOT held_called EQUAL 2)
        list(APPEND violations "OC-1: the hold runner RunHeldPairCapture is called ${held_called} times and written ${held_named} times (2 calls and its definition make 3)")
    endif()
    # The engines and the transaction: each engine is defined once and called once, the transaction is defined once and called by the pair and the one body.
    a0_count("${agent}" "CaptureStillOneShutterOnce[ \t\n]*[(]" one_engine)
    a0_count("${agent}" "CaptureStillPairShutterFirstOnce[ \t\n]*[(]" pair_engine)
    a0_count("${agent}" "CaptureStillTransaction[ \t\n]*[(]" transactions)
    if(NOT one_engine EQUAL 2 OR NOT pair_engine EQUAL 2 OR NOT transactions EQUAL 3)
        list(APPEND violations "OC-1: the one-body engine stands ${one_engine} times, the pair engine ${pair_engine} times and the transaction ${transactions} times (2, 2 and 3)")
    endif()
    # The purposes: five, each of the five answers defined once, and no hand-written reading of "not pair" or of "one_camera".
    a0_count("${agent}" "${strict_purpose_enum}" purpose_enums)
    if(NOT purpose_enums EQUAL 1)
        list(APPEND violations "OC-9: the capture purposes are not the five known ones in their order (${purpose_enums} declarations)")
    endif()
    foreach(helper IN LISTS strict_purpose_helpers)
        a0_count("${agent}" "bool[ \t\n]+${helper}[ \t\n]*[(]WpdAgentCapturePurpose" helper_defined)
        if(NOT helper_defined EQUAL 1)
            list(APPEND violations "OC-9: the answer ${helper} is defined ${helper_defined} times (once)")
        endif()
    endforeach()
    a0_count("${agent}" "![=][ \t\n]*WpdAgentCapturePurpose::(pair|one_camera)" not_equal_before)
    a0_count("${agent}" "WpdAgentCapturePurpose::(pair|one_camera)[ \t\n]*![=]" not_equal_after)
    a0_count("${agent}" "[=][=][ \t\n]*WpdAgentCapturePurpose::one_camera" equal_one_before)
    a0_count("${agent}" "WpdAgentCapturePurpose::one_camera[ \t\n]*[=][=]" equal_one_after)
    math(EXPR by_hand "${not_equal_before}+${not_equal_after}+${equal_one_before}+${equal_one_after}")
    if(by_hand GREATER 0)
        list(APPEND violations "OC-9: ${by_hand} comparisons read 'not pair' or 'one_camera' by hand (ask IsCalibrationCapture or IsOneCameraCapture)")
    endif()
    # #426 (the capture with Live View open): a session that a Live worker lent is adopted in one place, the port maker of the product
    # still. The unit holds the definition of Adopt and that one call; a second call is a second way to send through a lent session.
    a0_count("${agent}" "${a0_name_boundary_start}Adopt[ \t\n]*[(]" adopt_named)
    a0_count("${agent}" "(->|[.])[ \t\n]*Adopt[ \t\n]*[(]" adopt_called)
    if(NOT adopt_named EQUAL 2 OR NOT adopt_called EQUAL 1)
        list(APPEND violations "LO-1: Adopt is called ${adopt_called} times and written ${adopt_named} times (1 call and its definition make 2)")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Violations of the files of the one-camera shot (each text has its comments removed).
function(a0_strict_one_camera_files cap pair product_still job main one out)
    set(violations "")
    a0_strict_body("${cap}" "${strict_one_head}" one_body)
    a0_strict_body("${cap}" "${strict_pair_head}" pair_body)
    a0_strict_body("${pair}" "${strict_engine_head}" engine_body)
    if("${one_body}" STREQUAL "" OR "${pair_body}" STREQUAL "" OR "${engine_body}" STREQUAL "")
        list(APPEND violations "OC-2: the one-camera function, the pair function or the one-body engine is not found: the checks of them may be blind")
        set(${out} "${violations}" PARENT_SCOPE)
        return()
    endif()

    # OC-2: what each of the two functions leaves out.
    foreach(word IN LISTS strict_one_forbidden)
        a0_count("${one_body}" "${word}" hits)
        if(hits GREATER 0)
            list(APPEND violations "OC-2: the one-camera function holds ${word}")
        endif()
    endforeach()
    a0_count("${one_body}" "RunWpdAgentStillCapture[ \t\n]*[(]" pair_runner)
    if(pair_runner GREATER 0)
        list(APPEND violations "OC-2: the one-camera function calls the pair's function RunWpdAgentStillCapture")
    endif()
    foreach(word IN LISTS strict_pair_forbidden)
        a0_count("${pair_body}" "${word}" hits)
        if(hits GREATER 0)
            list(APPEND violations "OC-2: the pair function holds ${word}")
        endif()
    endforeach()

    # OC-3: the engine of one body gives every step the target and no other body. The preflight reads both bodies by its loop variable.
    a0_count("${engine_body}" "steps[.](prepare|shutter|collect|close|rescue)[ \t\n]*[(]" step_calls)
    a0_count("${engine_body}" "steps[.](prepare|shutter|collect|close|rescue)[ \t\n]*[(][ \t\n]*target[ \t\n]*[,)]" target_calls)
    a0_count("${engine_body}" "steps[.]preflight[ \t\n]*[(][ \t\n]*i[ \t\n]*," preflight_calls)
    if(NOT step_calls EQUAL 5 OR NOT target_calls EQUAL step_calls OR NOT preflight_calls EQUAL 1)
        list(APPEND violations "OC-3: the one-body engine calls ${step_calls} steps and ${target_calls} of them with the target (5 and all) and ${preflight_calls} preflight loops (1)")
    endif()

    # OC-4: the check before the first shutter (the registration and the settings write hold) is tied to "no shutter was sent yet" and to
    # nothing about which body it is. The approval record is not read in the shutter step: it is not a reason to stop (#458).
    a0_strict_body("${cap}" "${strict_shutter_head}" shutter_body)
    if("${shutter_body}" STREQUAL "")
        list(APPEND violations "OC-4: the shutter step of the transaction is not found")
    else()
        a0_count("${shutter_body}" "shutter_checked" checked_words)
        a0_count("${shutter_body}" "same_registration[ \t\n]*[(]" registration_checks)
        a0_count("${shutter_body}" "approved[ \t\n]*[(]" approval_checks)
        a0_count("${shutter_body}" "(^|[^A-Za-z0-9_])i[ \t\n]*(==|!=|<=|>=|<|>)" index_before)
        a0_count("${shutter_body}" "(==|!=|<=|>=|<|>)[ \t\n]*i([^A-Za-z0-9_]|$)" index_after)
        if(NOT checked_words EQUAL 2 OR NOT registration_checks EQUAL 1)
            list(APPEND violations "OC-4: the check before the first shutter is not the one check behind the flag shutter_checked (${checked_words} flag words, ${registration_checks} checks)")
        endif()
        if(approval_checks GREATER 0)
            list(APPEND violations "OC-4: the shutter step reads the approval record (${approval_checks} times): the approval never stops a shutter")
        endif()
        if(index_before GREATER 0 OR index_after GREATER 0)
            list(APPEND violations "OC-4: the check before the first shutter is tied to the index of the body")
        endif()
    endif()
    a0_count("${cap}" "bool[ \t\n]+shutter_checked[ \t\n]*=[ \t\n]*false[ \t\n]*;" checked_declared)
    if(NOT checked_declared EQUAL 1)
        list(APPEND violations "OC-4: the flag shutter_checked is declared ${checked_declared} times (once)")
    endif()

    # OC-5: the main names no word of the one-camera shot (the command and the answer pass through the session and the dispatcher).
    a0_count("${main}" "${strict_main_regex}" main_hits)
    if(main_hits GREATER 0)
        list(APPEND violations "OC-5: the main names ${main_hits} words of the one-camera shot")
    endif()

    # OC-6: the mark of the run is written before the runner, a mark that cannot be written ends the function, and the capture is called once.
    a0_position("${one_body}" "WriteOneCameraRecord[ \t\n]*[(]" at_mark)
    a0_position("${one_body}" "RunHeldPairCapture[ \t\n]*[(]" at_runner)
    a0_position("${one_body}" "(^|[^A-Za-z0-9_])CaptureOne[ \t\n]*[(]" at_capture)
    a0_count("${one_body}" "WriteOneCameraRecord[ \t\n]*[(]" marks)
    a0_count("${one_body}" "RunHeldPairCapture[ \t\n]*[(]" runners)
    a0_count("${one_body}" "(^|[^A-Za-z0-9_])CaptureOne[ \t\n]*[(]" captures)
    a0_count("${one_body}" "if[ \t\n]*[(][ \t\n]*![ \t\n]*WriteOneCameraRecord[ \t\n]*[(][^)]*[)][ \t\n]*[)]" mark_guards)
    if(NOT marks EQUAL 1 OR NOT runners EQUAL 1 OR NOT captures EQUAL 1 OR NOT mark_guards EQUAL 1
            OR at_mark LESS 0 OR NOT at_mark LESS at_runner OR NOT at_runner LESS at_capture)
        list(APPEND violations "OC-6: the mark of the run is not written once, behind its own guard, before the runner that calls the capture once")
    else()
        math(EXPR between_length "${at_runner}-${at_mark}")
        string(SUBSTRING "${one_body}" ${at_mark} ${between_length} between_mark_and_runner)
        if(NOT "${between_mark_and_runner}" MATCHES "return[ \t\n]+completion[ \t\n]*;")
            list(APPEND violations "OC-6: a mark that cannot be written does not end the function before the runner")
        endif()
    endif()

    # OC-7: the admission of each function names its purpose, and the product still picks the function by the purpose.
    a0_count("${one_body}" "![ \t\n]*IsOneCameraCapture[ \t\n]*[(][ \t\n]*request[.]purpose[ \t\n]*[)]" one_admission)
    a0_count("${one_body}" "![ \t\n]*valid_target" one_target_admission)
    a0_count("${pair_body}" "(^|[^!])IsOneCameraCapture[ \t\n]*[(][ \t\n]*request[.]purpose[ \t\n]*[)]" pair_admission)
    a0_count("${pair_body}" "request[.]one_camera_target[ \t\n]*!=[ \t\n]*-1" pair_target_admission)
    if(NOT one_admission EQUAL 1 OR one_target_admission LESS 1 OR NOT pair_admission EQUAL 1 OR NOT pair_target_admission EQUAL 1)
        list(APPEND violations "OC-7: the first admission of the one-camera function or of the pair function does not name its purpose and target")
    endif()
    a0_count("${product_still}" "IsOneCameraCapture[ \t\n]*[(][ \t\n]*request[.]purpose[ \t\n]*[)][ \t\n]*[?][ \t\n]*RunWpdAgentStillCaptureOne[ \t\n]*[(][^:]*:[ \t\n]*RunWpdAgentStillCapture[ \t\n]*[(]" picks)
    a0_count("${product_still}" "RunWpdAgentStillCaptureOne[ \t\n]*[(]" one_calls)
    a0_count("${product_still}" "RunWpdAgentStillCapture[ \t\n]*[(]" pair_calls)
    a0_count("${product_still}" "AddUnenteredPressRow[ \t\n]*[(]completion,[ \t\n]*unentered,[ \t\n]*![ \t\n]*IsOneCameraCapture[ \t\n]*[(][ \t\n]*request[.]purpose[ \t\n]*[)][ \t\n]*[)]" unentered_rows)
    if(NOT picks EQUAL 1 OR NOT one_calls EQUAL 1 OR NOT pair_calls EQUAL 1 OR NOT unentered_rows EQUAL 1)
        list(APPEND violations "OC-7: the product still does not pick the pair or the one-camera function once by the purpose (${picks} picks, ${one_calls} and ${pair_calls} calls)")
    endif()

    # OC-9: the five purposes, in this order, and the five answers fixed whole.
    a0_count("${job}" "${strict_purpose_enum}" job_enums)
    if(NOT job_enums EQUAL 1)
        list(APPEND violations "OC-9: the capture header does not declare the five purposes once, in their order")
    endif()
    a0_count("${job}" "default[ \t\n]*:" job_defaults)
    if(job_defaults GREATER 0)
        list(APPEND violations "OC-9: the capture header has a default label: an answer about a purpose must name every purpose")
    endif()
    foreach(helper IN LISTS strict_purpose_helpers)
        a0_strict_body("${job}" "constexpr[ \t\n]+bool[ \t\n]+${helper}[ \t\n]*[(]WpdAgentCapturePurpose[ \t\n]+purpose[ \t\n]*[)][ \t\n]*[{]" helper_body)
        a0_focus_canonical("${helper_body}" helper_seen)
        a0_focus_canonical("${strict_purpose_body_${helper}}" helper_wanted)
        if("${helper_body}" STREQUAL "" OR NOT "${helper_seen}" STREQUAL "${helper_wanted}")
            list(APPEND violations "OC-9: the answer ${helper} is not the fixed switch of five purposes")
        endif()
    endforeach()

    # OC-10: the answer writer of the one-camera screen.
    a0_count("${one}" "#[ \t]*include[ \t]*\"" quoted_includes)
    a0_count("${one}" "#[ \t]*include[ \t]*\"a0/phase0/experimental/wpd_camera_agent_protocol_v3[.]hpp\"" protocol_includes)
    string(REGEX REPLACE "#[ \t]*include[ \t]*<(cstddef|string|string_view|unordered_set|vector)>" "" one_rest "${one}")
    if(NOT quoted_includes EQUAL 1 OR NOT protocol_includes EQUAL 1 OR "${one_rest}" MATCHES "#[ \t]*include[ \t]*<" OR "${one}" MATCHES "#[ \t]*if")
        list(APPEND violations "OC-10: the answer writer of the one-camera screen reads more than the protocol header and the listed standard headers, or has an #if")
    endif()
    foreach(word IN LISTS strict_one_writer_forbidden)
        a0_count("${one}" "${word}" hits)
        if(hits GREATER 0)
            list(APPEND violations "OC-10: the answer writer of the one-camera screen holds ${word}")
        endif()
    endforeach()

    # OC-11: the engine of one body reads `present` in two places only. It skips a body that is not present and is not the target (the block ends
    # in `continue` and calls no step), and it ends before any step when the target is not present. The skip stands before the preflight call,
    # the refusal before every step, and the word `present` is indexed exactly twice in the body: "not present" is never worked out from what a
    # step answered.
    a0_count("${engine_body}" "${strict_skip_regex}" skip_blocks)
    a0_count("${engine_body}" "${strict_target_absent_regex}" target_absent_blocks)
    a0_count("${engine_body}" "(^|[^A-Za-z0-9_])present[ \t\n]*[[]" present_reads)
    a0_position("${engine_body}" "${strict_skip_regex}" at_skip)
    a0_position("${engine_body}" "${strict_target_absent_regex}" at_target_absent)
    a0_position("${engine_body}" "steps[.]preflight[ \t\n]*[(]" at_preflight)
    a0_position("${engine_body}" "${strict_step_call_regex}" at_first_step)
    string(REGEX MATCH "${strict_skip_regex}" skip_block "${engine_body}")
    string(REGEX MATCH "${strict_target_absent_regex}" target_absent_block "${engine_body}")
    if(NOT skip_blocks EQUAL 1 OR NOT target_absent_blocks EQUAL 1 OR NOT present_reads EQUAL 2 OR at_skip LESS 0 OR at_target_absent LESS 0
            OR at_preflight LESS 0 OR at_first_step LESS 0 OR NOT at_skip LESS at_preflight OR NOT at_target_absent LESS at_first_step
            OR "${skip_block}" MATCHES "steps" OR "${target_absent_block}" MATCHES "steps")
        list(APPEND violations "OC-11: the one-body engine does not read present in exactly the skip of an absent other body and the refusal of an absent target (${skip_blocks} skips, ${target_absent_blocks} refusals, ${present_reads} reads)")
    endif()

    # OC-12: the one-camera function refuses a target that is not present before the run folder and the mark of the run, marks the present bodies
    # only (the same filter makes the facts it returns), and hands the marked bodies to the hold runner as its last argument. The pair function
    # holds no `present` and no list of marked bodies. The transaction hands `present` to the one-body engine alone and the pair engine gets none.
    # The product still copies `present` from the frozen view only (one place), refuses a pair that lacks a body, and refuses to open a body that
    # was not present before the port is opened.
    a0_count("${one_body}" "${strict_one_absent_regex}" one_absent_admissions)
    a0_position("${one_body}" "${strict_one_absent_regex}" at_one_absent)
    a0_position("${one_body}" "RecordRun::CreateExclusive[ \t\n]*[(]" at_one_run)
    a0_position("${one_body}" "WriteOneCameraRecord[ \t\n]*[(]" at_one_mark)
    a0_count("${one_body}" "${strict_one_marked_regex}" one_marked)
    a0_count("${one_body}" "${strict_one_facts_regex}" one_facts)
    a0_count("${one_body}" "${strict_one_runner_tail_regex}" one_runner_tails)
    a0_count("${one_body}" "request[.]present" one_present_words)
    if(NOT one_absent_admissions EQUAL 1 OR at_one_absent LESS 0 OR at_one_run LESS 0 OR at_one_mark LESS 0 OR NOT at_one_absent LESS at_one_run
            OR NOT at_one_absent LESS at_one_mark OR NOT one_marked EQUAL 1 OR NOT one_facts EQUAL 1 OR NOT one_runner_tails EQUAL 1
            OR NOT one_present_words EQUAL 4)
        list(APPEND violations "OC-12: the one-camera function does not refuse an absent target first, or does not mark and report the present bodies only (${one_absent_admissions} refusals, ${one_marked} marks, ${one_facts} fact filters, ${one_runner_tails} runner tails, ${one_present_words} reads)")
    endif()
    a0_count("${pair_body}" "(^|[^A-Za-z0-9_])present([^A-Za-z0-9_]|$)" pair_present_words)
    a0_count("${pair_body}" "(^|[^A-Za-z0-9_])marked([^A-Za-z0-9_]|$)" pair_marked_words)
    if(pair_present_words GREATER 0 OR pair_marked_words GREATER 0)
        list(APPEND violations "OC-12: the pair function holds present or a list of marked bodies")
    endif()
    a0_count("${cap}" "CaptureStillOneShutterOnce[ \t\n]*[(]steps,[ \t\n]*one_target,[ \t\n]*admission,[ \t\n]*request[.]deadline,[ \t\n]*request[.]present[)]" one_engine_calls)
    a0_count("${cap}" "CaptureStillPairShutterFirstOnce[ \t\n]*[(]steps,[ \t\n]*admission,[ \t\n]*request[.]deadline[)]" pair_engine_calls)
    # The capture header assigns no `present` of a request. Its one assignment to a member of that name is the answer of the seam view
    # (`answer.present = true;`, #418), which is not the bodies that were found: it is counted apart, and anything else is a violation.
    a0_count("${cap}" "[.]present[ \t\n]*=[^=]" cap_present_all_assignments)
    a0_count("${cap}" "answer[.]present[ \t\n]*=[ \t\n]*true[ \t\n]*;" cap_answer_present_assignments)
    math(EXPR cap_present_assignments "${cap_present_all_assignments} - ${cap_answer_present_assignments}")
    if(NOT one_engine_calls EQUAL 1 OR NOT pair_engine_calls EQUAL 1 OR cap_present_assignments GREATER 0 OR cap_answer_present_assignments GREATER 1)
        list(APPEND violations "OC-12: the transaction does not hand present to the one-body engine alone, or the capture header assigns present (${one_engine_calls} one-body calls, ${pair_engine_calls} pair calls, ${cap_present_assignments} assignments)")
    endif()
    a0_count("${product_still}" "request[.]present[ \t\n]*=[ \t\n]*view->present[ \t\n]*[;]" still_present_copies)
    a0_count("${product_still}" "[.]present[ \t\n]*=[^=]" still_present_assignments)
    a0_count("${product_still}" "![ \t\n]*IsOneCameraCapture[ \t\n]*[(]purpose[)][ \t\n]*&&[ \t\n]*![ \t\n]*[(]view->present[[]0[]][ \t\n]*&&[ \t\n]*view->present[[]1[]][)]" still_pair_guards)
    a0_position("${product_still}" "if[ \t\n]*[(][ \t\n]*![ \t\n]*request[.]present[[]index[]][ \t\n]*[)][ \t\n]*throw" at_open_guard)
    a0_position("${product_still}" "port->Open[ \t\n]*[(]" at_port_open)
    if(NOT still_present_copies EQUAL 1 OR NOT still_present_assignments EQUAL 1 OR NOT still_pair_guards EQUAL 1 OR at_open_guard LESS 0
            OR at_port_open LESS 0 OR NOT at_open_guard LESS at_port_open)
        list(APPEND violations "OC-12: the product still does not take present from the frozen view alone, does not refuse a pair that lacks a body, or can open a body that was not present (${still_present_copies} copies, ${still_present_assignments} assignments, ${still_pair_guards} pair guards)")
    endif()
    # #426 (the capture with Live View open): a body is sent to through a session that its Live worker lent (port->Adopt) or through a
    # session opened here (port->Open). Each stands once in the file, both in the one function that makes the port (io.open), and the
    # refusal of a body that was not present stands before both there: such a body is neither opened nor adopted. Adopt is written twice
    # in the file, its definition and that call, so that no call of it goes through another name.
    a0_count("${product_still}" "port->Open[ \t\n]*[(]" still_port_opens)
    a0_count("${product_still}" "port->Adopt[ \t\n]*[(]" still_port_adopts)
    a0_count("${product_still}" "${a0_name_boundary_start}Adopt[ \t\n]*[(]" still_adopt_named)
    a0_strict_body("${product_still}" "io[.]open[ \t\n]*=[ \t\n]*[[]&[]][ \t\n]*[(][^(){}]*[)][ \t\n]*[{]" still_open_body)
    a0_position("${still_open_body}" "if[ \t\n]*[(][ \t\n]*![ \t\n]*request[.]present[[]index[]][ \t\n]*[)][ \t\n]*throw" at_body_guard)
    a0_position("${still_open_body}" "port->Open[ \t\n]*[(]" at_body_open)
    a0_position("${still_open_body}" "port->Adopt[ \t\n]*[(]" at_body_adopt)
    if(NOT still_port_opens EQUAL 1 OR NOT still_port_adopts EQUAL 1 OR NOT still_adopt_named EQUAL 2
            OR at_body_guard LESS 0 OR at_body_open LESS 0 OR at_body_adopt LESS 0
            OR NOT at_body_guard LESS at_body_open OR NOT at_body_guard LESS at_body_adopt)
        list(APPEND violations "OC-12: the product still can open or adopt the session of a body that was not present, or opens or adopts in a second place (${still_port_opens} opens, ${still_port_adopts} adopts, Adopt written ${still_adopt_named} times: its definition and its one call make 2)")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# --- the AF frame in a build without it -------------------------------------------------------------------------------------------------

# The names that the AF frame's own headers define. In a build without the AF frame they stand in no text of the Agent. The names of the work that
# is added later (the entrances of the session and of the dispatcher) are added to this list when they stand in the sources.
set(strict_af_names RunLiveAfArea BuildLiveAfAreaRequest ReserveProductLiveAfAreaOn ReserveProductLiveAfArea InstallProductLiveAfArea
    DescribeProductLiveAfArea ViewProductLiveAfArea VisitProductLiveAfAreaCamera ProductLiveAfAreaWorker LiveAfHooks
    LiveAfPointFromJpegPixel AfAreaDrive
    BuildProductLiveAfAreaMarksAnswer ProductLiveAfAreaMarksOf ProductLiveAfAreaFocusMarkOf BuildWpdAgentV3AfAreaMarksResponse
    CheckWpdAgentV3AfAreaMarks WpdAgentV3AfAreaMarksCamera WpdAgentV3AfAreaMarks)
# The marks of the AF frames (afAreaMarks): the names above are the product side and the writer of the answer, read by the Agent in the builds with the
# move of the AF frame only (the reader of the answers, which holds the same names for the client, is forbidden to the Agent). The protocol, the
# session and the dispatcher carry AfAreaMarks, af_area_marks_answer and SupportsAfAreaMarks in every build: those are no name of this list, and the
# one assignment of the boundary is counted in a0_strict_af_names.
# The names that the focus turn's header carries for the AF frame: they stand where the focus turn is read (the focus build) and nowhere else.
set(strict_af_turn_names ReserveAfArea RunAfAreaReservation ArmedAfArea ProductLiveAfAreaSpot ProductLiveAfAreaEnd AfAreaRefused
    FollowAfAreaWithFocus ProductLiveAfAreaFollow af_then_focus_ follow_deadline_ kProductLiveAfAreaFollowWindow)
# The names of the merged picture (#442, LIVE_AF_AREA_JOINED_ENABLED): the families of the session that reserves, the writer of its answer and the
# pure geometry's caller. They stand in no text of a build without that option, the build with the move of the AF frame alone included. The bare
# word AfAreaJoined is not one of them: the protocol, the session and the dispatcher carry it in every build.
set(strict_joined_names ProductLiveAfAreaJoined WpdAgentV3AfAreaJoined WpdAgentV3AfClick wpd_agent_v3_af_area_joined_detail)
# The names of the second press of a double click on the merged picture. It was withdrawn (#444) and removed (#456), with its build option: no
# build holds any of these names (the chain flag and its deadline, the function that raised them, its time, its entrance, its press and its
# boundary), and none is even declared.
set(strict_follow_names AfAreaJoinedFollow FollowProductLiveAfAreaJoined FollowAfAreaWithFocus ProductLiveAfAreaFollow af_then_focus_ follow_deadline_
    kProductLiveAfAreaFollowWindow FocusAfterJoinedMove af_area_follow_press)

# Violations of one text: none of the names of the AF frame's own headers.
function(a0_strict_af_names text label out)
    set(violations "")
    foreach(name IN LISTS strict_af_names)
        a0_count("${text}" "${a0_name_boundary_start}${name}${a0_name_boundary_end}" hits)
        if(hits GREATER 0)
            list(APPEND violations "AF-1: ${label} holds ${name} (${hits} times): this build has no AF frame")
        endif()
    endforeach()
    a0_count("${text}" "af_area_marks_answer[ \t\n]*=[^=]" marks_assigned)
    if(marks_assigned GREATER 0)
        list(APPEND violations "AF-1: ${label} assigns af_area_marks_answer (${marks_assigned} times): this build has no AF frame")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Violations of one text that reads the gate: the gate's AdmitAfArea is a declaration once, and the turn's names are declarations only where the focus turn is read.
function(a0_strict_af_declarations text with_focus_turn label out)
    set(violations "")
    set(turn_expected 0)
    if(with_focus_turn)
        set(turn_expected 1)
    endif()
    a0_count("${text}" "${a0_name_boundary_start}AdmitAfArea${a0_name_boundary_end}" admit_named)
    a0_count("${text}" "bool[ \t\n]+AdmitAfArea[ \t\n]*[(][^;{}]*[)][ \t\n]*;" admit_declared)
    if(NOT admit_named EQUAL 1 OR NOT admit_declared EQUAL 1)
        list(APPEND violations "AF-2: ${label} names AdmitAfArea ${admit_named} times and declares it ${admit_declared} times (once, as a declaration only)")
    endif()
    a0_count("${text}" "${a0_name_boundary_start}ReserveAfArea${a0_name_boundary_end}" reserve_named)
    a0_count("${text}" "bool[ \t\n]+ReserveAfArea[ \t\n]*[(][^;{}]*[)][ \t\n]*;" reserve_declared)
    if(NOT reserve_named EQUAL ${turn_expected} OR NOT reserve_declared EQUAL ${turn_expected})
        list(APPEND violations "AF-2: ${label} names ReserveAfArea ${reserve_named} times and declares it ${reserve_declared} times (${turn_expected} each, as a declaration only)")
    endif()
    a0_count("${text}" "${a0_name_boundary_start}RunAfAreaReservation${a0_name_boundary_end}" run_named)
    a0_count("${text}" "RunAfAreaReservation[ \t\n]*[(][^;{}]*[)][ \t\n]*;" run_declared)
    if(NOT run_named EQUAL ${turn_expected} OR NOT run_declared EQUAL ${turn_expected})
        list(APPEND violations "AF-2: ${label} names RunAfAreaReservation ${run_named} times and declares it ${run_declared} times (${turn_expected} each, as a declaration only)")
    endif()
    # The second press of the double click on the merged picture (#442) was removed (#456): it is not declared with the focus turn either.
    a0_count("${text}" "${a0_name_boundary_start}FollowAfAreaWithFocus${a0_name_boundary_end}" follow_named)
    a0_count("${text}" "ProductLiveAfAreaFollow[ \t\n]+FollowAfAreaWithFocus[ \t\n]*[(][^;{}]*[)][ \t\n]*;" follow_declared)
    if(NOT follow_named EQUAL 0 OR NOT follow_declared EQUAL 0)
        list(APPEND violations "AF-2: ${label} names FollowAfAreaWithFocus ${follow_named} times and declares it ${follow_declared} times (0 each: the second press was removed)")
    endif()
    # The worker's step between frames is only asked for (worker.AfAreaBetweenFrames), never defined or declared here.
    a0_count("${text}" "(^|[^.A-Za-z0-9_])AfAreaBetweenFrames" between_defined)
    if(between_defined GREATER 0)
        list(APPEND violations "AF-2: ${label} defines or declares AfAreaBetweenFrames (${between_defined} times): it may only be asked of the worker")
    endif()
    if(NOT with_focus_turn)
        foreach(name IN LISTS strict_af_turn_names)
            a0_count("${text}" "${a0_name_boundary_start}${name}${a0_name_boundary_end}" hits)
            if(hits GREATER 0)
                list(APPEND violations "AF-2: ${label} holds ${name} (${hits} times): the focus turn is not read in this build")
            endif()
        endforeach()
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Violations of the sections of a unit: no file of the AF frame's own headers is read.
function(a0_strict_af_sections prefix label out)
    set(violations "")
    if(${prefix}_COUNT GREATER 0)
        foreach(i RANGE 1 ${${prefix}_COUNT})
            if("${${prefix}_PATH_${i}}" MATCHES "/live_af_area[a-z_]*[.]hpp$|/wpd_product_live_af_area[a-z_]*[.]hpp$|/wpd_camera_agent_v3_af_area[a-z_]*[.]hpp$|/agent_live_focus/on_af[a-z_]*/")
                list(APPEND violations "AF-1: ${label} reads ${${prefix}_PATH_${i}}: this build has no AF frame")
            endif()
        endforeach()
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Violations of one text in a build without the merged picture (#442): none of the names of the session that reserves and of the writer of its answer.
function(a0_strict_joined_names text label out)
    set(violations "")
    foreach(name IN LISTS strict_joined_names)
        a0_count("${text}" "${name}" hits)
        if(hits GREATER 0)
            list(APPEND violations "AF-3: ${label} holds ${name} (${hits} times): this build has no move on the merged picture")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Violations of the sections of a unit in a build without the merged picture: none of its files and none of its focus folders is read.
function(a0_strict_joined_sections prefix label out)
    set(violations "")
    if(${prefix}_COUNT GREATER 0)
        foreach(i RANGE 1 ${${prefix}_COUNT})
            if("${${prefix}_PATH_${i}}" MATCHES "/wpd_product_live_af_area_joined_session[.]hpp$|/wpd_product_live_af_area_follow[.]hpp$|/wpd_camera_agent_v3_af_area_joined[.]hpp$|/agent_live_focus/on_af_joined")
                list(APPEND violations "AF-3: ${label} reads ${${prefix}_PATH_${i}}: this build has no move on the merged picture")
            endif()
        endforeach()
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Violations of one text, in every build: the second press (#442, removed in #456) is neither defined nor called, the chain flag is never raised, the
# deadline of the chain is never set, and none of the names of the second press stands.
function(a0_strict_chain_names text label out)
    set(violations "")
    a0_count("${text}" "ProductLiveFocusTurn::FollowAfAreaWithFocus[ \t\n]*[(]" defined)
    if(defined GREATER 0)
        list(APPEND violations "AF-4: ${label} defines FollowAfAreaWithFocus (${defined} times): this build has no second press")
    endif()
    a0_count("${text}" "[.>]FollowAfAreaWithFocus[ \t\n]*[(]" called)
    if(called GREATER 0)
        list(APPEND violations "AF-4: ${label} calls FollowAfAreaWithFocus (${called} times): this build has no second press")
    endif()
    a0_count("${text}" "af_then_focus_[ \t\n]*=[ \t\n]*true" raised)
    if(raised GREATER 0)
        list(APPEND violations "AF-4: ${label} raises af_then_focus_ (${raised} times): this build has no second press")
    endif()
    a0_count("${text}" "follow_deadline_[ \t\n]*=[^=]" deadline_set)
    if(deadline_set GREATER 0)
        list(APPEND violations "AF-4: ${label} sets follow_deadline_ (${deadline_set} times): this build has no second press")
    endif()
    foreach(name IN LISTS strict_follow_names)
        a0_count("${text}" "${name}" hits)
        if(hits GREATER 0)
            list(APPEND violations "AF-4: ${label} holds ${name} (${hits} times): this build has no second press")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Violations of the sections of a unit in every build: the removed follow file and the removed focus folder are not read.
function(a0_strict_chain_sections prefix label out)
    set(violations "")
    if(${prefix}_COUNT GREATER 0)
        foreach(i RANGE 1 ${${prefix}_COUNT})
            if("${${prefix}_PATH_${i}}" MATCHES "/wpd_product_live_af_area_follow[.]hpp$|/agent_live_focus/on_af_joined_focus/")
                list(APPEND violations "AF-4: ${label} reads ${${prefix}_PATH_${i}}: this build has no second press")
            endif()
        endforeach()
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# --- the real files and texts ------------------------------------------------------------------------------------------------------------

a0_strict_read("${strict_cap_file}" strict_cap)
a0_strict_read("${strict_pair_file}" strict_pair)
a0_strict_read("${strict_product_still_file}" strict_product_still)
a0_strict_read("${strict_job_file}" strict_job)
a0_strict_read("${strict_main_file}" strict_main)
a0_strict_read("${strict_one_file}" strict_one)

a0_strict_one_camera_agent("${agent_all}" strict_agent_violations)
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_file_violations)
foreach(violation IN LISTS strict_agent_violations strict_file_violations)
    list(APPEND failures "[strict one camera] ${violation}")
endforeach()

set(strict_focus_turn FALSE)
if(LIVE_FOCUS_ENABLED)
    set(strict_focus_turn TRUE)
endif()
# In the build with the move of the AF frame (LIVE_AF_AREA_ENABLED) its names, declarations and headers are the build's own: these three checks read
# a build without it and are not run there (the source check reads that build's two functions and its camera instead). The copies below that
# exercise the checks on texts made here are run in every build.
if(NOT LIVE_AF_AREA_ENABLED)
    a0_strict_af_names("${agent_all}" "the main unit" strict_af_main_names)
    a0_strict_af_names("${product_all}" "the product path" strict_af_product_names)
    a0_strict_af_declarations("${agent_all}" ${strict_focus_turn} "the main unit" strict_af_main_declarations)
    a0_strict_af_declarations("${product_all}" ${strict_focus_turn} "the product path" strict_af_product_declarations)
    a0_strict_af_sections(agent "the main unit" strict_af_main_sections)
    a0_strict_af_sections(product "the product path" strict_af_product_sections)
    foreach(violation IN LISTS strict_af_main_names strict_af_product_names strict_af_main_declarations strict_af_product_declarations
            strict_af_main_sections strict_af_product_sections)
        list(APPEND failures "[strict AF frame] ${violation}")
    endforeach()
    foreach(strict_unit RANGE 1 ${unit_total})
        a0_strict_af_names("${unit_${strict_unit}_all}" "the unit ${strict_unit}" strict_af_unit_names)
        a0_strict_af_sections(unit_${strict_unit} "the unit ${strict_unit}" strict_af_unit_sections)
        foreach(violation IN LISTS strict_af_unit_names strict_af_unit_sections)
            list(APPEND failures "[strict AF frame] ${violation}")
        endforeach()
    endforeach()
endif()
# The merged picture (#442): a build without the option holds none of the names, reads none of the files and none of the focus folders of it.
# These run in every build that lacks the option, the build with the move of the AF frame alone included (the source check reads the build
# that has it). Its removed second press is checked below, in every build.
if(NOT LIVE_AF_AREA_JOINED_ENABLED)
    a0_strict_joined_names("${agent_all}" "the main unit" strict_joined_main_names)
    a0_strict_joined_names("${product_all}" "the product path" strict_joined_product_names)
    a0_strict_joined_sections(agent "the main unit" strict_joined_main_sections)
    a0_strict_joined_sections(product "the product path" strict_joined_product_sections)
    foreach(violation IN LISTS strict_joined_main_names strict_joined_product_names strict_joined_main_sections strict_joined_product_sections)
        list(APPEND failures "[strict merged picture] ${violation}")
    endforeach()
    foreach(strict_unit RANGE 1 ${unit_total})
        a0_strict_joined_names("${unit_${strict_unit}_all}" "the unit ${strict_unit}" strict_joined_unit_names)
        a0_strict_joined_sections(unit_${strict_unit} "the unit ${strict_unit}" strict_joined_unit_sections)
        foreach(violation IN LISTS strict_joined_unit_names strict_joined_unit_sections)
            list(APPEND failures "[strict merged picture] ${violation}")
        endforeach()
    endforeach()
endif()
a0_strict_chain_names("${agent_all}" "the main unit" strict_chain_main_names)
a0_strict_chain_names("${product_all}" "the product path" strict_chain_product_names)
a0_strict_chain_sections(agent "the main unit" strict_chain_main_sections)
a0_strict_chain_sections(product "the product path" strict_chain_product_sections)
foreach(violation IN LISTS strict_chain_main_names strict_chain_product_names strict_chain_main_sections strict_chain_product_sections)
    list(APPEND failures "[strict second press] ${violation}")
endforeach()
foreach(strict_unit RANGE 1 ${unit_total})
    a0_strict_chain_names("${unit_${strict_unit}_all}" "the unit ${strict_unit}" strict_chain_unit_names)
    a0_strict_chain_sections(unit_${strict_unit} "the unit ${strict_unit}" strict_chain_unit_sections)
    foreach(violation IN LISTS strict_chain_unit_names strict_chain_unit_sections)
        list(APPEND failures "[strict second press] ${violation}")
    endforeach()
endforeach()

# --- blindness: every check refuses a copy with one change made on purpose --------------------------------------------------------------------

# One shot: a text of the one-camera function changed in a way that must be refused.
a0_strict_replaced("B1" "${strict_cap}" "{\"stage\", \"one_camera\"}, {\"outcome\", \"target\"}" "{\"stage\", \"one_camera\"}, AddComposite(), {\"outcome\", \"target\"}" strict_b1)
a0_strict_one_camera_files("${strict_b1}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B1: the one-camera function holds a compose word" strict_copy "OC-2: the one-camera function holds AddComposite")

a0_strict_replaced("B2" "${strict_pair}" "steps.prepare(target,deadline)" "steps.prepare(1-target,deadline)" strict_b2)
a0_strict_one_camera_files("${strict_cap}" "${strict_b2}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B2: the engine prepares another body than the target" strict_copy "OC-3")

a0_strict_replaced("B3" "${strict_cap}" "if (!shutter_checked) {" "if (!shutter_checked && i == 0) {" strict_b3)
a0_strict_one_camera_files("${strict_b3}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B3: the check before the first shutter tied to the index of the body" strict_copy "OC-4: the check before the first shutter is tied to the index")

# The approval record read in the shutter step, where it would stop a shutter again (#458).
a0_strict_replaced("B3b" "${strict_cap}" "if (!shutter_checked) {" "if (!shutter_checked) { if (!approved()) return StillShutterOutcome{};" strict_b3b)
a0_strict_one_camera_files("${strict_b3b}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B3b: the shutter step stops for the approval" strict_copy "OC-4: the shutter step reads the approval record")

a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}\nvoid injected(){RunWpdAgentStillCaptureOne;}\n" "${strict_one}" strict_copy)
a0_expect("B4: the main names the one-camera function" strict_copy "OC-5")

a0_strict_replaced("B5" "${strict_cap}" "if (!WriteOneCameraRecord(run, target)) {" "if (false) {" strict_b5)
a0_strict_one_camera_files("${strict_b5}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B5: the mark of the run has no guard" strict_copy "OC-6")

a0_strict_replaced("B6" "${strict_cap}" "ResultReason::SaveUnavailable);\n            return completion;\n        }\n        const auto location"
    "ResultReason::SaveUnavailable);\n        }\n        const auto location" strict_b6)
a0_strict_one_camera_files("${strict_b6}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B6: a mark that cannot be written does not end the function" strict_copy "OC-6: a mark that cannot be written")

a0_strict_replaced("B7" "${strict_cap}" "!IsOneCameraCapture(request.purpose) || !valid_target ||" "!valid_target ||" strict_b7)
a0_strict_one_camera_files("${strict_b7}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B7: the one-camera function takes a pair purpose" strict_copy "OC-7")

a0_strict_replaced("B8" "${strict_product_still}" "IsOneCameraCapture(request.purpose) ? RunWpdAgentStillCaptureOne(" "true ? RunWpdAgentStillCaptureOne(" strict_b8)
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_b8}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B8: the product still no longer picks the function by the purpose" strict_copy "OC-7: the product still")

a0_strict_replaced("B9" "${strict_job}" "case WpdAgentCapturePurpose::one_camera: return true;" "case WpdAgentCapturePurpose::one_camera: return false;" strict_b9)
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_product_still}" "${strict_b9}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B9: IsOneCameraCapture answers false for one_camera" strict_copy "OC-9: the answer IsOneCameraCapture is not the fixed switch")
a0_strict_replaced("B9b" "${strict_job}" "one_camera };" "one_camera, extra };" strict_b9b)
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_product_still}" "${strict_b9b}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B9b: a sixth purpose" strict_copy "OC-9: the capture header does not declare the five purposes")
a0_strict_replaced("B9c" "${strict_job}" "    }\n    return true;\n}" "    default: return true;\n    }\n    return true;\n}" strict_b9c)
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_product_still}" "${strict_b9c}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B9c: a default label in an answer about a purpose" strict_copy "OC-9: the capture header has a default label")

a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}"
    "${strict_one}\n#include \"a0/phase0/experimental/wpd_product_live_gate.hpp\"\n" strict_copy)
a0_expect("B10: the answer writer reads the gate" strict_copy "OC-10: the answer writer of the one-camera screen reads more")
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}"
    "${strict_one}\ninline void injected(){RunHeldPairCapture();}\n" strict_copy)
a0_expect("B10b: the answer writer holds a capture word" strict_copy "OC-10: the answer writer of the one-camera screen holds RunHeldPairCapture")

# A body that Live View did not find (#460): each change below is made to the real text and must be refused.
a0_strict_replaced("B13" "${strict_pair}" "if(!present[static_cast<std::size_t>(i)] && i!=target){" "if(!present[static_cast<std::size_t>(i)]){" strict_b13)
a0_strict_one_camera_files("${strict_cap}" "${strict_b13}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B13: the engine skips the target too" strict_copy "OC-11")
a0_strict_replaced("B13b" "${strict_pair}" "log(std::string(\"one_camera_other_absent body=\")+name(i));" "(void)steps.prepare(i,deadline);" strict_b13b)
a0_strict_one_camera_files("${strict_cap}" "${strict_b13b}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B13b: the skip of an absent body calls a step" strict_copy "OC-11")
a0_strict_replaced("B13c" "${strict_pair}" "if(!present[static_cast<std::size_t>(target)]){result.error=\"one-camera target is not present\";return finished();}" "" strict_b13c)
a0_strict_one_camera_files("${strict_cap}" "${strict_b13c}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B13c: the engine no longer refuses an absent target" strict_copy "OC-11")
a0_strict_replaced("B13d" "${strict_pair}" "result.preflight[i]=status;result.preflight_checked[i]=true;" "result.preflight[i]=status;result.preflight_checked[i]=true;if(present[0]){}" strict_b13d)
a0_strict_one_camera_files("${strict_cap}" "${strict_b13d}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B13d: the engine reads present in a third place" strict_copy "OC-11")
a0_strict_replaced("B14" "${strict_cap}" "if (request.present[i]) marked.push_back(aliases[i]);" "marked.push_back(aliases[i]);" strict_b14)
a0_strict_one_camera_files("${strict_b14}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B14: every body is marked" strict_copy "OC-12: the one-camera function does not refuse")
a0_strict_replaced("B14b" "${strict_cap}" "}, {}, marked, nothing_sent, &quiet_kept);" "});" strict_b14b)
a0_strict_one_camera_files("${strict_b14b}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B14b: the marked bodies are not handed to the hold runner" strict_copy "OC-12: the one-camera function does not refuse")
a0_strict_replaced("B14b2" "${strict_cap}" "}, {}, marked, nothing_sent, &quiet_kept);" "}, {}, std::nullopt, nothing_sent, &quiet_kept);" strict_b14b2)
a0_strict_one_camera_files("${strict_b14b2}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B14b2: the one-camera function hands no marked bodies to the hold runner" strict_copy "OC-12: the one-camera function does not refuse")
a0_strict_replaced("B14c" "${strict_cap}" "if (request.present[i]) facts.push_back(pair.holds[i]);" "facts.push_back(pair.holds[i]);" strict_b14c)
a0_strict_one_camera_files("${strict_b14c}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B14c: the facts of every body are returned" strict_copy "OC-12: the one-camera function does not refuse")
a0_strict_replaced("B14d" "${strict_cap}" "if (!request.present[static_cast<std::size_t>(target)]) {" "if (false) {" strict_b14d)
a0_strict_one_camera_files("${strict_b14d}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B14d: an absent target is not refused first" strict_copy "OC-12: the one-camera function does not refuse")
a0_strict_replaced("B14e" "${strict_cap}" "pair = CapturePair(request, run, root, io, control, completion.settings, failure, approval_matched);"
    "pair = CapturePair(request, run, root, io, control, completion.settings, failure, approval_matched); (void)request.present;" strict_b14e)
a0_strict_one_camera_files("${strict_b14e}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B14e: the pair function reads present" strict_copy "OC-12: the pair function holds present")
a0_strict_replaced("B14f" "${strict_cap}" "admission, request.deadline, request.present);" "admission, request.deadline);" strict_b14f)
a0_strict_one_camera_files("${strict_b14f}" "${strict_pair}" "${strict_product_still}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B14f: the transaction does not hand present to the engine" strict_copy "OC-12: the transaction")
a0_strict_replaced("B15" "${strict_product_still}" "if (!request.present[index]) throw std::runtime_error(\"camera was not present\");" "" strict_b15)
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_b15}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B15: a body that was not present can be opened" strict_copy "OC-12: the product still")
a0_strict_replaced("B15b" "${strict_product_still}" "request.present = view->present;" "request.present = {true, true};" strict_b15b)
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_b15b}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B15b: present is not taken from the frozen view" strict_copy "OC-12: the product still")
a0_strict_replaced("B15c" "${strict_product_still}" "if (!IsOneCameraCapture(purpose) && !(view->present[0] && view->present[1])) {" "if (false) {" strict_b15c)
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_b15c}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B15c: a pair that lacks a body is not refused" strict_copy "OC-12: the product still")
# #426: the refusal of an absent body stands before the adopt of a lent session as well as before the open. The copies move the refusal
# behind the adopt (it still stands before the open), move it out of the function that makes the port, add a second adopt or a second open
# there, and adopt in another function, by the port's name and by another name.
set(strict_still_guard "if (!request.present[index]) throw std::runtime_error(\"camera was not present\");")
set(strict_still_open "port->Open(ids[index], hashes[index]);")
set(strict_still_adopt "port->Adopt(loan_slot, index, hashes[index], fault);")
set(strict_still_expected "OC-12: the product still can open or adopt")
a0_strict_replaced("B15d" "${strict_b15}" "${strict_still_open}" "${strict_still_guard}\n                ${strict_still_open}" strict_b15d)
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_b15d}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B15d: a body that was not present can be adopted (the refusal stands before the open only)" strict_copy "${strict_still_expected}")
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "void injected(){ ${strict_still_guard} }\n${strict_b15}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B15e: the refusal stands outside the function that makes the port" strict_copy "${strict_still_expected}")
a0_strict_replaced("B15f" "${strict_product_still}" "${strict_still_adopt}" "${strict_still_adopt}\n                    ${strict_still_adopt}" strict_b15f)
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_b15f}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B15f: a second adopt" strict_copy "${strict_still_expected}")
a0_strict_replaced("B15g" "${strict_product_still}" "${strict_still_open}" "${strict_still_open}\n                ${strict_still_open}" strict_b15g)
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_b15g}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B15g: a second open" strict_copy "${strict_still_expected}")
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_product_still}\nvoid injected(NativeStillPort* port){ port->Adopt(nullptr, 0, {}, nullptr); }\n" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B15h: an adopt outside the function that makes the port" strict_copy "${strict_still_expected}")
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_product_still}\nvoid injected(NativeStillPort& other){ other.Adopt(nullptr, 0, {}, nullptr); }\n" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B15i: an adopt through another name" strict_copy "${strict_still_expected}")
a0_strict_replaced("B15j" "${strict_product_still}" "${strict_still_adopt}" "" strict_b15j)
a0_strict_one_camera_files("${strict_cap}" "${strict_pair}" "${strict_b15j}" "${strict_job}" "${strict_main}" "${strict_one}" strict_copy)
a0_expect("B15j: no adopt at all (the check of its place is not exercised by a file without it)" strict_copy "${strict_still_expected}")

# One shot, in the preprocessed main unit.
a0_strict_one_camera_agent("${agent_all}\nvoid injected(){auto held = RunHeldPairCapture(h, l, a, d, f);}\n" strict_copy)
a0_expect("B11: a third caller of the hold runner" strict_copy "OC-1: the hold runner")
a0_strict_one_camera_agent("${agent_all}\nvoid injected(){auto pair = CaptureStillOneShutterOnce(steps, 0, admission, deadline);}\n" strict_copy)
a0_expect("B11b: a second caller of the one-body engine" strict_copy "OC-1: the one-body engine")
a0_strict_one_camera_agent("${agent_all}\nbool injected(WpdAgentCapturePurpose purpose){return purpose != WpdAgentCapturePurpose::pair;}\n" strict_copy)
a0_expect("B12: a hand-written 'not pair'" strict_copy "OC-9: 1 comparisons")
a0_strict_one_camera_agent("${agent_all}\nbool injected(WpdAgentCapturePurpose purpose){return purpose == WpdAgentCapturePurpose::one_camera;}\n" strict_copy)
a0_expect("B12b: a hand-written 'one_camera'" strict_copy "OC-9: 1 comparisons")
# A lent session, in the preprocessed main unit: a second call of Adopt, and a second function of that name.
a0_strict_one_camera_agent("${agent_all}\nvoid injected(NativeStillPort* other){other->Adopt(loan, 0, identity, fault);}\n" strict_copy)
a0_expect("B16: a second place that adopts a lent session" strict_copy "LO-1: Adopt is called 2 times")
a0_strict_one_camera_agent("${agent_all}\nvoid injected(NativeStillPort& other){other.Adopt(loan, 0, identity, fault);}\n" strict_copy)
a0_expect("B16b: a second place that adopts a lent session, through a reference" strict_copy "LO-1: Adopt is called 2 times")
a0_strict_one_camera_agent("${agent_all}\nvoid Adopt(int);\n" strict_copy)
a0_expect("B16c: a second function named Adopt" strict_copy "LO-1: Adopt is called 1 times and written 3 times")

# AF frame, in a build without it. The copies are made on a base text: the Agent's own text in a build without the move, and in the build with the
# move (where the Agent holds the move's names and the first two checks below are not run on it) the three shared declarations alone, which is the
# text of a build without it.
if(LIVE_AF_AREA_ENABLED)
    set(strict_af_base "bool AdmitAfArea(ProductLiveFocusTurn& turn, IPortableDeviceValues* request, Clock::time_point now);\nbool ReserveAfArea(const ProductLiveAfAreaSpot& spot, bool capture, bool writing, Clock::time_point now);\nstd::optional<ProductLiveAfAreaEnd> RunAfAreaReservation(Run run, StopPair stop_pair);")
else()
    set(strict_af_base "${agent_all}")
endif()
a0_strict_af_names("${strict_af_base}\nvoid injected(){RunLiveAfArea(0);}\n" "the copy" strict_copy)
a0_expect("A1: a call of the AF frame's drive" strict_copy "AF-1: the copy holds RunLiveAfArea")
a0_strict_af_names("${strict_af_base}\nvoid injected(){auto request = BuildLiveAfAreaRequest(1, 2);}\n" "the copy" strict_copy)
a0_expect("A1b: the AF frame's request builder" strict_copy "AF-1: the copy holds BuildLiveAfAreaRequest")
a0_strict_af_names("${strict_af_base}\nvoid injected(){auto answer = BuildProductLiveAfAreaMarksAnswer(0, 0, 0);}\n" "the copy" strict_copy)
a0_expect("A1c: the answer of the marks of the AF frames" strict_copy "AF-1: the copy holds BuildProductLiveAfAreaMarksAnswer")
a0_strict_af_names("${strict_af_base}\nvoid injected(Boundaries& boundaries){boundaries.af_area_marks_answer = nullptr;}\n" "the copy" strict_copy)
a0_expect("A1d: the assignment of the marks boundary" strict_copy "AF-1: the copy assigns af_area_marks_answer")
a0_strict_af_names("${strict_af_base}\nbool injected(Session& session){return session.SupportsAfAreaMarks() && session.af_area_marks_answer;}\n" "the copy" strict_copy)
if(strict_copy)
    list(APPEND failures "the AF name check reports the names of the marks that every build carries (${strict_copy})")
endif()
a0_strict_af_declarations("${strict_af_base}\nbool WpdProductLiveGate::AdmitAfArea(ProductLiveFocusTurn& turn, IPortableDeviceValues* request, Clock::time_point now){return true;}\n"
    ${strict_focus_turn} "the copy" strict_copy)
a0_expect("A2: a definition of AdmitAfArea" strict_copy "AF-2: the copy names AdmitAfArea 2 times")
a0_strict_af_declarations("${strict_af_base}\nvoid injected(WpdProductLiveGate& gate_, ProductLiveFocusTurn& turn, IPortableDeviceValues* request){gate_.AdmitAfArea(turn, request, Clock::now());}\n"
    ${strict_focus_turn} "the copy" strict_copy)
a0_expect("A2b: a call of AdmitAfArea" strict_copy "AF-2: the copy names AdmitAfArea 2 times")
a0_strict_af_declarations("${strict_af_base}\nbool ReserveAfArea(const ProductLiveAfAreaSpot& spot, bool capture, bool writing, Clock::time_point now){return true;}\n"
    ${strict_focus_turn} "the copy" strict_copy)
a0_expect("A2c: a definition of ReserveAfArea" strict_copy "AF-2: the copy names ReserveAfArea")
a0_strict_af_declarations("${strict_af_base}\nstd::optional<ProductLiveAfAreaEnd> RunAfAreaReservation(Run run, StopPair stop_pair){return {};}\n"
    ${strict_focus_turn} "the copy" strict_copy)
a0_expect("A2d: a definition of RunAfAreaReservation" strict_copy "AF-2: the copy names RunAfAreaReservation")
a0_strict_af_declarations("${strict_af_base}\nvoid AfAreaBetweenFrames(){}\n" ${strict_focus_turn} "the copy" strict_copy)
a0_expect("A2e: a definition of the worker's AF step" strict_copy "AF-2: the copy defines or declares AfAreaBetweenFrames")
set(strict_section_copy_COUNT 1)
set(strict_section_copy_PATH_1 "${root_lower}/src/phase0/include/a0/phase0/experimental/wpd_product_live_af_area.hpp")
a0_strict_af_sections(strict_section_copy "the copy" strict_copy)
a0_expect("A3: a file of the AF frame's own headers" strict_copy "AF-1: the copy reads")
set(strict_section_copy_PATH_1 "${root_lower}/src/phase0/agent_live_focus/on_af/a0/phase0/agent_live_focus/wpd_agent_live_focus_scope.hpp")
a0_strict_af_sections(strict_section_copy "the copy" strict_copy)
a0_expect("A3b: a file of the AF frame's own focus path" strict_copy "AF-1: the copy reads")
set(strict_section_copy_PATH_1 "${root_lower}/src/phase0/include/a0/phase0/experimental/wpd_product_live_focus.hpp")
a0_strict_af_sections(strict_section_copy "the copy" strict_copy)
if(strict_copy)
    list(APPEND failures "the AF section check reports the focus turn's header (${strict_copy})")
endif()
# The second press was removed (#456): it is neither declared nor defined, and a definition or a call of it is refused (the same copies, on the base).
a0_strict_af_declarations("${strict_af_base}\ninline ProductLiveAfAreaFollow ProductLiveFocusTurn::FollowAfAreaWithFocus(Clock::time_point first_press, bool capture, bool writing, Clock::time_point now){return ProductLiveAfAreaFollow::Refused;}\n"
    ${strict_focus_turn} "the copy" strict_copy)
a0_expect("A2f: a definition of FollowAfAreaWithFocus" strict_copy "AF-2: the copy names FollowAfAreaWithFocus [12] times")
a0_strict_af_declarations("${strict_af_base}\nvoid injected(ProductLiveFocusTurn& turn){(void)turn.FollowAfAreaWithFocus(a, b, c, d);}\n"
    ${strict_focus_turn} "the copy" strict_copy)
a0_expect("A2g: a call of FollowAfAreaWithFocus" strict_copy "AF-2: the copy names FollowAfAreaWithFocus [12] times")

# The merged picture (#442), in a build without it. The base text is the Agent's own text in a build without the option, and in the build with it
# an empty text (a text of a build without the option holds none of the names).
if(LIVE_AF_AREA_JOINED_ENABLED)
    set(strict_joined_base "")
else()
    set(strict_joined_base "${agent_all}")
endif()
a0_strict_joined_names("${strict_joined_base}\nProductLiveAfAreaJoinedRecord injected_record;\n" "the copy" strict_copy)
a0_expect("A4: a name of the session of the merged picture" strict_copy "AF-3: the copy holds ProductLiveAfAreaJoined")
a0_strict_joined_names("${strict_joined_base}\nvoid injected(const WpdAgentV3AfAreaJoinedAnswer& answer){}\n" "the copy" strict_copy)
a0_expect("A4b: a name of the writer of the answer of the merged picture" strict_copy "AF-3: the copy holds WpdAgentV3AfAreaJoined")
a0_strict_joined_names("${strict_joined_base}\nvoid injected(const WpdAgentV3AfClick& click){}\n" "the copy" strict_copy)
a0_expect("A4c: the press of the merged picture's answer" strict_copy "AF-3: the copy holds WpdAgentV3AfClick")
a0_strict_joined_names("${strict_joined_base}\nconstexpr bool kProtocolCarries = AfAreaJoined;\n" "the copy" strict_copy)
if(strict_copy)
    list(APPEND failures "the merged-picture name check reports the bare word AfAreaJoined, which the protocol and the session carry in every build (${strict_copy})")
endif()
foreach(strict_joined_path
        "wpd_product_live_af_area_joined_session.hpp|src/phase0/include/a0/phase0/experimental"
        "wpd_product_live_af_area_follow.hpp|src/phase0/include/a0/phase0/experimental"
        "wpd_camera_agent_v3_af_area_joined.hpp|src/phase0/include/a0/phase0/experimental"
        "wpd_agent_live_focus_scope.hpp|src/phase0/agent_live_focus/on_af_joined/a0/phase0/agent_live_focus"
        "wpd_agent_live_focus_camera.hpp|src/phase0/agent_live_focus/on_af_joined_focus/a0/phase0/agent_live_focus")
    string(REPLACE "|" ";" strict_joined_fields "${strict_joined_path}")
    list(GET strict_joined_fields 0 strict_joined_file)
    list(GET strict_joined_fields 1 strict_joined_folder)
    set(strict_section_copy_PATH_1 "${root_lower}/${strict_joined_folder}/${strict_joined_file}")
    a0_strict_joined_sections(strict_section_copy "the copy" strict_copy)
    a0_expect("A5: ${strict_joined_file} read by a build without the merged picture" strict_copy "AF-3: the copy reads")
endforeach()
foreach(strict_joined_allowed
        "src/phase0/include/a0/phase0/experimental/wpd_product_live_af_area.hpp"
        "src/phase0/include/a0/phase0/experimental/wpd_product_live_af_area_session.hpp"
        "src/phase0/include/a0/phase0/experimental/live_composite_point.hpp"
        "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_af_area.hpp"
        "src/phase0/agent_live_focus/on_af/a0/phase0/agent_live_focus/wpd_agent_live_focus_scope.hpp")
    set(strict_section_copy_PATH_1 "${root_lower}/${strict_joined_allowed}")
    a0_strict_joined_sections(strict_section_copy "the copy" strict_copy)
    if(strict_copy)
        list(APPEND failures "the merged-picture section check reports ${strict_joined_allowed} (${strict_copy})")
    endif()
endforeach()

# The second press (#442, removed in #456), in every build. The base text is the Agent's own text.
set(strict_chain_base "${agent_all}")
a0_strict_chain_names("${strict_chain_base}" "the base" strict_copy)
if(strict_copy)
    list(APPEND failures "the second-press check reports the Agent's own text (${strict_copy})")
endif()
a0_strict_chain_names("${strict_chain_base}\ninline ProductLiveAfAreaFollow ProductLiveFocusTurn::FollowAfAreaWithFocus(Clock::time_point first_press, bool capture, bool writing, Clock::time_point now){return ProductLiveAfAreaFollow::Refused;}\n"
    "the copy" strict_copy)
a0_expect("A6: a definition of the second press" strict_copy "AF-4: the copy defines FollowAfAreaWithFocus")
a0_strict_chain_names("${strict_chain_base}\nvoid injected(ProductLiveFocusTurn& turn){(void)turn.FollowAfAreaWithFocus(a, b, c, d);}\n" "the copy" strict_copy)
a0_expect("A6b: a call of the second press" strict_copy "AF-4: the copy calls FollowAfAreaWithFocus")
a0_strict_chain_names("${strict_chain_base}\nvoid injected(){af_then_focus_ = true;}\n" "the copy" strict_copy)
a0_expect("A6c: the raising of the chain flag" strict_copy "AF-4: the copy raises af_then_focus_")
a0_strict_chain_names("${strict_chain_base}\nvoid injected(){follow_deadline_ = Clock::now();}\n" "the copy" strict_copy)
a0_expect("A6d: the setting of the chain deadline" strict_copy "AF-4: the copy sets follow_deadline_")
a0_strict_chain_names("${strict_chain_base}\nvoid injected(){auto f = FollowProductLiveAfAreaJoined;}\n" "the copy" strict_copy)
a0_expect("A6e: a name of the follow file" strict_copy "AF-4: the copy holds FollowProductLiveAfAreaJoined")
a0_strict_chain_names("${strict_chain_base}\nvoid injected(){auto f = InstallProductLiveAfAreaJoinedFollow;}\n" "the copy" strict_copy)
a0_expect("A6f: the entrance of the second press" strict_copy "AF-4: the copy holds AfAreaJoinedFollow")
foreach(strict_chain_path
        "src/phase0/include/a0/phase0/experimental/wpd_product_live_af_area_follow.hpp"
        "src/phase0/agent_live_focus/on_af_joined_focus/a0/phase0/agent_live_focus/wpd_agent_live_focus_scope.hpp")
    set(strict_section_copy_PATH_1 "${root_lower}/${strict_chain_path}")
    a0_strict_chain_sections(strict_section_copy "the copy" strict_copy)
    a0_expect("A7: ${strict_chain_path} read by a build without the second press" strict_copy "AF-4: the copy reads")
endforeach()
foreach(strict_chain_allowed
        "src/phase0/include/a0/phase0/experimental/wpd_product_live_af_area_joined_session.hpp"
        "src/phase0/agent_live_focus/on_af_joined/a0/phase0/agent_live_focus/wpd_agent_live_focus_scope.hpp")
    set(strict_section_copy_PATH_1 "${root_lower}/${strict_chain_allowed}")
    a0_strict_chain_sections(strict_section_copy "the copy" strict_copy)
    if(strict_copy)
        list(APPEND failures "the second-press section check reports ${strict_chain_allowed} (${strict_copy})")
    endif()
endforeach()

# The operation code of the AF frame, in every spelling that reads as the same number (decimal, hexadecimal with other upper bits, binary, octal,
# with digit separators). The check of the integer literals reads them all, in every unit (the focus codes and the settings code are read the same way).
foreach(strict_spelling "37381" "0x9205" "0X00009205u" "0x100009205ull" "0b1001001000000101" "0111005" "37'381")
    a0_focus_opcode_literals("const unsigned long long injected_code=${strict_spelling};" strict_literal_copy)
    if(NOT strict_literal_copy)
        list(APPEND failures "blind: the literal check does not see the AF frame's operation code written as ${strict_spelling}")
    endif()
endforeach()
