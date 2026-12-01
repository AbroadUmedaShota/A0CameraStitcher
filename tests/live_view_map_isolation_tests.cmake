cmake_minimum_required(VERSION 3.24)
# The check of the measured Live View map at the end of configure (cmake/a0_live_view_map.cmake), on small configure-only projects
# (-DLIVE_VIEW_MAP_MODULE=<cmake/a0_live_view_map.cmake> -DTEST_ROOT=<folder>). Each case has its own folders. No compiler is used: a deferred
# call registered after the case stops the configure step with a marker when every check before it passed, so no project is generated.
# The values given in a case are made up. The name of the measured target and of its folder are spelled here so that this file does not hold them.
foreach(a0_required LIVE_VIEW_MAP_MODULE TEST_ROOT)
    if(NOT DEFINED ${a0_required} OR "${${a0_required}}" STREQUAL "")
        message(FATAL_ERROR "${a0_required} is required")
    endif()
endforeach()
get_filename_component(LIVE_VIEW_MAP_MODULE "${LIVE_VIEW_MAP_MODULE}" ABSOLUTE)
get_filename_component(TEST_ROOT "${TEST_ROOT}" ABSOLUTE)
string(CONCAT a0_measured "a0_live_view_map_" "measured")
string(CONCAT a0_measured_folder "live-view-map/" "measured")
set(a0_marker "A0_LIVE_VIEW_MAP_CASE_ACCEPTED")
# How a case declares the development window. The real window and the Agent are executables: their private link stays out of
# INTERFACE_LINK_LIBRARIES. A static library records the same private link there as $<LINK_ONLY:...>, which the check counts as reaching the
# measured map, so a case that expects the check to pass must not use one. A case about what a library passes on sets a static library.
set(a0_window_declaration "add_executable(A0CameraStitcher.WpdDualPreview window.cpp)")

# `expected`: ACCEPT, or a regular expression of the refusal. `arguments`: extra -D arguments of the configure step.
function(check_case name expected arguments body)
    set(a0_source_dir "${TEST_ROOT}/${name}/source")
    set(a0_binary_dir "${TEST_ROOT}/${name}/build")
    file(REMOVE_RECURSE "${TEST_ROOT}/${name}")
    file(MAKE_DIRECTORY "${a0_source_dir}/sub")
    foreach(a0_file window.cpp agent.cpp other.cpp sub/sub.cpp)
        file(WRITE "${a0_source_dir}/${a0_file}" "")
    endforeach()
    file(WRITE "${a0_source_dir}/sub/CMakeLists.txt" "add_library(sub_library STATIC sub.cpp)\n")
    string(REPLACE "@MEASURED@" "${a0_measured}" a0_body "${body}")
    string(REPLACE "@MEASURED_FOLDER@" "${a0_measured_folder}" a0_body "${a0_body}")
    file(WRITE "${a0_source_dir}/CMakeLists.txt"
        "cmake_minimum_required(VERSION 3.24)\nproject(live_view_map_isolation NONE)\n"
        "include([==[${LIVE_VIEW_MAP_MODULE}]==])\n"
        "${a0_window_declaration}\nadd_library(other STATIC other.cpp)\n"
        "${a0_body}\n"
        "function(a0_case_marker)\n    message(FATAL_ERROR \"${a0_marker}\")\nendfunction()\n"
        "cmake_language(DEFER CALL a0_case_marker)\n")
    execute_process(COMMAND "${CMAKE_COMMAND}" -S "${a0_source_dir}" -B "${a0_binary_dir}" ${arguments}
        RESULT_VARIABLE a0_result OUTPUT_VARIABLE a0_output ERROR_VARIABLE a0_errors)
    set(a0_all "${a0_output}${a0_errors}")
    # cmake wraps a long message at a space, so a phrase of the expected pattern can be split by a line break: read every run of white space as one space.
    string(REGEX REPLACE "[ \t\r\n]+" " " a0_all "${a0_all}")
    if("${expected}" STREQUAL "ACCEPT")
        if(NOT a0_all MATCHES "${a0_marker}")
            message(FATAL_ERROR "${name}: expected the checks to pass, got ${a0_result}: ${a0_all}")
        endif()
    elseif(a0_all MATCHES "${a0_marker}" OR NOT a0_all MATCHES "${expected}")
        message(FATAL_ERROR "${name}: expected a refusal (${expected}), got ${a0_result}: ${a0_all}")
    endif()
    file(REMOVE_RECURSE "${TEST_ROOT}/${name}")
    message(STATUS "${name}: passed")
endfunction()

