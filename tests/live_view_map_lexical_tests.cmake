cmake_minimum_required(VERSION 3.25)

# Where the measured Live View map S may be named (-DSOURCE_ROOT=<repository> -DGIT=<git>). Reads the files that git tracks; runs nothing.
#
# The check of the measured map at the end of configure (cmake/a0_live_view_map.cmake) sees links, include directories and options. A custom
# command, a test or a copy step that reads or copies the generated header is outside it, and so is a source that reads the generated numbers
# without the one reader. This check reads the text instead:
#   - the name of the measured INTERFACE target and the path of its folder (any case, either slash) appear only in cmake/a0_live_view_map.cmake,
#     in the Agent's stops (cmake/a0_wpd_camera_agent_isolation.cmake, which let that folder through by name) and on the lines of CMakeLists.txt
#     that link it to a program of A0_LIVE_VIEW_MAP_MEASURED_USERS (one line per program);
#   - the namespace of the generated numbers and the two constants made from them appear only in live_view_frame_map.hpp, whose LiveViewMapsFor
#     is the one reader.
# The words are spelled here so that this file does not hold them. The check is not blind: it must fail on texts with one such line added.
# Only file names and line counts are printed, never a line.
foreach(a0_required SOURCE_ROOT GIT)
    if(NOT DEFINED ${a0_required} OR "${${a0_required}}" STREQUAL "")
        message(FATAL_ERROR "live view map lexical check: ${a0_required} is not given")
    endif()
endforeach()

string(CONCAT a0_measured_target "a0_live_view_map_" "measured")
string(CONCAT a0_values_namespace "live_view_map_" "values::")
# Lower-case patterns of the measured target and folder; patterns of the generated numbers.
# Compared after backslashes are turned into slashes.
set(a0_measured_pattern "${a0_measured_target}([^a-z0-9_]|$)|live-view-map/measure[d]")
set(a0_values_pattern "live_view_map_value[s]::|kLiveViewMapBuild[AB]")
# The module that makes the folders.
set(a0_measured_owners "cmake/a0_live_view_map.cmake")
set(a0_values_owner "src/phase0/include/a0/phase0/experimental/live_view_frame_map.hpp")
# The lines of CMakeLists.txt that may name the measured target: the private link of each program that may read the values of a body.
set(a0_allowed_lines_CMakeLists.txt
    "^[ ]*target_link_libraries[(]A0CameraStitcher[.]WpdDualPreview PRIVATE ${a0_measured_target}[)][ ]*$"
    "^[ ]*target_link_libraries[(]A0CameraStitcher[.]WpdCameraAgent PRIVATE ${a0_measured_target}[)][ ]*$")
# The line of the Agent's stops that lets that one folder through by name.
set(a0_allowed_lines_cmake/a0_wpd_camera_agent_isolation.cmake
    "^set[(]A0_WPD_CAMERA_AGENT_ALLOWED_INTERFACE_LIBRARIES ${a0_measured_target}[)][ ]*$")
set(a0_line_limited_files "CMakeLists.txt" "cmake/a0_wpd_camera_agent_isolation.cmake")
set(a0_text_extensions .c .cpp .h .hpp .inl .ipp .cmake .txt .in .ps1 .psm1 .cs .xaml .csproj .props .targets .json .py .bat .cmd .yml .yaml)

# The violations of one file (`path` relative to the repository, `text` its content).
function(a0_lexical_check_file path text out_var)
    set(a0_violations "")
    string(TOLOWER "${text}" a0_lower)
    string(REPLACE "\\" "/" a0_lower "${a0_lower}")
    if(NOT "${path}" IN_LIST a0_measured_owners AND a0_lower MATCHES "${a0_measured_pattern}")
        if("${path}" IN_LIST a0_line_limited_files)
            string(REPLACE "\r\n" "\n" a0_unix "${text}")
            string(REPLACE ";" "@SC@" a0_unix "${a0_unix}")
            string(REPLACE "\n" ";" a0_lines "${a0_unix}")
            set(a0_bad 0)
            set(a0_used "")
            foreach(a0_line IN LISTS a0_lines)
                string(TOLOWER "${a0_line}" a0_line_lower)
                string(REPLACE "\\" "/" a0_line_lower "${a0_line_lower}")
                if(NOT a0_line_lower MATCHES "${a0_measured_pattern}")
                    continue()
                endif()
                set(a0_line_allowed FALSE)
                foreach(a0_allowed IN LISTS a0_allowed_lines_${path})
                    if(a0_line MATCHES "${a0_allowed}" AND NOT "${a0_allowed}" IN_LIST a0_used)
                        set(a0_line_allowed TRUE)
                        list(APPEND a0_used "${a0_allowed}")
                        break()
                    endif()
                endforeach()
                if(NOT a0_line_allowed)
                    math(EXPR a0_bad "${a0_bad}+1")
                endif()
            endforeach()
            if(a0_bad GREATER 0)
                list(APPEND a0_violations "${path} names the measured Live View map on ${a0_bad} line(s) that are not the lines allowed to name it")
            endif()
        else()
            list(APPEND a0_violations "${path} names the measured Live View map")
        endif()
    endif()
    if(NOT "${path}" STREQUAL "${a0_values_owner}" AND text MATCHES "${a0_values_pattern}")
        list(APPEND a0_violations "${path} reads the generated numbers of S without LiveViewMapsFor")
    endif()
    set(${out_var} "${a0_violations}" PARENT_SCOPE)
