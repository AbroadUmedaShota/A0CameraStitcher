cmake_minimum_required(VERSION 3.24)
# The configure-time stops of the production WPD Camera Agent (cmake/a0_wpd_camera_agent_isolation.cmake) together with the check of the measured
# Live View map (cmake/a0_live_view_map.cmake), on small configure-only projects (-DAGENT_MODULE=<cmake/a0_wpd_camera_agent_isolation.cmake>
# -DLIVE_VIEW_MAP_MODULE=<cmake/a0_live_view_map.cmake> -DTEST_ROOT=<folder>). Each case writes empty files for the sources on the Agent's
# allowlists, makes a target of the Agent's name from them and registers the Agent's stops. No compiler is used: a deferred call registered after
# the case stops the configure step with a marker when every check before it passed, so no project is generated. Values are made up. The name of
# the measured target and of its folder are spelled here so that this file does not hold them.
foreach(a0_required AGENT_MODULE LIVE_VIEW_MAP_MODULE TEST_ROOT)
    if(NOT DEFINED ${a0_required} OR "${${a0_required}}" STREQUAL "")
        message(FATAL_ERROR "${a0_required} is required")
    endif()
endforeach()
foreach(a0_path AGENT_MODULE LIVE_VIEW_MAP_MODULE TEST_ROOT)
    get_filename_component(${a0_path} "${${a0_path}}" ABSOLUTE)
endforeach()
string(CONCAT a0_measured "a0_live_view_map_" "measured")
string(CONCAT a0_measured_folder "live-view-map/" "measured")
set(a0_marker "A0_AGENT_ISOLATION_CASE_ACCEPTED")

# The Agent and the libraries it may link, as the top-level CMakeLists.txt makes them (sources only; nothing is compiled).
set(a0_agent_project [==[
add_executable(A0CameraStitcher.WpdCameraAgent ${A0_WPD_CAMERA_AGENT_ALLOWED_SOURCES})
# The one folder of the focus press of the option (A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS), as the top-level CMakeLists.txt puts it.
target_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE ${A0_WPD_CAMERA_AGENT_LIVE_FOCUS_INCLUDE})
# The one folder of the capture with Live View open of the options (A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE), put the same way.
target_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE ${A0_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE_INCLUDE})
target_compile_definitions(A0CameraStitcher.WpdCameraAgent PRIVATE UNICODE _UNICODE NOMINMAX)
add_library(a0_wpd_live_view_codec STATIC src/phase0/experimental/wpd_live_view_codec.cpp)
add_library(a0_wpd_live_view_transfer STATIC src/phase0/experimental/wpd_live_view_transfer.cpp)
target_link_libraries(a0_wpd_live_view_transfer PUBLIC a0_wpd_live_view_codec)
target_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_wpd_live_view_transfer advapi32 ole32)
add_library(a0_m2_render STATIC src/m2/render.cpp src/m2/document_render.cpp src/m2/evaluation_render_conditions.cpp)
add_library(a0_m2_fixed_composite STATIC src/m2/fixed_scale_correction.cpp)
add_library(a0_m2_registration_pose STATIC src/m2/registration_pose.cpp)
add_library(a0_m2_seam_blend STATIC src/m2/seam_blend.cpp)
add_library(a0_m2_rig_profile_v2 STATIC src/m2/rig_profile_v2.cpp)
add_library(a0_m2_fixed_composite_maps STATIC src/m2/fixed_composite_maps.cpp)
add_library(a0_m2_fixed_composite_v2 STATIC src/m2/fixed_composite_condition_v2.cpp src/m2/fixed_composite_creation.cpp src/m2/fixed_scale_correction_v2.cpp
    src/m2/fixed_composite_condition_v3.cpp src/m2/fixed_composite_creation_v3.cpp)
add_library(a0_m2_registration_components STATIC src/m2/registration_components.cpp)
add_library(a0_m2_confirmed_position STATIC src/m2/confirmed_position_check.cpp)
target_link_libraries(a0_m2_fixed_composite_v2 PUBLIC a0_m2_fixed_composite a0_m2_rig_profile_v2 a0_m2_seam_blend a0_m2_fixed_composite_maps
    a0_m2_registration_pose a0_m2_render PRIVATE bcrypt)
