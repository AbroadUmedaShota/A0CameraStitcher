# Source checks of the placement of the two cameras (#463): the safety side of the Agent decides by the alias of a body and never reads the
# placement. Reads files only; runs nothing.
#
#   1. The files of the safety side (the settings write, the still pair and its text, the mat tilt board, the settings write screen) do not
#      name the placement, its header, the layout or the four functions that move a value between sides and registered order.
#   2. The functions that pick the bodies to shoot or to open, and the one that names a camera of the capture, carry none of those names:
#      StillTargets, StillTargetsOneCamera, FreezeProductCaptureWith, CaptureCameraAlias, ObservePreflightSettings, AbsentAliases (the
#      one-camera branch is made of them). The body of each is cut out of its file by matching its braces.
#   3. The function that takes a press of the placement (PressRigLayout of the Agent session) and the judgement of that press
#      (wpd_agent_rig_layout_press.hpp) name no port, no send, no start or stop of Live, no owed run, no hold, no approval and no settings
#      function: a placement press touches no camera.
#   4. Only the files of an allow table may name RigPlacement or its header in phase0; a file that is not in the table fails the check, and
#      so does a file that writes a placement record (PublishRigLayoutExclusive) and is not in its own table.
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
set(placement_body_names "RigPlacement|rig_placement|RigLayout|ToSides|ToRegistered|RegisteredIndexAt|AliasValuesOf|RigView|RigSide|RigBody")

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
#    the session the reader, the writer and the maker of the provisional condition), the screen of the development preview.
set(placement_allowed
    src/phase0/include/a0/phase0/experimental/rig_layout_text.hpp
    src/phase0/include/a0/phase0/experimental/agent_rig_layout_parts.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_composite.hpp
    src/phase0/include/a0/phase0/experimental/agent_stage2_condition.hpp
    src/phase0/include/a0/phase0/experimental/live_composite_frame.hpp
    src/phase0/include/a0/phase0/experimental/live_composite_point.hpp
    src/phase0/include/a0/phase0/experimental/live_placement.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_confirm_core.hpp
    src/phase0/include/a0/phase0/experimental/recalibration_job_core.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_product_recalibration.hpp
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
# Blindness of the checks.
# 1. The names of the placement.
foreach(sample "RigPlacement p" "#include \"rig_placement.hpp\"" "auto x = ToSides(p, a)" "ToRegistered(p, b)" "RegisteredIndexAt(p, side)"
        "AliasValuesOfSlots(p, s)" "RigLayoutRecord r")
    if(NOT "${sample}" MATCHES "${placement_names}")
        list(APPEND violations "blindness: the placement names do not see: ${sample}")
    endif()
endforeach()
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

if(violations)
    string(REPLACE ";" "\n  " report "${violations}")
    message(FATAL_ERROR "rig layout source check failed:\n  ${report}")
endif()
message(STATUS "rig layout source check: the safety side does not name the placement, the alias functions are free of it, a placement press touches no camera")
