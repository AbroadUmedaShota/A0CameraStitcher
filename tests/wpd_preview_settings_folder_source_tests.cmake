# The development preview works out where its settings and records sit from the same known folder as the product Agent, through the
# functions of wpd_agent_paths.hpp, and never from an environment variable. Reads the files only; runs nothing and touches no real folder.
#
#  1. In the WPD sources of the preview and the Agent (src/phase0/experimental/wpd_* and src/phase0/include/a0/phase0/experimental/wpd_*),
#     with the comments removed, there is no DefaultIdentityMapPath, LOCALAPPDATA, _dupenv_s, _wdupenv_s, getenv, _wgetenv,
#     ExpandEnvironmentStrings and no GetEnvironmentVariable. The one exception, named here, is the layout smoke's screenshot folder
#     (A0_LAYOUT_SHOT_DIR, in wpd_dual_preview_ui.hpp, once): it is where a test writes pictures, not a place of the settings or the records.
#     The Agent's own sources and the Phase 0 command line (src/phase0/phase0.cpp, src/phase0/main.cpp, src/phase0/hardware_camera_agent.cpp)
#     are outside these directories and are not changed by this check.
#  2. The known folder is asked for by wpd_agent_paths.hpp (once, in WpdAppDataFolder) and by no other file of those directories.
#     The settings write's record (wpd_settings_write.hpp, ProductD810SettingsWriteFolder) is worked out by WpdAppDataFolder as well,
#     so the development preview and the camera agent keep one record in one folder.
#     The capture record store (src/phase0/record_store and its headers) is scanned as well: it asks the known folder for nothing and reads
#     no environment variable. Its one place of the known folder (record_root_system.cpp) calls WpdAppDataFolder and nothing else, so the
#     places of the holds and the records cannot come apart from the places of the settings.
#  3. Each of the six files of the preview that work a place out calls the known folder functions, and the main file includes the header.
#  4. The check is not blind: the same check fails on a copy of each source with one forbidden word added, and does not fail on a copy
#     with the word added in a comment only.
# -DSOURCE_ROOT=<repository root>
if(NOT DEFINED SOURCE_ROOT OR NOT IS_DIRECTORY "${SOURCE_ROOT}")
    message(FATAL_ERROR "preview settings folder source check: SOURCE_ROOT is not given")
endif()
set(experimental "${SOURCE_ROOT}/src/phase0/experimental")
set(shared "${SOURCE_ROOT}/src/phase0/include/a0/phase0/experimental")

file(GLOB scanned_experimental "${experimental}/wpd_*")
file(GLOB scanned_shared "${shared}/wpd_*")
file(GLOB scanned_store
    "${SOURCE_ROOT}/src/phase0/record_store/*.cpp"
    "${SOURCE_ROOT}/src/phase0/record_store/detail/*.hpp"
    "${SOURCE_ROOT}/src/phase0/include/a0/phase0/record_store/*.hpp")
list(LENGTH scanned_store scanned_store_count)
if(scanned_store_count LESS 10)
    message(FATAL_ERROR "preview settings folder source check: only ${scanned_store_count} record store files found: the check may be blind")
endif()
set(scanned ${scanned_experimental} ${scanned_shared} ${scanned_store})
list(LENGTH scanned scanned_count)
if(scanned_count LESS 15)
    message(FATAL_ERROR "preview settings folder source check: only ${scanned_count} files found: the check may be blind")
endif()

set(forbidden_words "DefaultIdentityMapPath" "LOCALAPPDATA" "_dupenv_s" "_wdupenv_s" "getenv" "_wgetenv" "ExpandEnvironmentStrings" "GetEnvironmentVariable")
set(allowed_environment_file "wpd_dual_preview_ui.hpp")
set(allowed_environment_text "GetEnvironmentVariableW(L\"A0_LAYOUT_SHOT_DIR\"")

