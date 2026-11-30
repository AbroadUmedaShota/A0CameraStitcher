# S, the Live View-to-capture correspondence of each body (#309, ADR-0036 decision 1 item 2), as the build gets it.
#
# Two cache values, one per body, each "scale_x,scale_y,offset_x,offset_y" (live = scale * raw + offset, stored order, for the 640x424
# Live View frame). Both empty (the default): the nominal S is used. Both set: the numbers are written to a generated header of this build
# folder and reach only the targets named in A0_LIVE_VIEW_MAP_MEASURED_USERS. The values are never written to this repository (AGENTS.md):
# pass them on the command line of the operator PC's configure, never in a file under version control, and never in build/reference.
# The configure output says only that values are set; the log of a program carries a label of eight hex digits, not the values.
#
# The header live_view_frame_map.hpp includes a0_live_view_map_values.hpp, which is not in the source tree. This file writes it three times,
# with different content, into three folders of the build folder, and a target gets the folder it is allowed to read by linking the INTERFACE
# target of that folder:
#
#   a0_live_view_map_measured   generated/live-view-map/measured/   the cache values (label: eight hex digits of their SHA-256, or
#                                                                     "synthetic" when they are the made-up values below); without cache
#                                                                     values the nominal S (label "none")
#   a0_live_view_map_nominal    generated/live-view-map/nominal/    always the nominal S (label "none"): every other target that reads S
#   a0_live_view_map_synthetic  generated/live-view-map/synthetic/  the made-up values below (label "synthetic"), for the tests of S
#
# Only the targets of A0_LIVE_VIEW_MAP_MEASURED_USERS may link the measured folder, and only privately. The check runs at the end of the
# configure step over every target of the top-level directory and stops the configure step otherwise. A header of the three folders holds
# numbers, a label, the source of the numbers and a detect_mismatch line (a program that mixes translation units made with different labels
# does not link); it has no #if and no #include.

include("${CMAKE_CURRENT_LIST_DIR}/a0_link_isolation.cmake")

set(A0_WPD_LIVE_VIEW_MAP_A "" CACHE STRING "S of CAM-A for the 640x424 Live View frame: scale_x,scale_y,offset_x,offset_y (development preview only; never commit the values)")
set(A0_WPD_LIVE_VIEW_MAP_B "" CACHE STRING "S of CAM-B for the 640x424 Live View frame: scale_x,scale_y,offset_x,offset_y (development preview only; never commit the values)")

# The made-up values of the tests of S. They are not measured: the nominal scale (640/7360 across, 424/4912 down) times a made-up factor
# (A: 1.0035 across and 1.0020 down; B: 1.0050 across and 1.0010 down), rounded to 10 digits, and an offset chosen by hand. They stand for no
# camera; tests/live_view_frame_map_tests.cpp checks how they are made.
set(A0_LIVE_VIEW_MAP_SYNTHETIC_A "0.0872608696,0.0864918567,0.3,-0.2")
set(A0_LIVE_VIEW_MAP_SYNTHETIC_B "0.0873913043,0.0864055375,1.0,0.4")

# The targets that may link a0_live_view_map_measured (privately): the development window. Nothing else, test binaries and the Agent included
# (the Agent's build folder takes no values: cmake/a0_wpd_camera_agent_isolation.cmake).
set(A0_LIVE_VIEW_MAP_MEASURED_USERS A0CameraStitcher.WpdDualPreview)

set(a0_live_view_map_dir "${CMAKE_BINARY_DIR}/generated/live-view-map")

