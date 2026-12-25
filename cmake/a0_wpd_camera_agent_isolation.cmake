# Configure-time stops for the production WPD Camera Agent (A0CameraStitcher.WpdCameraAgent).
#
# The Agent is the product side of the two-camera Live View. It must not be built
# with, or carry, anything that belongs to the development window: the Nikon SDK,
# the development options (settings write, live-open capture probe, frame record,
# calibration, uncalibrated review), or the development libraries. The Live View
# map S of the bodies reaches it in one way only: the generated header of the
# measured folder of its own build folder (cmake/a0_live_view_map.cmake), never a
# definition, and its log carries the label of the values, never the values. A
# build folder without values gives it the nominal S. Everything here runs at the end of configure through
# a0_defer_to_end_of_configure, so definitions and link dependencies added after
# the Agent target was created are seen as well.
#
# Each stop is a FATAL_ERROR that names the condition and never prints a value.

include("${CMAKE_CURRENT_LIST_DIR}/a0_link_isolation.cmake")

# The sources that make up the Agent: the ones of the executable and the ones of the static libraries it links. The source checks
# (tests/wpd_camera_agent_source_tests.cmake) preprocess and read exactly these, so a source or a library that is not on the lists
# is refused at configure time (a0_wpd_camera_agent_assert_isolated) instead of being left unread. Paths are relative to the
# repository root. Adding an entry is a decision about what the Agent may contain; do it together with the source checks.
set(A0_WPD_CAMERA_AGENT_MAIN_SOURCE "src/phase0/wpd_camera_agent_main.cpp")
if(A0_BUILD_WPD_CAMERA_AGENT_RECORDING_DESTINATION)
    set(A0_WPD_CAMERA_AGENT_RECORDING_DESTINATION_SOURCE src/phase0/wpd_agent_recording_destination.cpp)
else()
    set(A0_WPD_CAMERA_AGENT_RECORDING_DESTINATION_SOURCE src/phase0/wpd_agent_recording_destination_disabled.cpp)
endif()
# The camera settings write (A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE; ADR-0038, ADR-0041). Like the recording destination, exactly one of two
# translation units is on the allowlist: the standard build has the disabled unit (an empty boundary), the opt-in build the unit that puts the
# settings screen behind that boundary. The enabled unit in the standard build, and the disabled unit in the opt-in build, are refused as a source
# that is not on the allowlist. The source checks (tests/wpd_camera_agent_source_tests.cmake) read the unit of the option and nothing else.
if(A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE)
    set(A0_WPD_CAMERA_AGENT_SETTINGS_WRITE_SOURCE src/phase0/wpd_agent_settings_write.cpp)
else()
    set(A0_WPD_CAMERA_AGENT_SETTINGS_WRITE_SOURCE src/phase0/wpd_agent_settings_write_disabled.cpp)
endif()
# The one-button recalibration (A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION; #351, #439). As for the settings write, exactly one of two translation
# units is on the allowlist: the standard build has the disabled unit (an empty boundary), the opt-in build the unit that puts the desk of the
# calibration behind that boundary. The four libraries of the calibration and their sources are on the allowlists of the opt-in build only;
# the standard build keeps two of them among the libraries it must not reach (step 7).
if(A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION)
    set(A0_WPD_CAMERA_AGENT_RECALIBRATION_SOURCE src/phase0/wpd_agent_recalibration.cpp)
    set(A0_WPD_CAMERA_AGENT_RECALIBRATION_LIBRARIES
        a0_m2_fixed_composite_recalibration a0_m2_recalibration_mat a0_recalibration_grid_reading a0_phase0_record_store_settings)
    set(A0_WPD_CAMERA_AGENT_RECALIBRATION_LIBRARY_SOURCES
        src/m2/fixed_composite_recalibration.cpp
        src/m2/rig_placement_provisional.cpp
        src/m2/recalibration_mat.cpp
        src/m2/recalibration_grid_reading.cpp
        src/phase0/record_store/settings_root.cpp
        src/phase0/record_store/settings_publish.cpp)
    set(A0_WPD_CAMERA_AGENT_RECALIBRATION_FORBIDDEN_LIBRARIES "")
else()
    set(A0_WPD_CAMERA_AGENT_RECALIBRATION_SOURCE src/phase0/wpd_agent_recalibration_disabled.cpp)
    set(A0_WPD_CAMERA_AGENT_RECALIBRATION_LIBRARIES "")
    set(A0_WPD_CAMERA_AGENT_RECALIBRATION_LIBRARY_SOURCES "")
    set(A0_WPD_CAMERA_AGENT_RECALIBRATION_FORBIDDEN_LIBRARIES a0_m2_fixed_composite_recalibration a0_recalibration_grid_reading)