target_link_libraries(a0_m2_confirmed_position PUBLIC a0_m2_fixed_composite_v2 a0_m2_registration_components)
target_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_m2_confirmed_position @LIVE_VIEW_MAP@)
# The tilt against the mat, as the top-level CMakeLists.txt makes it: its three sources, the render library publicly and content registration
# privately. The grid reading of the recalibration, the bridge from it to the calibration, is not made here: a case makes it when it needs it.
add_library(a0_m2_grid_sheet_tilt STATIC src/m2/grid_sheet_tilt.cpp src/m2/grid_sheet_tilt_lattice.cpp src/m2/grid_sheet_tilt_ridge.cpp)
target_link_libraries(a0_m2_grid_sheet_tilt PUBLIC a0_m2_render PRIVATE a0_m2_content_registration)
target_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_m2_grid_sheet_tilt)
add_library(a0_m2_content_registration STATIC src/m2/content_registration.cpp)
add_library(a0_m2_seam_gate STATIC src/m2/seam_gate.cpp src/m2/seam_gate_decision.cpp)
add_library(a0_m2_parallax_correction STATIC src/m2/parallax_correction.cpp)
add_library(a0_m2_fast_seam_measurer STATIC src/m2/fast_seam_measurer.cpp)
add_library(a0_m2_registration_gate STATIC src/m2/registration_gate.cpp)
add_library(a0_m2_capture_registration STATIC src/m2/capture_registration.cpp)
add_library(a0_m2_overlap_estimation STATIC src/m2/overlap_estimation.cpp src/m2/overlap_similarity.cpp)
add_library(a0_m2_setup STATIC src/m2/setup_assessment.cpp)
add_library(a0_m2_review_io STATIC src/m2/review_io.cpp)
add_library(a0_m2_still_review STATIC src/m2/still_review.cpp)
add_library(a0_m2_still_review_folder_existing STATIC src/m2/still_review_folder_existing.cpp)
add_library(a0_phase0_base STATIC src/phase0/transport_error.cpp src/phase0/sha256_hex.cpp)
add_library(a0_phase0_record_store STATIC
    src/phase0/record_store/agent_records.cpp src/phase0/record_store/jpeg_check.cpp src/phase0/record_store/original_persist.cpp
    src/phase0/record_store/record_paths.cpp src/phase0/record_store/record_root_known_folder.cpp src/phase0/record_store/record_write.cpp)
add_library(a0_phase0_record_store_system_root STATIC src/phase0/record_store/record_root_system.cpp)
target_link_libraries(a0_m2_content_registration PUBLIC a0_m2_seam_gate)
target_link_libraries(a0_m2_parallax_correction PUBLIC a0_m2_registration_gate)
target_link_libraries(a0_m2_fast_seam_measurer PUBLIC a0_m2_parallax_correction)
target_link_libraries(a0_m2_capture_registration PUBLIC a0_m2_content_registration a0_m2_fast_seam_measurer)
target_link_libraries(a0_m2_still_review PUBLIC a0_m2_review_io a0_m2_setup a0_m2_overlap_estimation a0_m2_capture_registration)
target_link_libraries(a0_m2_still_review_folder_existing PRIVATE a0_m2_review_io)
target_link_libraries(a0_phase0_record_store PUBLIC a0_phase0_base)
target_link_libraries(a0_phase0_record_store_system_root PUBLIC a0_phase0_record_store PRIVATE shell32)
target_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_phase0_record_store_system_root a0_m2_still_review a0_m2_still_review_folder_existing)
add_library(a0_m2_fixed_composite_condition_writer STATIC src/m2/fixed_composite_condition_write.cpp)
a0_defer_to_end_of_configure(a0_wpd_camera_agent_assert_isolated A0CameraStitcher.WpdCameraAgent)
]==])