# Writes the generated header of one folder. `numbers_A` and `numbers_B` are "scale_x,scale_y,offset_x,offset_y"; both empty: the nominal S,
# written as the expressions that live_view_frame_map.hpp compares with its own nominal S.
function(a0_live_view_map_write_header kind has_values provenance label numbers_A numbers_B)
    if(has_values)
        set(a0_has_values "true")
        foreach(a0_side A B)
            string(REPLACE "," ";" a0_list "${numbers_${a0_side}}")
            list(GET a0_list 0 a0_scale_x)
            list(GET a0_list 1 a0_scale_y)
            list(GET a0_list 2 a0_offset_x)
            list(GET a0_list 3 a0_offset_y)
            set(a0_numbers_${a0_side}
                "inline constexpr double k${a0_side}ScaleX = ${a0_scale_x}, k${a0_side}ScaleY = ${a0_scale_y}, k${a0_side}OffsetX = ${a0_offset_x}, k${a0_side}OffsetY = ${a0_offset_y};")
        endforeach()
    else()
        set(a0_has_values "false")
        foreach(a0_side A B)
            set(a0_numbers_${a0_side}
                "inline constexpr double k${a0_side}ScaleX = 640.0 / 7360.0, k${a0_side}ScaleY = 424.0 / 4912.0, k${a0_side}OffsetX = 0.0, k${a0_side}OffsetY = 0.0;")
        endforeach()
    endif()
    set(a0_content "// Written by cmake/a0_live_view_map.cmake at the configure step of this build folder. Not part of the sources; never commit it.\n")
    string(APPEND a0_content "#pragma once\n")
    if(MSVC)
        string(APPEND a0_content "#pragma detect_mismatch(\"a0_live_view_map\", \"${label}\")\n")
    endif()
    string(APPEND a0_content "namespace a0::phase0::experimental::live_view_map_values {\n")
    string(APPEND a0_content "// Whether the eight numbers are values of a body or a test (false: the nominal S).\n")
    string(APPEND a0_content "inline constexpr bool kHasValues = ${a0_has_values};\n")
    string(APPEND a0_content "// Where the numbers come from: measured, nominal or synthetic.\n")
    string(APPEND a0_content "inline constexpr const char* kProvenance = \"${provenance}\";\n")
    string(APPEND a0_content "// A label of the numbers for a log line: eight hex digits, none or synthetic. Never the numbers.\n")
    string(APPEND a0_content "inline constexpr const char* kLabel = \"${label}\";\n")
    string(APPEND a0_content "${a0_numbers_A}\n${a0_numbers_B}\n")
    string(APPEND a0_content "}  // namespace a0::phase0::experimental::live_view_map_values\n")
    # The file is written only when its content changed, so that a configure step that changes nothing does not rebuild what reads it.
    file(CONFIGURE OUTPUT "${a0_live_view_map_dir}/${kind}/a0_live_view_map_values.hpp" CONTENT "${a0_content}" @ONLY NEWLINE_STYLE UNIX)
endfunction()

set(a0_live_view_map_has_values OFF)
set(a0_live_view_map_measured_provenance "nominal")
set(a0_live_view_map_measured_label "none")
if(NOT "${A0_WPD_LIVE_VIEW_MAP_A}" STREQUAL "" OR NOT "${A0_WPD_LIVE_VIEW_MAP_B}" STREQUAL "")
    if("${A0_WPD_LIVE_VIEW_MAP_A}" STREQUAL "" OR "${A0_WPD_LIVE_VIEW_MAP_B}" STREQUAL "")
        message(FATAL_ERROR "A0_WPD_LIVE_VIEW_MAP_A and A0_WPD_LIVE_VIEW_MAP_B must both be set or both be empty.")
    endif()
    # The integer part has no leading zero: C++ reads 010 as an octal number, which is not the number that the label was made from.
    set(a0_live_view_map_number "[-+]?(0|[1-9][0-9]*)(\\.[0-9]+)?([eE][-+]?[0-9]+)?")
    foreach(a0_live_view_map_side A B)
        # The value is not echoed: a malformed one is still a measured value.
        if(NOT "${A0_WPD_LIVE_VIEW_MAP_${a0_live_view_map_side}}" MATCHES "^${a0_live_view_map_number},${a0_live_view_map_number},${a0_live_view_map_number},${a0_live_view_map_number}$")
            message(FATAL_ERROR "A0_WPD_LIVE_VIEW_MAP_${a0_live_view_map_side} must be four numbers scale_x,scale_y,offset_x,offset_y separated by commas (no spaces, no leading zero in the integer part).")
        endif()
    endforeach()
    file(TO_CMAKE_PATH "${CMAKE_BINARY_DIR}" a0_live_view_map_binary_dir)
    string(TOLOWER "${a0_live_view_map_binary_dir}" a0_live_view_map_binary_dir)
    if(a0_live_view_map_binary_dir MATCHES "(^|/)build/reference(/|$)")
        message(FATAL_ERROR "A0_WPD_LIVE_VIEW_MAP_A and A0_WPD_LIVE_VIEW_MAP_B must not be set in a build folder named build/reference "
            "(${CMAKE_BINARY_DIR}). Configure a development preview with measured values in its own folder.")
    endif()
    set(a0_live_view_map_has_values ON)
    if("${A0_WPD_LIVE_VIEW_MAP_A}" STREQUAL "${A0_LIVE_VIEW_MAP_SYNTHETIC_A}" AND "${A0_WPD_LIVE_VIEW_MAP_B}" STREQUAL "${A0_LIVE_VIEW_MAP_SYNTHETIC_B}")
        # The made-up values of the tests: a program of this folder says so instead of showing a label of a body.
        set(a0_live_view_map_measured_provenance "synthetic")
        set(a0_live_view_map_measured_label "synthetic")
    else()
        string(SHA256 a0_live_view_map_digest "${A0_WPD_LIVE_VIEW_MAP_A}|${A0_WPD_LIVE_VIEW_MAP_B}")
        string(SUBSTRING "${a0_live_view_map_digest}" 0 8 a0_live_view_map_digest)
        set(a0_live_view_map_measured_provenance "measured")
        set(a0_live_view_map_measured_label "${a0_live_view_map_digest}")
    endif()
    message(STATUS "A0_WPD_LIVE_VIEW_MAP_A and A0_WPD_LIVE_VIEW_MAP_B: values set (not shown), label ${a0_live_view_map_measured_label}")
