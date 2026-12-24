# Source checks of the placement of the two cameras (#463): the safety side of the Agent decides by the alias of a body and never reads the
# placement. Reads files only; runs nothing.
#
#   1. The files of the safety side (the settings write, the still pair and its text, the mat tilt board, the settings write screen) do not
#      name the placement, its header, the layout or the four functions that move a value between sides and registered order, nor the
#      quarter turns of a body (the counts, their header, the sides and bodies of the placement, the turn presses).
#   2. The functions that pick the bodies to shoot or to open, and the one that names a camera of the capture, carry none of those names:
#      StillTargets, StillTargetsOneCamera, FreezeProductCaptureWith, CaptureCameraAlias, ObservePreflightSettings, AbsentAliases (the
#      one-camera branch is made of them). The body of each is cut out of its file by matching its braces.
#  2b. The one function that FreezeProductCaptureWith hands the request of the capture to and that reads the placement
#      (NoteWhereTheBodiesSitForWords, for the words of a one-camera capture's rows, #466) is defined once, uses the request only to assign
#      the placement kept for those words (request.rig_placement) and names nothing that picks a body.
#   3. The function that takes a press of the placement (PressRigLayout of the Agent session), the two it calls to make the new placement
#      (PlacementAskedFor of the Agent session, ChangeRigLayout of the stage 2 session) and the judgement of that press
#      (wpd_agent_rig_layout_press.hpp) name no port, no send, no start or stop of Live (as a call or as a press), no press passed on, no
#      shutter, capture or focus work, no owed run, no hold, no approval and no settings function: a placement press touches no camera.
#   4. Only the files of an allow table may name RigPlacement or its header in phase0; a file that is not in the table fails the check, and
#      so does a file that writes a placement record (PublishRigLayoutExclusive) and is not in its own table.
#   5. The five functions that turned a picture by the one MountOrientation of the rig (WideStartOn, LensEstimatorPrior,
#      CameraOrientationOfCalibratedA, PlanLensAwarePreview, JpegPixelOf) no longer name rotated_180 or read a turned flag: they turn by
#      the count of each side (#463 stage 2). A wrapper of the old form that passes QuarterTurnsOf(orientation) on carries neither. The same holds
#      for WideStartFromPrior (the part of WideStartOn after the prior) and EstimateWideStartOfCameras (the wide search of the drawing's pair).
#   6. The sources of the settings write (the Agent's and the development window's) do not read the placement: their code (comments
#      removed, literals and include paths kept) names no placement, layout record, view of the placement, quarter turn, side or body of
#      the placement, and no orientation. The write goes by alias; the order of the bodies (CAM-B, then CAM-A) is fixed by
#      tests/d810_settings_write_tests.cpp, not here.
#   7. The words of the five buttons of the placement in the window (MainWindow.xaml) are the words of their constants in the text of the
#      placement (rig_layout_text.hpp): each button, found by its automation id, reads its constant (#464 L-8). A difference is reported;
#      this check changes no word of the window or of the text.
#   Blindness: each check is run on a text with one change made on purpose and must see it.
#
# -DSOURCE_ROOT=<repo>
if(NOT DEFINED SOURCE_ROOT OR "${SOURCE_ROOT}" STREQUAL "")
    message(FATAL_ERROR "rig layout source check: SOURCE_ROOT is not given")
endif()
file(TO_CMAKE_PATH "${SOURCE_ROOT}" root_path)

set(violations "")