# The text without the comments of the lines (// to the end of a line). A line is split on the first //, which no string of these files has.
function(strip_comments text out)
    string(REPLACE "\r\n" "\n" text "${text}")
    string(REPLACE ";" "@SC@" text "${text}")
    string(REPLACE "[" "@LB@" text "${text}")
    string(REPLACE "]" "@RB@" text "${text}")
    string(REPLACE "\n" ";" lines "${text}")
    set(kept "")
    foreach(line IN LISTS lines)
        string(FIND "${line}" "//" at)
        if(NOT at EQUAL -1)
            string(SUBSTRING "${line}" 0 ${at} line)
        endif()
        string(APPEND kept "${line}\n")
    endforeach()
    set(${out} "${kept}" PARENT_SCOPE)
endfunction()

# Puts every violation of 1 for one file into ${out}. `name` is the file name without a folder.
function(check_environment name text out)
    strip_comments("${text}" code)
    set(violations "")
    foreach(word IN LISTS forbidden_words)
        string(FIND "${code}" "${word}" at)
        if(at EQUAL -1)
            continue()
        endif()
        if("${name}" STREQUAL "${allowed_environment_file}" AND "${word}" STREQUAL "GetEnvironmentVariable")
            string(REPLACE "${allowed_environment_text}" "" without_allowed "${code}")
            string(FIND "${without_allowed}" "${word}" still)
            string(REGEX MATCHALL "GetEnvironmentVariable" every "${code}")
            list(LENGTH every every_count)
            if(still EQUAL -1 AND every_count EQUAL 1)
                continue()
            endif()
        endif()
        list(APPEND violations "${name}: ${word}")
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# 1 and 2.
set(known_folder_askers "")
foreach(file IN LISTS scanned)
    get_filename_component(name "${file}" NAME)
    file(READ "${file}" text)
    check_environment("${name}" "${text}" violations)
    if(violations)
        string(REPLACE ";" "\n  " shown "${violations}")
        message(FATAL_ERROR "preview settings folder source check: an environment read or the Phase 0 default location:\n  ${shown}")
    endif()
    strip_comments("${text}" code)
    string(REGEX MATCHALL "SHGetKnownFolderPath" asks "${code}")
    list(LENGTH asks ask_count)
    if(ask_count GREATER 0)
        list(APPEND known_folder_askers "${name}=${ask_count}")
    endif()
endforeach()
set(expected_askers "wpd_agent_paths.hpp=1")
list(SORT known_folder_askers)
list(SORT expected_askers)
if(NOT "${known_folder_askers}" STREQUAL "${expected_askers}")
    message(FATAL_ERROR "preview settings folder source check: the known folder is asked for by [${known_folder_askers}], expected [${expected_askers}]")
endif()

# 3. What each file calls (the names are the functions of wpd_agent_paths.hpp).
function(expect_calls file)
    file(READ "${experimental}/${file}" text)
    strip_comments("${text}" code)
    foreach(function IN LISTS ARGN)
        string(REGEX MATCHALL "${function}[(][)]" calls "${code}")
        if(NOT calls)
            message(FATAL_ERROR "preview settings folder source check: ${file} does not call ${function}()")
        endif()
    endforeach()
endfunction()
expect_calls(wpd_dual_preview_camera.hpp AgentIdentityMapPath WpdAppDataFolder)
expect_calls(wpd_dual_preview_live_probe.hpp WpdAppDataFolder)
expect_calls(wpd_dual_preview_main.cpp AgentIdentityMapPath WpdPhase0Folder)
expect_calls(wpd_dual_preview_ui.hpp WpdPhase0Folder WpdAppDataFolder)
expect_calls(wpd_recalibration_ui.hpp WpdPhase0Folder WpdAppDataFolder)
expect_calls(wpd_settings_write_ui.hpp AgentIdentityMapPath)
# The settings write's record folder: <WpdAppDataFolder>\settings-write, asked of WpdAppDataFolder and of nothing else.
file(READ "${shared}/wpd_settings_write.hpp" settings_write_text)
strip_comments("${settings_write_text}" settings_write_code)
if(NOT settings_write_code MATCHES "WpdAppDataFolder[(][)] / L\"settings-write\"")
    message(FATAL_ERROR "preview settings folder source check: wpd_settings_write.hpp does not keep its record in WpdAppDataFolder() / settings-write")