endfunction()

execute_process(COMMAND "${GIT}" -C "${SOURCE_ROOT}" ls-files
    RESULT_VARIABLE a0_git_result OUTPUT_VARIABLE a0_tracked ERROR_QUIET)
if(NOT a0_git_result EQUAL 0)
    message(FATAL_ERROR "live view map lexical check: git ls-files failed (${a0_git_result})")
endif()
string(REPLACE ";" "@SC@" a0_tracked "${a0_tracked}")
string(REPLACE "\n" ";" a0_tracked "${a0_tracked}")
set(a0_failures "")
set(a0_read 0)
set(a0_cmakelists_text "")
foreach(a0_path IN LISTS a0_tracked)
    if("${a0_path}" STREQUAL "" OR a0_path MATCHES "@SC@")
        continue()
    endif()
    get_filename_component(a0_extension "${a0_path}" LAST_EXT)
    string(TOLOWER "${a0_extension}" a0_extension)
    if(NOT "${a0_extension}" IN_LIST a0_text_extensions)
        continue()
    endif()
    if(NOT EXISTS "${SOURCE_ROOT}/${a0_path}" OR IS_DIRECTORY "${SOURCE_ROOT}/${a0_path}")
        continue()
    endif()
    file(READ "${SOURCE_ROOT}/${a0_path}" a0_text)
    math(EXPR a0_read "${a0_read}+1")
    if("${a0_path}" STREQUAL "CMakeLists.txt")
        set(a0_cmakelists_text "${a0_text}")
    endif()
    if("${a0_path}" STREQUAL "cmake/a0_wpd_camera_agent_isolation.cmake")
        set(a0_isolation_text "${a0_text}")
    endif()
    a0_lexical_check_file("${a0_path}" "${a0_text}" a0_violations)
    list(APPEND a0_failures ${a0_violations})
endforeach()
if(a0_read LESS 100 OR "${a0_cmakelists_text}" STREQUAL "")
    list(APPEND a0_failures "only ${a0_read} tracked text files were read, or CMakeLists.txt was not among them: the check may be blind")
endif()

# Blindness: texts with one line added must be reported.
function(a0_expect_reported name path text expected)
    a0_lexical_check_file("${path}" "${text}" a0_copy_violations)
    if(NOT a0_copy_violations MATCHES "${expected}")
        set(a0_failures "${a0_failures};blind: the check does not see ${name}" PARENT_SCOPE)
    endif()
endfunction()
a0_expect_reported("the target named in a test" "tests/sample.cmake" "target_link_libraries(x PRIVATE ${a0_measured_target})\n" "names the measured")
string(CONCAT a0_folder_line "file(COPY \"\${CMAKE_BINARY_DIR}/generated/LIVE-VIEW-MAP\\" "measured/x.hpp\" DESTINATION y)\n")
a0_expect_reported("the folder in another case and slash" "scripts/sample.cmake" "${a0_folder_line}" "names the measured")
a0_expect_reported("a second link in CMakeLists.txt" "CMakeLists.txt" "${a0_cmakelists_text}\ntarget_link_libraries(a0_other_tests PRIVATE ${a0_measured_target})\n" "CMakeLists.txt names")
a0_expect_reported("a comment in CMakeLists.txt" "CMakeLists.txt" "${a0_cmakelists_text}\n# links ${a0_measured_target}\n" "CMakeLists.txt names")
a0_expect_reported("a second line in the Agent's stops" "cmake/a0_wpd_camera_agent_isolation.cmake"
    "${a0_isolation_text}\n# ${a0_measured_target}\n" "a0_wpd_camera_agent_isolation.cmake names")
a0_expect_reported("the numbers read in a source" "src/phase0/sample.hpp" "double x = ${a0_values_namespace}kAScaleX;\n" "reads the generated numbers")
string(CONCAT a0_constant_line "auto m = kLiveViewMapBuild" "B;\n")
a0_expect_reported("a constant made from the numbers" "tests/sample.cpp" "${a0_constant_line}" "reads the generated numbers")

if(a0_failures)
    list(REMOVE_DUPLICATES a0_failures)
    string(REPLACE ";" "\n  " a0_shown "${a0_failures}")
    message(FATAL_ERROR "live view map lexical check failed:\n  ${a0_shown}")
endif()
message(STATUS "live view map lexical check: ${a0_read} tracked text files; the measured map is named only where it is linked, the numbers are read only by LiveViewMapsFor; the check also failed on every text that was changed on purpose")
