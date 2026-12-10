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
#        - the approval check before the first shutter is tied to "no shutter was sent yet", not to a body index (OC-4)
#        - the main names no word of the one-camera shot (OC-5)
#        - the mark of the run is written before the runner, and a mark that cannot be written ends the function before any command (OC-6)
#        - the admission of each function says which purpose it takes, and the product still calls the one-camera function by that purpose (OC-7)
#        - the purposes are the five known ones, the five answers are fixed whole (a switch with no default), and no comparison reads "not pair"
#          or "one_camera" by hand (OC-9)
#        - the answer writer of the one-camera screen reads the protocol header and standard headers only and holds no word of a camera or a
#          capture (OC-10)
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

    # OC-4: the approval check before the first shutter is tied to "no shutter was sent yet" and to nothing about which body it is.
    a0_strict_body("${cap}" "${strict_shutter_head}" shutter_body)
    if("${shutter_body}" STREQUAL "")
        list(APPEND violations "OC-4: the shutter step of the transaction is not found")
    else()
        a0_count("${shutter_body}" "shutter_checked" checked_words)
        a0_count("${shutter_body}" "same_registration[ \t\n]*[(]" registration_checks)
        a0_count("${shutter_body}" "approved[ \t\n]*[(]" approval_checks)
        a0_count("${shutter_body}" "(^|[^A-Za-z0-9_])i[ \t\n]*(==|!=|<=|>=|<|>)" index_before)
        a0_count("${shutter_body}" "(==|!=|<=|>=|<|>)[ \t\n]*i([^A-Za-z0-9_]|$)" index_after)
        if(NOT checked_words EQUAL 2 OR NOT registration_checks EQUAL 1 OR NOT approval_checks EQUAL 1)
            list(APPEND violations "OC-4: the approval before the first shutter is not the one check behind the flag shutter_checked (${checked_words} flag words)")
        endif()
        if(index_before GREATER 0 OR index_after GREATER 0)
            list(APPEND violations "OC-4: the approval before the first shutter is tied to the index of the body")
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
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# --- the AF frame in a build without it -------------------------------------------------------------------------------------------------

# The names that the AF frame's own headers define. In a build without the AF frame they stand in no text of the Agent. The names of the work that
# is added later (the entrances of the session and of the dispatcher) are added to this list when they stand in the sources.
set(strict_af_names RunLiveAfArea BuildLiveAfAreaRequest ReserveProductLiveAfAreaOn ReserveProductLiveAfArea InstallProductLiveAfArea
    DescribeProductLiveAfArea ViewProductLiveAfArea VisitProductLiveAfAreaCamera ProductLiveAfAreaWorker LiveAfHooks
    LiveAfPointFromJpegPixel AfAreaDrive)
# The names that the focus turn's header carries for the AF frame: they stand where the focus turn is read (the focus build) and nowhere else.
set(strict_af_turn_names ReserveAfArea RunAfAreaReservation ArmedAfArea ProductLiveAfAreaSpot ProductLiveAfAreaEnd AfAreaRefused)

# Violations of one text: none of the names of the AF frame's own headers.
function(a0_strict_af_names text label out)
    set(violations "")
    foreach(name IN LISTS strict_af_names)
        a0_count("${text}" "${a0_name_boundary_start}${name}${a0_name_boundary_end}" hits)
        if(hits GREATER 0)
            list(APPEND violations "AF-1: ${label} holds ${name} (${hits} times): this build has no AF frame")
        endif()
    endforeach()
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
            if("${${prefix}_PATH_${i}}" MATCHES "/live_af_area[a-z_]*[.]hpp$|/wpd_product_live_af_area[a-z_]*[.]hpp$|/agent_live_focus/on_af/")
                list(APPEND violations "AF-1: ${label} reads ${${prefix}_PATH_${i}}: this build has no AF frame")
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
a0_expect("B3: the approval before the first shutter tied to the index of the body" strict_copy "OC-4: the approval before the first shutter is tied to the index")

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

# One shot, in the preprocessed main unit.
a0_strict_one_camera_agent("${agent_all}\nvoid injected(){auto held = RunHeldPairCapture(h, l, a, d, f);}\n" strict_copy)
a0_expect("B11: a third caller of the hold runner" strict_copy "OC-1: the hold runner")
a0_strict_one_camera_agent("${agent_all}\nvoid injected(){auto pair = CaptureStillOneShutterOnce(steps, 0, admission, deadline);}\n" strict_copy)
a0_expect("B11b: a second caller of the one-body engine" strict_copy "OC-1: the one-body engine")
a0_strict_one_camera_agent("${agent_all}\nbool injected(WpdAgentCapturePurpose purpose){return purpose != WpdAgentCapturePurpose::pair;}\n" strict_copy)
a0_expect("B12: a hand-written 'not pair'" strict_copy "OC-9: 1 comparisons")
a0_strict_one_camera_agent("${agent_all}\nbool injected(WpdAgentCapturePurpose purpose){return purpose == WpdAgentCapturePurpose::one_camera;}\n" strict_copy)
a0_expect("B12b: a hand-written 'one_camera'" strict_copy "OC-9: 1 comparisons")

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

# The operation code of the AF frame, in every spelling that reads as the same number (decimal, hexadecimal with other upper bits, binary, octal,
# with digit separators). The check of the integer literals reads them all, in every unit (the focus codes and the settings code are read the same way).
foreach(strict_spelling "37381" "0x9205" "0X00009205u" "0x100009205ull" "0b1001001000000101" "0111005" "37'381")
    a0_focus_opcode_literals("const unsigned long long injected_code=${strict_spelling};" strict_literal_copy)
    if(NOT strict_literal_copy)
        list(APPEND failures "blind: the literal check does not see the AF frame's operation code written as ${strict_spelling}")
    endif()
endforeach()