# `expected`: ACCEPT, or a regular expression of the refusal. `arguments`: extra -D arguments of the configure step. The Agent links the
# measured folder of the Live View map, as the top-level CMakeLists.txt makes it, unless the case sets A0_CASE_LIVE_VIEW_MAP.
function(check_case name expected arguments body)
    if(NOT DEFINED A0_CASE_LIVE_VIEW_MAP)
        set(A0_CASE_LIVE_VIEW_MAP "@MEASURED@")
    endif()
    # Each case runs in a folder named by its number: the Visual Studio generator writes files about 140 characters below the build folder,
    # and a folder named after a long case passes the 260 characters of a Windows path (the configure then fails before the checks run).
    get_property(a0_case_number GLOBAL PROPERTY A0_ISOLATION_CASE_NUMBER)
    if("${a0_case_number}" STREQUAL "")
        set(a0_case_number 0)
    endif()
    math(EXPR a0_case_number "${a0_case_number}+1")
    set_property(GLOBAL PROPERTY A0_ISOLATION_CASE_NUMBER ${a0_case_number})
    set(a0_case_dir "${TEST_ROOT}/c${a0_case_number}")
    set(a0_source_dir "${a0_case_dir}/source")
    file(REMOVE_RECURSE "${a0_case_dir}")
    file(MAKE_DIRECTORY "${a0_source_dir}")
    include("${AGENT_MODULE}")
    foreach(a0_file IN LISTS A0_WPD_CAMERA_AGENT_ALLOWED_SOURCES A0_WPD_CAMERA_AGENT_ALLOWED_LIBRARY_SOURCES)
        file(WRITE "${a0_source_dir}/${a0_file}" "")
    endforeach()
    foreach(a0_file src/m2/fixed_composite_condition_write.cpp src/phase0/other.cpp
            src/phase0/record_store/caller_paths.cpp tests/record_root_test_seam.cpp src/m2/still_review_folder_reserve.cpp
            src/m2/recalibration_grid_reading.cpp src/phase0/wpd_agent_settings_write.cpp src/phase0/wpd_agent_settings_write_disabled.cpp)
        file(WRITE "${a0_source_dir}/${a0_file}" "")
    endforeach()
    file(WRITE "${a0_source_dir}/src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"
        "inline constexpr std::uint32_t kWpdAgentV3Stage = 3;\n")
    string(REPLACE "@LIVE_VIEW_MAP@" "${A0_CASE_LIVE_VIEW_MAP}" a0_project "${a0_agent_project}")
    string(REPLACE "@MEASURED@" "${a0_measured}" a0_project "${a0_project}")
    string(REPLACE "@MEASURED@" "${a0_measured}" a0_body "${body}")
    string(REPLACE "@MEASURED_FOLDER@" "${a0_measured_folder}" a0_body "${a0_body}")
    file(WRITE "${a0_source_dir}/CMakeLists.txt"
        "cmake_minimum_required(VERSION 3.24)\nproject(agent_isolation NONE)\n"
        "include([==[${LIVE_VIEW_MAP_MODULE}]==])\ninclude([==[${AGENT_MODULE}]==])\n"
        "${a0_project}\n${a0_body}\n"
        "function(a0_case_marker)\n    message(FATAL_ERROR \"${a0_marker}\")\nendfunction()\n"
        "cmake_language(DEFER CALL a0_case_marker)\n")
    execute_process(COMMAND "${CMAKE_COMMAND}" -S "${a0_source_dir}" -B "${a0_case_dir}/build" ${arguments}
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
    file(REMOVE_RECURSE "${a0_case_dir}")
    message(STATUS "${name}: passed")
endfunction()

set(a0_map_refused "Live View map|allowlist")
# The Agent as built: the Live View and stage 3 capture libraries, the tilt against the mat, and the measured folder of S.
check_case(as_built ACCEPT "" "")
# The tilt component the Agent links is accepted as it is built: its three sources and its two links (render, content registration). The
# body only makes sure that this case does link it.
check_case(tilt_linked ACCEPT "" "get_target_property(a0_agent_links A0CameraStitcher.WpdCameraAgent LINK_LIBRARIES)
if(NOT \"a0_m2_grid_sheet_tilt\" IN_LIST a0_agent_links)
    message(FATAL_ERROR \"the case does not link the tilt component\")
endif()")
check_case(wrong_protocol_stage "requires protocol stage 3" ""
    "file(WRITE \"\${CMAKE_SOURCE_DIR}/src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp\" \"inline constexpr std::uint32_t kWpdAgentV3Stage = 2;\")")
# Made-up values given to the Agent's build folder as cache values: they reach it through the generated header only.
check_case(values_given ACCEPT "-DA0_WPD_LIVE_VIEW_MAP_A=0.0870,0.0863,0.5,-0.5;-DA0_WPD_LIVE_VIEW_MAP_B=0.0874,0.0866,-0.5,0.5" "")
# Instead of the measured folder: the nominal one, the synthetic one, both nominal and measured.
set(A0_CASE_LIVE_VIEW_MAP a0_live_view_map_nominal)
check_case(nominal_link "${a0_map_refused}" "" "")
set(A0_CASE_LIVE_VIEW_MAP a0_live_view_map_synthetic)
check_case(synthetic_link "${a0_map_refused}" "" "")
set(A0_CASE_LIVE_VIEW_MAP "a0_live_view_map_nominal @MEASURED@")
check_case(nominal_and_measured "${a0_map_refused}" "" "")
unset(A0_CASE_LIVE_VIEW_MAP)
check_case(nominal_include "${a0_map_refused}" "" "target_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE \"\${CMAKE_BINARY_DIR}/generated/live-view-map/nominal\")")
# The measured folder named directly (not through its target) is refused as well.
check_case(measured_include "${a0_map_refused}" "" "target_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE \"\${CMAKE_BINARY_DIR}/generated/@MEASURED_FOLDER@\")")
check_case(synthetic_include "${a0_map_refused}" "" "target_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE \"\${CMAKE_BINARY_DIR}/generated/live-view-map/synthetic\")")
# A target without sources other than the nominal folder in its own form.
check_case(interface_with_definition "must have no|allowlist|not UNICODE" "" "target_compile_definitions(@MEASURED@ INTERFACE A0_SOMETHING)")
check_case(interface_with_two_folders "measured folder|Live View map" "" "target_include_directories(@MEASURED@ INTERFACE \"\${CMAKE_BINARY_DIR}/generated/@MEASURED_FOLDER@/../synthetic\")")
check_case(interface_with_link "must have no" "" "target_link_libraries(@MEASURED@ INTERFACE a0_m2_render)")
check_case(other_interface "allowlist|no sources" "" "add_library(other_interface INTERFACE)\ntarget_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE other_interface)")
# A source given through INTERFACE_SOURCES of a library on the allowlist, which is on no list and forbidden by no name.
check_case(interface_source "INTERFACE_SOURCES" "" "target_sources(a0_m2_render INTERFACE src/phase0/other.cpp)")
# A library on the allowlist whose own include directory or precompiled header names a folder of the Live View map.
check_case(library_private_include "Live View map" "" "target_include_directories(a0_m2_render PRIVATE \"\${CMAKE_BINARY_DIR}/generated/live-view-map/nominal\")")
check_case(agent_precompiled_header "Live View map" "" "set_property(TARGET A0CameraStitcher.WpdCameraAgent PROPERTY PRECOMPILE_HEADERS \"\${CMAKE_BINARY_DIR}/generated/@MEASURED_FOLDER@/a0_live_view_map_values.hpp\")")
check_case(alias "ALIAS, IMPORTED" "" "add_library(transfer_alias ALIAS a0_wpd_live_view_transfer)\ntarget_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE transfer_alias)")
check_case(imported "ALIAS, IMPORTED" "" "add_library(outside INTERFACE IMPORTED)\ntarget_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE outside)")
check_case(colons "ALIAS, IMPORTED|::" "" "add_library(outside::lib INTERFACE IMPORTED)\ntarget_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE outside::lib)")
check_case(caller_store "allowlist|must not link" ""
    "add_library(a0_phase0_record_store_caller STATIC src/phase0/record_store/caller_paths.cpp)\ntarget_link_libraries(a0_m2_review_io PRIVATE a0_phase0_record_store_caller)")
check_case(test_root "allowlist|must not link" ""
    "add_library(a0_phase0_record_store_test_root STATIC tests/record_root_test_seam.cpp)\ntarget_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_phase0_record_store_test_root)")
check_case(creating_reservation "allowlist|must not link" ""
    "add_library(a0_m2_still_review_folder_reserve STATIC src/m2/still_review_folder_reserve.cpp)\ntarget_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_m2_still_review_folder_reserve)")
check_case(replaced_root_source "not on the allowlist" ""
    "target_sources(a0_phase0_record_store_system_root PRIVATE tests/record_root_test_seam.cpp)")
check_case(external_link "unlisted link entry" ""
    "target_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE outside.lib)")
check_case(condition_writer "allowlist|must not link" "" "target_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_m2_fixed_composite_condition_writer)")
# The recording destination (the write of a camera setting) is compiled only in the opt-in build. The standard build (these cases) has the
# disabled source on its allowlist: the enabled source added to it is refused, and so is the development check of the recording destination
# in the Agent's build folder.
check_case(destination_enabled_in_standard "wpd_agent_recording_destination[.]cpp, which is not on the allowlist" ""
    "file(WRITE \"\${CMAKE_SOURCE_DIR}/src/phase0/wpd_agent_recording_destination.cpp\" \"\")
target_sources(A0CameraStitcher.WpdCameraAgent PRIVATE src/phase0/wpd_agent_recording_destination.cpp)")
check_case(destination_probe_option "same build folder as A0_BUILD_WPD_RECORDING_DESTINATION_PROBE" "-DA0_BUILD_WPD_RECORDING_DESTINATION_PROBE=ON" "")
# The camera settings write (#351, #416): the same two-unit switch. The standard build has the disabled unit on its allowlist (the cases above
# are that build), and the enabled unit added to it is refused; the opt-in build is accepted with the enabled unit, and the disabled unit
# added to it is refused, as is the development window's settings write in the Agent's build folder (also in the opt-in build).
set(a0_settings_option "-DA0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE=ON")
check_case(settings_write_enabled_in_standard "wpd_agent_settings_write[.]cpp, which is not on the allowlist" ""
    "target_sources(A0CameraStitcher.WpdCameraAgent PRIVATE src/phase0/wpd_agent_settings_write.cpp)")
check_case(settings_write_build ACCEPT "${a0_settings_option}" "get_target_property(a0_agent_sources A0CameraStitcher.WpdCameraAgent SOURCES)
if(NOT \"src/phase0/wpd_agent_settings_write.cpp\" IN_LIST a0_agent_sources OR \"src/phase0/wpd_agent_settings_write_disabled.cpp\" IN_LIST a0_agent_sources)
    message(FATAL_ERROR \"the case does not compile exactly the enabled settings write unit\")
endif()")
check_case(settings_write_disabled_in_opt_in "wpd_agent_settings_write_disabled[.]cpp, which is not on the allowlist" "${a0_settings_option}"
    "target_sources(A0CameraStitcher.WpdCameraAgent PRIVATE src/phase0/wpd_agent_settings_write_disabled.cpp)")
check_case(settings_write_dev_option "same build folder as A0_BUILD_WPD_SETTINGS_WRITE" "-DA0_BUILD_WPD_SETTINGS_WRITE=ON" "")
check_case(settings_write_dev_option_in_opt_in "same build folder as A0_BUILD_WPD_SETTINGS_WRITE" "${a0_settings_option};-DA0_BUILD_WPD_SETTINGS_WRITE=ON" "")
# The opt-in build is not a way round the other stops: the focus build and the settings write build together are accepted, and a source that is
# on no list is refused in the opt-in build as it is in the standard one.
check_case(settings_write_and_focus_build ACCEPT "${a0_settings_option};-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON" "")
check_case(settings_write_other_source "not on the allowlist" "${a0_settings_option}" "target_sources(A0CameraStitcher.WpdCameraAgent PRIVATE src/phase0/other.cpp)")
check_case(settings_write_development_main "not on the allowlist" "${a0_settings_option}"
    "file(WRITE \"\${CMAKE_SOURCE_DIR}/src/phase0/experimental/wpd_dual_preview_main.cpp\" \"\")
target_sources(A0CameraStitcher.WpdCameraAgent PRIVATE src/phase0/experimental/wpd_dual_preview_main.cpp)")
# The focus press: the Agent has exactly the one folder of its option on its own include path. The focus build is accepted with its folder;
# no folder, both folders, the folder of the other option, and a folder reached through a library are refused.
set(a0_focus_refused "exactly the focus folder of A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS")
check_case(focus_build ACCEPT "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON" "")
check_case(focus_folder_missing "${a0_focus_refused}" ""
    "set_property(TARGET A0CameraStitcher.WpdCameraAgent PROPERTY INCLUDE_DIRECTORIES \"\")")
check_case(focus_folder_missing_in_focus_build "${a0_focus_refused}" "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON"
    "set_property(TARGET A0CameraStitcher.WpdCameraAgent PROPERTY INCLUDE_DIRECTORIES \"\")")
check_case(focus_two_folders "${a0_focus_refused}" ""
    "target_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE \"\${CMAKE_SOURCE_DIR}/src/phase0/agent_live_focus/on\")")
check_case(focus_two_folders_in_focus_build "${a0_focus_refused}" "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON"
    "target_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE \"\${CMAKE_SOURCE_DIR}/src/phase0/agent_live_focus/off\")")
check_case(focus_other_folder "${a0_focus_refused}" ""
    "set_property(TARGET A0CameraStitcher.WpdCameraAgent PROPERTY INCLUDE_DIRECTORIES \"\${CMAKE_SOURCE_DIR}/src/phase0/agent_live_focus/on\")")
check_case(focus_other_folder_in_focus_build "${a0_focus_refused}" "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON"
    "set_property(TARGET A0CameraStitcher.WpdCameraAgent PROPERTY INCLUDE_DIRECTORIES \"\${CMAKE_SOURCE_DIR}/src/phase0/agent_live_focus/off\")")
# The move of the AF frame (A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA, which needs the focus press) has its own third folder: the build with both is
# accepted with it, and the folders of the other builds are refused there.
check_case(af_area_build ACCEPT "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON;-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA=ON" "")
check_case(af_area_folder_missing "${a0_focus_refused}" "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON;-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA=ON"
    "set_property(TARGET A0CameraStitcher.WpdCameraAgent PROPERTY INCLUDE_DIRECTORIES \"\")")
check_case(af_area_focus_folder "${a0_focus_refused}" "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON;-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA=ON"
    "set_property(TARGET A0CameraStitcher.WpdCameraAgent PROPERTY INCLUDE_DIRECTORIES \"\${CMAKE_SOURCE_DIR}/src/phase0/agent_live_focus/on\")")
check_case(af_area_two_folders "${a0_focus_refused}" "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON;-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA=ON"
    "target_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE \"\${CMAKE_SOURCE_DIR}/src/phase0/agent_live_focus/on\")")
check_case(af_area_folder_in_focus_build "${a0_focus_refused}" "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON"
    "set_property(TARGET A0CameraStitcher.WpdCameraAgent PROPERTY INCLUDE_DIRECTORIES \"\${CMAKE_SOURCE_DIR}/src/phase0/agent_live_focus/on_af\")")
check_case(af_area_and_settings_write_build ACCEPT "${a0_settings_option};-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON;-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA=ON" "")
# The move of both frames from the merged picture (A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED, #442; it needs the move of the AF frame) has a
# fourth folder (its second press of a double click was withdrawn in #444 and removed in #456, with its build option and its fifth folder):
# each build is accepted with its own folder only, and the folders of the other builds are refused there.
set(a0_af_options "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON;-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA=ON")
set(a0_joined_options "${a0_af_options};-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED=ON")
set(a0_agent_folders "\${CMAKE_SOURCE_DIR}/src/phase0/agent_live_focus")
check_case(af_area_joined_build ACCEPT "${a0_joined_options}" "get_target_property(a0_agent_dirs A0CameraStitcher.WpdCameraAgent INCLUDE_DIRECTORIES)
if(NOT \"${a0_agent_folders}/on_af_joined\" IN_LIST a0_agent_dirs)
    message(FATAL_ERROR \"the case does not put the folder of the merged picture on the include path\")
endif()")
check_case(af_area_joined_folder_missing "${a0_focus_refused}" "${a0_joined_options}"
    "set_property(TARGET A0CameraStitcher.WpdCameraAgent PROPERTY INCLUDE_DIRECTORIES \"\")")
check_case(af_area_joined_af_folder "${a0_focus_refused}" "${a0_joined_options}"
    "set_property(TARGET A0CameraStitcher.WpdCameraAgent PROPERTY INCLUDE_DIRECTORIES \"${a0_agent_folders}/on_af\")")
check_case(af_area_joined_two_folders "${a0_focus_refused}" "${a0_joined_options}"
    "target_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE \"${a0_agent_folders}/on_af\")")
check_case(af_area_joined_folder_in_af_build "${a0_focus_refused}" "${a0_af_options}"
    "set_property(TARGET A0CameraStitcher.WpdCameraAgent PROPERTY INCLUDE_DIRECTORIES \"${a0_agent_folders}/on_af_joined\")")
check_case(af_area_joined_and_settings_write_build ACCEPT "${a0_settings_option};${a0_joined_options}" "")
# An option without the option it stands on (the top-level CMakeLists.txt stops the configure of the whole project for each of these:
# "requires A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA" and "requires A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED"). These small projects do not
# include it; what they can show is that the Agent's module never puts a folder of the merged picture on the include path for such a combination.
set(a0_joined_never "get_target_property(a0_agent_dirs A0CameraStitcher.WpdCameraAgent INCLUDE_DIRECTORIES)
foreach(a0_agent_dir IN LISTS a0_agent_dirs)
    if(a0_agent_dir MATCHES \"on_af_joined\")
        message(FATAL_ERROR \"the case puts a folder of the merged picture on the include path: \${a0_agent_dir}\")
    endif()
endforeach()")
check_case(joined_without_af_area_has_no_joined_folder ACCEPT "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON;-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED=ON" "${a0_joined_never}")
check_case(joined_without_focus_has_no_joined_folder ACCEPT "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA=ON;-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED=ON" "${a0_joined_never}")
check_case(joined_alone_has_no_joined_folder ACCEPT "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED=ON" "${a0_joined_never}")
check_case(focus_folder_through_library "folder of the focus press other than through its own include" ""
    "target_include_directories(a0_m2_render INTERFACE \"\${CMAKE_SOURCE_DIR}/src/phase0/agent_live_focus/off\")")
# The capture with Live View open (A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE, #426 stage 4, ADR-0044; it needs the focus press): beside the
# folder of the focus press, the Agent has exactly the one folder of src/phase0/agent_live_capture of its options on its own include path.
# Each build is accepted with its own folder only; no folder, both folders, the folder of the other state, and a folder reached through a
# library are refused. The cases that take a folder away keep the folder of the focus press, so that the stop seen is the one of this folder.
set(a0_capture_refused "exactly the folder of the capture with Live View open of A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE")
set(a0_capture_options "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON;-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE=ON")
set(a0_capture_folders "\${CMAKE_SOURCE_DIR}/src/phase0/agent_live_capture")
set(a0_capture_has_off "get_target_property(a0_agent_dirs A0CameraStitcher.WpdCameraAgent INCLUDE_DIRECTORIES)
if(NOT \"${a0_capture_folders}/off\" IN_LIST a0_agent_dirs OR \"${a0_capture_folders}/on\" IN_LIST a0_agent_dirs)
    message(FATAL_ERROR \"the case does not put exactly the folder off of the capture with Live View open on the include path\")
endif()")
set(a0_capture_has_on "get_target_property(a0_agent_dirs A0CameraStitcher.WpdCameraAgent INCLUDE_DIRECTORIES)
if(NOT \"${a0_capture_folders}/on\" IN_LIST a0_agent_dirs OR \"${a0_capture_folders}/off\" IN_LIST a0_agent_dirs)
    message(FATAL_ERROR \"the case does not put exactly the folder on of the capture with Live View open on the include path\")
endif()")
set(a0_capture_only_focus "set_property(TARGET A0CameraStitcher.WpdCameraAgent PROPERTY INCLUDE_DIRECTORIES \"\${A0_WPD_CAMERA_AGENT_LIVE_FOCUS_INCLUDE}\")")
check_case(live_open_capture_standard_folder ACCEPT "" "${a0_capture_has_off}")
check_case(live_open_capture_focus_build_folder ACCEPT "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON" "${a0_capture_has_off}")
check_case(live_open_capture_build ACCEPT "${a0_capture_options}" "${a0_capture_has_on}")
check_case(live_open_capture_folder_missing "${a0_capture_refused}" "" "${a0_capture_only_focus}")
check_case(live_open_capture_folder_missing_in_capture_build "${a0_capture_refused}" "${a0_capture_options}" "${a0_capture_only_focus}")
check_case(live_open_capture_two_folders "${a0_capture_refused}" ""
    "target_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE \"${a0_capture_folders}/on\")")
check_case(live_open_capture_two_folders_in_capture_build "${a0_capture_refused}" "${a0_capture_options}"
    "target_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE \"${a0_capture_folders}/off\")")
check_case(live_open_capture_other_folder "${a0_capture_refused}" ""
    "${a0_capture_only_focus}\ntarget_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE \"${a0_capture_folders}/on\")")
check_case(live_open_capture_other_folder_in_capture_build "${a0_capture_refused}" "${a0_capture_options}"
    "${a0_capture_only_focus}\ntarget_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE \"${a0_capture_folders}/off\")")
check_case(live_open_capture_folder_through_library "folder of the capture with Live View open other than through its own include" ""
    "target_include_directories(a0_m2_render INTERFACE \"${a0_capture_folders}/off\")")
check_case(live_open_capture_folder_through_library_in_capture_build
    "folder of the capture with Live View open other than through its own include" "${a0_capture_options}"
    "target_include_directories(a0_m2_render INTERFACE \"${a0_capture_folders}/on\")")
# The option without the focus press (the top-level CMakeLists.txt stops the configure of the whole project for it: "requires
# A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS"). These small projects do not include it; what they can show is that the Agent's module never puts the
# folder on of the capture on the include path for that combination.
check_case(live_open_capture_without_focus_has_no_on_folder ACCEPT "-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE=ON" "${a0_capture_has_off}")
# The option is not a way round the other stops, and the other options are not a way round it: the build with every option of the focus
# family, the settings write and the capture is accepted with the folder on, and a source that is on no list is refused there too.
check_case(live_open_capture_and_joined_and_settings_write_build ACCEPT
    "${a0_settings_option};${a0_joined_options};-DA0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE=ON" "${a0_capture_has_on}")
check_case(live_open_capture_other_source "not on the allowlist" "${a0_capture_options}"
    "target_sources(A0CameraStitcher.WpdCameraAgent PRIVATE src/phase0/other.cpp)")
# The bridge from the grid reading to the calibration stays out: it links the tilt component and the recalibration of the fixed composite, and
# the Agent may link neither it nor that recalibration.
check_case(recal_bridge "allowlist|must not link" ""
    "add_library(a0_recalibration_grid_reading STATIC src/m2/recalibration_grid_reading.cpp)
target_link_libraries(a0_recalibration_grid_reading PUBLIC a0_m2_grid_sheet_tilt a0_m2_render)
target_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_recalibration_grid_reading)")
check_case(recal_bridge_in_tilt "allowlist|must not link" ""
    "add_library(a0_recalibration_grid_reading STATIC src/m2/recalibration_grid_reading.cpp)
target_link_libraries(a0_m2_grid_sheet_tilt PRIVATE a0_recalibration_grid_reading)")
# The tilt component gets no more than its table: a library that is not on the allowlist, a source that is not on it, and an entry that is not a
# target of this build are each refused when they come in through the tilt component.
check_case(tilt_extra_library "allowlist|must not link" ""
    "add_library(unlisted_extra STATIC src/phase0/other.cpp)
target_link_libraries(a0_m2_grid_sheet_tilt PRIVATE unlisted_extra)")
check_case(tilt_extra_source "not on the allowlist" "" "target_sources(a0_m2_grid_sheet_tilt PRIVATE src/phase0/other.cpp)")
check_case(tilt_external_link "unlisted link entry" "" "target_link_libraries(a0_m2_grid_sheet_tilt PRIVATE outside.lib)")
check_case(other_definition "not UNICODE" "" "target_compile_definitions(A0CameraStitcher.WpdCameraAgent PRIVATE A0_SOMETHING_ELSE=1)")
check_case(interface_definition "not UNICODE" "" "target_compile_definitions(a0_wpd_live_view_codec INTERFACE A0_SOMETHING_ELSE)")
check_case(definition_option "definition as a compile option" "" "target_compile_options(A0CameraStitcher.WpdCameraAgent PRIVATE /DA0_SOMETHING_ELSE)")
check_case(folder_definition "not UNICODE" "" "add_compile_definitions(A0_SOMETHING_ELSE)")
# Made-up values in the cache, with variables of the same names set empty: refused (S is given as the cache value only).
check_case(cache_hidden "cache value only" "-DA0_WPD_LIVE_VIEW_MAP_A=0.0870,0.0863,0.5,-0.5;-DA0_WPD_LIVE_VIEW_MAP_B=0.0874,0.0866,-0.5,0.5"
    "set(A0_WPD_LIVE_VIEW_MAP_A \"\")\nset(A0_WPD_LIVE_VIEW_MAP_B \"\")")
# Made-up values given as a definition: refused (a definition never carries S).
check_case(values_as_definition "must not carry the definition" ""
    "target_compile_definitions(A0CameraStitcher.WpdCameraAgent PRIVATE A0_WPD_LIVE_VIEW_MAP_A=1)")
message(STATUS "wpd camera agent isolation: every case passed")