endif()
# The focus press (A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS) and the move of the AF frame (A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA). No source and no
# definition: one of three folders is put on the Agent's include path, and the main reads its two headers (an empty one and the product camera in
# the standard build; the focus turn, the session's focus entrance and the product camera with its turn in the second; those and the move of the
# AF frame in the third; and, for #442, the move of both frames from the merged picture in a fourth (on_af_joined), needing the one before).
# Step 8 below checks that the Agent has exactly the folder of its options.
if(A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS AND A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA AND A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED)
    # The fourth folder: the move of both frames from the merged picture (#442).
    set(A0_WPD_CAMERA_AGENT_LIVE_FOCUS_FOLDER src/phase0/agent_live_focus/on_af_joined)
    set(A0_WPD_CAMERA_AGENT_CAMERA_HEADER src/phase0/include/a0/phase0/experimental/wpd_product_live_af_area_camera.hpp)
elseif(A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS AND A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA)
    # The third folder: the focus press and the move of the AF frame (A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA, which needs the focus press).
    set(A0_WPD_CAMERA_AGENT_LIVE_FOCUS_FOLDER src/phase0/agent_live_focus/on_af)
    set(A0_WPD_CAMERA_AGENT_CAMERA_HEADER src/phase0/include/a0/phase0/experimental/wpd_product_live_af_area_camera.hpp)
elseif(A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS)
    set(A0_WPD_CAMERA_AGENT_LIVE_FOCUS_FOLDER src/phase0/agent_live_focus/on)
    set(A0_WPD_CAMERA_AGENT_CAMERA_HEADER src/phase0/include/a0/phase0/experimental/wpd_product_live_focus_camera.hpp)
else()
    set(A0_WPD_CAMERA_AGENT_LIVE_FOCUS_FOLDER src/phase0/agent_live_focus/off)
    set(A0_WPD_CAMERA_AGENT_CAMERA_HEADER src/phase0/include/a0/phase0/experimental/wpd_product_live_camera.hpp)
endif()
set(A0_WPD_CAMERA_AGENT_LIVE_FOCUS_INCLUDE "${CMAKE_SOURCE_DIR}/${A0_WPD_CAMERA_AGENT_LIVE_FOCUS_FOLDER}")
# The capture with Live View open (A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE; #426 stage 4, ADR-0044). Delivered as the focus press is: no
# source and no definition, one of two folders of src/phase0/agent_live_capture on the Agent's include path, and the main reads its one
# header (an empty function in the folder off; in the folder on, the function that gives the stage 3 session the boundaries of the hold of the
# Live View sessions). The option needs the focus press (the top CMakeLists.txt stops a build that has it alone), so the folder on is
# picked only with both. Step 9 below checks that the Agent has exactly the folder of its options.
if(A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE AND A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS)
    set(A0_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE_FOLDER src/phase0/agent_live_capture/on)
else()
    set(A0_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE_FOLDER src/phase0/agent_live_capture/off)
endif()
set(A0_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE_INCLUDE "${CMAKE_SOURCE_DIR}/${A0_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE_FOLDER}")
set(A0_WPD_CAMERA_AGENT_ALLOWED_SOURCES
    src/phase0/wpd_camera_agent_main.cpp
    src/phase0/hardware_process_lease.cpp
    src/phase0/wpd_identity.cpp
    ${A0_WPD_CAMERA_AGENT_RECORDING_DESTINATION_SOURCE}
    ${A0_WPD_CAMERA_AGENT_SETTINGS_WRITE_SOURCE}
    ${A0_WPD_CAMERA_AGENT_RECALIBRATION_SOURCE})
# The Live View lanes and the capture-only review, geometry and trusted record store libraries.
set(A0_WPD_CAMERA_AGENT_ALLOWED_LIBRARIES a0_wpd_live_view_transfer a0_wpd_live_view_codec
    a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_rig_profile_v2 a0_m2_seam_blend a0_m2_fixed_composite_maps a0_m2_registration_pose
    a0_m2_render a0_m2_confirmed_position a0_m2_registration_components
    a0_phase0_base a0_phase0_record_store a0_phase0_record_store_system_root
    a0_m2_still_review a0_m2_still_review_folder_existing a0_m2_review_io a0_m2_setup a0_m2_overlap_estimation
    a0_m2_capture_registration a0_m2_content_registration a0_m2_seam_gate a0_m2_parallax_correction
    a0_m2_fast_seam_measurer a0_m2_registration_gate a0_m2_grid_sheet_tilt
    ${A0_WPD_CAMERA_AGENT_RECALIBRATION_LIBRARIES})