else()
    message(STATUS "A0_WPD_LIVE_VIEW_MAP_A and A0_WPD_LIVE_VIEW_MAP_B: empty, the nominal S is used")
endif()

a0_live_view_map_write_header(measured "${a0_live_view_map_has_values}" "${a0_live_view_map_measured_provenance}" "${a0_live_view_map_measured_label}"
    "${A0_WPD_LIVE_VIEW_MAP_A}" "${A0_WPD_LIVE_VIEW_MAP_B}")
a0_live_view_map_write_header(nominal OFF "nominal" "none" "" "")
a0_live_view_map_write_header(synthetic ON "synthetic" "synthetic" "${A0_LIVE_VIEW_MAP_SYNTHETIC_A}" "${A0_LIVE_VIEW_MAP_SYNTHETIC_B}")

foreach(a0_live_view_map_kind measured nominal synthetic)
    add_library(a0_live_view_map_${a0_live_view_map_kind} INTERFACE)
    target_include_directories(a0_live_view_map_${a0_live_view_map_kind} INTERFACE "${a0_live_view_map_dir}/${a0_live_view_map_kind}")
endforeach()

# At the end of the configure step, over every target of the top-level directory: a target that is not in A0_LIVE_VIEW_MAP_MEASURED_USERS
# must not link a0_live_view_map_measured or have its folder as an include directory, and a target that is must not pass it on to what
# links it (a static library made with a PUBLIC or INTERFACE link would carry it to a test binary). A target defined further down the
# top-level file, or added later, is covered without being named here.
function(a0_assert_live_view_map_measured_reached_only_by)
    if(NOT TARGET a0_live_view_map_measured)
        message(FATAL_ERROR "a0_live_view_map_measured is checked but not defined")
    endif()
    get_property(a0_all_targets DIRECTORY "${CMAKE_SOURCE_DIR}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(a0_target IN LISTS a0_all_targets)
        if("${a0_target}" STREQUAL "a0_live_view_map_measured")
            continue()
        endif()
        if("${a0_target}" IN_LIST ARGN)
            set(a0_properties INTERFACE_LINK_LIBRARIES INTERFACE_INCLUDE_DIRECTORIES)
        else()
            set(a0_properties LINK_LIBRARIES INTERFACE_LINK_LIBRARIES INCLUDE_DIRECTORIES INTERFACE_INCLUDE_DIRECTORIES)
        endif()
        foreach(a0_property IN LISTS a0_properties)
            get_target_property(a0_entries "${a0_target}" ${a0_property})
            if("${a0_entries}" STREQUAL "" OR "${a0_entries}" MATCHES "NOTFOUND$")
                continue()
            endif()
            if("${a0_entries}" MATCHES "a0_live_view_map_measured" OR "${a0_entries}" MATCHES "live-view-map/measured")
                message(FATAL_ERROR "${a0_target} reaches the measured Live View map (${a0_property}). Only ${ARGN} may link a0_live_view_map_measured, and "
                    "only privately; every other target that reads S links a0_live_view_map_nominal (or a0_live_view_map_synthetic for the tests of S).")
            endif()
        endforeach()
    endforeach()
endfunction()
a0_defer_to_end_of_configure(a0_assert_live_view_map_measured_reached_only_by ${A0_LIVE_VIEW_MAP_MEASURED_USERS})
