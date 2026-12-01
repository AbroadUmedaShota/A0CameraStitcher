# S, the Live View-to-capture correspondence of each body (#309, ADR-0036 decision 1 item 2), as the build gets it.
#
# Two cache values, one per body, each "scale_x,scale_y,offset_x,offset_y" (live = scale * raw + offset, stored order, for the 640x424
# Live View frame). Both empty (the default): the nominal S is used. Both set: the numbers are written to a generated header of this build
# folder and reach only the targets named in A0_LIVE_VIEW_MAP_MEASURED_USERS. The values are never written to this repository (AGENTS.md):
# pass them on the command line of the configure step on operator PC-1 (AGENTS.md), never in a file under version control, and never in build/reference.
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

set(A0_WPD_LIVE_VIEW_MAP_A "" CACHE STRING "S of CAM-A for the 640x424 Live View frame: scale_x,scale_y,offset_x,offset_y (read by the development window and the Camera Agent only; set on operator PC-1 only, never commit the values)")
set(A0_WPD_LIVE_VIEW_MAP_B "" CACHE STRING "S of CAM-B for the 640x424 Live View frame: scale_x,scale_y,offset_x,offset_y (read by the development window and the Camera Agent only; set on operator PC-1 only, never commit the values)")

# The made-up values of the tests of S. They are not measured: the nominal scale (640/7360 across, 424/4912 down) times a made-up factor
# (A: 1.0035 across and 1.0020 down; B: 1.0050 across and 1.0010 down), rounded to 10 digits, and an offset chosen by hand. They stand for no
# camera; tests/live_view_frame_map_tests.cpp checks how they are made.
set(A0_LIVE_VIEW_MAP_SYNTHETIC_A "0.0872608696,0.0864918567,0.3,-0.2")
set(A0_LIVE_VIEW_MAP_SYNTHETIC_B "0.0873913043,0.0864055375,1.0,0.4")

# The targets that may link a0_live_view_map_measured (privately): the development window and the production Camera Agent with the target that
# preprocesses its sources for the source checks (which takes the Agent's include directories). Nothing else: a test binary reads the nominal S or
# the made-up one. The Agent's own stops are in cmake/a0_wpd_camera_agent_isolation.cmake.
set(A0_LIVE_VIEW_MAP_MEASURED_USERS A0CameraStitcher.WpdDualPreview A0CameraStitcher.WpdCameraAgent A0CameraStitcher.WpdCameraAgent.Preprocess)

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

# A path or a list of paths as the checks below compare it: backslashes as slashes, lower case, "//" and "/./" folded.
function(a0_live_view_map_normalize text out_var)
    string(REPLACE "\\" "/" a0_text "${text}")
    string(TOLOWER "${a0_text}" a0_text)
    while(a0_text MATCHES "//" OR a0_text MATCHES "/[.]/")
        string(REGEX REPLACE "/+" "/" a0_text "${a0_text}")
        string(REPLACE "/./" "/" a0_text "${a0_text}")
    endwhile()
    set(${out_var} "${a0_text}" PARENT_SCOPE)
endfunction()