set(A0_WPD_CAMERA_AGENT_ALLOWED_LIBRARY_SOURCES
    src/phase0/experimental/wpd_live_view_transfer.cpp
    src/phase0/experimental/wpd_live_view_codec.cpp
    src/m2/render.cpp
    src/m2/document_render.cpp
    src/m2/evaluation_render_conditions.cpp
    src/m2/fixed_scale_correction.cpp
    src/m2/fixed_composite_maps.cpp
    src/m2/fixed_composite_condition_v2.cpp
    src/m2/fixed_composite_creation.cpp
    src/m2/fixed_scale_correction_v2.cpp
    src/m2/fixed_composite_condition_v3.cpp
    src/m2/fixed_composite_creation_v3.cpp
    src/m2/rig_placement.cpp
    src/m2/rig_layout_record.cpp
    src/m2/seam_blend.cpp
    src/m2/registration_pose.cpp
    src/m2/rig_profile_v2.cpp
    src/m2/registration_components.cpp
    src/m2/confirmed_position_check.cpp
    src/phase0/transport_error.cpp
    src/phase0/sha256_hex.cpp
    src/phase0/record_store/agent_records.cpp
    src/phase0/record_store/agent_diagnostics.cpp
    src/phase0/record_store/jpeg_check.cpp
    src/phase0/record_store/original_persist.cpp
    src/phase0/record_store/record_paths.cpp
    src/phase0/record_store/record_root_known_folder.cpp
    src/phase0/record_store/record_write.cpp
    src/phase0/record_store/transport_retire.cpp
    src/phase0/record_store/record_root_system.cpp
    src/m2/still_review.cpp
    src/m2/still_review_folder_existing.cpp
    src/m2/review_io.cpp
    src/m2/setup_assessment.cpp
    src/m2/overlap_estimation.cpp
    src/m2/overlap_similarity.cpp
    src/m2/capture_registration.cpp
    src/m2/content_registration.cpp
    src/m2/seam_gate.cpp
    src/m2/seam_gate_decision.cpp
    src/m2/parallax_correction.cpp
    src/m2/fast_seam_measurer.cpp
    src/m2/registration_gate.cpp
    src/m2/grid_sheet_tilt.cpp
    src/m2/grid_sheet_tilt_lattice.cpp
    src/m2/grid_sheet_tilt_ridge.cpp
    ${A0_WPD_CAMERA_AGENT_RECALIBRATION_LIBRARY_SOURCES})
# The one target without sources that the Agent may link: the measured folder of the Live View map S of its build folder (the generated header
# of the values given to this build folder, or of the nominal S when none are given). It is let through only in the form
# cmake/a0_live_view_map.cmake gives it (step 6).
set(A0_WPD_CAMERA_AGENT_ALLOWED_INTERFACE_LIBRARIES a0_live_view_map_measured)

# True when `text` contains one of the forbidden definition names (case
# insensitive). Sets `out_var` to the name found, or to the empty string.
function(a0_wpd_camera_agent_find_forbidden_definition text out_var)
    set(a0_forbidden_definitions
        A0_ENABLE_WPD_SETTINGS_WRITE
        A0_ENABLE_WPD_LIVE_CAPTURE_PROBE
        A0_ENABLE_WPD_LIVE_FRAME_RECORD
        A0_SETTINGS_WRITE_TEST_TABLES
        A0_ENABLE_WPD_RECALIBRATION
        A0_ENABLE_UNCALIBRATED_REVIEW
        A0_WPD_LIVE_VIEW_MAP_
        A0_NIKON_SDK_AVAILABLE)
    string(TOUPPER "${text}" a0_upper_text)
    foreach(a0_name IN LISTS a0_forbidden_definitions)
        string(FIND "${a0_upper_text}" "${a0_name}" a0_position)
        if(NOT a0_position EQUAL -1)
            set(${out_var} "${a0_name}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    set(${out_var} "" PARENT_SCOPE)
endfunction()

function(a0_wpd_camera_agent_assert_text_clean text origin)
    a0_wpd_camera_agent_find_forbidden_definition("${text}" a0_found)
    if(NOT "${a0_found}" STREQUAL "")
        message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent must not carry the definition ${a0_found} (found in ${origin}). "
            "The Agent is the product side; development definitions never reach it (ADR-0050).")
    endif()
