# The picture of C without a window (src/phase0/include/a0/phase0/experimental/live_composite_frame.hpp) is made ahead of the stage in which the
# production Camera Agent draws C. Until a change of that stage includes it, the Agent must not carry it. This reads the preprocessed
# translation units of the real Agent build (the same files as wpd_camera_agent_source_contracts: the Agent's main and the other units of the
# executable and of the libraries it links, preprocessed with the definitions and include paths of the Agent target) and fails when any of them
# names the header or one of its functions or types. The change that opens the stage removes this test together with the line of the Agent that
# includes the header.
#
# Blindness: the check is run again on copies of the Agent's main with one change made on purpose (a line directive of the header, a function of
# it) and must find each; and what it reads must be the real Agent (its argument names are in it).
#
# -DAGENT_PP=<file> -DUNIT_PP_LIST=<files separated by "|">
foreach(required AGENT_PP UNIT_PP_LIST)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "live composite frame not-enabled check: ${required} is not given")
    endif()
endforeach()
if(NOT EXISTS "${AGENT_PP}")
    message(FATAL_ERROR "live composite frame not-enabled check: ${AGENT_PP} does not exist; build the Agent's check target first")
endif()
string(REPLACE "|" ";" unit_pp_files "${UNIT_PP_LIST}")

set(names
    live_composite_frame
    DrawLiveComposite LiveCompositeChoice LiveCompositeFrame LiveCompositeOutcome LiveCompositeUtf8Of LiveCompositeDrawFailedText
    ReduceLiveFrame ReduceLivePair LiveReducedPair LiveFramePixels LiveFramePixelsOf BakedChoiceInForce kLiveFrameReducedDimension)

# The names that a preprocessed text holds. The file name is looked for in lower case (a line directive spells the path as the compiler got it).
function(a0_live_composite_hits text out)
    set(found "")
    string(TOLOWER "${text}" lower)
    foreach(name IN LISTS names)
        string(TOLOWER "${name}" lower_name)
        string(FIND "${lower}" "${lower_name}" at)
        if(NOT at EQUAL -1)
            list(APPEND found "${name}")
        endif()
    endforeach()
    set(${out} "${found}" PARENT_SCOPE)
endfunction()

file(READ "${AGENT_PP}" agent_text)
string(LENGTH "${agent_text}" agent_length)
if(agent_length LESS 100000)
    message(FATAL_ERROR "live composite frame not-enabled check: the Agent's preprocessed main is only ${agent_length} characters; it reads nothing real")
endif()
string(FIND "${agent_text}" "--pipe-name" argument_at)
if(argument_at EQUAL -1)
    message(FATAL_ERROR "live composite frame not-enabled check: the Agent's argument names are not in its preprocessed main")
endif()

set(failures 0)
set(texts "${AGENT_PP}")
foreach(unit_file IN LISTS unit_pp_files)
    if(NOT EXISTS "${unit_file}")
        message(FATAL_ERROR "live composite frame not-enabled check: ${unit_file} does not exist; build the Agent's check target first")
    endif()
    list(APPEND texts "${unit_file}")
endforeach()
list(LENGTH texts unit_count)
foreach(file IN LISTS texts)
    file(READ "${file}" text)
    a0_live_composite_hits("${text}" hits)
    if(NOT "${hits}" STREQUAL "")
        message(SEND_ERROR "the Agent's translation unit ${file} names the picture of C: ${hits}")
        math(EXPR failures "${failures}+1")
    endif()
endforeach()

# Blindness: the same check on copies with one change made on purpose.
a0_live_composite_hits("${agent_text}#line 1 \"C:\\\\repo\\\\src\\\\phase0\\\\include\\\\a0\\\\phase0\\\\experimental\\\\live_composite_frame.hpp\"\n" hit_line)
if("${hit_line}" STREQUAL "")
    message(SEND_ERROR "the check does not see the header named by a line directive")
    math(EXPR failures "${failures}+1")
endif()
foreach(name IN LISTS names)
    a0_live_composite_hits("${agent_text}\nvoid injected(){${name}(0);}\n" hit_name)
    if("${hit_name}" STREQUAL "")
        message(SEND_ERROR "the check does not see ${name} when it is put in")
        math(EXPR failures "${failures}+1")
    endif()
endforeach()

if(failures GREATER 0)
    message(FATAL_ERROR "live composite frame not-enabled check: ${failures} failure(s)")
endif()
message(STATUS "live composite frame not-enabled check: ${unit_count} translation units read, none names the picture of C")