set(a0_refused "Live View map|live-view-map")
check_case(window_private ACCEPT "" "target_link_libraries(A0CameraStitcher.WpdDualPreview PRIVATE @MEASURED@)")
check_case(agent_private ACCEPT "" "add_executable(A0CameraStitcher.WpdCameraAgent agent.cpp)\ntarget_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE @MEASURED@)")
check_case(agent_public "${a0_refused}" "" "add_library(A0CameraStitcher.WpdCameraAgent STATIC agent.cpp)\ntarget_link_libraries(A0CameraStitcher.WpdCameraAgent PUBLIC @MEASURED@)")
check_case(other_nominal ACCEPT "" "target_link_libraries(other PRIVATE a0_live_view_map_nominal)")
check_case(other_synthetic ACCEPT "" "target_link_libraries(other PRIVATE a0_live_view_map_synthetic)")
set(a0_window_declaration "add_library(A0CameraStitcher.WpdDualPreview STATIC window.cpp)")
check_case(window_public "${a0_refused}" "" "target_link_libraries(A0CameraStitcher.WpdDualPreview PUBLIC @MEASURED@)\ntarget_link_libraries(other PRIVATE A0CameraStitcher.WpdDualPreview)")
set(a0_window_declaration "add_executable(A0CameraStitcher.WpdDualPreview window.cpp)")
check_case(other_private "${a0_refused}" "" "target_link_libraries(other PRIVATE @MEASURED@)")
check_case(other_transitive "${a0_refused}" "" "add_library(bridge INTERFACE)\ntarget_link_libraries(bridge INTERFACE @MEASURED@)\ntarget_link_libraries(other PRIVATE bridge)")
check_case(alias "${a0_refused}" "" "add_library(map_alias ALIAS @MEASURED@)\ntarget_link_libraries(other PRIVATE map_alias)")
check_case(imported "${a0_refused}" ""
    "add_library(map_imported INTERFACE IMPORTED)\nset_property(TARGET map_imported PROPERTY INTERFACE_INCLUDE_DIRECTORIES \"\${CMAKE_BINARY_DIR}/generated/@MEASURED_FOLDER@\")\ntarget_link_libraries(other PRIVATE map_imported)")
check_case(imported_colons "${a0_refused}" ""
    "add_library(maps::measured INTERFACE IMPORTED)\nset_property(TARGET maps::measured PROPERTY INTERFACE_INCLUDE_DIRECTORIES \"\${CMAKE_BINARY_DIR}/generated/@MEASURED_FOLDER@\")\ntarget_link_libraries(other PRIVATE \"$<LINK_ONLY:maps::measured>\")")
check_case(include_folder "${a0_refused}" "" "target_include_directories(other PRIVATE \"\${CMAKE_BINARY_DIR}/generated/@MEASURED_FOLDER@\")")
check_case(include_backslash_upper "${a0_refused}" ""
    "string(REPLACE \"/\" \"\\\\\" a0_folder \"\${CMAKE_BINARY_DIR}/GENERATED/LIVE-VIEW-MAP/./MEASURED\")\nset_property(TARGET other PROPERTY INCLUDE_DIRECTORIES \"\${a0_folder}\")")
check_case(include_parent "${a0_refused}" "" "target_include_directories(other PRIVATE \"\${CMAKE_BINARY_DIR}/generated/live-view-map\")")
check_case(option_include "${a0_refused}" "" "target_compile_options(other PRIVATE \"/I\${CMAKE_BINARY_DIR}/generated/@MEASURED_FOLDER@\")")
check_case(option_force_include "${a0_refused}" "" "target_compile_options(other PRIVATE \"/FI\${CMAKE_BINARY_DIR}/generated/@MEASURED_FOLDER@/a0_live_view_map_values.hpp\")")
check_case(precompiled_header "${a0_refused}" "" "set_property(TARGET other PROPERTY PRECOMPILE_HEADERS \"\${CMAKE_BINARY_DIR}/generated/@MEASURED_FOLDER@/a0_live_view_map_values.hpp\")")
check_case(flags "${a0_refused}" "" "string(APPEND CMAKE_CXX_FLAGS \" /I\${CMAKE_BINARY_DIR}/generated/@MEASURED_FOLDER@\")")
check_case(subdirectory "subdirectory" "" "add_subdirectory(sub)")
# Made-up values: a leading zero in the integer part is refused (C++ would read it as an octal number).
check_case(leading_zero "four numbers" "-DA0_WPD_LIVE_VIEW_MAP_A=08,0.0864,0.3,-0.2;-DA0_WPD_LIVE_VIEW_MAP_B=0.0873,0.0864,1.0,0.4" "")
message(STATUS "live view map isolation: every case passed")