endfunction()

# Fails when a source of `target` is not in `allowed` (paths relative to the repository root). Generator expressions and sources outside
# the repository are refused as well: they cannot be preprocessed by the checks. A source given to what links `target` (INTERFACE_SOURCES)
# is refused whatever it is: it would be compiled into the Agent without being on a list.
function(a0_wpd_camera_agent_assert_listed_sources target allowed origin)
    get_target_property(a0_interface_sources "${target}" INTERFACE_SOURCES)
    if(NOT "${a0_interface_sources}" STREQUAL "" AND NOT "${a0_interface_sources}" MATCHES "NOTFOUND$")
        message(FATAL_ERROR "${origin} gives INTERFACE_SOURCES to what links it; the Agent compiles only the sources on the allowlist.")
    endif()
    get_target_property(a0_sources "${target}" SOURCES)
    if("${a0_sources}" STREQUAL "" OR "${a0_sources}" MATCHES "NOTFOUND$")
        message(FATAL_ERROR "${origin} has no sources: the source checks may be blind.")
    endif()
    foreach(a0_source IN LISTS a0_sources)
        if("${a0_source}" MATCHES "[$]<")
            message(FATAL_ERROR "${origin} has a source given as a generator expression (${a0_source}); the source checks cannot read it.")
        endif()
        get_filename_component(a0_absolute "${a0_source}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
        file(RELATIVE_PATH a0_relative "${CMAKE_SOURCE_DIR}" "${a0_absolute}")
        if(NOT "${a0_relative}" IN_LIST allowed)
            message(FATAL_ERROR "${origin} compiles ${a0_relative}, which is not on the allowlist of cmake/a0_wpd_camera_agent_isolation.cmake. "
                "The source checks do not read it.")
        endif()
    endforeach()
endfunction()

# Checked at the end of configure. `target` is the Agent target.
function(a0_wpd_camera_agent_assert_isolated target)
    # The active protocol stage and these allowances move together.
    set(a0_stage_header "${CMAKE_SOURCE_DIR}/src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp")
    file(READ "${a0_stage_header}" a0_stage_source)
    if(NOT a0_stage_source MATCHES "(^|\n)[ \t]*inline[ \t]+constexpr[ \t]+std::uint32_t[ \t]+kWpdAgentV3Stage[ \t]*=[ \t]*3[ \t]*;[ \t]*\r?(\n|$)")
        message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent requires protocol stage 3 for its isolation allowlist.")
    endif()

    # 1. The Nikon SDK and WPD are never mixed in one build (ADR-0050 decision 2).
    if(A0_NIKON_SDK_AVAILABLE)
        message(FATAL_ERROR "A0_BUILD_WPD_CAMERA_AGENT=ON requires an SDK-free build: A0_NIKON_SDK_AVAILABLE is ON.")
    endif()

    # 2. The development options sit in the same build folder as the development
    #    window. The Agent is configured on its own.
    foreach(a0_development_option
            A0_BUILD_WPD_DUAL_PREVIEW
            A0_BUILD_WPD_SETTINGS_WRITE
            A0_BUILD_WPD_LIVE_CAPTURE_PROBE
            A0_BUILD_WPD_RECALIBRATION
            A0_BUILD_WPD_RECORDING_DESTINATION_PROBE
            A0_BUILD_WPD_LIVE_FRAME_RECORD)
        if(${a0_development_option})
            message(FATAL_ERROR "A0_BUILD_WPD_CAMERA_AGENT=ON must not be configured in the same build folder as ${a0_development_option}=ON. "
                "Use a separate build folder for the Agent.")
        endif()
    endforeach()

    # 3. The Live View map S of the bodies may be given to the Agent's build folder (the two cache values, on operator PC-1 only, AGENTS.md). It reaches
    #    the Agent only as the numbers of the generated header of the measured folder (step 6 lets that folder through and no other); no
    #    definition carries it (step 5 refuses A0_WPD_LIVE_VIEW_MAP_), and the configure output and the log carry its label, never the values
    #    (cmake/a0_live_view_map.cmake). The cache entries are read as well as the variables: a variable of the same name set empty must not
    #    hide a cache value from the check below.
    foreach(a0_side A B)
        if(NOT "${A0_WPD_LIVE_VIEW_MAP_${a0_side}}" STREQUAL "$CACHE{A0_WPD_LIVE_VIEW_MAP_${a0_side}}")
            message(FATAL_ERROR "A0_WPD_LIVE_VIEW_MAP_${a0_side} is set as a variable that differs from its cache entry. S is given to the Agent's "
                "build folder as the cache value only.")
        endif()
    endforeach()

    # 4. Never in the reference build folder (compared in lower case and as a path component).
    file(TO_CMAKE_PATH "${CMAKE_BINARY_DIR}" a0_agent_binary_dir)
    string(TOLOWER "${a0_agent_binary_dir}" a0_agent_binary_dir)
    if(a0_agent_binary_dir MATCHES "(^|/)build/reference(/|$)")
        message(FATAL_ERROR "A0_BUILD_WPD_CAMERA_AGENT=ON must not be used in a build folder named build/reference.")
    endif()

    # 5. No development definition on the Agent: on the target and on everything it
    #    reaches through link libraries, on the directory, and in the compiler flags.
    set(a0_system_libraries advapi32 bcrypt ole32 shell32 windowscodecs PortableDeviceGuids)
    set(a0_pending "${target}")
    set(a0_seen "")
    while(NOT "${a0_pending}" STREQUAL "")
        list(POP_FRONT a0_pending a0_current)
        if("${a0_current}" STREQUAL "" OR "${a0_current}" IN_LIST a0_seen)
            continue()
        endif()
        list(APPEND a0_seen "${a0_current}")
        # The Agent reaches only targets of this build that are named as they are: an ALIAS, an IMPORTED target and a name with "::" would
        # bring something that is not on the allowlists below under another name.
        get_target_property(a0_aliased "${a0_current}" ALIASED_TARGET)
        get_target_property(a0_imported "${a0_current}" IMPORTED)
        if(a0_aliased OR a0_imported OR "${a0_current}" MATCHES "::")
            message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent reaches ${a0_current}, an ALIAS, IMPORTED or \"::\" target. The Agent links targets of this build by their own names only.")
        endif()
        foreach(a0_property COMPILE_DEFINITIONS INTERFACE_COMPILE_DEFINITIONS COMPILE_OPTIONS INTERFACE_COMPILE_OPTIONS)
            get_target_property(a0_entries "${a0_current}" ${a0_property})
            if(NOT "${a0_entries}" STREQUAL "" AND NOT "${a0_entries}" MATCHES "NOTFOUND$")
                a0_wpd_camera_agent_assert_text_clean("${a0_entries}" "${a0_property} of ${a0_current}")
            endif()
        endforeach()
        foreach(a0_property LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
            get_target_property(a0_entries "${a0_current}" ${a0_property})
            if("${a0_entries}" STREQUAL "" OR "${a0_entries}" MATCHES "NOTFOUND$")
                continue()
            endif()
            foreach(a0_link IN LISTS a0_entries)
                if(a0_link MATCHES "^[$]<LINK_ONLY:([A-Za-z0-9_.]+)>$")
                    set(a0_link "${CMAKE_MATCH_1}")
                endif()
                if(a0_link MATCHES "::")
                    message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent reaches a link entry with \"::\" (${a0_property} of ${a0_current}). The Agent links targets of this build by their own names only.")
                endif()
                if(TARGET "${a0_link}")
                    list(APPEND a0_pending "${a0_link}")
                elseif(NOT a0_link IN_LIST a0_system_libraries)
                    message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent has an unlisted link entry in ${a0_property} of ${a0_current}.")
                endif()
            endforeach()
        endforeach()
    endwhile()
    foreach(a0_property COMPILE_DEFINITIONS COMPILE_OPTIONS)
        get_directory_property(a0_entries DIRECTORY "${CMAKE_SOURCE_DIR}" ${a0_property})
        if(NOT "${a0_entries}" STREQUAL "")
            a0_wpd_camera_agent_assert_text_clean("${a0_entries}" "${a0_property} of the build folder")
        endif()
    endforeach()
    foreach(a0_flags_variable CMAKE_CXX_FLAGS CMAKE_CXX_FLAGS_DEBUG CMAKE_CXX_FLAGS_RELEASE
            CMAKE_CXX_FLAGS_RELWITHDEBINFO CMAKE_CXX_FLAGS_MINSIZEREL)
        if(NOT "${${a0_flags_variable}}" STREQUAL "")
            a0_wpd_camera_agent_assert_text_clean("${${a0_flags_variable}}" "${a0_flags_variable}")
        endif()
    endforeach()

    # 5b. The definitions the Agent is compiled with are UNICODE, _UNICODE and NOMINMAX, nothing else: the Agent's own, the INTERFACE
    #     definitions of everything it reaches and the folder's. A definition given as an option (/D or -D) is refused as well.
    set(a0_allowed_definitions UNICODE _UNICODE NOMINMAX)
    get_directory_property(a0_directory_definitions DIRECTORY "${CMAKE_SOURCE_DIR}" COMPILE_DEFINITIONS)
    foreach(a0_definition IN LISTS a0_directory_definitions)
        if(NOT "${a0_definition}" IN_LIST a0_allowed_definitions)
            message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent is compiled with a definition of the build folder that is not UNICODE, _UNICODE or NOMINMAX.")
        endif()
    endforeach()
    foreach(a0_current IN LISTS a0_seen)
        if("${a0_current}" STREQUAL "${target}")
            set(a0_definition_properties COMPILE_DEFINITIONS INTERFACE_COMPILE_DEFINITIONS)
            set(a0_option_properties COMPILE_OPTIONS INTERFACE_COMPILE_OPTIONS)
        else()
            set(a0_definition_properties INTERFACE_COMPILE_DEFINITIONS)
            set(a0_option_properties INTERFACE_COMPILE_OPTIONS)
        endif()
        foreach(a0_property IN LISTS a0_definition_properties)
            get_target_property(a0_entries "${a0_current}" ${a0_property})
            if("${a0_entries}" STREQUAL "" OR "${a0_entries}" MATCHES "NOTFOUND$")
                continue()
            endif()
            foreach(a0_definition IN LISTS a0_entries)
                if(NOT "${a0_definition}" IN_LIST a0_allowed_definitions)
                    message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent is compiled with a definition that is not UNICODE, _UNICODE or NOMINMAX "
                        "(${a0_property} of ${a0_current}).")
                endif()
            endforeach()
        endforeach()
        foreach(a0_property IN LISTS a0_option_properties)
            get_target_property(a0_entries "${a0_current}" ${a0_property})
            if("${a0_entries}" STREQUAL "" OR "${a0_entries}" MATCHES "NOTFOUND$")
                continue()
            endif()
            foreach(a0_option IN LISTS a0_entries)
                if("${a0_option}" MATCHES "^[/-]D" OR "${a0_option}" MATCHES "[$<>:][/-]D")
                    message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent is given a definition as a compile option (${a0_property} of ${a0_current}).")
                endif()
            endforeach()
        endforeach()
    endforeach()

    # 6. Every source that is compiled into the Agent is on the allowlist, and so is every library target it reaches (the source checks
    #    read exactly the listed sources). A library target that is not listed, or a listed library that holds a source that is not listed,
    #    is refused. A target without sources is let through only when it is named in A0_WPD_CAMERA_AGENT_ALLOWED_INTERFACE_LIBRARIES and has
    #    the form of a folder of the Live View map: an INTERFACE library with no sources, no link, no definition, no option, no link option,
    #    and one include directory, the measured folder of this build folder (compared after normalizing the path).
    a0_wpd_camera_agent_assert_listed_sources("${target}" "${A0_WPD_CAMERA_AGENT_ALLOWED_SOURCES}" "the Agent target")
    file(TO_CMAKE_PATH "${a0_live_view_map_dir}/measured" a0_map_folder)
    string(TOLOWER "${a0_map_folder}" a0_map_folder)
    foreach(a0_reached IN LISTS a0_seen)
        if("${a0_reached}" STREQUAL "${target}")
            continue()
        endif()
        if("${a0_reached}" IN_LIST A0_WPD_CAMERA_AGENT_ALLOWED_INTERFACE_LIBRARIES)
            get_target_property(a0_type "${a0_reached}" TYPE)
            if(NOT "${a0_type}" STREQUAL "INTERFACE_LIBRARY")
                message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent reaches ${a0_reached}, which is let through only as an INTERFACE library.")
            endif()
            foreach(a0_property SOURCES INTERFACE_SOURCES INTERFACE_LINK_LIBRARIES INTERFACE_COMPILE_DEFINITIONS INTERFACE_COMPILE_OPTIONS
                    INTERFACE_LINK_OPTIONS INTERFACE_SYSTEM_INCLUDE_DIRECTORIES INTERFACE_PRECOMPILE_HEADERS)
                get_target_property(a0_entries "${a0_reached}" ${a0_property})
                if(NOT "${a0_entries}" STREQUAL "" AND NOT "${a0_entries}" MATCHES "NOTFOUND$")
                    message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent reaches ${a0_reached}, which must have no ${a0_property}.")
                endif()
            endforeach()
            get_target_property(a0_entries "${a0_reached}" INTERFACE_INCLUDE_DIRECTORIES)
            list(LENGTH a0_entries a0_count)
            file(TO_CMAKE_PATH "${a0_entries}" a0_entry)
            string(TOLOWER "${a0_entry}" a0_entry)
            string(REGEX REPLACE "/+" "/" a0_entry "${a0_entry}")
            string(REPLACE "/./" "/" a0_entry "${a0_entry}")
            string(REGEX REPLACE "/$" "" a0_entry "${a0_entry}")
            if(NOT a0_count EQUAL 1 OR NOT "${a0_entry}" STREQUAL "${a0_map_folder}")
                message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent reaches ${a0_reached}, whose include directory must be the measured folder of the "
                    "Live View map of this build folder and nothing else.")
            endif()
            continue()
        endif()
        if(NOT "${a0_reached}" IN_LIST A0_WPD_CAMERA_AGENT_ALLOWED_LIBRARIES)
            message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent reaches the library target ${a0_reached}, which is not on the allowlist of "
                "cmake/a0_wpd_camera_agent_isolation.cmake. The source checks do not read its sources.")
        endif()
        get_target_property(a0_type "${a0_reached}" TYPE)
        if(NOT a0_type STREQUAL "STATIC_LIBRARY")
            message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent reaches ${a0_reached}, which must be a static library.")
        endif()
        a0_wpd_camera_agent_assert_listed_sources("${a0_reached}" "${A0_WPD_CAMERA_AGENT_ALLOWED_LIBRARY_SOURCES}" "the library ${a0_reached}")
    endforeach()

    # 6b. The include directories and options of the Agent and of everything it reaches name no folder of the Live View map: the Agent gets the
    #     measured folder of its own build folder only through the INTERFACE target of that folder, whose form step 6 checks. Not the nominal
    #     folder (the Agent would read two headers of S), not the synthetic one (the made-up S of the tests), not a folder of another build
    #     folder, in any spelling.
    foreach(a0_current IN LISTS a0_seen)
        if("${a0_current}" IN_LIST A0_WPD_CAMERA_AGENT_ALLOWED_INTERFACE_LIBRARIES)
            continue()
        endif()
        if("${a0_current}" STREQUAL "${target}")
            set(a0_properties INCLUDE_DIRECTORIES INTERFACE_INCLUDE_DIRECTORIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES COMPILE_OPTIONS INTERFACE_COMPILE_OPTIONS
                PRECOMPILE_HEADERS INTERFACE_PRECOMPILE_HEADERS)
        else()
            # A library's own (PRIVATE) include directories and precompiled headers too: its sources are compiled into the Agent.
            set(a0_properties INCLUDE_DIRECTORIES INTERFACE_INCLUDE_DIRECTORIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES COMPILE_OPTIONS
                INTERFACE_COMPILE_OPTIONS PRECOMPILE_HEADERS INTERFACE_PRECOMPILE_HEADERS)
        endif()
        foreach(a0_property IN LISTS a0_properties)
            get_target_property(a0_entries "${a0_current}" ${a0_property})
            if("${a0_entries}" STREQUAL "" OR "${a0_entries}" MATCHES "NOTFOUND$")
                continue()
            endif()
            string(REPLACE "\\" "/" a0_entries "${a0_entries}")
            string(TOLOWER "${a0_entries}" a0_entries)
            if(a0_entries MATCHES "live-view-map")
                message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent reaches a folder of the Live View map other than through the measured folder's "
                    "target (${a0_property} of ${a0_current}).")
            endif()
        endforeach()
    endforeach()

    # 8. The focus press: the Agent's own include directories name exactly one folder of src/phase0/agent_live_focus, the one of its
    #    option, and nothing it reaches names either folder. The two folders hold headers of the same names, so a second folder or the
    #    wrong one would change the camera that is compiled without changing a source.
    set(a0_focus_folders "")
    foreach(a0_current IN LISTS a0_seen)
        foreach(a0_property INCLUDE_DIRECTORIES INTERFACE_INCLUDE_DIRECTORIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES)
            get_target_property(a0_entries "${a0_current}" ${a0_property})
            if("${a0_entries}" STREQUAL "" OR "${a0_entries}" MATCHES "NOTFOUND$")
                continue()
            endif()
            foreach(a0_entry IN LISTS a0_entries)
                file(TO_CMAKE_PATH "${a0_entry}" a0_entry)
                string(TOLOWER "${a0_entry}" a0_entry)
                if(a0_entry MATCHES "agent_live_focus")
                    if(NOT "${a0_current}" STREQUAL "${target}" OR NOT a0_property STREQUAL "INCLUDE_DIRECTORIES")
                        message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent reaches a folder of the focus press other than through its own include "
                            "directories (${a0_property} of ${a0_current}).")
                    endif()
                    list(APPEND a0_focus_folders "${a0_entry}")
                endif()
            endforeach()
        endforeach()
    endforeach()
    file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}/${A0_WPD_CAMERA_AGENT_LIVE_FOCUS_FOLDER}" a0_expected_focus_folder)
    string(TOLOWER "${a0_expected_focus_folder}" a0_expected_focus_folder)
    if(NOT "${a0_focus_folders}" STREQUAL "${a0_expected_focus_folder}")
        message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent must have exactly the focus folder of A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS on its include path.")
    endif()

    # 9. The capture with Live View open: the same rule as step 8 for the folders of src/phase0/agent_live_capture. The Agent's own include
    #    directories name exactly one of them, the one of its options, and nothing it reaches names either. The two folders hold a header
    #    of the same name, so a second folder or the wrong one would change what a capture does to Live View without changing a source.
    #    Checked after step 8, so that a build that has neither family of folders is stopped by step 8.
    set(a0_capture_folders "")
    foreach(a0_current IN LISTS a0_seen)
        foreach(a0_property INCLUDE_DIRECTORIES INTERFACE_INCLUDE_DIRECTORIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES)
            get_target_property(a0_entries "${a0_current}" ${a0_property})
            if("${a0_entries}" STREQUAL "" OR "${a0_entries}" MATCHES "NOTFOUND$")
                continue()
            endif()
            foreach(a0_entry IN LISTS a0_entries)
                file(TO_CMAKE_PATH "${a0_entry}" a0_entry)
                string(TOLOWER "${a0_entry}" a0_entry)
                if(a0_entry MATCHES "agent_live_capture")
                    if(NOT "${a0_current}" STREQUAL "${target}" OR NOT a0_property STREQUAL "INCLUDE_DIRECTORIES")
                        message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent reaches a folder of the capture with Live View open other than through its "
                            "own include directories (${a0_property} of ${a0_current}).")
                    endif()
                    list(APPEND a0_capture_folders "${a0_entry}")
                endif()
            endforeach()
        endforeach()
    endforeach()
    file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}/${A0_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE_FOLDER}" a0_expected_capture_folder)
    string(TOLOWER "${a0_expected_capture_folder}" a0_expected_capture_folder)
    if(NOT "${a0_capture_folders}" STREQUAL "${a0_expected_capture_folder}")
        message(FATAL_ERROR "A0CameraStitcher.WpdCameraAgent must have exactly the folder of the capture with Live View open of "
            "A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE on its include path.")
    endif()

    # 7. The product review uses the pinned existing-folder reservation and the system record root.
    a0_assert_no_link_dependency("${target}"
        FORBIDDEN_LIBRARIES a0_m2_offline_stitcher ${A0_WPD_CAMERA_AGENT_RECALIBRATION_FORBIDDEN_LIBRARIES}
            a0_phase0_core a0_phase0_record_store_caller a0_phase0_record_store_test_root
            a0_m2_fixed_composite_condition_writer a0_m2_still_review_folder_reserve a0_m2_still_review_test_hooks
            a0_m2_document_correction
        FORBIDDEN_SOURCES "/experimental/wpd_dual_preview_" "/experimental/wpd_settings_" "/experimental/wpd_recalibration_"
            "/experimental/still_review_main" "/nikon_.*\\.cpp$"
            "/wpd_transport\\.cpp$" "/phase0\\.cpp$" "/fixed_composite_condition_write[a-z0-9_]*\\.cpp$"
            "/record_store/caller_paths\\.cpp$" "/record_root_test_seam\\.cpp$" "/wpd_identity_write\\.cpp$")
endfunction()