# ---------------------------------------------------------------------------------------------------------------------------
# Reading. The same text rules as the other source checks: CRLF folded, the characters that CMake lists use put aside, comments removed.
function(a0_strip_comments text out)
    string(REGEX REPLACE "/[*]([^*]|[*]+[^*/])*[*]+/" "" text "${text}")
    string(REGEX REPLACE "//[^\n]*" "" text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

function(a0_fold text out)
    string(REPLACE "\r\n" "\n" text "${text}")
    string(REPLACE ";" "@SC@" text "${text}")
    string(REPLACE "[" "@LB@" text "${text}")
    string(REPLACE "]" "@RB@" text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# The code of a file: comments removed.
function(a0_read_code relative out)
    set(path "${root_path}/${relative}")
    if(NOT EXISTS "${path}")
        list(APPEND violations "${relative} does not exist")
        set(violations "${violations}" PARENT_SCOPE)
        set(${out} "" PARENT_SCOPE)
        return()
    endif()
    file(READ "${path}" raw)
    a0_fold("${raw}" folded)
    a0_strip_comments("${folded}" stripped)
    set(${out} "${stripped}" PARENT_SCOPE)
endfunction()

# The code of a file with the text of its string literals taken out, so that a brace or a name inside a literal is not read as code.
function(a0_without_literals text out)
    string(REGEX REPLACE "\"([^\"\\\\\n]|\\\\.)*\"" "\"\"" text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# ---------------------------------------------------------------------------------------------------------------------------
# The cutting of a function body. `name` is the name of the function; every definition of it in `text` (a name followed by its parameters
# and a brace, with a type before it) gives one body, the text between its braces; a call, a declaration and the name inside another
# name give none. `text` is folded and has no comment and no literal.
function(a0_function_bodies text name out)
    set(bodies "")
    set(rest "${text}")
    set(head_regex "[A-Za-z0-9_:<>,]*[A-Za-z0-9_>&*][ \t\n]+${name}[ \t\n]*[(][^{}@]*[)][ \t\n]*(const[ \t\n]*)?(noexcept[ \t\n]*)?[{]")
    while(TRUE)
        string(REGEX MATCH "${head_regex}" head "${rest}")
        if("${head}" STREQUAL "")
            break()
        endif()
        string(FIND "${rest}" "${head}" at)
        string(LENGTH "${head}" head_length)
        math(EXPR after "${at}+${head_length}")
        string(SUBSTRING "${rest}" ${after} -1 rest)
        # "return NAME(...) {" is a call in a statement, not a definition.
        if("${head}" MATCHES "^(return|else|case|new|delete|throw)[ \t\n]")
            continue()
        endif()
        set(depth 1)
        set(body "")
        set(walk "${rest}")
        while(depth GREATER 0)
            string(REGEX MATCH "^[^{}]*[{}]" chunk "${walk}")
            if("${chunk}" STREQUAL "")
                break()
            endif()
            string(LENGTH "${chunk}" chunk_length)
            math(EXPR last "${chunk_length}-1")
            string(SUBSTRING "${chunk}" ${last} 1 brace)
            string(SUBSTRING "${walk}" ${chunk_length} -1 walk)
            if("${brace}" STREQUAL "{")
                math(EXPR depth "${depth}+1")
                string(APPEND body "${chunk}")
            else()
                math(EXPR depth "${depth}-1")
                if(depth GREATER 0)
                    string(APPEND body "${chunk}")
                else()
                    string(SUBSTRING "${chunk}" 0 ${last} before_close)
                    string(APPEND body "${before_close}")
                endif()
            endif()
        endwhile()
        if(depth GREATER 0)
            list(APPEND violations "the braces of a body of ${name} do not close")
            set(violations "${violations}" PARENT_SCOPE)
        endif()
        # A body is kept in a list: it holds no semicolon and no bracket (they are folded), so the list stays whole.
        list(APPEND bodies "${body}")
    endwhile()
    set(${out} "${bodies}" PARENT_SCOPE)
endfunction()

# ---------------------------------------------------------------------------------------------------------------------------
# The names of the placement.
set(placement_names "RigPlacement|rig_placement[.]hpp|RigLayout|ToSides|ToRegistered|RegisteredIndexAt|AliasValuesOf")
# In a body that picks bodies by alias: the same names and the types and the view of the placement.
set(placement_body_names "RigPlacement|rig_placement|RigLayout|ToSides|ToRegistered|RegisteredIndexAt|AliasValuesOf|RigView|RigSide|RigBody|SideTurns|TurnsOf|TurnsAt|QuarterTurns|quarter_turn|TurnCamera|TurnBoth")
# The quarter turns of a body, which the safety side never reads either: the counts, their header, the sides and bodies, the turn presses.
set(turn_names "SideTurns|TurnsOf|TurnsAt|QuarterTurns|quarter_turn[.]hpp|RigBody|RigSide|TurnCamera|TurnBoth")

# ---------------------------------------------------------------------------------------------------------------------------
# 1. The files of the safety side.
set(safety_files
    src/phase0/include/a0/phase0/experimental/d810_settings_write.hpp
    src/phase0/include/a0/phase0/experimental/still_pair.hpp
    src/phase0/include/a0/phase0/experimental/still_pair_text.hpp
    src/phase0/include/a0/phase0/experimental/mat_tilt_board.hpp
    src/phase0/wpd_agent_settings_write.cpp
    src/phase0/include/a0/phase0/experimental/d810_settings_write_screen.hpp)
foreach(relative IN LISTS safety_files)
    a0_read_code("${relative}" code)
    if("${code}" MATCHES "${placement_names}")
        list(APPEND violations "${relative} names the placement (${CMAKE_MATCH_0}); the safety side decides by alias")
    endif()
    if("${code}" MATCHES "${turn_names}")
        list(APPEND violations "${relative} names a quarter turn of a body (${CMAKE_MATCH_0}); the safety side decides by alias")
    endif()
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# 2. The functions that pick or name a body by its alias: file|function.
set(alias_functions
    "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_session.hpp|StillTargets"
    "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_session.hpp|StillTargetsOneCamera"
    "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_session.hpp|AbsentAliases"
    "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_session.hpp|AbsentAliases"
    "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp|AbsentAliases"
    "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp|ObservePreflightSettings"
    "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_capture.hpp|CaptureCameraAlias"
    "src/phase0/include/a0/phase0/experimental/wpd_agent_product_still.hpp|FreezeProductCaptureWith")
foreach(row IN LISTS alias_functions)
    string(REPLACE "|" ";" fields "${row}")
    list(GET fields 0 relative)
    list(GET fields 1 func_name)
    a0_read_code("${relative}" code)
    a0_without_literals("${code}" bare)
    a0_function_bodies("${bare}" "${func_name}" bodies)
    list(LENGTH bodies found)
    if(found EQUAL 0)
        list(APPEND violations "${relative}: no definition of ${func_name} was found (the check is blind to it)")
    endif()
    foreach(body IN LISTS bodies)
        if("${body}" MATCHES "${placement_body_names}")
            list(APPEND violations "${relative}: the body of ${func_name} names the placement (${CMAKE_MATCH_0}); it picks a body by alias")
        endif()
    endforeach()
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# 2b. The one function that FreezeProductCaptureWith hands the request of the capture to and that reads the placement:
#     NoteWhereTheBodiesSitForWords, which keeps the placement for the words of a one-camera capture's rows (#466). It stands outside the
#     body that check 2 reads, so it is read here: defined exactly once; of the request it names only the placement kept for the words, and
#     only to assign it (request.rig_placement = ...); it names nothing that picks a body (the target of a one-camera capture, the bodies
#     that are present, an alias). The attribute of its parameters is taken out before the cutting: the cutter reads no bracket inside a
#     parameter list.
set(words_helper_file "src/phase0/include/a0/phase0/experimental/wpd_agent_product_still.hpp")
set(words_helper_name "NoteWhereTheBodiesSitForWords")
set(words_helper_picks "one_camera_target|present|aliases|alias")
# `text` is folded and has no comment and no literal. `out_found` gets the count of the definitions, `out_faults` what a definition does
# that it may not.
function(a0_words_helper_read text out_found out_faults)
    string(REPLACE "@LB@@LB@maybe_unused@RB@@RB@" "" text "${text}")
    a0_function_bodies("${text}" "${words_helper_name}" bodies)
    list(LENGTH bodies found)
    set(faults "")
    set(write_regex "([^A-Za-z0-9_])request[ \t\n]*[.][ \t\n]*rig_placement[ \t\n]*=([^=])")
    foreach(body IN LISTS bodies)
        set(padded " ${body} ")
        if("${padded}" MATCHES "[^A-Za-z0-9_](${words_helper_picks})[^A-Za-z0-9_]")
            list(APPEND faults "it names what picks a body (${CMAKE_MATCH_1})")
        endif()
        string(REGEX MATCHALL "${write_regex}" writes "${padded}")
        list(LENGTH writes write_count)
        if(write_count EQUAL 0)
            list(APPEND faults "it does not assign request.rig_placement (a request under another name is not read by this check)")
        endif()
        string(REGEX REPLACE "${write_regex}" "\\1\\2" rest "${padded}")
        if("${rest}" MATCHES "[^A-Za-z0-9_]request[^A-Za-z0-9_]")
            list(APPEND faults "it uses the request for more than the assignment of request.rig_placement")
        endif()
    endforeach()
    set(${out_found} "${found}" PARENT_SCOPE)
    set(${out_faults} "${faults}" PARENT_SCOPE)
    set(violations "${violations}" PARENT_SCOPE)
endfunction()
a0_read_code("${words_helper_file}" words_code)
a0_without_literals("${words_code}" words_bare)
a0_words_helper_read("${words_bare}" words_found words_faults)
if(NOT words_found EQUAL 1)
    list(APPEND violations "${words_helper_file}: ${words_found} definitions of ${words_helper_name}, expected 1")
endif()
foreach(fault IN LISTS words_faults)
    list(APPEND violations "${words_helper_file}: ${words_helper_name} is handed the request of the capture: ${fault}")
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# 3. A placement press touches no camera: label|regex|a text that carries it.
set(call_label "")
set(call_regex "")
set(call_sample "")
macro(a0_forbid_call label regex sample)
    list(APPEND call_label "${label}")
    list(APPEND call_regex "${regex}")
    string(REPLACE ";" "@SC@" a0_escaped_call_sample "${sample}")
    list(APPEND call_sample "${a0_escaped_call_sample}")
endmacro()
a0_forbid_call("port" "(^|[^A-Za-z0-9_])port[A-Za-z_]*[ \t\n]*(->|[.])" "void f(){ port_->Send(x); }")
a0_forbid_call("port_" "(^|[^A-Za-z0-9_])port_" "void f(){ auto p = port_; }")
a0_forbid_call("Send" "(^|[^A-Za-z0-9_])Send[A-Za-z0-9_]*[ \t\n]*[(]" "void f(){ SendCommand(x); }")
a0_forbid_call("StartLive" "StartLive[A-Za-z0-9_]*[ \t\n]*[(]" "void f(){ StartLive(); }")
a0_forbid_call("StopLive" "StopLive[A-Za-z0-9_]*[ \t\n]*[(]" "void f(){ StopLive(); }")
a0_forbid_call("live press" "(^|[^A-Za-z0-9_])(StartLive|StopLive)([^A-Za-z0-9_]|$)" "void f(){ x.Run(WpdAgentPress::StopLive); }")
a0_forbid_call("press passed on" "(^|[^A-Za-z0-9_])Press[ \t\n]*[(]" "void f(){ stage2_.Press(forwarded); }")
a0_forbid_call("camera work" "[A-Za-z_]*(Capture|Shutter|Focus|AfArea|Shoot)[A-Za-z_]*[ \t\n]*[(]" "void f(){ CapturePair(x); }")
a0_forbid_call("live_owed_run_" "live_owed_run_" "void f(){ live_owed_run_ = 1; }")
a0_forbid_call("hold" "[A-Za-z_]*Hold[A-Za-z_]*[ \t\n]*[(]" "void f(){ ReleaseCameraHold(x); }")
a0_forbid_call("approval" "[A-Za-z_]*Approv[A-Za-z_]*[ \t\n]*[(]" "void f(){ ApproveSettings(x); }")
a0_forbid_call("settings" "[A-Za-z_]*Setting[A-Za-z_]*[ \t\n]*[(]" "void f(){ WriteSettings(x); }")
a0_forbid_call("settings_" "(^|[^A-Za-z0-9_])settings_[ \t\n]*(->|[.]|=)" "void f(){ settings_ = {}; }")

function(a0_call_hits text out)
    set(hits "")
    list(LENGTH call_label total)
    math(EXPR last "${total}-1")
    foreach(index RANGE 0 ${last})
        list(GET call_label ${index} label)
        list(GET call_regex ${index} regex)
        if("${text}" MATCHES "${regex}")
            list(APPEND hits "${label}")
        endif()
    endforeach()
    set(${out} "${hits}" PARENT_SCOPE)
endfunction()

a0_read_code("src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp" session_code)
a0_without_literals("${session_code}" session_bare)
a0_function_bodies("${session_bare}" "PressRigLayout" press_bodies)
list(LENGTH press_bodies press_found)
if(NOT press_found EQUAL 1)
    list(APPEND violations "wpd_camera_agent_v3_session.hpp: ${press_found} definitions of PressRigLayout, expected 1")
endif()
foreach(body IN LISTS press_bodies)
    a0_call_hits("${body}" hits)
    if(hits)
        list(APPEND violations "the body of PressRigLayout reaches a camera or a guard of the cameras: ${hits}")
    endif()
endforeach()
# The two functions the press calls to make the new placement: each found exactly once, under the same calls.
function(a0_check_press_helper bare file_name helper_name)
    a0_function_bodies("${bare}" "${helper_name}" helper_bodies)
    list(LENGTH helper_bodies helper_found)
    if(NOT helper_found EQUAL 1)
        list(APPEND violations "${file_name}: ${helper_found} definitions of ${helper_name}, expected 1")
    endif()
    foreach(body IN LISTS helper_bodies)
        a0_call_hits("${body}" hits)
        if(hits)
            list(APPEND violations "the body of ${helper_name} (called by a placement press) reaches a camera or a guard of the cameras: ${hits}")
        endif()
    endforeach()
    set(violations "${violations}" PARENT_SCOPE)
endfunction()
a0_check_press_helper("${session_bare}" "wpd_camera_agent_v3_session.hpp" "PlacementAskedFor")
a0_read_code("src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_session.hpp" stage2_code)
a0_without_literals("${stage2_code}" stage2_bare)
a0_check_press_helper("${stage2_bare}" "wpd_camera_agent_v2_session.hpp" "ChangeRigLayout")
a0_read_code("src/phase0/include/a0/phase0/experimental/wpd_agent_rig_layout_press.hpp" press_code)
a0_without_literals("${press_code}" press_bare)
a0_call_hits("${press_bare}" press_hits)
if(press_hits)
    list(APPEND violations "wpd_agent_rig_layout_press.hpp reaches a camera or a guard of the cameras: ${press_hits}")
endif()

# ---------------------------------------------------------------------------------------------------------------------------
# 4. The allow tables. Relative to the repository.
#    Files of phase0 that may name RigPlacement or its header: the text of the placement, the stage 2 session and its lanes, the Agent
#    session and the capture of it, the readers of the placement, the calibration and the boundaries of the product's calibration (which give
#    the session the reader, the writer and the maker of the provisional condition, and carry the placement in force from the session to the
#    rows of the calibration's way in), the screen of the development preview.
set(placement_allowed
    src/phase0/include/a0/phase0/experimental/rig_layout_text.hpp
    src/phase0/include/a0/phase0/experimental/agent_rig_layout_parts.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_composite.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_condition.hpp
    src/phase0/include/a0/phase0/experimental/live_composite_frame.hpp
    src/phase0/include/a0/phase0/experimental/live_composite_point.hpp
    src/phase0/include/a0/phase0/experimental/live_hand_lane.hpp
    src/phase0/include/a0/phase0/experimental/live_placement.hpp
    src/phase0/include/a0/phase0/experimental/live_registration_runtime.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_confirm_core.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_job_core.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_product_recalibration.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_recalibration.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_recalibration_desk.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_session.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_capture.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_capture_job.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp
    src/phase0/include/a0/phase0/experimental/wpd_product_live_af_area_joined_session.hpp
    src/phase0/include/a0/phase0/experimental/wpd_window_rig_read.hpp
    src/phase0/experimental/wpd_dual_preview_ui.hpp)
#    Files that may write a placement record: the entrance of the store, and the boundaries of the product's calibration, whose writer the
#    stage 2 session calls only when a person presses a change of the placement.
set(writer_allowed
    src/phase0/include/a0/phase0/record_store/agent_settings.hpp
    src/phase0/record_store/settings_publish.cpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_product_recalibration.hpp)

file(GLOB_RECURSE phase0_sources "${root_path}/src/phase0/*.hpp" "${root_path}/src/phase0/*.cpp" "${root_path}/src/m3/*.cs")
set(placement_users "")
set(writer_users "")
foreach(path IN LISTS phase0_sources)
    file(RELATIVE_PATH relative "${root_path}" "${path}")
    file(READ "${path}" raw)
    if(NOT raw MATCHES "RigPlacement|rig_placement|PublishRigLayoutExclusive")
        continue()
    endif()
    a0_fold("${raw}" folded)
    a0_strip_comments("${folded}" code)
    if(path MATCHES "[.]cs$")
        # The C# side never reads or writes the placement record and never names the C++ type.
        if("${code}" MATCHES "PublishRigLayoutExclusive|rig_placement")
            list(APPEND violations "${relative} names the store's writer or the C++ placement header")
        endif()
        continue()
    endif()
    if("${code}" MATCHES "(^|[^A-Za-z0-9_])RigPlacement([^A-Za-z0-9_]|$)|rig_placement[.]hpp")
        if(NOT relative IN_LIST placement_allowed)
            list(APPEND placement_users "${relative}")
        endif()
    endif()
    if("${code}" MATCHES "PublishRigLayoutExclusive")
        if(NOT relative IN_LIST writer_allowed)
            list(APPEND writer_users "${relative}")
        endif()
    endif()
endforeach()
foreach(relative IN LISTS placement_users)
    list(APPEND violations "${relative} names RigPlacement and is not in the table of the files that may")
endforeach()
foreach(relative IN LISTS writer_users)
    list(APPEND violations "${relative} writes a placement record and is not in the table of the files that may")
endforeach()
# A file of the table that does not exist any more is a table that was not kept up.
foreach(relative IN LISTS placement_allowed)
    if(NOT EXISTS "${root_path}/${relative}")
        list(APPEND violations "the allow table names ${relative}, which does not exist")
    endif()
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# 5. The functions that turn a picture by the count of each side: file|function. Every definition is read (an old form that passes on is
#    one of them), and a function that is not found is a check that is blind to it.
set(turned_by_count_functions
    "src/m2/fixed_composite_recalibration.cpp|WideStartOn"
    "src/m2/fixed_composite_recalibration.cpp|WideStartFromPrior"
    "src/m2/fixed_composite_recalibration.cpp|EstimateWideStartOfCameras"
    "src/m2/uncalibrated_review_impl.hpp|LensEstimatorPrior"
    "src/phase0/include/a0/phase0/experimental/live_registration_display.hpp|CameraOrientationOfCalibratedA"
    "src/phase0/include/a0/phase0/experimental/fixed_composite_preview.hpp|PlanLensAwarePreview"
    "src/phase0/include/a0/phase0/experimental/live_composite_point.hpp|JpegPixelOf")
set(one_orientation_names "rotated_180|(->|[.])turned([^A-Za-z0-9_]|$)")
foreach(row IN LISTS turned_by_count_functions)
    string(REPLACE "|" ";" fields "${row}")
    list(GET fields 0 relative)
    list(GET fields 1 func_name)
    a0_read_code("${relative}" code)
    a0_without_literals("${code}" bare)
    a0_function_bodies("${bare}" "${func_name}" bodies)
    list(LENGTH bodies found)
    if(found EQUAL 0)
        list(APPEND violations "${relative}: no definition of ${func_name} was found (the check is blind to it)")
    endif()
    foreach(body IN LISTS bodies)
        if("${body}" MATCHES "${one_orientation_names}")
            list(APPEND violations "${relative}: a body of ${func_name} turns by the one orientation of the rig (${CMAKE_MATCH_0}); it turns by the count of each side")
        endif()
    endforeach()
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# 6. The sources of the settings write read nothing of the placement.
set(settings_write_files
    src/phase0/include/a0/phase0/experimental/d810_settings_write.hpp
    src/phase0/include/a0/phase0/experimental/d810_settings_write_screen.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_settings_write.hpp
    src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp
    src/phase0/include/a0/phase0/experimental/wpd_settings_write_camera_access.hpp
    src/phase0/wpd_agent_settings_write.cpp
    src/phase0/wpd_agent_settings_write_disabled.cpp
    src/phase0/experimental/wpd_settings_write_preview_entry.hpp
    src/phase0/experimental/wpd_settings_write_ui.hpp)
set(settings_write_placement_names "[Pp]lacement|[Rr]ig_?[Ll]ayout|RigView|[Qq]uarter_?[Tt]urn|SideTurns|TurnsOf|TurnsAt|RigBody|RigSide|[Oo]rientation")
foreach(relative IN LISTS settings_write_files)
    a0_read_code("${relative}" code)
    if("${code}" MATCHES "${settings_write_placement_names}")
        list(APPEND violations "${relative} reads the placement (${CMAKE_MATCH_0}); the settings write goes by alias")
    endif()
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# 7. The words of the buttons of the placement: constant of rig_layout_text.hpp|automation id of the button in MainWindow.xaml.
set(button_rows
    "kSwapSidesButton|WpdSwapSides"
    "kTurnRightButton|WpdTurnClockwise"
    "kTurnLeftButton|WpdTurnCounterclockwise"
    "kTurnBothRightButtonDraft|WpdTurnBothClockwise"
    "kTurnBothLeftButtonDraft|WpdTurnBothCounterclockwise"
    "kRigLayoutPanelButtonDraft|WpdRigLayoutPanelToggle")
# The tooltips of the buttons that open the bubble of the placement: constant of rig_layout_text.hpp|automation id of the button.
set(tooltip_rows
    "kRigLayoutPanelToolTipDraft|WpdRigLayoutPanelToggle")

# The words of a constant: the literal given to the name (a longer name that begins with it is another constant). Empty when there is none.
function(a0_constant_words text constant out)
    if("${text}" MATCHES "(^|[^A-Za-z0-9_])${constant}[ \t\n]*=[ \t\n]*\"([^\"\n]*)\"")
        set(${out} "${CMAKE_MATCH_2}" PARENT_SCOPE)
    else()
        set(${out} "" PARENT_SCOPE)
    endif()
endfunction()

# The words of a button: the Content of the one element that carries the automation id, written before it in the same tag (no tag mark
# between them). Empty when there is none.
function(a0_button_words markup automation_id out)
    if("${markup}" MATCHES "Content=\"([^\"]*)\"[^<>]*AutomationProperties[.]AutomationId=\"${automation_id}\"")
        set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
    else()
        set(${out} "" PARENT_SCOPE)
    endif()
endfunction()

# The tooltip of a button: the ToolTip of the one element that carries the automation id, written before it in the same tag (no tag mark
# between them). Empty when there is none.
function(a0_button_tooltip markup automation_id out)
    if("${markup}" MATCHES "ToolTip=\"([^\"]*)\"[^<>]*AutomationProperties[.]AutomationId=\"${automation_id}\"")
        set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
    else()
        set(${out} "" PARENT_SCOPE)
    endif()
endfunction()

# What differs between a button and its constant: empty when the button reads the words of the constant.
function(a0_button_words_differ markup text constant automation_id out)
    a0_constant_words("${text}" "${constant}" words)
    a0_button_words("${markup}" "${automation_id}" shown)
    if("${words}" STREQUAL "")
        set(${out} "rig_layout_text.hpp gives no words to ${constant}" PARENT_SCOPE)
    elseif("${shown}" STREQUAL "")
        set(${out} "MainWindow.xaml has no button ${automation_id} with words" PARENT_SCOPE)
    elseif(NOT "${shown}" STREQUAL "${words}")
        set(${out} "the button ${automation_id} of MainWindow.xaml reads '${shown}' and ${constant} of rig_layout_text.hpp reads '${words}'" PARENT_SCOPE)
    else()
        set(${out} "" PARENT_SCOPE)
    endif()
endfunction()

a0_read_code("src/phase0/include/a0/phase0/experimental/rig_layout_text.hpp" placement_text_code)
set(window_markup "")
set(window_markup_path "${root_path}/src/m3/OperatorShell/MainWindow.xaml")
if(NOT EXISTS "${window_markup_path}")
    list(APPEND violations "src/m3/OperatorShell/MainWindow.xaml does not exist")
else()
    file(READ "${window_markup_path}" window_markup_raw)
    a0_fold("${window_markup_raw}" window_markup)
endif()
foreach(row IN LISTS button_rows)
    string(REPLACE "|" ";" fields "${row}")
    list(GET fields 0 constant)
    list(GET fields 1 automation_id)
    a0_button_words_differ("${window_markup}" "${placement_text_code}" "${constant}" "${automation_id}" difference)
    if(NOT "${difference}" STREQUAL "")
        list(APPEND violations "the words of a button of the placement differ: ${difference}")
    endif()
endforeach()

foreach(row IN LISTS tooltip_rows)
    string(REPLACE "|" ";" fields "${row}")
    list(GET fields 0 constant)
    list(GET fields 1 automation_id)
    a0_constant_words("${placement_text_code}" "${constant}" words)
    a0_button_tooltip("${window_markup}" "${automation_id}" shown)
    if("${words}" STREQUAL "")
        list(APPEND violations "the tooltip of a button of the placement differs: rig_layout_text.hpp gives no words to ${constant}")
    elseif("${shown}" STREQUAL "")
        list(APPEND violations "the tooltip of a button of the placement differs: MainWindow.xaml has no button ${automation_id} with a tooltip")
    elseif(NOT "${shown}" STREQUAL "${words}")
        list(APPEND violations "the tooltip of a button of the placement differs: the button ${automation_id} of MainWindow.xaml reads '${shown}' and ${constant} of rig_layout_text.hpp reads '${words}'")
    endif()
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# Blindness of the checks.
# 1. The names of the placement.
foreach(sample "RigPlacement p" "#include \"rig_placement.hpp\"" "auto x = ToSides(p, a)" "ToRegistered(p, b)" "RegisteredIndexAt(p, side)"
        "AliasValuesOfSlots(p, s)" "RigLayoutRecord r")
    if(NOT "${sample}" MATCHES "${placement_names}")
        list(APPEND violations "blindness: the placement names do not see: ${sample}")
    endif()
endforeach()
foreach(sample "SideTurns t" "#include \"quarter_turn.hpp\"" "TurnsOf(p, body)" "TurnsAt(p, side)" "QuarterTurns k" "RigBody::camera_b"
        "RigSide::left" "WpdAgentV3Press::TurnCamera" "WpdAgentV3Press::TurnBoth")
    if(NOT "${sample}" MATCHES "${turn_names}")
        list(APPEND violations "blindness: the turn names do not see: ${sample}")
    endif()
endforeach()
if("int alias_index = 0; std::string alias = \"CAM-A\";" MATCHES "${turn_names}")
    list(APPEND violations "blindness: the turn names refuse a choice by alias")
endif()
a0_fold("// RigPlacement is not an input here\nint x;" blind_comment_folded)
a0_strip_comments("${blind_comment_folded}" blind_comment)
if("${blind_comment}" MATCHES "${placement_names}")
    list(APPEND violations "blindness: a name in a comment is counted")
endif()
# 2. The cutting of a body.
a0_fold("void A(){ RigPlacement p; }\nstd::optional<int> StillTargets(){ if(x){ y; } return z; }\nvoid B(){ ToSides(q); }" blind_text)
a0_function_bodies("${blind_text}" "StillTargets" blind_bodies)
list(LENGTH blind_bodies blind_count)
if(NOT blind_count EQUAL 1)
    list(APPEND violations "blindness: the cutter finds ${blind_count} bodies of StillTargets in a text with one")
else()
    list(GET blind_bodies 0 blind_body)
    if("${blind_body}" MATCHES "${placement_body_names}")
        list(APPEND violations "blindness: the cutter takes in the text of the functions around the body")
    endif()
    if(NOT "${blind_body}" MATCHES "return z")
        list(APPEND violations "blindness: the cutter does not take the whole body (an inner brace ended it)")
    endif()
endif()
a0_fold("int StillTargets(){ { RigView v; } return 0; }" blind_inner)
a0_function_bodies("${blind_inner}" "StillTargets" blind_inner_bodies)
if(NOT "${blind_inner_bodies}" MATCHES "${placement_body_names}")
    list(APPEND violations "blindness: a name inside an inner brace is not seen")
endif()
a0_fold("void F(){ auto a = StillTargets(); if (a) { RigPlacement p; } }\nvoid G(){ return StillTargets(); }" blind_call)
a0_function_bodies("${blind_call}" "StillTargets" blind_call_bodies)
list(LENGTH blind_call_bodies blind_call_count)
if(NOT blind_call_count EQUAL 0)
    list(APPEND violations "blindness: a call of StillTargets is taken for a definition (${blind_call_count})")
endif()
a0_fold("int Other(){ return 1; }\nvoid StillTargetsOneCamera(int a, int b) const { ToRegistered(p, c); }" blind_two)
a0_function_bodies("${blind_two}" "StillTargetsOneCamera" blind_two_bodies)
if(NOT "${blind_two_bodies}" MATCHES "ToRegistered")
    list(APPEND violations "blindness: a definition with parameters and const is not found")
endif()
a0_fold("void StillTargets2(){ RigPlacement p; }" blind_other_name)
a0_function_bodies("${blind_other_name}" "StillTargets" blind_other_bodies)
list(LENGTH blind_other_bodies blind_other_count)
if(NOT blind_other_count EQUAL 0)
    list(APPEND violations "blindness: the name inside another name is taken for the function")
endif()
a0_fold("void f(){ const char* s = \"}{\"; RigLayout r; }" blind_literal)
a0_without_literals("${blind_literal}" blind_literal_bare)
if("${blind_literal_bare}" MATCHES "[}{]\"")
    list(APPEND violations "blindness: a literal is not taken out")
endif()
# 2b. The function that is handed the request: as it stands it is found and accepted; one statement more that picks a body, passes the
#     request on or reads it is seen; a request under another name is seen; a call is not a definition.
set(blind_words_head "template<class S> inline void NoteWhereTheBodiesSitForWords(@LB@@LB@maybe_unused@RB@@RB@ S& stage, P purpose, @LB@@LB@maybe_unused@RB@@RB@ R& request) noexcept")
set(blind_words_keep "if (IsOneCameraCapture(purpose)) { try { request.rig_placement = stage.RigView().placement@SC@ } catch (...) {} }")
a0_words_helper_read("${blind_words_head} { ${blind_words_keep} }" blind_words_found blind_words_faults)
if(NOT blind_words_found EQUAL 1 OR NOT "${blind_words_faults}" STREQUAL "")
    list(APPEND violations "blindness: the function that is handed the request is refused as it stands, or not found (${blind_words_found}: ${blind_words_faults})")
endif()
foreach(sample IN ITEMS "request.one_camera_target = 1@SC@" "request.present@LB@1@RB@ = false@SC@" "Choose(request)@SC@"
        "if (request.rig_placement == p) { stage.Stop()@SC@ }" "auto alias = stage.Alias(0)@SC@")
    a0_words_helper_read("${blind_words_head} { ${blind_words_keep} ${sample} }" blind_words_found blind_words_faults)
    if(NOT blind_words_found EQUAL 1 OR "${blind_words_faults}" STREQUAL "")
        list(APPEND violations "blindness: the check of the function that is handed the request does not see: ${sample}")
    endif()
endforeach()
string(REPLACE "request" "r" blind_words_renamed "${blind_words_head} { ${blind_words_keep} }")
a0_words_helper_read("${blind_words_renamed}" blind_words_found blind_words_faults)
if(NOT blind_words_found EQUAL 1 OR "${blind_words_faults}" STREQUAL "")
    list(APPEND violations "blindness: a request under another name passes the check of the function that is handed it")
endif()
a0_words_helper_read("void F(){ NoteWhereTheBodiesSitForWords(stage, purpose, request)@SC@ }" blind_words_found blind_words_faults)
if(NOT blind_words_found EQUAL 0)
    list(APPEND violations "blindness: a call of the function that is handed the request is taken for its definition (${blind_words_found})")
endif()
# 3. The calls that a placement press must not make.
list(LENGTH call_label total_calls)
list(LENGTH call_regex total_regexes)
list(LENGTH call_sample total_samples)
if(NOT total_regexes EQUAL total_calls OR NOT total_samples EQUAL total_calls)
    list(APPEND violations "blindness: the lists of the calls are not the same length (${total_calls} labels, ${total_regexes} regexes, ${total_samples} samples)")
endif()
math(EXPR last_call "${total_calls}-1")
foreach(index RANGE 0 ${last_call})
    list(GET call_label ${index} label)
    list(GET call_sample ${index} sample)
    string(REPLACE "@SC@" ";" sample "${sample}")
    a0_call_hits("${sample}" sample_hits)
    if(NOT label IN_LIST sample_hits)
        list(APPEND violations "blindness: the call check does not see ${label}")
    endif()
endforeach()
a0_call_hits("RigLayoutPressBlocked(facts); settings_busy = true; Code::SettingsWriteHold; DecideRigLayoutPress(facts)" clean_hits)
if(clean_hits)
    list(APPEND violations "blindness: the call check refuses what the press judge says (${clean_hits})")
endif()
a0_call_hits("const auto next = PlacementAskedFor(request, view.placement); const auto change = stage2_.ChangeRigLayout(*next); return m2::TurnCamera(p, b, d); if (IsRigLayoutPress(r)) { } Code::CaptureRunning; base_.LiveRunning()" clean_turn_hits)
if(clean_turn_hits)
    list(APPEND violations "blindness: the call check refuses the making of the new placement (${clean_turn_hits})")
endif()
# 5. The one orientation of the rig in a body of the five functions.
a0_fold("int JpegPixelOf(const G& g, int u){ if (g.turned) { u = g.w - 1 - u; } return u; }" blind_turned)
a0_function_bodies("${blind_turned}" "JpegPixelOf" blind_turned_bodies)
if(NOT "${blind_turned_bodies}" MATCHES "${one_orientation_names}")
    list(APPEND violations "blindness: a turned flag read in a body is not seen")
endif()
a0_fold("bool LensEstimatorPrior(const P& p, MountOrientation o){ return o == MountOrientation::rotated_180; }" blind_rotated)
a0_function_bodies("${blind_rotated}" "LensEstimatorPrior" blind_rotated_bodies)
if(NOT "${blind_rotated_bodies}" MATCHES "${one_orientation_names}")
    list(APPEND violations "blindness: rotated_180 in a body is not seen")
endif()
a0_fold("inline std::optional<C> CameraOrientationOfCalibratedA(const A& a, MountOrientation mount) { return CameraOrientationOfCalibratedA(a, QuarterTurnsOf(mount)); }\ninline std::optional<C> CameraOrientationOfCalibratedA(const A& a, QuarterTurns turns) { const bool turned = turns.Odd(); return Of(a, turns, turned); }" blind_wrapper)
a0_function_bodies("${blind_wrapper}" "CameraOrientationOfCalibratedA" blind_wrapper_bodies)
list(LENGTH blind_wrapper_bodies blind_wrapper_count)
if(NOT blind_wrapper_count EQUAL 2)
    list(APPEND violations "blindness: the cutter finds ${blind_wrapper_count} bodies of a function with an old form and a new form, expected 2")
endif()
if("${blind_wrapper_bodies}" MATCHES "${one_orientation_names}")
    list(APPEND violations "blindness: an old form that passes QuarterTurnsOf(orientation) on, or a local named turned, is refused")
endif()
# 6. The placement in a source of the settings write.
foreach(sample "const auto order = setup.composite_placement" "#include \"a0/m2/experimental/rig_placement.hpp\"" "auto v = session.RigView()"
        "if (record.rig_layout) {}" "#include \"rig_layout_text.hpp\"" "QuarterTurns k" "#include \"quarter_turn.hpp\"" "m2::SideTurnsOf(p)"
        "RigBody::cam_b" "RigSide::right" "MountOrientation m" "LoadMountOrientationSettings(path)")
    if(NOT "${sample}" MATCHES "${settings_write_placement_names}")
        list(APPEND violations "blindness: the settings write check does not see: ${sample}")
    endif()
endforeach()
a0_fold("for (const char* alias : {\"CAM-B\", \"CAM-A\"}) { if (!WriteOne(alias)) return false; } // returns in the order of the aliases" blind_write_folded)
a0_strip_comments("${blind_write_folded}" blind_write)
if("${blind_write}" MATCHES "${settings_write_placement_names}")
    list(APPEND violations "blindness: the settings write check refuses a write by alias (${CMAKE_MATCH_0})")
endif()
# 7. The words of a button and of its constant.
set(blind_text "inline constexpr std::string_view kSwapButtonDraft = \"draft-words\"@SC@\ninline constexpr std::string_view kSwapButton = \"swap-words\"@SC@")
set(blind_markup "<Button Content=\"swap-words\" Command=\"{Binding SwapSidesCommand}\" AutomationProperties.AutomationId=\"WpdSwap\" />")
a0_button_words_differ("${blind_markup}" "${blind_text}" "kSwapButton" "WpdSwap" blind_same)
if(NOT "${blind_same}" STREQUAL "")
    list(APPEND violations "blindness: a button that reads the words of its constant is refused (${blind_same})")
endif()
a0_constant_words("${blind_text}" "kSwapButton" blind_constant_words)
if(NOT "${blind_constant_words}" STREQUAL "swap-words")
    list(APPEND violations "blindness: the words of a constant are taken from a longer name that begins with it")
endif()
string(REPLACE "swap-words\" Command" "swap-word\" Command" blind_changed "${blind_markup}")
a0_button_words_differ("${blind_changed}" "${blind_text}" "kSwapButton" "WpdSwap" blind_changed_difference)
if("${blind_changed_difference}" STREQUAL "")
    list(APPEND violations "blindness: a button whose words differ from its constant is not seen")
endif()
a0_button_words_differ("<Button Content=\"swap-words\" /><Button AutomationProperties.AutomationId=\"WpdSwap\" />" "${blind_text}" "kSwapButton" "WpdSwap" blind_other_tag)
if("${blind_other_tag}" STREQUAL "")
    list(APPEND violations "blindness: the words of another tag are taken for the button")
endif()
a0_button_words_differ("<Button Content=\"swap-words\" AutomationProperties.AutomationId=\"WpdSwapBoth\" />" "${blind_text}" "kSwapButton" "WpdSwap" blind_other_id)
if("${blind_other_id}" STREQUAL "")
    list(APPEND violations "blindness: a button with a longer automation id is taken for the button")
endif()
a0_button_words_differ("${blind_markup}" "${blind_text}" "kTurnButton" "WpdSwap" blind_no_constant)
if("${blind_no_constant}" STREQUAL "")
    list(APPEND violations "blindness: a constant that the text does not give is not seen")
endif()
# 7b. The tooltip of a button.
set(blind_tip_markup "<ToggleButton Content=\"x\" ToolTip=\"tip-words\" AutomationProperties.AutomationId=\"WpdTip\" />")
a0_button_tooltip("${blind_tip_markup}" "WpdTip" blind_tip)
if(NOT "${blind_tip}" STREQUAL "tip-words")
    list(APPEND violations "blindness: the tooltip of a button is not read")
endif()
a0_button_tooltip("<Button ToolTip=\"tip-words\" /><Button AutomationProperties.AutomationId=\"WpdTip\" />" "WpdTip" blind_tip_other_tag)
if(NOT "${blind_tip_other_tag}" STREQUAL "")
    list(APPEND violations "blindness: the tooltip of another tag is taken for the button")
endif()
a0_button_tooltip("<Button ToolTip=\"tip-words\" AutomationProperties.AutomationId=\"WpdTipBoth\" />" "WpdTip" blind_tip_other_id)
if(NOT "${blind_tip_other_id}" STREQUAL "")
    list(APPEND violations "blindness: a button with a longer automation id is taken for the button when its tooltip is read")
endif()

if(violations)
    string(REPLACE ";" "\n  " report "${violations}")
    message(FATAL_ERROR "rig layout source check failed:\n  ${report}")
endif()
message(STATUS "rig layout source check: the safety side does not name the placement, the alias functions are free of it, a placement press touches no camera, the settings write reads no placement, the buttons of the placement read the words of their constants")