endif()
string(REGEX MATCHALL "SHGetKnownFolderPath|FOLDERID_" settings_write_other "${settings_write_code}")
if(settings_write_other)
    message(FATAL_ERROR "preview settings folder source check: wpd_settings_write.hpp asks for the known folder another way: ${settings_write_other}")
endif()
# The one place where the record store asks for the known folder: it calls WpdAppDataFolder and nothing else of the sort.
file(READ "${SOURCE_ROOT}/src/phase0/record_store/record_root_system.cpp" store_system_text)
strip_comments("${store_system_text}" store_system_code)
string(REGEX MATCHALL "WpdAppDataFolder[(][)]" store_calls "${store_system_code}")
if(NOT store_calls)
    message(FATAL_ERROR "preview settings folder source check: record_root_system.cpp does not call WpdAppDataFolder()")
endif()
string(REGEX MATCHALL "AgentIdentityMapPath|WpdPhase0Folder|SHGetKnownFolderPath|FOLDERID_" store_other "${store_system_code}")
if(store_other)
    message(FATAL_ERROR "preview settings folder source check: record_root_system.cpp asks for the known folder another way: ${store_other}")
endif()
file(READ "${experimental}/wpd_dual_preview_main.cpp" main_text)
if(NOT main_text MATCHES "#include \"a0/phase0/experimental/wpd_agent_paths[.]hpp\"")
    message(FATAL_ERROR "preview settings folder source check: wpd_dual_preview_main.cpp does not include wpd_agent_paths.hpp")
endif()

# 4. The check is not blind.
file(READ "${experimental}/wpd_dual_preview_ui.hpp" ui_text)
foreach(word IN LISTS forbidden_words)
    check_environment("${allowed_environment_file}" "${ui_text}\nvoid injected(){${word}(0)}\n" mutated)
    if(NOT mutated)
        message(FATAL_ERROR "preview settings folder source check: the check did not see an added ${word}")
    endif()
    check_environment("${allowed_environment_file}" "${ui_text}\n// ${word}(0)\n" in_comment)
    if(in_comment)
        message(FATAL_ERROR "preview settings folder source check: the check stopped at ${word} in a comment: ${in_comment}")
    endif()
endforeach()
# The record store is covered by the same check: a forbidden word in its sources is seen, and a known folder asker in them is counted.
check_environment("record_root_system.cpp" "${store_system_text}\nvoid injected(){getenv(0)}\n" store_mutated)
if(NOT store_mutated)
    message(FATAL_ERROR "preview settings folder source check: the check did not see an environment read added to a record store source")
endif()
check_environment("record_root_system.cpp" "${store_system_text}\n// getenv(0)\n" store_in_comment)
if(store_in_comment)
    message(FATAL_ERROR "preview settings folder source check: the check stopped at getenv in a comment of a record store source")
endif()
strip_comments("${store_system_text}\nvoid injected(){SHGetKnownFolderPath(0)}\n" store_asker_code)
string(REGEX MATCHALL "SHGetKnownFolderPath" store_askers "${store_asker_code}")
if(NOT store_askers)
    message(FATAL_ERROR "preview settings folder source check: the check did not count a known folder asker added to a record store source")
endif()
string(REGEX MATCHALL "AgentIdentityMapPath|WpdPhase0Folder|SHGetKnownFolderPath|FOLDERID_" store_other_mutated "${store_asker_code}")
if(NOT store_other_mutated)
    message(FATAL_ERROR "preview settings folder source check: the check did not see another way to ask the known folder in record_root_system.cpp")
endif()
# A second GetEnvironmentVariable beside the named one in the same file is seen.
check_environment("${allowed_environment_file}" "${ui_text}\nvoid injected(){GetEnvironmentVariableW(L\"OTHER\",0,0)}\n" second)
if(NOT second)
    message(FATAL_ERROR "preview settings folder source check: the check did not see a second GetEnvironmentVariable beside the named one")
endif()
message(STATUS "preview settings folder source check: ${scanned_count} WPD sources have no environment read, the known folder is asked for in one file, and the preview calls the functions")