# The targets that `target` reaches through LINK_LIBRARIES and INTERFACE_LINK_LIBRARIES (transitively, `target` itself included; with
# INTERFACE_ONLY, the first step is taken through INTERFACE_LINK_LIBRARIES only). An ALIAS is replaced by the target it names. An entry is
# split at the delimiters of generator expressions; a name with "::" is kept whole as well, so an IMPORTED target of that form is followed.
function(a0_live_view_map_link_closure target out_var)
    cmake_parse_arguments(PARSE_ARGV 2 a0_closure "INTERFACE_ONLY" "" "")
    set(a0_pending "${target}")
    set(a0_seen "")
    set(a0_first TRUE)
    while(NOT "${a0_pending}" STREQUAL "")
        list(POP_FRONT a0_pending a0_current)
        if(NOT TARGET "${a0_current}")
            continue()
        endif()
        get_target_property(a0_aliased "${a0_current}" ALIASED_TARGET)
        if(a0_aliased)
            set(a0_current "${a0_aliased}")
        endif()
        if("${a0_current}" IN_LIST a0_seen)
            continue()
        endif()
        list(APPEND a0_seen "${a0_current}")
        if(a0_first AND a0_closure_INTERFACE_ONLY)
            set(a0_properties INTERFACE_LINK_LIBRARIES)
        else()
            set(a0_properties LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
        endif()
        set(a0_first FALSE)
        foreach(a0_property IN LISTS a0_properties)
            get_target_property(a0_entries "${a0_current}" ${a0_property})
            if("${a0_entries}" STREQUAL "" OR "${a0_entries}" MATCHES "NOTFOUND$")
                continue()
            endif()
            foreach(a0_entry IN LISTS a0_entries)
                string(REPLACE "\\" ";" a0_coarse_words "${a0_entry}")
                string(REGEX REPLACE "[$<>,()/ \"']" ";" a0_coarse_words "${a0_coarse_words}")
                foreach(a0_coarse IN LISTS a0_coarse_words)
                    string(REPLACE ":" ";" a0_fine "${a0_coarse}")
                    # "LINK_ONLY:name::x" and ":name::x" (the rest of "$<...>:name::x") without the part before the first single colon.
                    string(REGEX REPLACE "^[A-Za-z_]*:([^:])" "\\1" a0_unprefixed "${a0_coarse}")
                    foreach(a0_word "${a0_coarse}" "${a0_unprefixed}" ${a0_fine})
                        if(NOT "${a0_word}" STREQUAL "" AND TARGET "${a0_word}")
                            list(APPEND a0_pending "${a0_word}")
                        endif()
                    endforeach()
                endforeach()
            endforeach()
        endforeach()
    endwhile()
    set(${out_var} "${a0_seen}" PARENT_SCOPE)
endfunction()

# At the end of the configure step, over every target of the top-level directory: a target that is not in A0_LIVE_VIEW_MAP_MEASURED_USERS
# must not reach a0_live_view_map_measured or its folder, and a target that is must not pass it on to what links it (a static library made
# with a PUBLIC or INTERFACE link would carry it to a test binary). A target defined further down the top-level file, or added later, is
# covered without being named here. What is compared:
#   - the link: every target reached through the link (an ALIAS by the target it names, an IMPORTED target too); none is the measured one;
#   - the include directories (own and INTERFACE, plain and SYSTEM) of the target and of every target it reaches, after normalizing the
#     path: an entry that names a folder of live-view-map is exactly the nominal or the synthetic folder;
#   - the compile options and precompiled headers (own and INTERFACE) of the target and of what it reaches, the folder's compile options
#     and include directories and CMAKE_CXX_FLAGS*: none names live-view-map (a /I, /FI or -I there would pass the checks above).
# A subdirectory is refused: its targets are not in the list read here.
function(a0_assert_live_view_map_measured_reached_only_by)
    if(NOT TARGET a0_live_view_map_measured)
        message(FATAL_ERROR "a0_live_view_map_measured is checked but not defined")
    endif()
    get_property(a0_subdirectories DIRECTORY "${CMAKE_SOURCE_DIR}" PROPERTY SUBDIRECTORIES)
    if(NOT "${a0_subdirectories}" STREQUAL "")
        message(FATAL_ERROR "The build has a subdirectory: the check of the measured Live View map reads the targets of the top-level directory only.")
    endif()
    a0_live_view_map_normalize("${a0_live_view_map_dir}/nominal" a0_nominal_dir)
    a0_live_view_map_normalize("${a0_live_view_map_dir}/synthetic" a0_synthetic_dir)
    set(a0_refusal "Only ${ARGN} may link a0_live_view_map_measured, and only privately; every other target that reads S links "
        "a0_live_view_map_nominal (or a0_live_view_map_synthetic for the tests of S).")
    foreach(a0_property COMPILE_OPTIONS INCLUDE_DIRECTORIES)
        get_directory_property(a0_entries DIRECTORY "${CMAKE_SOURCE_DIR}" ${a0_property})
        a0_live_view_map_normalize("${a0_entries}" a0_entries)
        if(a0_entries MATCHES "live-view-map")
            message(FATAL_ERROR "The ${a0_property} of the build folder name a folder of the Live View map. ${a0_refusal}")
        endif()
    endforeach()
    foreach(a0_flags_variable CMAKE_CXX_FLAGS CMAKE_CXX_FLAGS_DEBUG CMAKE_CXX_FLAGS_RELEASE CMAKE_CXX_FLAGS_RELWITHDEBINFO CMAKE_CXX_FLAGS_MINSIZEREL)
        a0_live_view_map_normalize("${${a0_flags_variable}}" a0_entries)
        if(a0_entries MATCHES "live-view-map")
            message(FATAL_ERROR "${a0_flags_variable} names a folder of the Live View map. ${a0_refusal}")
        endif()
    endforeach()
    get_property(a0_all_targets DIRECTORY "${CMAKE_SOURCE_DIR}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(a0_target IN LISTS a0_all_targets)
        if("${a0_target}" STREQUAL "a0_live_view_map_measured")
            continue()
        endif()
        if("${a0_target}" IN_LIST ARGN)
            # A user: what it passes on (its INTERFACE side and what that reaches).
            a0_live_view_map_link_closure("${a0_target}" a0_reached INTERFACE_ONLY)
            set(a0_own_properties INTERFACE_INCLUDE_DIRECTORIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES INTERFACE_COMPILE_OPTIONS INTERFACE_PRECOMPILE_HEADERS)
        else()
            a0_live_view_map_link_closure("${a0_target}" a0_reached)
            set(a0_own_properties INCLUDE_DIRECTORIES INTERFACE_INCLUDE_DIRECTORIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES
                COMPILE_OPTIONS INTERFACE_COMPILE_OPTIONS PRECOMPILE_HEADERS INTERFACE_PRECOMPILE_HEADERS)
        endif()
        if("a0_live_view_map_measured" IN_LIST a0_reached)
            message(FATAL_ERROR "${a0_target} reaches the measured Live View map (link). ${a0_refusal}")
        endif()
        foreach(a0_current IN LISTS a0_reached)
            if("${a0_current}" STREQUAL "${a0_target}")
                set(a0_properties ${a0_own_properties})
            else()
                set(a0_properties INTERFACE_INCLUDE_DIRECTORIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES INTERFACE_COMPILE_OPTIONS INTERFACE_PRECOMPILE_HEADERS)
            endif()
            foreach(a0_property IN LISTS a0_properties)
                get_target_property(a0_entries "${a0_current}" ${a0_property})
                if("${a0_entries}" STREQUAL "" OR "${a0_entries}" MATCHES "NOTFOUND$")
                    continue()
                endif()
                if(a0_property MATCHES "INCLUDE_DIRECTORIES$")
                    foreach(a0_entry IN LISTS a0_entries)
                        a0_live_view_map_normalize("${a0_entry}" a0_entry)
                        string(REGEX REPLACE "/$" "" a0_entry "${a0_entry}")
                        if(a0_entry MATCHES "live-view-map" AND NOT a0_entry STREQUAL a0_nominal_dir AND NOT a0_entry STREQUAL a0_synthetic_dir)
                            message(FATAL_ERROR "${a0_target} reaches a folder of the Live View map other than the nominal or the synthetic one "
                                "(${a0_property} of ${a0_current}). ${a0_refusal}")
                        endif()
                    endforeach()
                else()
                    a0_live_view_map_normalize("${a0_entries}" a0_entries)
                    if(a0_entries MATCHES "live-view-map")
                        message(FATAL_ERROR "${a0_target} names a folder of the Live View map in ${a0_property} of ${a0_current}. ${a0_refusal}")
                    endif()
                endif()
            endforeach()
        endforeach()
    endforeach()
endfunction()
a0_defer_to_end_of_configure(a0_assert_live_view_map_measured_reached_only_by ${A0_LIVE_VIEW_MAP_MEASURED_USERS})
