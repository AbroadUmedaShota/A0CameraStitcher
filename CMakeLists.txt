cmake_minimum_required(VERSION 3.25)
project(A0CameraStitcherPhase0 VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(NIKON_D810_SDK_ROOT "" CACHE PATH "Ignored local path to the licensed Nikon D810 Camera Remote SDK")

set(A0_NIKON_SDK_AVAILABLE OFF)
if(NIKON_D810_SDK_ROOT)
    file(GLOB_RECURSE A0_NIKON_MAID_HEADERS LIST_DIRECTORIES FALSE
        "${NIKON_D810_SDK_ROOT}/Maid3.h"
        "${NIKON_D810_SDK_ROOT}/*/Maid3.h"
        "${NIKON_D810_SDK_ROOT}/*/*/Maid3.h"
        "${NIKON_D810_SDK_ROOT}/*/*/*/Maid3.h"
        "${NIKON_D810_SDK_ROOT}/*/*/*/*/Maid3.h"
        "${NIKON_D810_SDK_ROOT}/*/*/*/*/*/Maid3.h"
        "${NIKON_D810_SDK_ROOT}/*/*/*/*/*/*/Maid3.h")
    file(GLOB_RECURSE A0_NIKON_MODULES LIST_DIRECTORIES FALSE
        "${NIKON_D810_SDK_ROOT}/Type0014.md3"
        "${NIKON_D810_SDK_ROOT}/*/Type0014.md3"
        "${NIKON_D810_SDK_ROOT}/*/*/Type0014.md3"
        "${NIKON_D810_SDK_ROOT}/*/*/*/Type0014.md3"
        "${NIKON_D810_SDK_ROOT}/*/*/*/*/Type0014.md3"
        "${NIKON_D810_SDK_ROOT}/*/*/*/*/*/Type0014.md3"
        "${NIKON_D810_SDK_ROOT}/*/*/*/*/*/*/Type0014.md3")
    list(FILTER A0_NIKON_MAID_HEADERS INCLUDE REGEX "Module/Win/Header Files/Maid3\\.h$")
    list(FILTER A0_NIKON_MODULES INCLUDE REGEX "Module/Win/Binary Files/x64/Type0014\\.md3$")
    list(LENGTH A0_NIKON_MAID_HEADERS A0_NIKON_HEADER_COUNT)
    list(LENGTH A0_NIKON_MODULES A0_NIKON_MODULE_COUNT)
    if(A0_NIKON_HEADER_COUNT EQUAL 1 AND A0_NIKON_MODULE_COUNT EQUAL 1)
        list(GET A0_NIKON_MAID_HEADERS 0 A0_NIKON_MAID_HEADER)
        list(GET A0_NIKON_MODULES 0 A0_NIKON_MODULE)
        get_filename_component(A0_NIKON_INCLUDE_DIR "${A0_NIKON_MAID_HEADER}" DIRECTORY)
        get_filename_component(A0_NIKON_BINARY_DIR "${A0_NIKON_MODULE}" DIRECTORY)
        if(EXISTS "${A0_NIKON_INCLUDE_DIR}/Maid3d1.h"
                AND EXISTS "${A0_NIKON_INCLUDE_DIR}/NkTypes.h"
                AND EXISTS "${A0_NIKON_BINARY_DIR}/NkdPTP.dll"
                AND EXISTS "${A0_NIKON_BINARY_DIR}/NkRoyalmile.dll"
                AND EXISTS "${A0_NIKON_BINARY_DIR}/dnssd.dll")
            set(A0_NIKON_SDK_AVAILABLE ON)
        endif()
    endif()
endif()

# The capture record store: the guards for the folders that capture evidence is written into (reparse-point chain, exclusive create,
# no replacing rename, name and length checks). Split in libraries so that the camera agent can use the part that takes no path and
# cannot reach the part that takes one.
#   a0_phase0_base                      TransportError and Sha256Hex (moved out of a0_phase0_core; the same files)
#   a0_phase0_record_store              the store itself; agent_records.hpp is the header the camera agent may include
#   a0_phase0_record_store_system_root  the real answers to "where is the known folder" and "is this drive fixed"
#   a0_phase0_record_store_test_root    the answers a test chooses (tests only; never linked together with the system root)
#   a0_phase0_record_store_caller       the functions that take a path (caller_paths.hpp), for the window and the command line tools
add_library(a0_phase0_base STATIC
    src/phase0/transport_error.cpp
    src/phase0/sha256_hex.cpp
)
target_include_directories(a0_phase0_base PUBLIC src/phase0/include src/common/include)
target_compile_definitions(a0_phase0_base PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(a0_phase0_base PRIVATE bcrypt)

add_library(a0_phase0_record_store STATIC
    src/phase0/record_store/agent_records.cpp
    src/phase0/record_store/agent_diagnostics.cpp
    src/phase0/record_store/jpeg_check.cpp
    src/phase0/record_store/original_persist.cpp
    src/phase0/record_store/record_paths.cpp
    src/phase0/record_store/record_root_known_folder.cpp
    src/phase0/record_store/record_write.cpp
    src/phase0/record_store/transport_retire.cpp
)
target_compile_definitions(a0_phase0_record_store PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(a0_phase0_record_store PUBLIC a0_phase0_base PRIVATE ole32 windowscodecs)

add_library(a0_phase0_record_store_system_root STATIC
    src/phase0/record_store/record_root_system.cpp
)
target_compile_definitions(a0_phase0_record_store_system_root PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(a0_phase0_record_store_system_root PUBLIC a0_phase0_record_store PRIVATE shell32 ole32)

add_library(a0_phase0_record_store_caller STATIC
    src/phase0/record_store/caller_paths.cpp
)
target_compile_definitions(a0_phase0_record_store_caller PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(a0_phase0_record_store_caller PUBLIC a0_phase0_record_store)

# The entrance into the settings folder (agent_settings.hpp): the root of that folder and the three functions that place a new revision of
# the condition, the copy of its profile and the mark of the calibration. The camera agent does not link it until the change that
# enables the calibration in the operator app (the isolation check lists the libraries and sources the agent may use).
add_library(a0_phase0_record_store_settings STATIC
    src/phase0/record_store/settings_root.cpp
    src/phase0/record_store/settings_publish.cpp
)
target_compile_definitions(a0_phase0_record_store_settings PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(a0_phase0_record_store_settings PUBLIC a0_phase0_record_store)

if(MSVC)
    foreach(a0_record_store_target a0_phase0_base a0_phase0_record_store a0_phase0_record_store_system_root a0_phase0_record_store_caller a0_phase0_record_store_settings)
        target_compile_options(${a0_record_store_target} PRIVATE /W4 /permissive- /EHsc /utf-8)
    endforeach()
else()
    foreach(a0_record_store_target a0_phase0_base a0_phase0_record_store a0_phase0_record_store_system_root a0_phase0_record_store_caller a0_phase0_record_store_settings)
        target_compile_options(${a0_record_store_target} PRIVATE -Wall -Wextra -Wpedantic)
    endforeach()
endif()

add_library(a0_phase0_core    src/phase0/cli_safety.cpp
    src/phase0/dual_binding_camera_agent.cpp
    src/phase0/dual_bound_live_view.cpp
    src/phase0/dual_hardware_capture_backend.cpp
    src/phase0/dual_hardware_camera_agent.cpp
    src/phase0/dual_hardware_camera_agent_store.cpp
    src/phase0/dual_identity_session_binding.cpp
    src/phase0/hardware_camera_agent.cpp
    src/phase0/hardware_camera_agent_pipe.cpp
    src/phase0/phase0.cpp
    src/phase0/wpd_identity.cpp
    src/phase0/wpd_identity_write.cpp
    src/phase0/fake_camera_transport.cpp
    src/phase0/hardware_process_lease.cpp
    src/phase0/preview_worker_owner.cpp
    src/phase0/preview_worker_failure_journal.cpp
    src/phase0/nikon_sdk_runtime_path.cpp
    src/phase0/nikon_sdk_transport.cpp
    src/phase0/pc_direct_capture.cpp
    src/phase0/wpd_alias_proof.cpp
    src/phase0/wpd_transport.cpp
)
target_include_directories(a0_phase0_core PUBLIC src/phase0/include src/common/include)
target_compile_definitions(a0_phase0_core PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(a0_phase0_core PUBLIC a0_phase0_base a0_phase0_record_store_caller)
target_link_libraries(a0_phase0_core PRIVATE advapi32 bcrypt ole32 shell32 PortableDeviceGuids windowscodecs)

if(A0_NIKON_SDK_AVAILABLE)
    target_include_directories(a0_phase0_core PRIVATE "${A0_NIKON_INCLUDE_DIR}")
    target_compile_definitions(a0_phase0_core PRIVATE
        A0_NIKON_SDK_AVAILABLE=1)
    message(STATUS "Nikon D810 licensed adapter enabled from ignored local SDK root")
elseif(NIKON_D810_SDK_ROOT)
    message(WARNING "NIKON_D810_SDK_ROOT is incomplete or ambiguous; building the gated stub")
endif()

# Two-worker Live View preview proof of concept (PreviewWorker / PreviewCommissioning
# and their process-spawning tests). This is an experiment that has not passed the
# ADR-0031 gate and sits outside the AGENTS.md "at most one Nikon SDK session at a
# time" production contract. Default OFF whenever the licensed SDK is enabled
# (A0_NIKON_SDK_AVAILABLE), so an SDK-enabled build does not build the POC
# executables and tests without an explicit, reviewed choice for that build (POC
# code that is part of a0_phase0_core, such as preview_worker_owner.cpp, is still
# compiled into the library; this option does not gate it);
# default ON in the SDK-less stub build, where it already runs as software-only
# regression evidence. Turning this ON in an SDK-enabled build requires an explicit
# -DA0_BUILD_DUAL_PREVIEW_POC=ON and a human approval recorded for that specific
# build. option() only applies its default on the first configure of a build
# directory: a value already in CMakeCache.txt (for example ON left by an earlier
# stub configure) is kept, which the warning below makes visible.
if(A0_NIKON_SDK_AVAILABLE)
    option(A0_BUILD_DUAL_PREVIEW_POC
        "Build the experimental two-worker Live View preview POC and its tests. Defaults OFF when the Nikon SDK is enabled; requires explicit ON plus a per-build human approval."
        OFF)
else()
    option(A0_BUILD_DUAL_PREVIEW_POC
        "Build the experimental two-worker Live View preview POC and its tests. Defaults ON in the SDK-less stub build."
        ON)
endif()
message(STATUS "A0_BUILD_DUAL_PREVIEW_POC=${A0_BUILD_DUAL_PREVIEW_POC} (A0_NIKON_SDK_AVAILABLE=${A0_NIKON_SDK_AVAILABLE})")
if(A0_NIKON_SDK_AVAILABLE AND A0_BUILD_DUAL_PREVIEW_POC)
    message(WARNING
        "A0_BUILD_DUAL_PREVIEW_POC is ON in an SDK-enabled build: the experimental "
        "two-worker Live View preview POC executables and tests will be built. "
        "Every such build needs its own recorded human approval. "
        "The ON value may be a stale cache entry left by an earlier stub configure "
        "of this build directory; if it was not chosen for this build, reconfigure "
        "with -DA0_BUILD_DUAL_PREVIEW_POC=OFF or use a fresh build directory.")
endif()

if(MSVC)
    target_compile_options(a0_phase0_core PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(a0_phase0_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(A0CameraStitcher.Phase0 src/phase0/main.cpp)
add_executable(A0CameraStitcher.MarkerDiagnostic src/phase0/marker_diagnostic_main.cpp)
target_link_libraries(A0CameraStitcher.MarkerDiagnostic PRIVATE a0_phase0_core)
if(NOT A0_NIKON_SDK_AVAILABLE)
    target_compile_definitions(A0CameraStitcher.MarkerDiagnostic PRIVATE A0_MARKER_DIAGNOSTIC_TEST_ROOT=1)
endif()
if(MSVC)
    target_compile_options(A0CameraStitcher.MarkerDiagnostic PRIVATE /W4 /permissive- /EHsc /utf-8)
endif()
add_executable(A0CameraStitcher.SingleWorkerPreview src/phase0/single_worker_preview_main.cpp)
if(A0_BUILD_DUAL_PREVIEW_POC)
    add_executable(A0CameraStitcher.PreviewWorker src/phase0/preview_worker_main.cpp)
    target_link_libraries(A0CameraStitcher.PreviewWorker PRIVATE a0_phase0_core)
    target_compile_definitions(A0CameraStitcher.PreviewWorker PRIVATE NOMINMAX)
    if(NOT A0_NIKON_SDK_AVAILABLE)
        target_compile_definitions(A0CameraStitcher.PreviewWorker PRIVATE A0_PREVIEW_STUB_TEST_CONTEXT=1)
    endif()
    add_executable(A0CameraStitcher.PreviewCommissioning WIN32 src/phase0/preview_commissioning_main.cpp)
    target_link_libraries(A0CameraStitcher.PreviewCommissioning PRIVATE a0_phase0_core user32 gdi32 ole32 shell32 windowscodecs)
    target_compile_definitions(A0CameraStitcher.PreviewCommissioning PRIVATE UNICODE _UNICODE NOMINMAX)
    add_dependencies(A0CameraStitcher.PreviewCommissioning A0CameraStitcher.PreviewWorker)
    if(MSVC)
        target_compile_options(A0CameraStitcher.PreviewCommissioning PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
endif()
target_link_libraries(A0CameraStitcher.SingleWorkerPreview PRIVATE a0_phase0_core)
target_compile_definitions(A0CameraStitcher.SingleWorkerPreview PRIVATE NOMINMAX)
if(MSVC)
    target_compile_options(A0CameraStitcher.SingleWorkerPreview PRIVATE /W4 /permissive- /EHsc /utf-8)
endif()
target_link_libraries(A0CameraStitcher.Phase0 PRIVATE a0_phase0_core)
if(MSVC)
    target_compile_options(A0CameraStitcher.Phase0 PRIVATE /W4 /permissive- /EHsc)
endif()

add_executable(A0CameraStitcher.CameraAgent
    src/phase0/hardware_camera_agent_main.cpp)
target_link_libraries(A0CameraStitcher.CameraAgent PRIVATE a0_phase0_core)
target_compile_definitions(A0CameraStitcher.CameraAgent PRIVATE UNICODE _UNICODE NOMINMAX)
if(MSVC)
    target_compile_options(A0CameraStitcher.CameraAgent PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(A0CameraStitcher.CameraAgent PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(A0CameraStitcher.DualCameraAgent
    src/phase0/dual_hardware_camera_agent_main.cpp)
target_link_libraries(A0CameraStitcher.DualCameraAgent PRIVATE a0_phase0_core)
target_compile_definitions(A0CameraStitcher.DualCameraAgent PRIVATE UNICODE _UNICODE NOMINMAX)
if(MSVC)
    target_compile_options(A0CameraStitcher.DualCameraAgent PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(A0CameraStitcher.DualCameraAgent PRIVATE -Wall -Wextra -Wpedantic)
endif()

# S, the Live View-to-capture correspondence of each body: the cache values A0_WPD_LIVE_VIEW_MAP_A and A0_WPD_LIVE_VIEW_MAP_B are written to a generated header
# of this build folder (three folders, measured, nominal and synthetic, each with an INTERFACE target a0_live_view_map_<folder>). A target that
# includes live_view_frame_map.hpp links one of them; only the targets of A0_LIVE_VIEW_MAP_MEASURED_USERS may link the measured one: the development window and
# the Camera Agent (cmake/a0_live_view_map.cmake). The values stay in the build folder of this PC: never in the repository, never carried to another PC.
include(cmake/a0_live_view_map.cmake)

# WPD Camera Agent (production, SDK-free; #351 stage 1). OFF by default. Build it in its own folder (planned: build/wpf-wpd-agent).
# It compiles the lease and read-only identity map, and links the Live View and product capture libraries. The stops (SDK, development options, S, build/reference, development definitions, development
# libraries and sources) are in cmake/a0_wpd_camera_agent_isolation.cmake and run at the end of configure.
option(A0_BUILD_WPD_CAMERA_AGENT "Build the production WPD Camera Agent (SDK-free; own build folder, never with the development options)" OFF)
option(A0_BUILD_WPD_CAMERA_AGENT_RECORDING_DESTINATION "Enable the operator-confirmed recording destination preparation in the dedicated WPD Agent build" OFF)
if(A0_BUILD_WPD_CAMERA_AGENT_RECORDING_DESTINATION AND NOT A0_BUILD_WPD_CAMERA_AGENT)
    message(FATAL_ERROR "Recording destination preparation requires the WPD Camera Agent build.")
endif()
# The camera settings write of the operator screen (ISO, shutter speed, aperture, white balance and metering of CAM-B and CAM-A, only on the
# operator's confirmation; ADR-0038, ADR-0041, #351, #416). OFF by default: the standard Agent builds the disabled translation unit, which
# returns an empty boundary, so it has no operation, no press and none of the shared settings parts. ON builds the translation unit that
# puts the settings screen of the development preview behind that boundary. The two translation units are the only switch: no source file
# of the Agent has a conditional compilation for it. The unit of the option is chosen in cmake/a0_wpd_camera_agent_isolation.cmake, which
# puts it on the allowlist; the source, map and object checks read the unit of the option (-DSETTINGS_WRITE_ENABLED below).
option(A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE "Enable the operator-confirmed camera settings write in the dedicated WPD Agent build" OFF)
if(A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE AND NOT A0_BUILD_WPD_CAMERA_AGENT)
    message(FATAL_ERROR "The camera settings write requires the WPD Camera Agent build.")
endif()
# The focus press of the operator screen (AF, and one fixed fine step near or far, on the camera the operator chose; ADR-0036 decision 2,
# ADR-0050 decision 9). OFF by default: the standard Agent reads src/phase0/agent_live_focus/off and has no focus drive at all, and its
# source checks forbid the two focus operation codes everywhere. ON reads src/phase0/agent_live_focus/on, whose camera sends the drive of a
# press through the one send port; its source checks allow the two codes at two fixed expressions only (tests/wpd_camera_agent_source_tests.cmake).
option(A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS "Enable the operator focus press (AF and one fixed fine step) in the dedicated WPD Agent build" OFF)
if(A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS AND NOT A0_BUILD_WPD_CAMERA_AGENT)
    message(FATAL_ERROR "The operator focus press requires the WPD Camera Agent build.")
endif()
# The move of the AF frame of the operator screen (the optional operation `afArea` and the press `MoveAfArea` of v3; #426). OFF by default:
# neither the standard Agent nor the Agent with the focus press alone has any part of it. ON reads src/phase0/agent_live_focus/on_af, whose camera
# chooses between the focus drive and the move of the AF frame at the one send port; its source checks allow the operation code of the move at
# two fixed functions only (tests/wpd_camera_agent_source_tests.cmake). It stands on the focus press, so it requires A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS;
# it can be built together with the calibration, the recording destination and the settings write alike (the Agent's own rule against calibration
# with the settings write stays).
option(A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA "Enable the operator move of the AF frame in the dedicated WPD Agent build" OFF)
if(A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA AND NOT A0_BUILD_WPD_CAMERA_AGENT)
    message(FATAL_ERROR "The operator move of the AF frame requires the WPD Camera Agent build.")
endif()
if(A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA AND NOT A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS)
    message(FATAL_ERROR "The operator move of the AF frame requires A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS.")
endif()
# The move of both AF frames from one point of the merged picture (the optional operation `afAreaJoined` and the press `MoveAfAreaJoined` of
# v3; #442). OFF by default: no other build has any part of it. It reads src/phase0/agent_live_focus/on_af_joined and adds no operation code
# and no send: the reservations go through the turns and the send port of the move of the AF frame and of the focus press. It needs the move
# of the AF frame. The second press of a double click on that picture had a build option of its own; it was withdrawn (#444) and removed (#456).
option(A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED "Enable the move of both AF frames from the merged picture in the dedicated WPD Agent build" OFF)
if(A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED AND NOT A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA)
    message(FATAL_ERROR "The move of both AF frames requires A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA.")
endif()
# The capture with Live View open of the operator screen (#426 stage 4, ADR-0044): a capture borrows the Live View sessions that are open
# and sends through them, in place of stopping and closing Live View first. OFF by default: the Agent reads
# src/phase0/agent_live_capture/off, whose one function installs nothing, and every capture stops and closes Live View first, as before.
# ON reads src/phase0/agent_live_capture/on, whose function gives the stage 3 session the boundaries of the hold of the Live View
# sessions. The folder is the only switch, as for the focus press: no source, no definition and no conditional compilation. It stands on
# the cameras of the focus builds, which can lend their open session, so it requires A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS; it can be built
# together with the move of the AF frame, the calibration, the recording destination and the settings write alike. The folder is chosen in
# cmake/a0_wpd_camera_agent_isolation.cmake, and the source and map checks read the option (-DLIVE_OPEN_CAPTURE_ENABLED below).
option(A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE "Enable the capture with Live View open in the dedicated WPD Agent build" OFF)
if(A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE AND NOT A0_BUILD_WPD_CAMERA_AGENT)
    message(FATAL_ERROR "The capture with Live View open requires the WPD Camera Agent build.")
endif()
if(A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE AND NOT A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS)
    message(FATAL_ERROR "The capture with Live View open requires A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS.")
endif()
# The one-button recalibration of the operator screen (the optional operation `calibration` and the press `Recalibration` of v3; #351, #439).
# OFF by default: the standard Agent builds the disabled translation unit, which returns an empty boundary, so it has no operation, no press
# and none of the calibration's parts (the flow, the desk, the job, the confirmation, the reader of the mark, the sinks), and links none of
# its libraries. ON builds the translation unit that puts the desk of the development window's calibration behind that boundary and links the
# four libraries of the calibration. The two translation units are the only switch: no source file of the Agent has a conditional compilation
# for it. The unit of the option is chosen in cmake/a0_wpd_camera_agent_isolation.cmake; the source, map and object checks read the unit of
# the option (-DRECALIBRATION_ENABLED below). Unlike the development window, whose ban stands on a window width check, the Agent has no
# window: the owner decided on 2026-12-09 that the operator app carries the calibration and the settings write in one build.
option(A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION "Enable the operator one-button recalibration in the dedicated WPD Agent build" OFF)
if(A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION AND NOT A0_BUILD_WPD_CAMERA_AGENT)
    message(FATAL_ERROR "The one-button recalibration requires the WPD Camera Agent build.")
endif()
if(A0_BUILD_WPD_CAMERA_AGENT)
    include(cmake/a0_wpd_camera_agent_isolation.cmake)
    add_executable(A0CameraStitcher.WpdCameraAgent
        src/phase0/wpd_camera_agent_main.cpp
        src/phase0/hardware_process_lease.cpp
        src/phase0/wpd_identity.cpp
        ${A0_WPD_CAMERA_AGENT_RECORDING_DESTINATION_SOURCE}
        ${A0_WPD_CAMERA_AGENT_SETTINGS_WRITE_SOURCE}
        ${A0_WPD_CAMERA_AGENT_RECALIBRATION_SOURCE})
    target_include_directories(A0CameraStitcher.WpdCameraAgent PRIVATE src/phase0/include src/common/include
        ${A0_WPD_CAMERA_AGENT_LIVE_FOCUS_INCLUDE} ${A0_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE_INCLUDE})
    target_compile_definitions(A0CameraStitcher.WpdCameraAgent PRIVATE UNICODE _UNICODE NOMINMAX)
    target_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_wpd_live_view_transfer advapi32 bcrypt ole32 shell32 windowscodecs PortableDeviceGuids)
    # The libraries of the stage 2 lanes (the allowlist of cmake/a0_wpd_camera_agent_isolation.cmake; src/m2/include comes with them).
    target_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_rig_profile_v2 a0_m2_seam_blend
        a0_m2_fixed_composite_maps a0_m2_registration_pose a0_m2_render a0_m2_confirmed_position a0_m2_registration_components)
    target_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_phase0_record_store_system_root
        a0_m2_still_review a0_m2_still_review_folder_existing)
    # The tilt against the mat, shown beside the level of each camera (display only): the same component the development preview uses, run on
    # the agent's own verified originals. Reached only by the targets of A0_GRID_SHEET_TILT_ALLOWED_USERS.
    target_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_m2_grid_sheet_tilt)
    # The one-button recalibration (A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION only): the computation and the mat of the job core, the grid
    # reading of the mat pair, and the entrance of the settings folder that the confirmation writes through (the sinks of the desk). The
    # allowlist of the isolation names the same four, in the same build only.
    if(A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION)
        target_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_m2_fixed_composite_recalibration a0_m2_recalibration_mat
            a0_recalibration_grid_reading a0_phase0_record_store_settings)
    endif()
    # The Live View map S of this build folder: the values given to it on operator PC-1 (AGENTS.md), or the nominal S when none are given. The Agent's log
    # carries the label of the values, never the values.
    target_link_libraries(A0CameraStitcher.WpdCameraAgent PRIVATE a0_live_view_map_measured)
    if(MSVC)
        # /utf-8: the Live worker's sentences are Japanese. /fp:precise (the compiler's default, written out): the header-only arithmetic of the
        # lanes is compiled with the option of the window, the host tests and the m2 libraries.
        target_compile_options(A0CameraStitcher.WpdCameraAgent PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        # The camera entry point exceeds the standard COFF section limit: in Debug first, and in Release too since the hand adjustment of the
        # result (#445).
        target_compile_options(A0CameraStitcher.WpdCameraAgent PRIVATE /bigobj)
        # The map of the linked executable is read after the build to check that no development symbol is present.
        target_link_options(A0CameraStitcher.WpdCameraAgent PRIVATE /MAP)
    else()
        target_compile_options(A0CameraStitcher.WpdCameraAgent PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    a0_defer_to_end_of_configure(a0_wpd_camera_agent_assert_isolated A0CameraStitcher.WpdCameraAgent)
    # The agent reaches the capture record store through agent_records.hpp only: not the path-taking part, not the test answers, not the core.
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency A0CameraStitcher.WpdCameraAgent
        FORBIDDEN_LIBRARIES a0_phase0_record_store_caller a0_phase0_record_store_test_root a0_phase0_core)
endif()

add_library(a0_m2_optical
    src/m2/optical_planner.cpp
)
target_include_directories(a0_m2_optical PUBLIC src/m2/include)
if(MSVC)
    target_compile_options(a0_m2_optical PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(a0_m2_optical PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_library(a0_m2_setup
    src/m2/setup_assessment.cpp
)
target_include_directories(a0_m2_setup PUBLIC src/m2/include)
if(MSVC)
    target_compile_options(a0_m2_setup PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(a0_m2_setup PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_library(a0_m2_measurement
    src/m2/synthetic_measurement.cpp
)
target_include_directories(a0_m2_measurement PUBLIC src/m2/include)
target_link_libraries(a0_m2_measurement PUBLIC a0_m2_setup)
if(MSVC)
    target_compile_options(a0_m2_measurement PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(a0_m2_measurement PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_library(a0_m2_stitch_metrics
    src/m2/stitch_metrics.cpp
)
target_include_directories(a0_m2_stitch_metrics PUBLIC src/m2/include)
if(MSVC)
    target_compile_options(a0_m2_stitch_metrics PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(a0_m2_stitch_metrics PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Pure pixel computation for the stitch (no Win32, COM, WIC, BCrypt or file I/O).
# a0_m2_offline_stitcher depends on this library, never the reverse (Issue #268).
add_library(a0_m2_render
    src/m2/render.cpp
    src/m2/document_render.cpp
    src/m2/evaluation_render_conditions.cpp
)
target_include_directories(a0_m2_render PUBLIC src/m2/include)
include(cmake/a0_link_isolation.cmake)
# Deferred so that link dependencies added after this point are also checked.
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_render)
if(MSVC)
    target_compile_options(a0_m2_render PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(a0_m2_render PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Pure bounded document-similarity calculation. Not wired into product capture.
add_library(a0_m2_document_correction src/m2/document_correction.cpp src/m2/raw_document_correction.cpp)
target_include_directories(a0_m2_document_correction PUBLIC src/m2/include)
target_link_libraries(a0_m2_document_correction PUBLIC a0_m2_render)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_document_correction)
if(MSVC)
    target_compile_options(a0_m2_document_correction PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_document_correction PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Pure, fixed-projection-guided image matching; not linked into product entry.
add_library(a0_m2_image_patch_correction src/m2/image_patch_correction.cpp src/m2/image_patch_seed_selection.cpp)
target_include_directories(a0_m2_image_patch_correction PUBLIC src/m2/include)
target_link_libraries(a0_m2_image_patch_correction PUBLIC a0_m2_document_correction)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_image_patch_correction)
if(MSVC)
    target_compile_options(a0_m2_image_patch_correction PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_image_patch_correction PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Pure uncalibrated A|B estimators: translation (#364, live C) and still tile
# similarity (#365). No profile, file, clock or camera dependency; no acceptance value.
add_library(a0_m2_overlap_estimation src/m2/overlap_estimation.cpp src/m2/overlap_similarity.cpp)
target_include_directories(a0_m2_overlap_estimation PUBLIC src/m2/include)
target_link_libraries(a0_m2_overlap_estimation PUBLIC a0_m2_render)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_overlap_estimation)
if(MSVC)
    target_compile_options(a0_m2_overlap_estimation PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_overlap_estimation PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Seam-cut blend for the uncalibrated Merge (#368). Pure buffers; design
# constants only, no acceptance value. Product rendering stays a0_m2_render.
add_library(a0_m2_seam_blend src/m2/seam_blend.cpp)
target_include_directories(a0_m2_seam_blend PUBLIC src/m2/include)
target_link_libraries(a0_m2_seam_blend PUBLIC a0_m2_render)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_seam_blend)
if(MSVC)
    target_compile_options(a0_m2_seam_blend PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_seam_blend PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Fixed composite condition record (#399): strict reader and formatter (the record's code is in the header) and the
# overlap-band seam default. Development only; it holds no approval and is not part of the product stitch path.
# The exclusive file writers of the records are in a0_m2_fixed_composite_condition_writer.
add_library(a0_m2_fixed_composite src/m2/fixed_scale_correction.cpp)
target_include_directories(a0_m2_fixed_composite PUBLIC src/m2/include src/common/include)
target_link_libraries(a0_m2_fixed_composite PUBLIC a0_m2_render)
target_compile_definitions(a0_m2_fixed_composite PRIVATE UNICODE _UNICODE NOMINMAX)
if(MSVC)
    target_compile_options(a0_m2_fixed_composite PRIVATE /W4 /permissive- /EHsc /utf-8)
else()
    target_compile_options(a0_m2_fixed_composite PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Seam quality gate measurer and decision (#386, docs/M2_SEAM_QUALITY_GATE.md).
# Pure buffers and output-to-camera mappings; never reads a composite.
add_library(a0_m2_seam_gate src/m2/seam_gate.cpp src/m2/seam_gate_decision.cpp)
target_include_directories(a0_m2_seam_gate PUBLIC src/m2/include PRIVATE src/common/include)
target_link_libraries(a0_m2_seam_gate PUBLIC a0_m2_render)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_seam_gate)
if(MSVC)
    target_compile_options(a0_m2_seam_gate PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_seam_gate PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Pose of camera B against its calibration (#417): the rigid motion of the document plane in B's camera frame
# and the homography it gives. Pure computation; shared by the fixed composite maps, the estimator and the probe.
add_library(a0_m2_registration_pose src/m2/registration_pose.cpp)
target_include_directories(a0_m2_registration_pose PUBLIC src/m2/include)
target_link_libraries(a0_m2_registration_pose PUBLIC a0_m2_render)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_registration_pose)
if(MSVC)
    target_compile_options(a0_m2_registration_pose PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_registration_pose PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Registration model probe (#417 P0): fits registration models to the displacement field the seam gate
# measures on a saved pair. Pure computation; development only and linked by no product target.
add_library(a0_m2_registration_probe src/m2/registration_probe.cpp)
target_include_directories(a0_m2_registration_probe PUBLIC src/m2/include)
target_link_libraries(a0_m2_registration_probe PUBLIC a0_m2_seam_gate a0_m2_registration_pose a0_m2_render)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_registration_probe)
if(MSVC)
    target_compile_options(a0_m2_registration_probe PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_registration_probe PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Pure bounded photometric estimation, no product/profile acceptance gate.
add_library(a0_m2_color_correction src/m2/color_correction.cpp)
target_include_directories(a0_m2_color_correction PUBLIC src/m2/include)
target_link_libraries(a0_m2_color_correction PUBLIC a0_m2_render)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_color_correction)
if(MSVC)
    target_compile_options(a0_m2_color_correction PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_color_correction PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Pure strict policy parser and detailed diagnostics for opt-in correction eval.
add_library(a0_m2_stitch_correction_job src/m2/stitch_correction_job.cpp)
target_include_directories(a0_m2_stitch_correction_job PUBLIC src/m2/include PRIVATE src/common/include)
target_link_libraries(a0_m2_stitch_correction_job PUBLIC a0_m2_image_patch_correction)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_stitch_correction_job)
if(MSVC)
    target_compile_options(a0_m2_stitch_correction_job PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_stitch_correction_job PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Pure strict color policy reader and hash-bound detailed diagnostics.
add_library(a0_m2_stitch_color_job src/m2/stitch_color_job.cpp)
target_include_directories(a0_m2_stitch_color_job PUBLIC src/m2/include PRIVATE src/common/include)
target_link_libraries(a0_m2_stitch_color_job PUBLIC a0_m2_color_correction)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_stitch_color_job)
if(MSVC)
    target_compile_options(a0_m2_stitch_color_job PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_stitch_color_job PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Strict immutable v2 document reader. The renderer does not depend on this
# Windows hashing boundary, and the synthetic generator remains independent.
add_library(a0_m2_rig_profile_v2 src/m2/rig_profile_v2.cpp)
target_include_directories(a0_m2_rig_profile_v2 PUBLIC src/m2/include PRIVATE src/common/include)
target_link_libraries(a0_m2_rig_profile_v2 PUBLIC a0_m2_render PRIVATE bcrypt)
target_compile_definitions(a0_m2_rig_profile_v2 PRIVATE UNICODE _UNICODE NOMINMAX)
if(MSVC)
    target_compile_options(a0_m2_rig_profile_v2 PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_rig_profile_v2 PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Fixed composite condition v2 (#405 W1): the lens-aware record that names a
# calibrated draft rig profile by hash. Development only and unapproved; the
# v1 library above is unchanged and this one builds on it.
# W6 adds the shared output-to-camera mappings (a lens scale of camera B about a
# fixed centre) and the creation checks that run the mapped fixed seam over every
# output row.
# The output-to-camera mappings of the lens-aware fixed composite, with the scale and pose corrections of camera B. Pure
# computation (no hashing, no files), so the estimator (a0_m2_content_registration) can link it.
add_library(a0_m2_fixed_composite_maps src/m2/fixed_composite_maps.cpp)
target_include_directories(a0_m2_fixed_composite_maps PUBLIC src/m2/include PRIVATE src/m2)
target_link_libraries(a0_m2_fixed_composite_maps PUBLIC a0_m2_seam_blend a0_m2_registration_pose a0_m2_render)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_fixed_composite_maps)
if(MSVC)
    target_compile_options(a0_m2_fixed_composite_maps PRIVATE /W4 /permissive- /EHsc /utf-8)
else()
    target_compile_options(a0_m2_fixed_composite_maps PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_library(a0_m2_fixed_composite_v2 src/m2/fixed_composite_condition_v2.cpp src/m2/fixed_composite_creation.cpp src/m2/fixed_scale_correction_v2.cpp
    src/m2/fixed_composite_condition_v3.cpp src/m2/fixed_composite_creation_v3.cpp
    # #463: the placement of the two cameras (PlacementOfCondition, the profile bytes of a v3/v4 condition) and the layout record's reader.
    src/m2/rig_placement.cpp src/m2/rig_layout_record.cpp)
target_include_directories(a0_m2_fixed_composite_v2 PUBLIC src/m2/include src/common/include PRIVATE src/m2)
target_link_libraries(a0_m2_fixed_composite_v2 PUBLIC a0_m2_fixed_composite a0_m2_rig_profile_v2 a0_m2_seam_blend a0_m2_fixed_composite_maps a0_m2_registration_pose a0_m2_render PRIVATE bcrypt)
target_compile_definitions(a0_m2_fixed_composite_v2 PRIVATE UNICODE _UNICODE NOMINMAX)
if(MSVC)
    target_compile_options(a0_m2_fixed_composite_v2 PRIVATE /W4 /permissive- /EHsc /utf-8)
else()
    target_compile_options(a0_m2_fixed_composite_v2 PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Four small pure functions of the registration that a program without the estimator and without the capture's decision still needs: the
# distance of a pose from the condition's pose against the envelope (RegistrationComponentsFromBase), the code of an envelope component
# (EnvelopeComponentCode) and the direction of a camera and one camera's against the other's (OrientationOf, RelativeOrientationOf). Their
# declarations stay in capture_registration.hpp and content_registration.hpp. The two libraries that held them link this one (PUBLIC), so
# everything that linked them still gets these functions. Pure computation: no camera, file or clock, no estimator, no seam gate.
add_library(a0_m2_registration_components src/m2/registration_components.cpp)
target_include_directories(a0_m2_registration_components PUBLIC src/m2/include)
target_link_libraries(a0_m2_registration_components PUBLIC a0_m2_registration_pose)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_registration_components)
if(MSVC)
    target_compile_options(a0_m2_registration_components PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_registration_components PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# The writers of the condition records and of the profile file beside them (v1, v2 and v3): an exclusive partial, flushed, read back and moved
# without replacing (CreateFileW, WriteFile, MoveFileExW, remove of the own partial). Apart from the readers so that a program that only reads
# a condition does not hold them: the window, the tools and the tests link this library; the camera program does not.
add_library(a0_m2_fixed_composite_condition_writer src/m2/fixed_composite_condition_write.cpp src/m2/fixed_composite_condition_write_v2.cpp
    src/m2/fixed_composite_condition_write_v3.cpp)
target_include_directories(a0_m2_fixed_composite_condition_writer PUBLIC src/m2/include src/common/include PRIVATE src/m2)
target_link_libraries(a0_m2_fixed_composite_condition_writer PUBLIC a0_m2_fixed_composite_v2 a0_m2_fixed_composite)
target_compile_definitions(a0_m2_fixed_composite_condition_writer PRIVATE UNICODE _UNICODE NOMINMAX)
if(MSVC)
    target_compile_options(a0_m2_fixed_composite_condition_writer PRIVATE /W4 /permissive- /EHsc /utf-8)
else()
    target_compile_options(a0_m2_fixed_composite_condition_writer PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Per-capture registration of camera B by the content of the overlap (#417 P2, docs/design/fixed-composite-registration.md):
# coarse search, the seam gate's point measurer on a sparse lattice, a robust pose fit and the checks. Pure
# computation: no camera, file or clock.
add_library(a0_m2_content_registration src/m2/content_registration.cpp)
target_include_directories(a0_m2_content_registration PUBLIC src/m2/include)
target_link_libraries(a0_m2_content_registration PUBLIC a0_m2_seam_gate a0_m2_registration_pose a0_m2_registration_components a0_m2_fixed_composite_maps a0_m2_render)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_content_registration)
if(MSVC)
    target_compile_options(a0_m2_content_registration PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_content_registration PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Layer 2 of the paper-surface correction (#417): the seam-column regression, the fold and gutter lines. Pure computation: no
# camera, file or clock, and no hashing (so it links no BCrypt).
add_library(a0_m2_parallax_correction src/m2/parallax_correction.cpp)
target_include_directories(a0_m2_parallax_correction PUBLIC src/m2/include)
target_link_libraries(a0_m2_parallax_correction PUBLIC a0_m2_registration_gate a0_m2_seam_gate a0_m2_registration_pose a0_m2_fixed_composite_maps a0_m2_render)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_parallax_correction)
if(MSVC)
    target_compile_options(a0_m2_parallax_correction PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_parallax_correction PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# The fast measurer for layer 2's points (#417, design 11.31): an estimate-only measurer on the output strip. Pure computation. The
# seam gate and the registration gate do not link it.
add_library(a0_m2_fast_seam_measurer src/m2/fast_seam_measurer.cpp)
target_include_directories(a0_m2_fast_seam_measurer PUBLIC src/m2/include)
target_link_libraries(a0_m2_fast_seam_measurer PUBLIC a0_m2_parallax_correction a0_m2_seam_gate a0_m2_render)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_fast_seam_measurer)
if(MSVC)
    target_compile_options(a0_m2_fast_seam_measurer PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_fast_seam_measurer PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# The gate for the registered composite (#417): Omega only, the seam gate unchanged underneath. Pure computation.
add_library(a0_m2_registration_gate src/m2/registration_gate.cpp)
target_include_directories(a0_m2_registration_gate PUBLIC src/m2/include)
target_link_libraries(a0_m2_registration_gate PUBLIC a0_m2_seam_gate a0_m2_seam_blend a0_m2_registration_pose a0_m2_fixed_composite_maps a0_m2_render)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_registration_gate)
if(MSVC)
    target_compile_options(a0_m2_registration_gate PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_registration_gate PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# What one capture decides about camera B's registration (#417): the geometry level, the warnings and the assessment, the time
# plan, the geometry hash. Pure computation; the SHA-256 provider is a parameter, so this links no BCrypt.
add_library(a0_m2_capture_registration src/m2/capture_registration.cpp)
target_include_directories(a0_m2_capture_registration PUBLIC src/m2/include PRIVATE src/common/include)
target_link_libraries(a0_m2_capture_registration PUBLIC a0_m2_content_registration a0_m2_registration_components a0_m2_parallax_correction a0_m2_fast_seam_measurer
    a0_m2_registration_gate a0_m2_fixed_composite_maps a0_m2_render)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_capture_registration)
if(MSVC)
    target_compile_options(a0_m2_capture_registration PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_capture_registration PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Recalibration of camera B from one pair (#434, docs/design/recalibration-from-pair.md): the wide search, the estimator in six degrees of
# freedom, the new draft profile with B's pose baked in, the candidate revision (kind recalibrated) and its checks. Pure computation: no camera,
# no file, no clock; the SHA-256 provider is a parameter.
add_library(a0_m2_fixed_composite_recalibration src/m2/fixed_composite_recalibration.cpp src/m2/rig_placement_provisional.cpp)
target_include_directories(a0_m2_fixed_composite_recalibration PUBLIC src/m2/include PRIVATE src/common/include)
target_link_libraries(a0_m2_fixed_composite_recalibration PUBLIC a0_m2_fixed_composite_v2 a0_m2_content_registration a0_m2_overlap_estimation a0_m2_rig_profile_v2
    a0_m2_fixed_composite_maps a0_m2_seam_blend a0_m2_registration_pose a0_m2_render a0_m2_recalibration_mat)
if(MSVC)
    target_compile_options(a0_m2_fixed_composite_recalibration PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
else()
    target_compile_options(a0_m2_fixed_composite_recalibration PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# The mat stage of the one-button recalibration (#434): the shape shared by both cameras, one pose per camera, the numbering of the two grids, the
# frame closest to the current calibration, the numbers of each camera and the stop lines. Pure computation on 3x3 matrices: no camera, lens, image, file
# or clock, and no link dependency (the grid measurement parts are not included).
add_library(a0_m2_recalibration_mat src/m2/recalibration_mat.cpp)
target_include_directories(a0_m2_recalibration_mat PUBLIC src/m2/include)
if(MSVC)
    target_compile_options(a0_m2_recalibration_mat PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
else()
    target_compile_options(a0_m2_recalibration_mat PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_recalibration_mat)

# The checks that a hand step of the confirmed position passes (#437 stage 2, ADR-0046): the pose envelope and the cheap cover check on the position a
# hand step gives. Pure computation: no camera, window, clock or file. It needs the condition library (the cover check) and the envelope check of a pose
# (a0_m2_registration_components, not the capture's decision), so it is a library of its own; the arithmetic of confirmed_position.hpp (how a number is written, the entered amounts, the expression that turns them into a
# position, the difference at the seam) is header only. No link isolation is asserted: the condition library links BCrypt.
add_library(a0_m2_confirmed_position src/m2/confirmed_position_check.cpp)
target_include_directories(a0_m2_confirmed_position PUBLIC src/m2/include)
target_link_libraries(a0_m2_confirmed_position PUBLIC a0_m2_fixed_composite_v2 a0_m2_registration_components a0_m2_fixed_composite_maps a0_m2_seam_blend
    a0_m2_registration_pose a0_m2_render)
if(MSVC)
    target_compile_options(a0_m2_confirmed_position PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
else()
    target_compile_options(a0_m2_confirmed_position PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Tilt of a camera against a flat square-grid sheet (#440 stage 2, docs/design/grid-sheet-tilt.md): a measurement for a person to read. Pure
# computation: no camera, file, clock, OpenCV or Win32. It calls content_registration::OrientationOf (one definition of tilt and direction) and
# is never called by the registration, the composite, the confirmed position or a decision of the capture. It is called after a pair capture,
# for display only: the camera agent and the development preview measure the saved originals and show the result beside the level of each
# camera, and nothing that decides reads it. A calibration reaches it only through the grid reading of the one-button recalibration (#434), to
# measure the mat-only pair that recalibration captures: only the targets named in A0_GRID_SHEET_TILT_ALLOWED_USERS may reach it, and the check
# below fails the configure step when any other target does.
add_library(a0_m2_grid_sheet_tilt
    src/m2/grid_sheet_tilt.cpp
    src/m2/grid_sheet_tilt_lattice.cpp
    src/m2/grid_sheet_tilt_ridge.cpp
)
target_include_directories(a0_m2_grid_sheet_tilt PUBLIC src/m2/include PRIVATE src/m2)
target_link_libraries(a0_m2_grid_sheet_tilt PUBLIC a0_m2_render PRIVATE a0_m2_content_registration)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_grid_sheet_tilt)
# An allow-list, checked at the end of the configure step over every target of the top-level directory: a target defined further down this
# file, or added later, is covered without being named here. A target that is to show the tilt is added to this list by name, and so is a
# target that runs the one-button recalibration with the grid reading. a0_recalibration_rig_layout_tests (#463) is a test executable that runs
# the recalibration job with the real grid reading on mats drawn after a quarter turn; it decides nothing and composes nothing of the product.
set(A0_GRID_SHEET_TILT_ALLOWED_USERS a0_m2_grid_sheet_tilt m2_grid_sheet_tilt_contracts m2_grid_sheet_tilt_display_tests
    a0_recalibration_grid_reading a0_recalibration_job_tests m2_recalibration_grid_reading_contracts A0CameraStitcher.StillReview
    A0CameraStitcher.WpdDualPreview a0_preview_settings_write_confirm_tests A0CameraStitcher.WpdCameraAgent a0_agent_stage3_capture_tests
    a0_agent_stage4_recalibration_tests a0_recalibration_rig_layout_tests)
function(a0_assert_grid_sheet_tilt_reached_only_by)
    if(NOT TARGET a0_m2_grid_sheet_tilt)
        message(FATAL_ERROR "a0_m2_grid_sheet_tilt is checked but not defined")
    endif()
    get_property(a0_all_targets DIRECTORY "${CMAKE_SOURCE_DIR}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(a0_target IN LISTS a0_all_targets)
        if("${a0_target}" IN_LIST ARGN)
            continue()
        endif()
        a0_assert_no_link_dependency("${a0_target}" FORBIDDEN_LIBRARIES a0_m2_grid_sheet_tilt)
    endforeach()
endfunction()
a0_defer_to_end_of_configure(a0_assert_grid_sheet_tilt_reached_only_by ${A0_GRID_SHEET_TILT_ALLOWED_USERS})
if(MSVC)
    target_compile_options(a0_m2_grid_sheet_tilt PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
else()
    target_compile_options(a0_m2_grid_sheet_tilt PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# The grid reading of the one-button recalibration (#434): measures one photograph of the mat with the grid sheet tilt measurement and copies the
# result into the recalibration's own plain values (MatGridReading). The only library that links both; it is named in the allow-list above. No link
# isolation is asserted here: the recalibration library links BCrypt through the condition library.
add_library(a0_recalibration_grid_reading src/m2/recalibration_grid_reading.cpp)
target_include_directories(a0_recalibration_grid_reading PUBLIC src/m2/include)
target_link_libraries(a0_recalibration_grid_reading PUBLIC a0_m2_grid_sheet_tilt a0_m2_fixed_composite_recalibration a0_m2_render)
if(MSVC)
    target_compile_options(a0_recalibration_grid_reading PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
else()
    target_compile_options(a0_recalibration_grid_reading PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

# Development-only probe of #417 (P0): reads a saved pair and a fixed composite condition v2, measures the
# B-minus-A displacement field over the overlap band and fits registration models to it. Never part of the
# product; it composes nothing and uses no camera.
option(A0_BUILD_REGISTRATION_PROBE "Build the development-only registration model probe (#417)" OFF)
if(A0_BUILD_REGISTRATION_PROBE)
    add_executable(A0CameraStitcher.RegistrationModelProbe src/m2/registration_probe_main.cpp)
    target_include_directories(A0CameraStitcher.RegistrationModelProbe PRIVATE src/common/include)
    target_link_libraries(A0CameraStitcher.RegistrationModelProbe PRIVATE
        a0_m2_registration_probe a0_m2_content_registration a0_m2_parallax_correction a0_m2_registration_gate a0_m2_fixed_composite_v2
        a0_m2_seam_gate a0_m2_render ole32 oleaut32 windowscodecs bcrypt)
    target_compile_definitions(A0CameraStitcher.RegistrationModelProbe PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(A0CameraStitcher.RegistrationModelProbe PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
    endif()
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency A0CameraStitcher.RegistrationModelProbe
        FORBIDDEN_LIBRARIES a0_m2_offline_stitcher a0_m2_synthetic_pair
        FORBIDDEN_SOURCES "offline_stitcher" "stitch_job_manifest" "synthetic_pair")
endif()

add_library(a0_m2_offline_stitcher
    src/m2/offline_stitcher.cpp
    src/m2/stitch_job_manifest.cpp
)
target_include_directories(a0_m2_offline_stitcher PUBLIC src/m2/include src/common/include)
target_link_libraries(a0_m2_offline_stitcher PUBLIC a0_m2_setup a0_m2_render
    PRIVATE a0_m2_rig_profile_v2 ole32 windowscodecs bcrypt)
target_compile_definitions(a0_m2_offline_stitcher PRIVATE UNICODE _UNICODE NOMINMAX)
if(MSVC)
    target_compile_options(a0_m2_offline_stitcher PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(a0_m2_offline_stitcher PRIVATE -Wall -Wextra -Wpedantic)
endif()

# The immutable-file and WIC tools that the offline stitcher's publish path and the still review writer both use (src/m2/review_io.hpp is
# private to src/m2). SHA-256 is the caller's; the library neither loads nor names a cryptography provider and creates no folder. The
# offline stitcher always links it, so it is defined in every build.
add_library(a0_m2_review_io src/m2/review_io.cpp)
target_include_directories(a0_m2_review_io PUBLIC src/m2/include src/common/include)
target_link_libraries(a0_m2_review_io PUBLIC a0_m2_render PRIVATE ole32 windowscodecs)
target_compile_definitions(a0_m2_review_io PRIVATE UNICODE _UNICODE NOMINMAX)
if(MSVC)
    target_compile_options(a0_m2_review_io PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(a0_m2_review_io PRIVATE -Wall -Wextra -Wpedantic)
endif()
target_link_libraries(a0_m2_offline_stitcher PRIVATE a0_m2_review_io)

# The still review writer (#351 stage 3): the composite of a pair capture, its report, the saved-review reader and the review session,
# out of the offline stitcher and without any #if, so that the development window and the camera agent can call the same writer.
#   a0_m2_still_review                  the writer; it calls the folder reservation of still_review_folder_reserve.hpp but has no body for it
#   a0_m2_still_review_folder_reserve   the reservation that creates the folders (the window, the StillReview program and their tests)
#   a0_m2_still_review_folder_existing the reservation for a folder already made by the capture record store
#   a0_m2_still_review_test_hooks       the setters of the writer's own test hooks (defined with the tests below; tests and the window only)
# Only the targets of A0_M2_STILL_REVIEW_ALLOWED_USERS may reach the writer; the offline stitcher and the product M2Adapter may not.
if(A0_BUILD_WPD_DUAL_PREVIEW OR A0_BUILD_WPD_CAMERA_AGENT)
    add_library(a0_m2_still_review src/m2/still_review.cpp)
    target_include_directories(a0_m2_still_review PUBLIC src/m2/include src/common/include PRIVATE src/m2)
    target_link_libraries(a0_m2_still_review PUBLIC a0_m2_review_io a0_m2_setup a0_m2_render a0_m2_overlap_estimation a0_m2_seam_blend
        a0_m2_fixed_composite a0_m2_fixed_composite_v2 a0_m2_capture_registration PRIVATE a0_m2_rig_profile_v2 ole32 windowscodecs)
    target_compile_definitions(a0_m2_still_review PRIVATE UNICODE _UNICODE NOMINMAX)
    add_library(a0_m2_still_review_folder_reserve src/m2/still_review_folder_reserve.cpp)
    target_include_directories(a0_m2_still_review_folder_reserve PRIVATE src/m2)
    target_link_libraries(a0_m2_still_review_folder_reserve PUBLIC a0_m2_still_review)
    target_compile_definitions(a0_m2_still_review_folder_reserve PRIVATE UNICODE _UNICODE NOMINMAX)
    add_library(a0_m2_still_review_folder_existing STATIC src/m2/still_review_folder_existing.cpp)
    target_link_libraries(a0_m2_still_review_folder_existing PRIVATE a0_m2_review_io)
    target_compile_definitions(a0_m2_still_review_folder_existing PRIVATE UNICODE _UNICODE NOMINMAX)
    foreach(a0_still_review_library a0_m2_still_review a0_m2_still_review_folder_reserve a0_m2_still_review_folder_existing)
        if(MSVC)
            target_compile_options(${a0_still_review_library} PRIVATE /W4 /permissive- /EHsc /utf-8)
        else()
            target_compile_options(${a0_still_review_library} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
    endforeach()
    # An allow-list, checked at the end of the configure step over every target of the top-level directory (the same form as
    # A0_GRID_SHEET_TILT_ALLOWED_USERS). A target that is to call the writer is added here by name.
    set(A0_M2_STILL_REVIEW_ALLOWED_USERS a0_m2_still_review a0_m2_still_review_folder_reserve a0_m2_still_review_test_hooks
        A0CameraStitcher.WpdDualPreview a0_preview_settings_write_confirm_tests A0CameraStitcher.StillReview a0_still_review_tests
        a0_still_review_lens_tests a0_still_review_registration_tests a0_pair_review_registration_tests a0_confirmed_position_cover_tests
        a0_seam_crops_tests a0_recalibration_job_tests a0_agent_stage3_capture_tests a0_agent_stage3_capture_agreement_tests
        a0_agent_capture_soak_tests
        A0CameraStitcher.WpdCameraAgent a0_agent_stage4_session_tests a0_agent_stage4_recalibration_tests a0_agent_stage4_live_agreement_tests
        a0_agent_recalibration_sinks_tests a0_rig_layout_review_tests a0_rig_layout_job_tests a0_recalibration_rig_layout_tests)
    function(a0_assert_still_review_reached_only_by)
        if(NOT TARGET a0_m2_still_review)
            message(FATAL_ERROR "a0_m2_still_review is checked but not defined")
        endif()
        get_property(a0_all_targets DIRECTORY "${CMAKE_SOURCE_DIR}" PROPERTY BUILDSYSTEM_TARGETS)
        foreach(a0_target IN LISTS a0_all_targets)
            if("${a0_target}" IN_LIST ARGN)
                continue()
            endif()
            a0_assert_no_link_dependency("${a0_target}" FORBIDDEN_LIBRARIES a0_m2_still_review)
        endforeach()
    endfunction()
    a0_defer_to_end_of_configure(a0_assert_still_review_reached_only_by ${A0_M2_STILL_REVIEW_ALLOWED_USERS})
endif()
# The product offline stitcher and M2Adapter never reach the writer, its folder reservation or its test hooks.
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_offline_stitcher
    FORBIDDEN_LIBRARIES a0_m2_still_review a0_m2_still_review_folder_reserve a0_m2_still_review_test_hooks)
a0_defer_to_end_of_configure(a0_assert_no_link_dependency A0CameraStitcher.M2Adapter
    FORBIDDEN_LIBRARIES a0_m2_still_review a0_m2_still_review_folder_reserve a0_m2_still_review_test_hooks)

add_executable(A0CameraStitcher.M2Adapter
    src/m2/offline_stitcher_adapter_main.cpp
)
target_link_libraries(A0CameraStitcher.M2Adapter PRIVATE a0_m2_offline_stitcher ole32 windowscodecs)
target_compile_definitions(A0CameraStitcher.M2Adapter PRIVATE UNICODE _UNICODE NOMINMAX)
if(MSVC)
    target_compile_options(A0CameraStitcher.M2Adapter PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(A0CameraStitcher.M2Adapter PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(A0CameraStitcher.OpticalPlanner src/m2/main.cpp)
target_link_libraries(A0CameraStitcher.OpticalPlanner PRIVATE a0_m2_optical)
if(MSVC)
    target_compile_options(A0CameraStitcher.OpticalPlanner PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(A0CameraStitcher.OpticalPlanner PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Ground-truth synthetic image pair generator (issue #269). It must stay
# independent of the product warp/blend, otherwise a defect in the product could
# also shape the images used to judge it. Fail the configure step if the target
# can reach a0_m2_offline_stitcher, directly or through any dependency, or
# compiles one of its sources.
add_library(a0_m2_synthetic_pair
    src/m2/synthetic_pair_chart.cpp
    src/m2/synthetic_pair_geometry.cpp
    src/m2/synthetic_pair_json.cpp
    src/m2/synthetic_pair_render.cpp
    src/m2/synthetic_pair_spec.cpp
    src/m2/synthetic_pair_writer.cpp
)
target_include_directories(a0_m2_synthetic_pair PUBLIC src/m2/include PRIVATE src/m2)
target_link_libraries(a0_m2_synthetic_pair PRIVATE ole32 windowscodecs bcrypt psapi)
target_compile_definitions(a0_m2_synthetic_pair PRIVATE UNICODE _UNICODE NOMINMAX)
if(MSVC)
    # No fast-math and no FMA contraction: the pixels must not depend on the build.
    target_compile_options(a0_m2_synthetic_pair PRIVATE /W4 /permissive- /EHsc /fp:precise)
else()
    target_compile_options(a0_m2_synthetic_pair PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()

add_executable(A0CameraStitcher.SyntheticPairGenerator src/m2/synthetic_pair_generator_main.cpp)
target_link_libraries(A0CameraStitcher.SyntheticPairGenerator PRIVATE a0_m2_synthetic_pair)
target_compile_definitions(A0CameraStitcher.SyntheticPairGenerator PRIVATE UNICODE _UNICODE NOMINMAX)
if(MSVC)
    target_compile_options(A0CameraStitcher.SyntheticPairGenerator PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(A0CameraStitcher.SyntheticPairGenerator PRIVATE -Wall -Wextra -Wpedantic)
endif()
a0_defer_to_end_of_configure(a0_assert_no_product_stitch_dependency a0_m2_synthetic_pair)
a0_defer_to_end_of_configure(a0_assert_no_product_stitch_dependency A0CameraStitcher.SyntheticPairGenerator)

option(A0_BUILD_RENDER_BENCHMARK "Build the evaluation-only legacy render benchmark (#270)" OFF)
if(A0_BUILD_RENDER_BENCHMARK)
    add_executable(A0CameraStitcher.RenderBenchmark src/m2/render_benchmark_main.cpp)
    target_link_libraries(A0CameraStitcher.RenderBenchmark PRIVATE
        a0_m2_render a0_m2_stitch_metrics ole32 windowscodecs bcrypt psapi version)
    target_compile_definitions(A0CameraStitcher.RenderBenchmark PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(A0CameraStitcher.RenderBenchmark PRIVATE /W4 /permissive- /EHsc)
    endif()
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency
        A0CameraStitcher.RenderBenchmark
        FORBIDDEN_LIBRARIES a0_m2_offline_stitcher a0_m2_synthetic_pair
        FORBIDDEN_SOURCES "offline_stitcher" "stitch_job_manifest" "synthetic_pair")
endif()

# Draft evaluation is a separate, opt-in executable, never a product adapter
# capability or a dependency of the application/distribution targets (#273).
option(A0_BUILD_STITCH_EVAL "Build the evaluation-only calibrated-draft stitch executable (#273)" OFF)
if(A0_BUILD_STITCH_EVAL)
    add_executable(A0CameraStitcher.StitchEval src/m2/stitch_eval_main.cpp)
    target_include_directories(A0CameraStitcher.StitchEval PRIVATE src/common/include)
    target_link_libraries(A0CameraStitcher.StitchEval PRIVATE
        a0_m2_render a0_m2_rig_profile_v2 a0_m2_stitch_correction_job a0_m2_stitch_color_job ole32 windowscodecs bcrypt shell32 uuid)
    target_compile_definitions(A0CameraStitcher.StitchEval PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(A0CameraStitcher.StitchEval PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency A0CameraStitcher.StitchEval
        FORBIDDEN_LIBRARIES a0_m2_offline_stitcher a0_m2_synthetic_pair
        FORBIDDEN_SOURCES "offline_stitcher" "stitch_job_manifest" "synthetic_pair")
endif()

add_library(a0_m2_stitch_evaluation
    src/m2/stitch_evaluation.cpp src/m2/stitch_evaluation_json.cpp)
target_include_directories(a0_m2_stitch_evaluation PUBLIC src/m2/include PRIVATE src/common/include)
if(MSVC)
    target_compile_options(a0_m2_stitch_evaluation PRIVATE /W4 /permissive- /EHsc /fp:precise)
endif()
a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_m2_stitch_evaluation)
a0_defer_to_end_of_configure(a0_assert_no_stitch_evaluator_dependency a0_m2_stitch_evaluation)

option(A0_BUILD_STITCH_EVALUATOR "Build the independent image evaluator (#275)" OFF)
if(A0_BUILD_STITCH_EVALUATOR)
    add_executable(A0CameraStitcher.StitchEvaluator src/m2/stitch_evaluator_main.cpp)
    target_include_directories(A0CameraStitcher.StitchEvaluator PRIVATE src/common/include)
    target_link_libraries(A0CameraStitcher.StitchEvaluator PRIVATE
        a0_m2_stitch_evaluation ole32 windowscodecs bcrypt shell32 uuid)
    target_compile_definitions(A0CameraStitcher.StitchEvaluator PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(A0CameraStitcher.StitchEvaluator PRIVATE /W4 /permissive- /EHsc)
    endif()
    a0_defer_to_end_of_configure(a0_assert_no_stitch_evaluator_dependency A0CameraStitcher.StitchEvaluator)
endif()

add_library(a0_m2_calibration_view_geometry src/m2/calibration_view_geometry.cpp)
target_include_directories(a0_m2_calibration_view_geometry PUBLIC src/m2/include)
if(MSVC)
    target_compile_options(a0_m2_calibration_view_geometry PRIVATE /W4 /permissive- /EHsc /fp:precise)
endif()
a0_defer_to_end_of_configure(a0_assert_no_calibration_view_dependency a0_m2_calibration_view_geometry)

# Strict reader of the calibration observation session (#286). STL and the
# shared JSON parser only; no Win32, OpenCV, product computation, generator
# or profile reader.
add_library(a0_m2_calibration_observation_session src/m2/calibration_observation_session.cpp)
target_include_directories(a0_m2_calibration_observation_session PUBLIC src/m2/include PRIVATE src/common/include)
if(MSVC)
    target_compile_options(a0_m2_calibration_observation_session PRIVATE /W4 /permissive- /EHsc /fp:precise)
endif()
a0_defer_to_end_of_configure(a0_assert_no_calibration_view_dependency a0_m2_calibration_observation_session)

# Closed-form undistorted intrinsics from an observation session (#289).
# STL, #283 and #286 only; no Win32, OpenCV, generator or profile reader.
add_library(a0_m2_calibration_intrinsics src/m2/calibration_intrinsics.cpp)
target_include_directories(a0_m2_calibration_intrinsics PUBLIC src/m2/include)
target_link_libraries(a0_m2_calibration_intrinsics PUBLIC
    a0_m2_calibration_view_geometry a0_m2_calibration_observation_session)
if(MSVC)
    target_compile_options(a0_m2_calibration_intrinsics PRIVATE /W4 /permissive- /EHsc /fp:precise)
endif()
a0_defer_to_end_of_configure(a0_assert_no_calibration_view_dependency a0_m2_calibration_intrinsics)

# Lens intrinsics by Levenberg-Marquardt from a distorted analytic session (#290).
# STL and #289 only; no Win32, OpenCV, generator or profile reader.
add_library(a0_m2_calibration_lens src/m2/calibration_lens.cpp)
target_include_directories(a0_m2_calibration_lens PUBLIC src/m2/include)
target_link_libraries(a0_m2_calibration_lens PUBLIC a0_m2_calibration_intrinsics)
if(MSVC)
    target_compile_options(a0_m2_calibration_lens PRIVATE /W4 /permissive- /EHsc /fp:precise)
endif()
a0_defer_to_end_of_configure(a0_assert_no_calibration_view_dependency a0_m2_calibration_lens)

# Planar calibration (#374): STL and the lens stage only; no Win32, OpenCV,
# generator or profile reader. Flat chart placements, nominal K.
add_library(a0_m2_planar_calibration src/m2/planar_calibration.cpp)
target_include_directories(a0_m2_planar_calibration PUBLIC src/m2/include)
target_link_libraries(a0_m2_planar_calibration PUBLIC a0_m2_calibration_lens)
if(MSVC)
    target_compile_options(a0_m2_planar_calibration PRIVATE /W4 /permissive- /EHsc /fp:precise)
endif()
a0_defer_to_end_of_configure(a0_assert_no_calibration_view_dependency a0_m2_planar_calibration)

# Draft profile/report writer is a development tool, never a product dependency.
# Kept separate from the STL-only calibration libraries: only this layer uses
# the strict profile reader and Windows SHA-256 / durable artifact publication.
option(A0_BUILD_DRAFT_CALIBRATOR "Build the development-only draft calibration artifact writer (#313)" OFF)
if(A0_BUILD_DRAFT_CALIBRATOR)
    add_library(a0_m2_draft_calibration src/m2/draft_calibration_artifacts.cpp src/m2/planar_calibration_artifacts.cpp)
    target_include_directories(a0_m2_draft_calibration PUBLIC src/m2/include PRIVATE src/common/include)
    target_link_libraries(a0_m2_draft_calibration PUBLIC a0_m2_calibration_lens a0_m2_planar_calibration PRIVATE a0_m2_rig_profile_v2 bcrypt)
    target_compile_definitions(a0_m2_draft_calibration PRIVATE UNICODE _UNICODE NOMINMAX)
    add_executable(A0CameraStitcher.DraftCalibrator src/m2/draft_calibrator_main.cpp)
    target_link_libraries(A0CameraStitcher.DraftCalibrator PRIVATE a0_m2_draft_calibration)
    target_compile_definitions(A0CameraStitcher.DraftCalibrator PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(a0_m2_draft_calibration PRIVATE /W4 /permissive- /EHsc /fp:precise)
        target_compile_options(A0CameraStitcher.DraftCalibrator PRIVATE /W4 /permissive- /EHsc)
    endif()
endif()

include(CTest)
if(BUILD_TESTING AND A0_BUILD_DRAFT_CALIBRATOR)
    add_executable(m2_draft_calibration_artifacts_contracts tests/draft_calibration_artifacts_tests.cpp)
    target_link_libraries(m2_draft_calibration_artifacts_contracts PRIVATE a0_m2_draft_calibration a0_m2_rig_profile_v2)
    target_include_directories(m2_draft_calibration_artifacts_contracts PRIVATE src/common/include)
    target_compile_definitions(m2_draft_calibration_artifacts_contracts PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(m2_draft_calibration_artifacts_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_dependencies(m2_draft_calibration_artifacts_contracts A0CameraStitcher.DraftCalibrator)
    add_test(NAME m2_draft_calibration_artifacts_contracts
        COMMAND m2_draft_calibration_artifacts_contracts $<TARGET_FILE:A0CameraStitcher.DraftCalibrator>)
    set_tests_properties(m2_draft_calibration_artifacts_contracts PROPERTIES TIMEOUT 1200)

    add_executable(m2_planar_calibration_contracts tests/planar_calibration_tests.cpp)
    target_link_libraries(m2_planar_calibration_contracts PRIVATE a0_m2_draft_calibration a0_m2_rig_profile_v2 a0_m2_synthetic_pair)
    target_include_directories(m2_planar_calibration_contracts PRIVATE src/m2 src/common/include)
    target_compile_definitions(m2_planar_calibration_contracts PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(m2_planar_calibration_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_dependencies(m2_planar_calibration_contracts A0CameraStitcher.DraftCalibrator)
    add_test(NAME m2_planar_calibration_contracts
        COMMAND m2_planar_calibration_contracts $<TARGET_FILE:A0CameraStitcher.DraftCalibrator>)
    set_tests_properties(m2_planar_calibration_contracts PROPERTIES TIMEOUT 1200)

    # Model comparison script (#374): synthetic scenario from --write-fixture. Needs PowerShell 7.5+.
    add_test(NAME m2_planar_model_compare
        COMMAND pwsh -NoProfile -File "${CMAKE_SOURCE_DIR}/tests/planar_model_compare_tests.ps1"
            -CalibratorExecutable "$<TARGET_FILE:A0CameraStitcher.DraftCalibrator>"
            -ContractsExecutable "$<TARGET_FILE:m2_planar_calibration_contracts>")
    set_tests_properties(m2_planar_model_compare PROPERTIES TIMEOUT 1200)
endif()
if(BUILD_TESTING)
    add_executable(m2_calibration_view_geometry_contracts tests/calibration_view_geometry_tests.cpp)
    target_link_libraries(m2_calibration_view_geometry_contracts PRIVATE a0_m2_calibration_view_geometry)
    if(MSVC)
        target_compile_options(m2_calibration_view_geometry_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    a0_defer_to_end_of_configure(a0_assert_no_calibration_view_dependency m2_calibration_view_geometry_contracts)
    add_test(NAME m2_calibration_view_geometry_contracts COMMAND m2_calibration_view_geometry_contracts)
    add_test(NAME m2_calibration_view_link_isolation
        COMMAND "${CMAKE_COMMAND}" "-DISOLATION_MODULE=${CMAKE_SOURCE_DIR}/cmake/a0_link_isolation.cmake"
            "-DTEST_ROOT=${CMAKE_BINARY_DIR}/cal-v"
            -P "${CMAKE_SOURCE_DIR}/tests/calibration_view_isolation_tests.cmake")
    add_executable(m2_calibration_observation_session_contracts tests/calibration_observation_session_tests.cpp)
    target_link_libraries(m2_calibration_observation_session_contracts PRIVATE a0_m2_calibration_observation_session)
    # src/m2 for the internal exact-predicate header; common for building mutated JSON.
    target_include_directories(m2_calibration_observation_session_contracts PRIVATE src/m2 src/common/include)
    if(MSVC)
        target_compile_options(m2_calibration_observation_session_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    a0_defer_to_end_of_configure(a0_assert_no_calibration_view_dependency m2_calibration_observation_session_contracts)
    add_test(NAME m2_calibration_observation_session_contracts
        COMMAND m2_calibration_observation_session_contracts "${CMAKE_SOURCE_DIR}/tests/fixtures/calibration-session")
    add_test(NAME m2_calibration_observation_session_limits
        COMMAND m2_calibration_observation_session_contracts "${CMAKE_SOURCE_DIR}/tests/fixtures/calibration-session" --limits)
    set_tests_properties(m2_calibration_observation_session_limits PROPERTIES TIMEOUT 900)
    add_test(NAME m2_calibration_observation_session_link_isolation
        COMMAND "${CMAKE_COMMAND}" "-DISOLATION_MODULE=${CMAKE_SOURCE_DIR}/cmake/a0_link_isolation.cmake"
            "-DTEST_ROOT=${CMAKE_BINARY_DIR}/cal-s"
            -P "${CMAKE_SOURCE_DIR}/tests/calibration_observation_session_isolation_tests.cmake")
    add_executable(m2_calibration_intrinsics_contracts tests/calibration_intrinsics_tests.cpp)
    target_link_libraries(m2_calibration_intrinsics_contracts PRIVATE a0_m2_calibration_intrinsics)
    if(MSVC)
        target_compile_options(m2_calibration_intrinsics_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    a0_defer_to_end_of_configure(a0_assert_no_calibration_view_dependency m2_calibration_intrinsics_contracts)
    add_test(NAME m2_calibration_intrinsics_contracts COMMAND m2_calibration_intrinsics_contracts)
    add_test(NAME m2_calibration_intrinsics_link_isolation
        COMMAND "${CMAKE_COMMAND}" "-DISOLATION_MODULE=${CMAKE_SOURCE_DIR}/cmake/a0_link_isolation.cmake"
            "-DTEST_ROOT=${CMAKE_BINARY_DIR}/cal-i"
            -P "${CMAKE_SOURCE_DIR}/tests/calibration_intrinsics_isolation_tests.cmake")
    add_executable(m2_calibration_lens_contracts tests/calibration_lens_tests.cpp)
    target_link_libraries(m2_calibration_lens_contracts PRIVATE a0_m2_calibration_lens)
    # src/m2 for the internal lens model header.
    target_include_directories(m2_calibration_lens_contracts PRIVATE src/m2)
    if(MSVC)
        target_compile_options(m2_calibration_lens_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    a0_defer_to_end_of_configure(a0_assert_no_calibration_view_dependency m2_calibration_lens_contracts)
    add_test(NAME m2_calibration_lens_contracts COMMAND m2_calibration_lens_contracts)
    add_test(NAME m2_calibration_lens_link_isolation
        COMMAND "${CMAKE_COMMAND}" "-DISOLATION_MODULE=${CMAKE_SOURCE_DIR}/cmake/a0_link_isolation.cmake"
            "-DTEST_ROOT=${CMAKE_BINARY_DIR}/cal-l"
            -P "${CMAKE_SOURCE_DIR}/tests/calibration_lens_isolation_tests.cmake")
    # Links the synthetic pair generator on purpose, to compare the distortion
    # formula bit for bit. This executable is outside the calibration isolation.
    add_executable(m2_calibration_lens_formula tests/calibration_lens_formula_tests.cpp)
    target_link_libraries(m2_calibration_lens_formula PRIVATE a0_m2_synthetic_pair)
    target_include_directories(m2_calibration_lens_formula PRIVATE src/m2)
    if(MSVC)
        target_compile_options(m2_calibration_lens_formula PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_calibration_lens_formula COMMAND m2_calibration_lens_formula)
endif()

# Development-only fiducial detector (Issue #310, #277 stage 3b). It is the one
# place that links OpenCV, and only when this option is ON (default OFF). With
# the option OFF, OpenCV is not searched for and configure does not need it.
# The product libraries and executables, the pure calibration libraries and
# every other test must not reach OpenCV; the check below enforces it for every
# target that is not listed here. OpenCV is not in the source tree: point
# OpenCV_DIR at the directory that holds OpenCVConfig.cmake (see
# docs/M2_FIDUCIAL_DETECTOR.md).
option(A0_BUILD_FIDUCIAL_DETECTOR "Build the development-only fiducial detector that links OpenCV (#310)" OFF)
set(A0_FIDUCIAL_DETECTOR_TARGETS a0_m2_fiducial_detector A0CameraStitcher.FiducialDetector m2_fiducial_detector_contracts)
if(A0_BUILD_FIDUCIAL_DETECTOR)
    find_package(OpenCV 4.14 CONFIG QUIET)
    if(NOT OpenCV_FOUND)
        message(FATAL_ERROR
            "A0_BUILD_FIDUCIAL_DETECTOR is ON but OpenCV 4.14 or later (4.x) was not found. "
            "Set OpenCV_DIR to the directory with OpenCVConfig.cmake, see docs/M2_FIDUCIAL_DETECTOR.md.")
    endif()
    message(STATUS "Fiducial detector: OpenCV ${OpenCV_VERSION} from ${OpenCV_DIR} (development tool only)")

    add_library(a0_m2_fiducial_detector src/m2/fiducial_detector.cpp)
    target_include_directories(a0_m2_fiducial_detector PUBLIC src/m2/include PRIVATE src/common/include)
    target_link_libraries(a0_m2_fiducial_detector PUBLIC a0_m2_calibration_observation_session ${OpenCV_LIBS} PRIVATE bcrypt)
    target_compile_definitions(a0_m2_fiducial_detector PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(a0_m2_fiducial_detector PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    a0_defer_to_end_of_configure(a0_assert_fiducial_detector_independent a0_m2_fiducial_detector)

    add_executable(A0CameraStitcher.FiducialDetector src/m2/fiducial_detector_main.cpp)
    target_link_libraries(A0CameraStitcher.FiducialDetector PRIVATE a0_m2_fiducial_detector)
    target_compile_definitions(A0CameraStitcher.FiducialDetector PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(A0CameraStitcher.FiducialDetector PRIVATE /W4 /permissive- /EHsc)
    endif()
    a0_defer_to_end_of_configure(a0_assert_fiducial_detector_independent A0CameraStitcher.FiducialDetector)
    # The OpenCV runtime library is a DLL; place it next to the executable.
    add_custom_command(TARGET A0CameraStitcher.FiducialDetector POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:A0CameraStitcher.FiducialDetector> $<TARGET_FILE_DIR:A0CameraStitcher.FiducialDetector>
        COMMAND_EXPAND_LISTS)

    if(BUILD_TESTING)
        # Links the synthetic pair generator on purpose: the generator is the
        # source of the images and of the ground truth, which only the test
        # sees. The detector library and executable are checked above.
        add_executable(m2_fiducial_detector_contracts tests/fiducial_detector_tests.cpp)
        target_link_libraries(m2_fiducial_detector_contracts PRIVATE
            a0_m2_fiducial_detector a0_m2_synthetic_pair a0_m2_calibration_lens)
        if(A0_BUILD_DRAFT_CALIBRATOR)
            # Explicit heavy test mode only; no product/detector dependency.
            target_link_libraries(m2_fiducial_detector_contracts PRIVATE
                a0_m2_draft_calibration a0_m2_rig_profile_v2)
            target_compile_definitions(m2_fiducial_detector_contracts PRIVATE A0_TEST_DRAFT_CALIBRATOR=1)
        endif()
        target_compile_definitions(m2_fiducial_detector_contracts PRIVATE UNICODE _UNICODE NOMINMAX)
        if(MSVC)
            target_compile_options(m2_fiducial_detector_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
        endif()
        add_custom_command(TARGET m2_fiducial_detector_contracts POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:m2_fiducial_detector_contracts> $<TARGET_FILE_DIR:m2_fiducial_detector_contracts>
            COMMAND_EXPAND_LISTS)
        add_dependencies(m2_fiducial_detector_contracts A0CameraStitcher.FiducialDetector)
        add_test(NAME m2_fiducial_detector_contracts
            COMMAND m2_fiducial_detector_contracts --exe $<TARGET_FILE:A0CameraStitcher.FiducialDetector>)
        set_tests_properties(m2_fiducial_detector_contracts PROPERTIES TIMEOUT 1800)

        # Printable detector chart (#371): export, PDF checks, and detection of a
        # simulated capture of the generated chart. Needs Chrome or Edge.
        find_program(A0_POWERSHELL_EXECUTABLE NAMES pwsh powershell REQUIRED)
        add_test(NAME m2_detector_chart
            COMMAND "${A0_POWERSHELL_EXECUTABLE}" -NoProfile -File "${CMAKE_SOURCE_DIR}/scripts/Test-DetectorChart.ps1"
                -DetectorExecutable $<TARGET_FILE:A0CameraStitcher.FiducialDetector>)
        set_tests_properties(m2_detector_chart PROPERTIES TIMEOUT 900)
    endif()
endif()
a0_defer_to_end_of_configure(a0_assert_opencv_only_in_allowed_targets ALLOWED ${A0_FIDUCIAL_DETECTOR_TARGETS})
if(BUILD_TESTING)
    add_test(NAME m2_fiducial_detector_link_isolation
        COMMAND "${CMAKE_COMMAND}" "-DISOLATION_MODULE=${CMAKE_SOURCE_DIR}/cmake/a0_link_isolation.cmake"
            "-DTEST_ROOT=${CMAKE_BINARY_DIR}/fid-i"
            -P "${CMAKE_SOURCE_DIR}/tests/fiducial_detector_isolation_tests.cmake")
endif()

if(BUILD_TESTING)
    add_executable(m2_stitch_evaluation_contracts tests/stitch_evaluation_tests.cpp)
    # The existing library validates the schema contract only. No measurement
    # or expectation is generated by it; the evaluator itself never links it.
    target_link_libraries(m2_stitch_evaluation_contracts PRIVATE a0_m2_stitch_evaluation a0_m2_stitch_metrics)
    target_include_directories(m2_stitch_evaluation_contracts PRIVATE src/common/include)
    if(MSVC)
        target_compile_options(m2_stitch_evaluation_contracts PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME m2_stitch_evaluation_contracts COMMAND m2_stitch_evaluation_contracts
        "${CMAKE_SOURCE_DIR}/tests/fixtures/stitch-evaluation")
    add_test(NAME m2_stitch_evaluator_link_isolation
        COMMAND "${CMAKE_COMMAND}" "-DISOLATION_MODULE=${CMAKE_SOURCE_DIR}/cmake/a0_link_isolation.cmake"
            "-DTEST_ROOT=${CMAKE_BINARY_DIR}/evaluator-link-isolation"
            -P "${CMAKE_SOURCE_DIR}/tests/stitch_evaluator_isolation_tests.cmake")
endif()
if(BUILD_TESTING AND A0_BUILD_STITCH_EVALUATOR)
    find_program(A0_STITCH_EVALUATOR_PWSH_EXECUTABLE NAMES pwsh REQUIRED)
    add_executable(m2_stitch_evaluator_cli_contracts tests/stitch_evaluator_cli_tests.cpp)
    target_include_directories(m2_stitch_evaluator_cli_contracts PRIVATE src/common/include)
    target_link_libraries(m2_stitch_evaluator_cli_contracts PRIVATE ole32 windowscodecs bcrypt shell32 uuid)
    target_compile_definitions(m2_stitch_evaluator_cli_contracts PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(m2_stitch_evaluator_cli_contracts PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_dependencies(m2_stitch_evaluator_cli_contracts A0CameraStitcher.StitchEvaluator A0CameraStitcher.SyntheticPairGenerator)
    add_test(NAME m2_stitch_evaluator_cli_contracts COMMAND m2_stitch_evaluator_cli_contracts
        "${CMAKE_SOURCE_DIR}/tests/fixtures/stitch-evaluation" $<TARGET_FILE:A0CameraStitcher.StitchEvaluator>
        $<TARGET_FILE:A0CameraStitcher.SyntheticPairGenerator>)
    set_tests_properties(m2_stitch_evaluator_cli_contracts PROPERTIES TIMEOUT 300)
    add_test(NAME m2_stitch_evaluator_schema_contracts
        COMMAND "${A0_STITCH_EVALUATOR_PWSH_EXECUTABLE}" -NoProfile -File
            "${CMAKE_SOURCE_DIR}/scripts/Test-StitchEvaluatorSchema.ps1"
            -RepositoryRoot "${CMAKE_SOURCE_DIR}"
            -Harness $<TARGET_FILE:m2_stitch_evaluator_cli_contracts>
            -Evaluator $<TARGET_FILE:A0CameraStitcher.StitchEvaluator>
            -Generator $<TARGET_FILE:A0CameraStitcher.SyntheticPairGenerator>
            -EvidenceParent "${CMAKE_BINARY_DIR}")
    set_tests_properties(m2_stitch_evaluator_schema_contracts PROPERTIES TIMEOUT 300)
endif()
if(BUILD_TESTING)
    add_test(NAME m2_stitch_eval_default_off
        COMMAND "${CMAKE_COMMAND}"
            "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}"
            "-DTEST_ROOT=${CMAKE_BINARY_DIR}/eval-default-off"
            "-DTEST_GENERATOR=${CMAKE_GENERATOR}"
            "-DTEST_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
            -P "${CMAKE_SOURCE_DIR}/tests/stitch_eval_default_off.cmake")
endif()
if(BUILD_TESTING AND A0_BUILD_STITCH_EVAL)
    add_executable(m2_stitch_eval_contracts tests/stitch_eval_tests.cpp)
    target_include_directories(m2_stitch_eval_contracts PRIVATE src/common/include)
    target_link_libraries(m2_stitch_eval_contracts PRIVATE ole32 windowscodecs bcrypt shell32 uuid)
    target_compile_definitions(m2_stitch_eval_contracts PRIVATE UNICODE _UNICODE NOMINMAX)
    add_dependencies(m2_stitch_eval_contracts A0CameraStitcher.StitchEval A0CameraStitcher.M2Adapter)
    if(MSVC)
        target_compile_options(m2_stitch_eval_contracts PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME m2_stitch_eval_contracts COMMAND m2_stitch_eval_contracts
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2"
        $<TARGET_FILE:A0CameraStitcher.StitchEval> $<TARGET_FILE:A0CameraStitcher.M2Adapter>)
    set_tests_properties(m2_stitch_eval_contracts PROPERTIES TIMEOUT 1800)
    find_program(A0_STITCH_CORRECTION_PWSH_EXECUTABLE pwsh REQUIRED)
    add_test(NAME m2_stitch_correction_schema_contracts
        COMMAND "${A0_STITCH_CORRECTION_PWSH_EXECUTABLE}" -NoProfile -File
            "${CMAKE_SOURCE_DIR}/scripts/Test-StitchCorrectionSchema.ps1"
            -RepositoryRoot "${CMAKE_SOURCE_DIR}"
            -Harness $<TARGET_FILE:m2_stitch_eval_contracts>
            -Evaluator $<TARGET_FILE:A0CameraStitcher.StitchEval>
            -Adapter $<TARGET_FILE:A0CameraStitcher.M2Adapter>
            -EvidenceParent "${CMAKE_BINARY_DIR}")
    set_tests_properties(m2_stitch_correction_schema_contracts PROPERTIES TIMEOUT 1800)
endif()
if(BUILD_TESTING AND A0_BUILD_RENDER_BENCHMARK)
    add_test(NAME m2_render_benchmark_self_test
        COMMAND A0CameraStitcher.RenderBenchmark --self-test)
    add_test(NAME m2_render_benchmark_metrics
        COMMAND pwsh -NoProfile -File "${CMAKE_SOURCE_DIR}/tests/render_benchmark_metrics_tests.ps1"
            -BenchmarkExe "$<TARGET_FILE:A0CameraStitcher.RenderBenchmark>")
    set_tests_properties(m2_render_benchmark_self_test m2_render_benchmark_metrics PROPERTIES TIMEOUT 120)
endif()
if(BUILD_TESTING)
    # Anonymized real-device responses replayed by the native contract tests (issue #231).
    set(A0_REPLAY_FIXTURE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/hardware-replay")
    add_executable(a0_phase0_tests tests/phase0_tests.cpp)
    # ole32/windowscodecs: the dual-capture tests encode a full-size JPEG with WIC.
    target_link_libraries(a0_phase0_tests PRIVATE a0_phase0_core ole32 windowscodecs)
    if(MSVC)
        target_compile_options(a0_phase0_tests PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME phase0_contracts COMMAND a0_phase0_tests)

    # The capture record store (#351): the guards for the folders that capture evidence is written into.
    #  - a0_phase0_record_store_test_root gives the root check the answers a test chooses (known folder, drive type); a test that
    #    makes a record root links it and never the real answers (a0_phase0_record_store_system_root).
    #  - phase0_record_store_contracts: the store alone (not a0_phase0_core, not the real known-folder answers).
    #  - phase0_record_store_root_parity_contracts: the same root places given to the store and to the hardware Camera Agent's check.
    #  - phase0_record_store_source_contracts: what the camera agent sees of the store, one maker of the root type, nothing copied.
    add_library(a0_phase0_record_store_test_root STATIC tests/record_root_test_seam.cpp)
    target_include_directories(a0_phase0_record_store_test_root PUBLIC tests PRIVATE src/phase0/record_store)
    target_compile_definitions(a0_phase0_record_store_test_root PRIVATE UNICODE _UNICODE NOMINMAX)
    target_link_libraries(a0_phase0_record_store_test_root PUBLIC a0_phase0_record_store)

    add_executable(a0_phase0_record_store_tests tests/record_store_contract_tests.cpp)
    target_link_libraries(a0_phase0_record_store_tests PRIVATE a0_phase0_record_store_test_root a0_phase0_record_store_settings a0_phase0_record_store_caller ole32 windowscodecs)
    # The contract tests call the private path functions directly (detail/path_ops.hpp), to see that they refuse a path that leaves the root.
    target_include_directories(a0_phase0_record_store_tests PRIVATE src/phase0/record_store)
    target_compile_definitions(a0_phase0_record_store_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    add_test(NAME phase0_record_store_contracts COMMAND a0_phase0_record_store_tests)

    # The record of the placement of the two cameras (#463): the folder of the numbered records in the settings store, on test roots only.
    add_executable(a0_rig_layout_store_tests tests/rig_layout_store_tests.cpp)
    target_link_libraries(a0_rig_layout_store_tests PRIVATE a0_phase0_record_store_test_root a0_phase0_record_store_settings a0_phase0_record_store_caller ole32 windowscodecs)
    target_include_directories(a0_rig_layout_store_tests PRIVATE src/phase0/record_store tests)
    target_compile_definitions(a0_rig_layout_store_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    add_test(NAME rig_layout_store_contracts COMMAND a0_rig_layout_store_tests)

    # The diagnostic file of the camera agent (#466): the shape of a line, the lines in a file, the limits, a place that cannot be written. Test roots only.
    add_executable(a0_agent_diagnostics_tests tests/agent_diagnostics_tests.cpp)
    target_link_libraries(a0_agent_diagnostics_tests PRIVATE a0_phase0_record_store_test_root a0_phase0_record_store_settings a0_phase0_record_store_caller ole32 windowscodecs)
    target_include_directories(a0_agent_diagnostics_tests PRIVATE src/phase0/record_store tests)
    target_compile_definitions(a0_agent_diagnostics_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    add_test(NAME agent_diagnostics_contracts COMMAND a0_agent_diagnostics_tests)
    set_tests_properties(agent_diagnostics_contracts PROPERTIES TIMEOUT 120)

    add_executable(a0_camera_hold_tests tests/camera_hold_tests.cpp)
    target_link_libraries(a0_camera_hold_tests PRIVATE a0_phase0_record_store_test_root advapi32)
    target_compile_definitions(a0_camera_hold_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    add_test(NAME phase0_camera_hold_contracts COMMAND a0_camera_hold_tests)

    add_executable(a0_preview_capture_hold_tests tests/preview_capture_hold_tests.cpp)
    target_include_directories(a0_preview_capture_hold_tests PRIVATE src/common/include)
    target_link_libraries(a0_preview_capture_hold_tests PRIVATE a0_phase0_record_store_test_root bcrypt)
    target_compile_definitions(a0_preview_capture_hold_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    add_test(NAME preview_capture_hold_contracts COMMAND a0_preview_capture_hold_tests "${CMAKE_CURRENT_SOURCE_DIR}")

    add_executable(a0_agent_stage3_session_tests tests/agent_stage3_session_tests.cpp)
    # src/m2/include: the session holds the tilt against the mat (mat_tilt_board.hpp), whose headers are the m2 ones; no library of m2 is linked.
    target_include_directories(a0_agent_stage3_session_tests PRIVATE src/common/include src/m2/include)
    target_link_libraries(a0_agent_stage3_session_tests PRIVATE a0_phase0_record_store_test_root shell32 ole32)
    target_compile_definitions(a0_agent_stage3_session_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        # The object file passes the section limit with the stage 2 stand-ins of #457.
        target_compile_options(a0_agent_stage3_session_tests PRIVATE /bigobj)
    endif()
    add_test(NAME agent_stage3_session_contracts COMMAND a0_agent_stage3_session_tests "${CMAKE_CURRENT_SOURCE_DIR}")
    # How long the v3 dispatcher holds its lock for state, compositeFrame, DismissResult and tick (#304, a measurement, not a test: no add_test).
    add_executable(a0_agent_lock_hold_bench EXCLUDE_FROM_ALL tests/agent_lock_hold_bench.cpp)
    target_include_directories(a0_agent_lock_hold_bench PRIVATE src/common/include src/m2/include)
    target_link_libraries(a0_agent_lock_hold_bench PRIVATE a0_phase0_record_store_test_root shell32 ole32)
    target_compile_definitions(a0_agent_lock_hold_bench PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(a0_agent_lock_hold_bench PRIVATE /EHsc /utf-8)
    endif()

    # The tilt against the mat that the camera agent keeps (#440): the board without a window (mat_tilt_board.hpp, the part the development
    # preview uses as well). The measuring is a made-up function, so this does not link the component's library (a0_m2_grid_sheet_tilt, which
    # only the targets of A0_GRID_SHEET_TILT_ALLOWED_USERS may reach).
    add_executable(a0_agent_stage3_photo_tilt_tests tests/agent_stage3_photo_tilt_tests.cpp)
    target_include_directories(a0_agent_stage3_photo_tilt_tests PRIVATE src/phase0/include src/m2/include src/common/include)
    target_link_libraries(a0_agent_stage3_photo_tilt_tests PRIVATE a0_phase0_record_store_test_root a0_m2_render shell32 ole32)
    target_compile_definitions(a0_agent_stage3_photo_tilt_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(a0_agent_stage3_photo_tilt_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME agent_stage3_photo_tilt_contracts COMMAND a0_agent_stage3_photo_tilt_tests "${CMAKE_CURRENT_SOURCE_DIR}")
    set_tests_properties(agent_stage3_photo_tilt_contracts PROPERTIES TIMEOUT 120)

    # The v3 state fixtures against what the stage 3 session writes (#351): the real session and dispatcher over a stage 2 made of each
    # fixture's stage 2 parts, the holds of a test root and a capture of a fake job. The sentences are compared byte for byte.
    add_executable(a0_agent_stage3_fixture_agreement_tests tests/agent_stage3_fixture_agreement_tests.cpp)
    target_include_directories(a0_agent_stage3_fixture_agreement_tests PRIVATE src/phase0/include src/m2/include src/common/include)
    target_link_libraries(a0_agent_stage3_fixture_agreement_tests PRIVATE a0_phase0_record_store_test_root shell32 ole32)
    target_compile_definitions(a0_agent_stage3_fixture_agreement_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(a0_agent_stage3_fixture_agreement_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME agent_stage3_fixture_agreement_contracts COMMAND a0_agent_stage3_fixture_agreement_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/wpd-camera-agent-v3")
    set_tests_properties(agent_stage3_fixture_agreement_contracts PROPERTIES TIMEOUT 120)

    if(A0_BUILD_WPD_CAMERA_AGENT)
        add_executable(a0_agent_stage3_capture_tests tests/agent_stage3_capture_tests.cpp)
        target_link_libraries(a0_agent_stage3_capture_tests PRIVATE a0_phase0_record_store_test_root
            a0_wpd_live_view_transfer a0_m2_still_review a0_m2_still_review_folder_existing
            a0_m2_fixed_composite_condition_writer a0_live_view_map_nominal ole32 PortableDeviceGuids)
        # The product's measuring of the tilt against the mat calls the component (a0_m2_grid_sheet_tilt, which this target may link).
        target_link_libraries(a0_agent_stage3_capture_tests PRIVATE a0_m2_grid_sheet_tilt)
        # The product's check of a hand step on the result screen (#445) calls the check of the confirmed position (CheckHandStep).
        target_link_libraries(a0_agent_stage3_capture_tests PRIVATE a0_m2_confirmed_position)
        target_compile_definitions(a0_agent_stage3_capture_tests PRIVATE UNICODE _UNICODE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_agent_stage3_capture_tests PRIVATE /W4 /permissive- /EHsc /utf-8 /bigobj)
        endif()
        add_test(NAME agent_stage3_capture_contracts COMMAND a0_agent_stage3_capture_tests)
        set_tests_properties(agent_stage3_capture_contracts PROPERTIES TIMEOUT 1200)

        # What the live C of the stage 2 session was drawn with is what the capture's JPEG is made with, through the product functions: the real
        # stage 2 session (fake cameras, a condition v3 of the shared rig profile), a hand position, the frozen view, the setup of the capture, the
        # capture on two fake bodies with full-size originals that hold a pattern, the answer given back to the frozen runtime, and the next
        # StartLive; and the JPEG of the development window's assembly of the same originals. Some scenes use originals that hold a drawing (tests/similarity_scene.hpp,
        # header only) and conditions with the photo correction's lower limit, to see the position corrected from the photos reach the JPEG and the next
        # live C. The libraries are those of the stage 2 tests
        # (a0_agent_stage2_libraries and a0_agent_stage2_test_libraries, which are set further down in this file) and those of the capture
        # test above. Built in the Agent's own build folder only. No camera, no pipe, no window.
        # The target calls the still review writer, so it has to be named in A0_M2_STILL_REVIEW_ALLOWED_USERS (above); the allow-list is
        # not changed here, and until the name is in it the target is not made (and the configure step says so).
        if("a0_agent_stage3_capture_agreement_tests" IN_LIST A0_M2_STILL_REVIEW_ALLOWED_USERS)
            add_executable(a0_agent_stage3_capture_agreement_tests tests/agent_stage3_capture_agreement_tests.cpp)
            target_include_directories(a0_agent_stage3_capture_agreement_tests PRIVATE src/phase0/include src/common/include tests)
            target_compile_definitions(a0_agent_stage3_capture_agreement_tests PRIVATE UNICODE _UNICODE NOMINMAX)
            target_link_libraries(a0_agent_stage3_capture_agreement_tests PRIVATE
                a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_rig_profile_v2 a0_m2_seam_blend a0_m2_fixed_composite_maps
                a0_m2_registration_pose a0_m2_render a0_m2_confirmed_position a0_m2_registration_components
                a0_wpd_live_view_transfer a0_m2_fixed_composite_condition_writer advapi32 ole32 shell32 windowscodecs PortableDeviceGuids
                a0_phase0_record_store_test_root a0_m2_still_review a0_m2_still_review_folder_existing a0_live_view_map_nominal)
            if(MSVC)
                target_compile_options(a0_agent_stage3_capture_agreement_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
            endif()
            add_test(NAME agent_stage3_capture_agreement_contracts COMMAND a0_agent_stage3_capture_agreement_tests "${CMAKE_SOURCE_DIR}"
                "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
            set_tests_properties(agent_stage3_capture_agreement_contracts PROPERTIES TIMEOUT 3600 RUN_SERIAL TRUE)
        else()
            message(STATUS "a0_agent_stage3_capture_agreement_tests is not made: it calls the still review writer and is not named in A0_M2_STILL_REVIEW_ALLOWED_USERS")
        endif()

        # Many pair captures in one process (#469): growth of memory, handles, threads and time per pair. The libraries are those of
        # the agreement test above. The short run is a ctest; the long run of 300 pairs is a target that runs only when it is named.
        if("a0_agent_capture_soak_tests" IN_LIST A0_M2_STILL_REVIEW_ALLOWED_USERS)
            add_executable(a0_agent_capture_soak_tests tests/agent_capture_soak_tests.cpp)
            target_include_directories(a0_agent_capture_soak_tests PRIVATE src/phase0/include src/common/include tests)
            target_compile_definitions(a0_agent_capture_soak_tests PRIVATE UNICODE _UNICODE NOMINMAX)
            target_link_libraries(a0_agent_capture_soak_tests PRIVATE
                a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_rig_profile_v2 a0_m2_seam_blend a0_m2_fixed_composite_maps
                a0_m2_registration_pose a0_m2_render a0_m2_confirmed_position a0_m2_registration_components
                a0_wpd_live_view_transfer a0_m2_fixed_composite_condition_writer advapi32 ole32 shell32 windowscodecs PortableDeviceGuids
                a0_phase0_record_store_test_root a0_m2_still_review a0_m2_still_review_folder_existing a0_live_view_map_nominal psapi)
            if(MSVC)
                target_compile_options(a0_agent_capture_soak_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
            endif()
            add_test(NAME agent_capture_soak_contracts COMMAND a0_agent_capture_soak_tests
                "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2" 20)
            set_tests_properties(agent_capture_soak_contracts PROPERTIES TIMEOUT 1200 RUN_SERIAL TRUE)
            # Not a ctest and not part of ALL: cmake --build <build folder> --config Release --target agent_capture_soak_long
            add_custom_target(agent_capture_soak_long
                COMMAND a0_agent_capture_soak_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2" 300
                DEPENDS a0_agent_capture_soak_tests USES_TERMINAL VERBATIM)
        else()
            message(STATUS "a0_agent_capture_soak_tests is not made: it calls the still review writer and is not named in A0_M2_STILL_REVIEW_ALLOWED_USERS")
        endif()

        # The stage 4 session (the one-button recalibration) through its dispatcher, with a made-up stage 2 session, made-up captures and made-up
        # boundaries of the recalibration: the purpose pair answered as the stage 3 session answers it, the facts of the flow, the presses during a
        # calibration and when Live starts again. No camera, no pipe, no window; every file in a temporary folder. The libraries are those of the
        # stage 3 capture test above and the recalibration's computation (the job core is compiled in; this test gives it no sink).
        if("a0_agent_stage4_session_tests" IN_LIST A0_M2_STILL_REVIEW_ALLOWED_USERS)
            add_executable(a0_agent_stage4_session_tests tests/agent_stage4_session_tests.cpp)
            target_include_directories(a0_agent_stage4_session_tests PRIVATE src/phase0/include src/m2/include src/common/include)
            target_link_libraries(a0_agent_stage4_session_tests PRIVATE a0_phase0_record_store_test_root
                a0_wpd_live_view_transfer a0_m2_still_review a0_m2_still_review_folder_existing
                a0_m2_fixed_composite_condition_writer a0_live_view_map_nominal a0_m2_fixed_composite_recalibration a0_m2_recalibration_mat
                ole32 shell32 windowscodecs PortableDeviceGuids)
            target_compile_definitions(a0_agent_stage4_session_tests PRIVATE UNICODE _UNICODE NOMINMAX)
            if(MSVC)
                target_compile_options(a0_agent_stage4_session_tests PRIVATE /W4 /permissive- /EHsc /utf-8 /bigobj)
            endif()
            add_test(NAME agent_stage4_session_contracts COMMAND a0_agent_stage4_session_tests)
            set_tests_properties(agent_stage4_session_contracts PROPERTIES TIMEOUT 300)
        else()
            message(STATUS "a0_agent_stage4_session_tests is not made: it calls the still review writer and is not named in A0_M2_STILL_REVIEW_ALLOWED_USERS")
        endif()
    endif()

    # The entrance into the settings folder and the camera agent's sinks of the recalibration (#434): the sinks called directly on a record root and
    # a settings folder inside a temporary folder (the store's test answers for the known folder). The target reads the product's boundary header
    # (wpd_agent_product_recalibration.hpp), which includes the recalibration desk's header, so it is made with the Agent's build only.
    # The source check reads the entrance and the sinks as files and runs nothing.
    if(A0_BUILD_WPD_CAMERA_AGENT)
        add_executable(a0_agent_recalibration_sinks_tests tests/agent_recalibration_sinks_tests.cpp)
        target_include_directories(a0_agent_recalibration_sinks_tests PRIVATE src/phase0/include src/m2/include src/common/include tests)
        target_compile_definitions(a0_agent_recalibration_sinks_tests PRIVATE UNICODE _UNICODE NOMINMAX)
        target_link_libraries(a0_agent_recalibration_sinks_tests PRIVATE a0_phase0_record_store_test_root a0_phase0_record_store_settings
            a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_rig_profile_v2 a0_m2_seam_blend a0_m2_fixed_composite_maps
            a0_m2_registration_pose a0_m2_render a0_m2_confirmed_position a0_m2_registration_components a0_live_view_map_nominal advapi32 ole32 shell32 windowscodecs)
        if(MSVC)
            target_compile_options(a0_agent_recalibration_sinks_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        endif()
        add_test(NAME agent_recalibration_sinks_contracts COMMAND a0_agent_recalibration_sinks_tests)
        set_tests_properties(agent_recalibration_sinks_contracts PROPERTIES TIMEOUT 300)
    endif()
    add_test(NAME recalibration_sinks_source_contracts
        COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/recalibration_sinks_source_tests.cmake")
    set_tests_properties(recalibration_sinks_source_contracts PROPERTIES TIMEOUT 60)

    add_executable(a0_phase0_record_store_root_parity_tests tests/record_store_root_parity_tests.cpp)
    target_link_libraries(a0_phase0_record_store_root_parity_tests PRIVATE a0_phase0_record_store_test_root a0_phase0_core ole32 windowscodecs)
    target_compile_definitions(a0_phase0_record_store_root_parity_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    add_test(NAME phase0_record_store_root_parity_contracts COMMAND a0_phase0_record_store_root_parity_tests)

    # Writes evidence in fixed situations and prints the files and the event lines; built against two versions of the library, the two
    # outputs can be compared. It uses only the API of the evidence writer that exists in both. Not a test: it needs the other version.
    add_executable(a0_evidence_output_dump tests/evidence_output_dump.cpp)
    target_link_libraries(a0_evidence_output_dump PRIVATE a0_phase0_core)
    target_compile_definitions(a0_evidence_output_dump PRIVATE UNICODE _UNICODE NOMINMAX)

    if(MSVC)
        foreach(a0_record_store_test a0_phase0_record_store_test_root a0_phase0_record_store_tests a0_rig_layout_store_tests a0_agent_diagnostics_tests a0_camera_hold_tests
            a0_agent_stage3_session_tests a0_preview_capture_hold_tests a0_phase0_record_store_root_parity_tests a0_evidence_output_dump)
            target_compile_options(${a0_record_store_test} PRIVATE /W4 /permissive- /EHsc /utf-8)
        endforeach()
        set(a0_record_store_check_dir "${CMAKE_BINARY_DIR}/record_store_source_check")
        add_custom_target(A0CameraStitcher.RecordStore.AgentViewPreprocess ALL
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${a0_record_store_check_dir}"
            COMMAND "${CMAKE_CXX_COMPILER}" /nologo /P /utf-8 /std:c++20 "-I${CMAKE_SOURCE_DIR}/src/phase0/include"
                "/Fi${a0_record_store_check_dir}/agent_view.i" "${CMAKE_SOURCE_DIR}/tests/record_store_agent_view_probe.cpp"
            VERBATIM
            COMMENT "Preprocessing the header that the camera agent sees of the capture record store")
        add_test(NAME phase0_record_store_source_contracts
            COMMAND "${CMAKE_COMMAND}"
                "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}"
                "-DAGENT_VIEW_PP=${a0_record_store_check_dir}/agent_view.i"
                -P "${CMAKE_SOURCE_DIR}/tests/record_store_source_tests.cmake")
        set_tests_properties(phase0_record_store_source_contracts PROPERTIES TIMEOUT 300)
    endif()
    # Header-only policy with no MAID/Windows dependency, so it builds and
    # runs regardless of A0_NIKON_SDK_AVAILABLE (see sdk_pending_command.hpp).
    add_executable(a0_sdk_pending_command_tests tests/sdk_pending_command_tests.cpp)
    target_link_libraries(a0_sdk_pending_command_tests PRIVATE a0_phase0_core)
    if(MSVC)
        target_compile_options(a0_sdk_pending_command_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_sdk_pending_command_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME sdk_pending_command_contracts COMMAND a0_sdk_pending_command_tests)

    add_executable(a0_sdk_buffer_arena_tests tests/sdk_buffer_arena_tests.cpp)
    target_link_libraries(a0_sdk_buffer_arena_tests PRIVATE a0_phase0_core)
    if(MSVC)
        target_compile_options(a0_sdk_buffer_arena_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_sdk_buffer_arena_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME sdk_buffer_arena_contracts COMMAND a0_sdk_buffer_arena_tests)

    add_executable(a0_nikon_sdk_runtime_path_tests
        tests/nikon_sdk_runtime_path_tests.cpp)
    target_link_libraries(a0_nikon_sdk_runtime_path_tests PRIVATE a0_phase0_core)
    target_include_directories(a0_nikon_sdk_runtime_path_tests PRIVATE src/phase0)
    if(A0_NIKON_SDK_AVAILABLE)
        target_compile_definitions(a0_nikon_sdk_runtime_path_tests PRIVATE
            A0_TEST_NIKON_SDK_ENABLED=1)
    endif()
    if(MSVC)
        target_compile_options(a0_nikon_sdk_runtime_path_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_nikon_sdk_runtime_path_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME nikon_sdk_runtime_path_contracts
        COMMAND a0_nikon_sdk_runtime_path_tests)

    add_executable(a0_phase0_cli_safety_tests tests/phase0_cli_safety_tests.cpp)
    target_link_libraries(a0_phase0_cli_safety_tests PRIVATE a0_phase0_core)
    if(MSVC)
        target_compile_options(a0_phase0_cli_safety_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_phase0_cli_safety_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME phase0_cli_safety_contracts COMMAND a0_phase0_cli_safety_tests)

    add_executable(a0_hardware_camera_agent_tests tests/hardware_camera_agent_tests.cpp)
    target_link_libraries(a0_hardware_camera_agent_tests PRIVATE a0_phase0_core)
    target_compile_definitions(a0_hardware_camera_agent_tests PRIVATE A0_REPLAY_FIXTURE_DIR="${A0_REPLAY_FIXTURE_DIR}")
    target_include_directories(a0_hardware_camera_agent_tests PRIVATE src/phase0)
    if(MSVC)
        target_compile_options(a0_hardware_camera_agent_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_hardware_camera_agent_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME hardware_camera_agent_contracts COMMAND a0_hardware_camera_agent_tests)

    add_executable(a0_dual_hardware_camera_agent_tests
        tests/dual_hardware_camera_agent_tests.cpp)
    target_link_libraries(a0_dual_hardware_camera_agent_tests PRIVATE a0_phase0_core)
    if(MSVC)
        target_compile_options(a0_dual_hardware_camera_agent_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_dual_hardware_camera_agent_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME dual_hardware_camera_agent_contracts
        COMMAND a0_dual_hardware_camera_agent_tests)

    add_executable(a0_dual_hardware_camera_agent_store_tests
        tests/dual_hardware_camera_agent_store_tests.cpp)
    target_link_libraries(a0_dual_hardware_camera_agent_store_tests PRIVATE a0_phase0_core)
    target_compile_definitions(a0_dual_hardware_camera_agent_store_tests PRIVATE A0_REPLAY_FIXTURE_DIR="${A0_REPLAY_FIXTURE_DIR}")
    if(MSVC)
        target_compile_options(a0_dual_hardware_camera_agent_store_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_dual_hardware_camera_agent_store_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME dual_hardware_camera_agent_store_contracts
        COMMAND a0_dual_hardware_camera_agent_store_tests)

    add_executable(a0_dual_identity_session_binding_tests
        tests/dual_identity_session_binding_tests.cpp)
    target_link_libraries(a0_dual_identity_session_binding_tests PRIVATE a0_phase0_core)
    if(MSVC)
        target_compile_options(a0_dual_identity_session_binding_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_dual_identity_session_binding_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME dual_identity_session_binding_contracts
        COMMAND a0_dual_identity_session_binding_tests)

    add_executable(a0_nikon_dual_session_adapter_tests
        tests/nikon_dual_session_adapter_tests.cpp)
    target_link_libraries(a0_nikon_dual_session_adapter_tests PRIVATE a0_phase0_core)
    if(MSVC)
        target_compile_options(a0_nikon_dual_session_adapter_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_nikon_dual_session_adapter_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME nikon_dual_session_adapter_contracts
        COMMAND a0_nikon_dual_session_adapter_tests)

    add_executable(a0_dual_hardware_capture_backend_tests
        tests/dual_hardware_capture_backend_tests.cpp)
    target_link_libraries(a0_dual_hardware_capture_backend_tests PRIVATE a0_phase0_core)
    target_compile_definitions(a0_dual_hardware_capture_backend_tests PRIVATE A0_REPLAY_FIXTURE_DIR="${A0_REPLAY_FIXTURE_DIR}")
    target_include_directories(a0_dual_hardware_capture_backend_tests PRIVATE src/phase0)
    if(MSVC)
        target_compile_options(a0_dual_hardware_capture_backend_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_dual_hardware_capture_backend_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME dual_hardware_capture_backend_contracts
        COMMAND a0_dual_hardware_capture_backend_tests)

    add_executable(a0_pc_direct_capture_tests
        tests/pc_direct_capture_tests.cpp)
    target_link_libraries(a0_pc_direct_capture_tests PRIVATE
        a0_phase0_core ole32 windowscodecs)
    if(MSVC)
        target_compile_options(a0_pc_direct_capture_tests PRIVATE
            /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_pc_direct_capture_tests PRIVATE
            -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME pc_direct_capture_contracts
        COMMAND a0_pc_direct_capture_tests)

    add_executable(a0_wpd_dual_read_only_probe_tests
        tests/wpd_dual_read_only_probe_tests.cpp)
    target_link_libraries(a0_wpd_dual_read_only_probe_tests PRIVATE a0_phase0_core)
    if(MSVC)
        target_compile_options(a0_wpd_dual_read_only_probe_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_wpd_dual_read_only_probe_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME wpd_dual_read_only_probe_contracts
        COMMAND a0_wpd_dual_read_only_probe_tests)

    add_executable(a0_stitch_job_manifest_tests
        tests/stitch_job_manifest_tests.cpp)
    target_link_libraries(a0_stitch_job_manifest_tests PRIVATE a0_m2_offline_stitcher)
    if(MSVC)
        target_compile_options(a0_stitch_job_manifest_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_stitch_job_manifest_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME m2_stitch_job_manifest_contracts
        COMMAND a0_stitch_job_manifest_tests)

    add_executable(a0_dual_binding_camera_agent_tests
        tests/dual_binding_camera_agent_tests.cpp)
    target_link_libraries(a0_dual_binding_camera_agent_tests PRIVATE a0_phase0_core)
    if(NOT A0_NIKON_SDK_AVAILABLE)
        target_compile_definitions(a0_dual_binding_camera_agent_tests PRIVATE
            A0_TEST_NIKON_SDK_STUB=1)
    endif()
    if(MSVC)
        target_compile_options(a0_dual_binding_camera_agent_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_dual_binding_camera_agent_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME dual_binding_camera_agent_contracts
        COMMAND a0_dual_binding_camera_agent_tests)

    add_executable(a0_dual_binding_camera_agent_pipe_tests
        tests/dual_binding_camera_agent_pipe_tests.cpp)
    target_link_libraries(a0_dual_binding_camera_agent_pipe_tests PRIVATE a0_phase0_core)
    if(MSVC)
        target_compile_options(a0_dual_binding_camera_agent_pipe_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_dual_binding_camera_agent_pipe_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME dual_binding_camera_agent_pipe_contracts
        COMMAND a0_dual_binding_camera_agent_pipe_tests)

    # Message construction/validation only; no product or camera transport links.
    add_library(a0_wpd_live_view_codec STATIC src/phase0/experimental/wpd_live_view_codec.cpp)
    target_include_directories(a0_wpd_live_view_codec PUBLIC src/phase0/include)
    target_compile_definitions(a0_wpd_live_view_codec PUBLIC NOMINMAX)
    target_link_libraries(a0_wpd_live_view_codec PRIVATE ole32 PortableDeviceGuids)
    add_executable(a0_wpd_live_view_codec_tests tests/wpd_live_view_codec_tests.cpp)
    target_link_libraries(a0_wpd_live_view_codec_tests PRIVATE a0_wpd_live_view_codec ole32 PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_wpd_live_view_codec PRIVATE /W4 /permissive- /EHsc)
        target_compile_options(a0_wpd_live_view_codec_tests PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME wpd_live_view_codec_contracts COMMAND a0_wpd_live_view_codec_tests)
    set_tests_properties(wpd_live_view_codec_contracts PROPERTIES TIMEOUT 15)

    add_library(a0_wpd_live_view_transfer STATIC src/phase0/experimental/wpd_live_view_transfer.cpp)
    target_link_libraries(a0_wpd_live_view_transfer PUBLIC a0_wpd_live_view_codec)
    add_executable(a0_wpd_live_view_transfer_tests tests/wpd_live_view_transfer_tests.cpp)
    target_link_libraries(a0_wpd_live_view_transfer_tests PRIVATE a0_wpd_live_view_transfer ole32 PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_wpd_live_view_transfer PRIVATE /W4 /permissive- /EHsc)
        target_compile_options(a0_wpd_live_view_transfer_tests PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME wpd_live_view_transfer_contracts COMMAND a0_wpd_live_view_transfer_tests)
    set_tests_properties(wpd_live_view_transfer_contracts PROPERTIES TIMEOUT 15)

    add_executable(a0_d810_preview_tests tests/d810_preview_tests.cpp)
    target_link_libraries(a0_d810_preview_tests PRIVATE a0_wpd_live_view_codec ole32 PortableDeviceGuids)
    if(MSVC)
        # /utf-8: the focus sentences (live_focus_operation.hpp, through preview_focus.hpp) are Japanese.
        target_compile_options(a0_d810_preview_tests PRIVATE /utf-8)
    endif()
    add_test(NAME d810_preview_contracts COMMAND a0_d810_preview_tests)
    set_tests_properties(d810_preview_contracts PROPERTIES TIMEOUT 15)
    # The body's level values over about one second (#440): circular mean, spread, pose. No device, no clock.
    add_executable(a0_d810_level_average_tests tests/d810_level_average_tests.cpp)
    target_link_libraries(a0_d810_level_average_tests PRIVATE a0_wpd_live_view_codec ole32 PortableDeviceGuids)
    add_test(NAME d810_level_average_contracts COMMAND a0_d810_level_average_tests)
    set_tests_properties(d810_level_average_contracts PROPERTIES TIMEOUT 15)
    # The sentence of the level row without a window (d810_level_text.hpp): the words compared with the window's code as it was before the move, the
    # table of the marks and sentences, the one sentence of `none`, no word of where a camera is, and the header read as a file (no word of an
    # Agent's check, no #if, no window). No device, no camera, no window.
    add_executable(a0_d810_level_text_tests tests/d810_level_text_tests.cpp)
    target_include_directories(a0_d810_level_text_tests PRIVATE src/phase0/include src/common/include)
    target_compile_definitions(a0_d810_level_text_tests PRIVATE NOMINMAX)
    target_link_libraries(a0_d810_level_text_tests PRIVATE a0_wpd_live_view_codec ole32 PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_d810_level_text_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME d810_level_text_contracts COMMAND a0_d810_level_text_tests "${CMAKE_SOURCE_DIR}")
    set_tests_properties(d810_level_text_contracts PROPERTIES TIMEOUT 60)
    # Product Live View send gate (ADR-0036 decision 2, 1-a). A header-only part used by this test alone: no
    # device, no camera, not linked into any product or agent binary, independent of A0_BUILD_WPD_DUAL_PREVIEW.
    add_executable(a0_wpd_product_live_gate_tests tests/wpd_product_live_gate_tests.cpp)
    target_link_libraries(a0_wpd_product_live_gate_tests PRIVATE a0_wpd_live_view_codec ole32 PortableDeviceGuids)
    if(MSVC)
        # /utf-8: the focus sentences (live_focus_operation.hpp, through wpd_product_live_focus.hpp) are Japanese.
        target_compile_options(a0_wpd_product_live_gate_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME wpd_product_live_gate_contracts COMMAND a0_wpd_product_live_gate_tests)
    set_tests_properties(wpd_product_live_gate_contracts PROPERTIES TIMEOUT 60)
    # The camera of the product camera agent (ProductLiveCamera, ADR-0036 decision 2, item 1-a) on a fake IPortableDevice that
    # implements SendCommand only: the send order, the thread rule, the gate's refusals, the confirmation after Stop and the cleanup
    # Stop. No device, no camera, not linked into any product or agent binary, independent of A0_BUILD_WPD_DUAL_PREVIEW.
    add_executable(a0_wpd_product_live_camera_tests tests/wpd_product_live_camera_tests.cpp)
    target_link_libraries(a0_wpd_product_live_camera_tests PRIVATE a0_wpd_live_view_transfer ole32 shell32 windowscodecs PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_wpd_product_live_camera_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME wpd_product_live_camera_contracts COMMAND a0_wpd_product_live_camera_tests)
    set_tests_properties(wpd_product_live_camera_contracts PROPERTIES TIMEOUT 60)
    # The same camera in the Agent build with the focus press (wpd_product_live_focus_camera.hpp) on the same kind of fake body: one press
    # reserved on the camera's turn and run by its BetweenFrames, through the real send port. No device, no camera, not linked into any
    # product or agent binary.
    add_executable(a0_wpd_product_live_focus_camera_tests tests/wpd_product_live_focus_camera_tests.cpp)
    target_link_libraries(a0_wpd_product_live_focus_camera_tests PRIVATE a0_wpd_live_view_transfer ole32 shell32 windowscodecs PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_wpd_product_live_focus_camera_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME wpd_product_live_focus_camera_contracts COMMAND a0_wpd_product_live_focus_camera_tests)
    set_tests_properties(wpd_product_live_focus_camera_contracts PROPERTIES TIMEOUT 60)
    # The loan of a camera's open Live View session to a still capture (wpd_product_live_loan.hpp; #426 stage 4, ADR-0044): the word of the
    # loan through every change from every state, and the hold of the two cameras of the focus builds at their frame boundary, on the same
    # kind of fake body. The argument is the header, which the test also reads as a file. No device, no camera, not linked into any product
    # or agent binary.
    add_executable(a0_wpd_product_live_loan_tests tests/wpd_product_live_loan_tests.cpp)
    target_link_libraries(a0_wpd_product_live_loan_tests PRIVATE a0_wpd_live_view_transfer ole32 shell32 windowscodecs PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_wpd_product_live_loan_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME wpd_product_live_loan_contracts COMMAND a0_wpd_product_live_loan_tests
        "${CMAKE_SOURCE_DIR}/src/phase0/include/a0/phase0/experimental/wpd_product_live_loan.hpp")
    set_tests_properties(wpd_product_live_loan_contracts PROPERTIES TIMEOUT 60)
    # Read-only camera settings (#416 stage A): table, property description parser, display, comparison,
    # the read-only gate and the read flow against synthetic bodies. No device, no camera, and independent of
    # A0_BUILD_WPD_DUAL_PREVIEW.
    add_executable(a0_d810_settings_tests tests/d810_settings_tests.cpp)
    target_link_libraries(a0_d810_settings_tests PRIVATE a0_wpd_live_view_transfer ole32 PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_d810_settings_tests PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME d810_settings_contracts COMMAND a0_d810_settings_tests)
    set_tests_properties(d810_settings_contracts PROPERTIES TIMEOUT 180)
    # Settings write (#416 stage B): item table, the fixed write table, plans, the write gate's sweep, the write
    # session and the operation record against synthetic bodies and a temporary folder. No device, no camera.
    # The test is not a product binary; the product's write path is behind A0_BUILD_WPD_SETTINGS_WRITE below.
    # The tests hand the controller tables of their own through D810SettingsWriteTestAccess (tests/d810_settings_write_test_access.hpp,
    # the friend the shared headers name and no product file defines); elsewhere the controller is built from the fixed product table alone.
    add_executable(a0_d810_settings_write_tests tests/d810_settings_write_tests.cpp)
    target_compile_definitions(a0_d810_settings_write_tests PRIVATE A0_ENABLE_WPD_SETTINGS_WRITE=1)
    target_link_libraries(a0_d810_settings_write_tests PRIVATE a0_wpd_live_view_transfer ole32 shell32 PortableDeviceGuids)
    if(MSVC)
        # /utf-8: the screen's operator text (d810_settings_write_screen.hpp) is Japanese.
        target_compile_options(a0_d810_settings_write_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME d810_settings_write_contracts COMMAND a0_d810_settings_write_tests)
    set_tests_properties(d810_settings_write_contracts PROPERTIES TIMEOUT 600)
    # The development preview and the operator app's Camera Agent make the same plan, writes, record, panel, controls and sentences for the
    # camera settings write (#416, #351). The development side is assembled without a window over the synthetic bodies of
    # tests/settings_write_fake_bodies.hpp; the operator side is the real v3 dispatcher and session driven with the same scripts as the pipe's
    # JSON (RunOperator), over the boundary that MakeWpdAgentSettingsWriteOver gives for the world's record and access
    # (MakeOperatorBoundary). That boundary is the Agent's own translation unit (src/phase0/wpd_agent_settings_write.cpp), compiled into this test
    # alone: its factory opens the settings folder of the user and finds the real cameras, and this test never calls the factory (the entrance
    # over a given record and access is the one it calls). The factory names the hardware lease, so that translation unit is compiled in as well,
    # with the libraries it needs as in the Agent. The first test needs no operator side. Argument 1 is the repository root (the window's source,
    # the source of the preview's Live button and of its host, and the Agent's source are read). The session reads a record store root of its
    # own under the temporary folder (the record store tests' seam), so the target links a0_phase0_record_store_test_root and, as the session tests do, src/m2/include (the session holds the tilt against
    # the mat) and the definitions of the Agent's translation units. The isolation checks of the Agent (cmake/a0_wpd_camera_agent_isolation.cmake
    # and tests/wpd_camera_agent_*.cmake) read the Agent target and the libraries it reaches; this target is neither.
    add_executable(a0_settings_write_dev_operator_agreement_tests tests/settings_write_dev_operator_agreement_tests.cpp
        src/phase0/wpd_agent_settings_write.cpp
        src/phase0/hardware_process_lease.cpp)
    target_compile_definitions(a0_settings_write_dev_operator_agreement_tests PRIVATE A0_ENABLE_WPD_SETTINGS_WRITE=1 UNICODE _UNICODE NOMINMAX)
    target_include_directories(a0_settings_write_dev_operator_agreement_tests PRIVATE src/phase0/include src/common/include src/m2/include tests)
    target_link_libraries(a0_settings_write_dev_operator_agreement_tests PRIVATE a0_phase0_record_store_test_root a0_wpd_live_view_transfer advapi32 bcrypt ole32 shell32 PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_settings_write_dev_operator_agreement_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME settings_write_dev_assembly_contracts COMMAND a0_settings_write_dev_operator_agreement_tests "${CMAKE_SOURCE_DIR}" dev)
    add_test(NAME settings_write_dev_operator_agreement COMMAND a0_settings_write_dev_operator_agreement_tests "${CMAKE_SOURCE_DIR}" agreement)
    add_test(NAME settings_write_operator_pipe_checks COMMAND a0_settings_write_dev_operator_agreement_tests "${CMAKE_SOURCE_DIR}" pipe)
    set_tests_properties(settings_write_dev_assembly_contracts settings_write_dev_operator_agreement settings_write_operator_pipe_checks PROPERTIES TIMEOUT 600)
    # The sentences of the shared settings parts as the v3 pipe carries them (#416): every one fits the 512 bytes of a pipe sentence
    # and its text rules. It reads the screen header itself (its literals), so a new sentence is checked without a change here.
    add_executable(a0_settings_write_wire_text_tests tests/settings_write_wire_text_tests.cpp)
    target_include_directories(a0_settings_write_wire_text_tests PRIVATE src/phase0/include src/common/include)
    target_link_libraries(a0_settings_write_wire_text_tests PRIVATE a0_wpd_live_view_transfer ole32 shell32 PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_settings_write_wire_text_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME settings_write_wire_text_contracts COMMAND a0_settings_write_wire_text_tests
        "${CMAKE_SOURCE_DIR}/src/phase0/include/a0/phase0/experimental/d810_settings_write_screen.hpp")
    set_tests_properties(settings_write_wire_text_contracts PROPERTIES TIMEOUT 120)
    add_executable(a0_d810_capture_block_reader_tests tests/d810_capture_block_reader_tests.cpp)
    target_include_directories(a0_d810_capture_block_reader_tests PRIVATE src/phase0/include)
    if(MSVC)
        target_compile_options(a0_d810_capture_block_reader_tests PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME d810_capture_block_reader_contracts COMMAND a0_d810_capture_block_reader_tests)
    add_test(NAME d810_capture_block_reader_source_contracts
        COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}"
            -P "${CMAKE_SOURCE_DIR}/tests/d810_capture_block_reader_source_tests.cmake")
    set_tests_properties(d810_capture_block_reader_contracts d810_capture_block_reader_source_contracts PROPERTIES TIMEOUT 60)
    # Values chosen per camera (#416): the pickable items, the list of pickable values built from a property
    # description, display names, panel cells and the draft of picks. Pure data and display, no WPD, no gate, no
    # write code: the test builds in the default (OFF) tree; only the preview built with the write option includes the header.
    # Like the write test it defines A0_ENABLE_WPD_SETTINGS_WRITE (the header no longer needs it: the guard stands in the
    # preview's entry, wpd_settings_write_preview_entry.hpp); the product preview target does not define it when the option is OFF.
    add_executable(a0_d810_settings_choice_tests tests/d810_settings_choice_tests.cpp)
    target_compile_definitions(a0_d810_settings_choice_tests PRIVATE A0_ENABLE_WPD_SETTINGS_WRITE=1)
    target_include_directories(a0_d810_settings_choice_tests PRIVATE src/phase0/include)
    if(MSVC)
        # /utf-8: the display names (d810_settings_choice.hpp) are Japanese.
        target_compile_options(a0_d810_settings_choice_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME d810_settings_choice_contracts COMMAND a0_d810_settings_choice_tests)
    set_tests_properties(d810_settings_choice_contracts PROPERTIES TIMEOUT 120)
    add_executable(a0_preview_back_buffer_tests tests/preview_back_buffer_tests.cpp)
    target_include_directories(a0_preview_back_buffer_tests PRIVATE src/phase0/include)
    target_compile_definitions(a0_preview_back_buffer_tests PRIVATE NOMINMAX)
    target_link_libraries(a0_preview_back_buffer_tests PRIVATE user32 gdi32)
    add_test(NAME preview_back_buffer_contracts COMMAND a0_preview_back_buffer_tests)
    set_tests_properties(preview_back_buffer_contracts PROPERTIES TIMEOUT 15)
    add_executable(a0_preview_focus_mailbox_tests tests/preview_focus_mailbox_tests.cpp)
    target_link_libraries(a0_preview_focus_mailbox_tests PRIVATE a0_wpd_live_view_codec)
    if(MSVC)
        # /utf-8: the focus sentences (live_focus_operation.hpp, through preview_focus.hpp) are Japanese.
        target_compile_options(a0_preview_focus_mailbox_tests PRIVATE /utf-8)
    endif()
    add_test(NAME preview_focus_mailbox_contracts COMMAND a0_preview_focus_mailbox_tests)
    set_tests_properties(preview_focus_mailbox_contracts PROPERTIES TIMEOUT 15)
    # Where the buttons of the development preview stand (#437): pure arithmetic, no window.
    add_executable(a0_preview_button_layout_tests tests/preview_button_layout_tests.cpp)
    target_include_directories(a0_preview_button_layout_tests PRIVATE src/phase0/include)
    add_test(NAME preview_button_layout_contracts COMMAND a0_preview_button_layout_tests)
    set_tests_properties(preview_button_layout_contracts PROPERTIES TIMEOUT 15)
    # AF frame of the development preview (#426): header words, validity, display mapping, log throttle; no device.
    add_executable(a0_preview_af_point_tests tests/preview_af_point_tests.cpp)
    target_link_libraries(a0_preview_af_point_tests PRIVATE a0_wpd_live_view_codec ole32 PortableDeviceGuids)
    if(MSVC)
        # /utf-8: the focus sentences (live_focus_operation.hpp, through preview_af_point.hpp) are Japanese.
        target_compile_options(a0_preview_af_point_tests PRIVATE /utf-8)
    endif()
    add_test(NAME preview_af_point_contracts COMMAND a0_preview_af_point_tests)
    set_tests_properties(preview_af_point_contracts PROPERTIES TIMEOUT 30)
    add_executable(a0_preview_shutdown_tests tests/preview_shutdown_tests.cpp)
    target_include_directories(a0_preview_shutdown_tests PRIVATE src/phase0/include)
    add_test(NAME preview_shutdown_contracts COMMAND a0_preview_shutdown_tests)
    set_tests_properties(preview_shutdown_contracts PROPERTIES TIMEOUT 15)
    # How a pair of cameras goes through one Live session (start of both, the stop when only the first could start, the end of both, when a
    # restart may start, the sentence for a failure), with a camera type that has only Run and the state fields. No device, no window.
    add_executable(a0_wpd_live_pair_tests tests/wpd_live_pair_tests.cpp)
    target_link_libraries(a0_wpd_live_pair_tests PRIVATE a0_wpd_live_view_codec ole32 PortableDeviceGuids)
    target_include_directories(a0_wpd_live_pair_tests PRIVATE src/phase0/include)
    if(MSVC)
        target_compile_options(a0_wpd_live_pair_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME wpd_live_pair_contracts COMMAND a0_wpd_live_pair_tests)
    set_tests_properties(wpd_live_pair_contracts PROPERTIES TIMEOUT 30)
    # The header of the pair's progress has no window, no way to send a command to a camera, no environment variable and none of the
    # preview's test replacements, and it never starts a camera again after a failure; the window uses it (reads the sources; runs nothing).
    add_test(NAME wpd_live_pair_source_contracts
        COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}/src/phase0/experimental"
            "-DPAIR=${CMAKE_SOURCE_DIR}/src/phase0/include/a0/phase0/experimental/wpd_live_pair.hpp"
            -P "${CMAKE_SOURCE_DIR}/tests/wpd_live_pair_source_tests.cmake")
    set_tests_properties(wpd_live_pair_source_contracts PROPERTIES TIMEOUT 30)
    add_executable(a0_wpd_still_capture_tests tests/wpd_still_capture_tests.cpp)
    target_link_libraries(a0_wpd_still_capture_tests PRIVATE a0_wpd_live_view_transfer ole32 PortableDeviceGuids)
    add_test(NAME wpd_still_capture_contracts COMMAND a0_wpd_still_capture_tests)
    set_tests_properties(wpd_still_capture_contracts PROPERTIES TIMEOUT 60)
    add_executable(a0_wpd_still_core_tests tests/wpd_still_core_tests.cpp)
    target_link_libraries(a0_wpd_still_core_tests PRIVATE a0_wpd_live_view_transfer a0_phase0_record_store ole32 PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_wpd_still_core_tests PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME wpd_still_core_contracts COMMAND a0_wpd_still_core_tests)
    # Two of its scenes wait the whole 15 seconds for an image that does not come (the second one came with #426 stage 4), so half of the
    # former limit of 60 seconds is waiting: the limit leaves room for a loaded machine.
    set_tests_properties(wpd_still_core_contracts PROPERTIES TIMEOUT 120)

    add_executable(a0_recording_destination_preparation_tests tests/recording_destination_preparation_tests.cpp)
    target_include_directories(a0_recording_destination_preparation_tests PRIVATE src/phase0/include)
    if(MSVC)
        target_compile_options(a0_recording_destination_preparation_tests PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME recording_destination_preparation_contracts COMMAND a0_recording_destination_preparation_tests)
    # Pair transaction (#389): both shutters before either import, original
    # handling on every stop point, completion events per body (#381). Synthetic
    # channels only.
    add_executable(a0_wpd_still_pair_tests tests/wpd_still_pair_tests.cpp)
    # src/m2/include: still_pair_text.hpp reads the fixed composite sentences (fixed_composite_text.hpp), whose headers are the m2 ones.
    target_include_directories(a0_wpd_still_pair_tests PRIVATE src/m2/include)
    target_link_libraries(a0_wpd_still_pair_tests PRIVATE a0_wpd_live_view_transfer a0_phase0_core ole32 windowscodecs PortableDeviceGuids)
    if(MSVC)
        # /utf-8: the operator sentences of a stopped preflight (still_pair_text.hpp, #430) are Japanese.
        target_compile_options(a0_wpd_still_pair_tests PRIVATE /utf-8)
    endif()
    add_test(NAME wpd_still_pair_contracts COMMAND a0_wpd_still_pair_tests)
    set_tests_properties(wpd_still_pair_contracts PROPERTIES TIMEOUT 120)
    # Live-open capture probe (#426 stage 4, ADR-0044 stage P): its own allowlist, channel, event ledger and procedure on a
    # synthetic body, and the one-owner state of a session. The header refuses to compile without
    # A0_ENABLE_WPD_LIVE_CAPTURE_PROBE, which this test binary defines itself (it is not a product binary); the preview
    # defines it only with A0_BUILD_WPD_LIVE_CAPTURE_PROBE below.
    add_executable(a0_wpd_live_capture_probe_tests tests/wpd_live_capture_probe_tests.cpp)
    target_compile_definitions(a0_wpd_live_capture_probe_tests PRIVATE A0_ENABLE_WPD_LIVE_CAPTURE_PROBE=1)
    target_link_libraries(a0_wpd_live_capture_probe_tests PRIVATE a0_wpd_live_view_transfer ole32 PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_wpd_live_capture_probe_tests PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME wpd_live_capture_probe_contracts COMMAND a0_wpd_live_capture_probe_tests)
    set_tests_properties(wpd_live_capture_probe_contracts PROPERTIES TIMEOUT 60)
    add_executable(a0_preview_session_owner_tests tests/preview_session_owner_tests.cpp)
    target_include_directories(a0_preview_session_owner_tests PRIVATE src/phase0/include)
    if(MSVC)
        target_compile_options(a0_preview_session_owner_tests PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME preview_session_owner_contracts COMMAND a0_preview_session_owner_tests)
    set_tests_properties(preview_session_owner_contracts PROPERTIES TIMEOUT 30)
    add_executable(a0_preview_merge_tests tests/preview_merge_tests.cpp)
    target_include_directories(a0_preview_merge_tests PRIVATE src/phase0/include src/common/include)
    target_link_libraries(a0_preview_merge_tests PRIVATE a0_m2_render a0_m2_overlap_estimation)
    if(MSVC)
        target_compile_options(a0_preview_merge_tests PRIVATE /utf-8)
    endif()
    add_test(NAME preview_merge_contracts COMMAND a0_preview_merge_tests)
    # Live C drawn with the fixed composite condition (#401): scaled condition,
    # blend settings at view scale, seam fit, choice of C. Camera free.
    add_executable(a0_fixed_composite_preview_tests tests/fixed_composite_preview_tests.cpp)
    target_include_directories(a0_fixed_composite_preview_tests PRIVATE src/phase0/include src/common/include)
    target_link_libraries(a0_fixed_composite_preview_tests PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_seam_blend a0_m2_render a0_m2_fixed_composite_condition_writer a0_live_view_map_nominal)
    if(MSVC)
        target_compile_options(a0_fixed_composite_preview_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME preview_fixed_composite_contracts COMMAND a0_fixed_composite_preview_tests)
    set_tests_properties(preview_fixed_composite_contracts PROPERTIES TIMEOUT 600)
    # Live C drawn with the lens-aware fixed composite condition v2 (#405 W5): mapping, table,
    # grid and seam against the full-size mapping, the choice of C, the texts, and the v1 pin.
    add_executable(a0_fixed_composite_preview_v2_tests tests/fixed_composite_preview_v2_tests.cpp)
    target_include_directories(a0_fixed_composite_preview_v2_tests PRIVATE src/phase0/include src/common/include)
    target_link_libraries(a0_fixed_composite_preview_v2_tests PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_seam_blend a0_m2_render a0_m2_fixed_composite_condition_writer a0_live_view_map_nominal)
    if(MSVC)
        target_compile_options(a0_fixed_composite_preview_v2_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME preview_fixed_composite_v2_contracts COMMAND a0_fixed_composite_preview_v2_tests
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
    set_tests_properties(preview_fixed_composite_v2_contracts PROPERTIES TIMEOUT 900)
    # Live C drawn with the registered fixed composite condition v3 (#417 LC): B's pose and the paper surface in C's grid, the two
    # faces of B's table, the difference that decides a new bake, and the chain from a scripted estimate to the picture. With the
    # fixed mapping and a zero base pose it is the v2 C byte for byte.
    add_executable(a0_fixed_composite_preview_v3_tests tests/fixed_composite_preview_v3_tests.cpp)
    target_include_directories(a0_fixed_composite_preview_v3_tests PRIVATE src/phase0/include src/common/include)
    target_link_libraries(a0_fixed_composite_preview_v3_tests PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_seam_blend a0_m2_render a0_m2_fixed_composite_condition_writer a0_live_view_map_nominal)
    if(MSVC)
        target_compile_options(a0_fixed_composite_preview_v3_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
    endif()
    add_test(NAME preview_fixed_composite_v3_contracts COMMAND a0_fixed_composite_preview_v3_tests
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
    set_tests_properties(preview_fixed_composite_v3_contracts PROPERTIES TIMEOUT 900)
    # Where S of the live view comes from, in a build that is given values (#309): LiveViewMapsFor with the synthetic values that this
    # binary gets from its own header (made up for the test; a build without values is held by preview_fixed_composite_v2_contracts).
    add_executable(a0_live_view_frame_map_tests tests/live_view_frame_map_tests.cpp)
    target_include_directories(a0_live_view_frame_map_tests PRIVATE src/phase0/include src/common/include)
    target_link_libraries(a0_live_view_frame_map_tests PRIVATE a0_m2_render a0_live_view_map_synthetic)
    # The values come from the synthetic folder of the build folder (a0_live_view_map_synthetic). They are made up, not measured; see
    # cmake/a0_live_view_map.cmake, and tests/live_view_frame_map_tests.cpp checks how they are made.
    if(MSVC)
        target_compile_options(a0_live_view_frame_map_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME preview_live_view_frame_map_contracts COMMAND a0_live_view_frame_map_tests)
    set_tests_properties(preview_live_view_frame_map_contracts PROPERTIES TIMEOUT 60)
    # What the screen before the shot shows about the cameras (#417 LC): A's direction at calibration and B's against A from the
    # estimator's own orientation (content_registration::OrientationOf), the sentences through TXT and the state of the live C.
    # Projections are built from known rotations.
    add_executable(a0_live_registration_display_tests tests/live_registration_display_tests.cpp)
    target_include_directories(a0_live_registration_display_tests PRIVATE src/phase0/include src/common/include)
    target_link_libraries(a0_live_registration_display_tests PRIVATE a0_m2_content_registration a0_m2_registration_pose a0_m2_render)
    if(MSVC)
        target_compile_options(a0_live_registration_display_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
    endif()
    add_test(NAME preview_live_registration_display_contracts COMMAND a0_live_registration_display_tests)
    set_tests_properties(preview_live_registration_display_contracts PROPERTIES TIMEOUT 120)
    # The position that the live C is drawn with (#437 stage 1): one position, replaced only by an estimate that was asked for, a new condition
    # or a shot; no time, frames, thread or window. Header only.
    add_executable(a0_live_placement_tests tests/live_placement_tests.cpp)
    target_include_directories(a0_live_placement_tests PRIVATE src/phase0/include src/common/include)
    target_link_libraries(a0_live_placement_tests PRIVATE a0_m2_render)
    if(MSVC)
        target_compile_options(a0_live_placement_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME preview_live_placement_contracts COMMAND a0_live_placement_tests)
    set_tests_properties(preview_live_placement_contracts PROPERTIES TIMEOUT 120)
    # The state machine of the live C's registration (#417 LC): start, follow-up, change detection, stale results, holding and
    # the decision to bake camera B's table again, with a scripted estimator. Header only; no camera, clock or thread.
    add_executable(a0_live_registration_tracker_tests tests/live_registration_tracker_tests.cpp)
    target_include_directories(a0_live_registration_tracker_tests PRIVATE src/phase0/include src/common/include)
    target_link_libraries(a0_live_registration_tracker_tests PRIVATE a0_m2_render)
    if(MSVC)
        target_compile_options(a0_live_registration_tracker_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME preview_live_registration_tracker_contracts COMMAND a0_live_registration_tracker_tests)
    set_tests_properties(preview_live_registration_tracker_contracts PROPERTIES TIMEOUT 120)
    # The worker of the live C (#417 LC, #437 stage 1): the estimate when one is asked for, the bake of B's table whenever the position is to
    # be replaced, the swap of the plan that C draws with and the status that the window shows, on a synthetic rig with a scripted estimator.
    # One test runs the worker thread itself. No camera, file or window.
    add_executable(a0_live_registration_runtime_tests tests/live_registration_runtime_tests.cpp)
    target_include_directories(a0_live_registration_runtime_tests PRIVATE src/phase0/include src/common/include)
    target_link_libraries(a0_live_registration_runtime_tests PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_seam_blend a0_m2_content_registration a0_m2_registration_pose a0_m2_render a0_live_view_map_nominal)
    if(MSVC)
        target_compile_options(a0_live_registration_runtime_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
    endif()
    add_test(NAME preview_live_registration_runtime_contracts COMMAND a0_live_registration_runtime_tests)
    set_tests_properties(preview_live_registration_runtime_contracts PROPERTIES TIMEOUT 300)
    # What a pair capture and the live view hand each other (#437, live_capture_handoff.hpp), the functions that the window and the operator
    # app's capture both call: every field of the grant in the confirmed position, and a verified record given to a runtime at the levels
    # confirmed, G4 and photo-corrected, with no runtime, and over a position set by hand. A synthetic rig; no camera, file or window.
    add_executable(a0_live_capture_handoff_tests tests/live_capture_handoff_tests.cpp)
    target_include_directories(a0_live_capture_handoff_tests PRIVATE src/phase0/include src/common/include)
    target_link_libraries(a0_live_capture_handoff_tests PRIVATE a0_m2_capture_registration a0_m2_fixed_composite_v2 a0_m2_fixed_composite
        a0_m2_seam_blend a0_m2_content_registration a0_m2_registration_pose a0_m2_render a0_live_view_map_nominal)
    if(MSVC)
        target_compile_options(a0_live_capture_handoff_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
    endif()
    add_test(NAME live_capture_handoff_contracts COMMAND a0_live_capture_handoff_tests)
    set_tests_properties(live_capture_handoff_contracts PROPERTIES TIMEOUT 120)
    # The estimate of the live C on synthetic scenes of the live view's coarseness (camera free; #417 LC).
    add_executable(a0_live_registration_estimator_tests tests/live_registration_estimator_tests.cpp)
    target_include_directories(a0_live_registration_estimator_tests PRIVATE src/phase0/include src/common/include tests)
    target_link_libraries(a0_live_registration_estimator_tests PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_seam_blend a0_m2_content_registration a0_m2_registration_pose a0_m2_render a0_live_view_map_nominal)
    if(MSVC)
        target_compile_options(a0_live_registration_estimator_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
    endif()
    add_test(NAME preview_live_registration_estimator_contracts COMMAND a0_live_registration_estimator_tests)
    set_tests_properties(preview_live_registration_estimator_contracts PROPERTIES TIMEOUT 900)
    # The link closure of the camera program's second stage: the runtime of the live C (with the entrance that is not connected), the hand step's checks
    # and the cover check, all used by one small program, linked with the libraries of the confirmed position and without a0_m2_content_registration
    # and a0_m2_capture_registration (the estimator and the capture's decision). The map of the link has no object of those two libraries. Camera and
    # window free.
    add_executable(a0_agent_stage2_link_closure_tests tests/agent_stage2_link_closure_tests.cpp)
    target_include_directories(a0_agent_stage2_link_closure_tests PRIVATE src/phase0/include src/common/include)
    target_link_libraries(a0_agent_stage2_link_closure_tests PRIVATE a0_m2_confirmed_position a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_seam_blend
        a0_m2_fixed_composite_maps a0_m2_registration_pose a0_m2_registration_components a0_m2_render a0_live_view_map_nominal)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_agent_stage2_link_closure_tests
        FORBIDDEN_LIBRARIES a0_m2_content_registration a0_m2_capture_registration a0_m2_fixed_composite_condition_writer a0_m2_seam_gate
        FORBIDDEN_SOURCES "/fixed_composite_condition_write[a-z0-9_]*\\.cpp$")
    if(MSVC)
        target_compile_options(a0_agent_stage2_link_closure_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        target_link_options(a0_agent_stage2_link_closure_tests PRIVATE "/MAP:$<TARGET_FILE_DIR:a0_agent_stage2_link_closure_tests>/a0_agent_stage2_link_closure_tests.map")
    endif()
    add_test(NAME agent_stage2_link_closure
        COMMAND "${CMAKE_COMMAND}" "-DEXE=$<TARGET_FILE:a0_agent_stage2_link_closure_tests>"
            "-DMAP=$<TARGET_FILE_DIR:a0_agent_stage2_link_closure_tests>/a0_agent_stage2_link_closure_tests.map"
            -P "${CMAKE_SOURCE_DIR}/tests/agent_stage2_link_closure_tests.cmake")
    set_tests_properties(agent_stage2_link_closure PROPERTIES TIMEOUT 60)
    # The picture of C without a window (live_composite_frame.hpp): the reduction, the choice, the plan in force and the drawing compared with the
    # code as the preview had it, the pixels of a condition v3 made by the tool and read by the preview's reader, what is not drawn, and the header
    # read as a file (no word of an Agent's check, no #if, no window). Camera free, window free.
    add_executable(a0_live_composite_frame_tests tests/live_composite_frame_tests.cpp)
    target_include_directories(a0_live_composite_frame_tests PRIVATE src/phase0/include src/common/include)
    target_compile_definitions(a0_live_composite_frame_tests PRIVATE NOMINMAX)
    target_link_libraries(a0_live_composite_frame_tests PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_seam_blend a0_m2_content_registration a0_m2_registration_pose a0_m2_render a0_m2_fixed_composite_condition_writer a0_live_view_map_nominal)
    if(MSVC)
        target_compile_options(a0_live_composite_frame_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
    endif()
    add_test(NAME preview_live_composite_frame_contracts COMMAND a0_live_composite_frame_tests
        "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
    set_tests_properties(preview_live_composite_frame_contracts PROPERTIES TIMEOUT 900)
    # One point of the picture of C and back (live_composite_point.hpp, #442), on made-up coordinate tables: the forward step, the nearest shown
    # column of a row, the way back and the divisor that ReduceLiveFrame shares. Camera free, window free, no file.
    add_executable(a0_live_composite_point_tests tests/live_composite_point_tests.cpp)
    target_include_directories(a0_live_composite_point_tests PRIVATE src/phase0/include src/common/include)
    target_compile_definitions(a0_live_composite_point_tests PRIVATE NOMINMAX)
    target_link_libraries(a0_live_composite_point_tests PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_seam_blend a0_m2_content_registration a0_m2_registration_pose a0_m2_render a0_m2_fixed_composite_condition_writer a0_live_view_map_nominal)
    if(MSVC)
        target_compile_options(a0_live_composite_point_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
    endif()
    add_test(NAME preview_live_composite_point_contracts COMMAND a0_live_composite_point_tests)
    set_tests_properties(preview_live_composite_point_contracts PROPERTIES TIMEOUT 120)
    # The move of both AF frames from one point of the merged picture and the AF that a double click adds (#442), on fake cameras with a real
    # focus turn each: the reservation of one press, the second press and the chain in the turn, and the answer to afAreaJoined. Nothing is sent.
    # Camera free, window free, no file; not linked into any product or agent binary.
    add_executable(a0_wpd_product_live_af_area_joined_tests tests/wpd_product_live_af_area_joined_tests.cpp)
    target_include_directories(a0_wpd_product_live_af_area_joined_tests PRIVATE src/phase0/include src/common/include src/m2/include)
    target_compile_definitions(a0_wpd_product_live_af_area_joined_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    target_link_libraries(a0_wpd_product_live_af_area_joined_tests PRIVATE a0_phase0_record_store_test_root a0_wpd_live_view_codec
        a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_seam_blend a0_m2_content_registration a0_m2_registration_pose a0_m2_render
        a0_m2_fixed_composite_condition_writer a0_live_view_map_nominal shell32 ole32 PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_wpd_product_live_af_area_joined_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
    endif()
    add_test(NAME wpd_product_live_af_area_joined_contracts COMMAND a0_wpd_product_live_af_area_joined_tests)
    set_tests_properties(wpd_product_live_af_area_joined_contracts PROPERTIES TIMEOUT 120)
    add_executable(a0_seam_blend_tests tests/seam_blend_tests.cpp)
    target_link_libraries(a0_seam_blend_tests PRIVATE a0_m2_render a0_m2_seam_blend)
    add_test(NAME m2_seam_blend_contracts COMMAND a0_seam_blend_tests)
    set_tests_properties(m2_seam_blend_contracts PROPERTIES TIMEOUT 300)
    # Colour match of B to A in the fixed-seam renders (#415): per-channel global and seam gains from the
    # paper pixels. Synthetic pages only.
    add_executable(a0_seam_color_match_tests tests/seam_color_match_tests.cpp)
    target_link_libraries(a0_seam_color_match_tests PRIVATE a0_m2_render a0_m2_seam_blend)
    add_test(NAME m2_seam_color_match_contracts COMMAND a0_seam_color_match_tests)
    set_tests_properties(m2_seam_color_match_contracts PROPERTIES TIMEOUT 300)
    # Feather of the remaining colour difference into B at the seam (#429). Synthetic frames only.
    add_executable(a0_seam_color_feather_tests tests/seam_color_feather_tests.cpp)
    target_link_libraries(a0_seam_color_feather_tests PRIVATE a0_m2_render a0_m2_seam_blend)
    add_test(NAME m2_seam_color_feather_contracts COMMAND a0_seam_color_feather_tests)
    set_tests_properties(m2_seam_color_feather_contracts PROPERTIES TIMEOUT 300)
    # Fixed vertical seam on a pair of output-to-camera mappings (#405 W2): the pair
    # mapping of RenderPair, a lens-distorted document mapping, a reduced output.
    add_executable(a0_seam_blend_mapped_tests tests/seam_blend_mapped_tests.cpp)
    target_link_libraries(a0_seam_blend_mapped_tests PRIVATE a0_m2_render a0_m2_seam_blend)
    add_test(NAME m2_seam_blend_mapped_contracts COMMAND a0_seam_blend_mapped_tests)
    set_tests_properties(m2_seam_blend_mapped_contracts PROPERTIES TIMEOUT 900)
    # The thread count of the fixed-seam renders (#417): the same bytes, record and counts for every count.
    add_executable(a0_seam_blend_threads_tests tests/seam_blend_threads_tests.cpp)
    target_link_libraries(a0_seam_blend_threads_tests PRIVATE a0_m2_render a0_m2_seam_blend)
    add_test(NAME m2_seam_blend_threads_contracts COMMAND a0_seam_blend_threads_tests)
    set_tests_properties(m2_seam_blend_threads_contracts PROPERTIES TIMEOUT 600)
    # The fixed-seam render split into a measurement and the mixing of a rectangle (the result screen's preview): the renders against the
    # code before the split (a verbatim copy, built with the flags of a0_m2_seam_blend), and the rectangles against the whole raster.
    add_executable(a0_seam_blend_split_tests tests/seam_blend_split_tests.cpp tests/seam_blend_presplit_reference.cpp)
    target_include_directories(a0_seam_blend_split_tests PRIVATE src/m2)
    target_link_libraries(a0_seam_blend_split_tests PRIVATE a0_m2_render a0_m2_seam_blend)
    if(MSVC)
        target_compile_options(a0_seam_blend_split_tests PRIVATE /W4 /permissive- /EHsc /fp:precise)
    else()
        target_compile_options(a0_seam_blend_split_tests PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
    endif()
    add_test(NAME m2_seam_blend_split_contracts COMMAND a0_seam_blend_split_tests)
    set_tests_properties(m2_seam_blend_split_contracts PROPERTIES TIMEOUT 600)
    add_executable(a0_fixed_composite_condition_tests tests/fixed_composite_condition_tests.cpp)
    target_link_libraries(a0_fixed_composite_condition_tests PRIVATE a0_m2_fixed_composite a0_m2_fixed_composite_condition_writer)
    if(MSVC)
        target_compile_options(a0_fixed_composite_condition_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME m2_fixed_composite_condition_contracts COMMAND a0_fixed_composite_condition_tests)
    set_tests_properties(m2_fixed_composite_condition_contracts PROPERTIES TIMEOUT 60)
    # Per-capture scale correction of a fixed composite (#400): geometry, the
    # scale-only fit and its decision. Camera and file free.
    add_executable(a0_fixed_scale_correction_tests tests/fixed_scale_correction_tests.cpp)
    target_link_libraries(a0_fixed_scale_correction_tests PRIVATE a0_m2_fixed_composite a0_m2_seam_blend a0_m2_overlap_estimation)
    if(MSVC)
        target_compile_options(a0_fixed_scale_correction_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME m2_fixed_scale_correction_contracts COMMAND a0_fixed_scale_correction_tests)
    set_tests_properties(m2_fixed_scale_correction_contracts PROPERTIES TIMEOUT 900)
    add_executable(a0_overlap_similarity_tests tests/overlap_similarity_tests.cpp)
    target_link_libraries(a0_overlap_similarity_tests PRIVATE a0_m2_render a0_m2_overlap_estimation)
    # src/common/include: still_review.hpp reads rig_placement.hpp, which reads the header-only protocol_json.hpp.
    target_include_directories(a0_overlap_similarity_tests PRIVATE src/common/include)
    add_test(NAME m2_overlap_similarity_contracts COMMAND a0_overlap_similarity_tests)
    set_tests_properties(m2_overlap_similarity_contracts PROPERTIES TIMEOUT 900)
    add_executable(a0_still_pair_tests tests/still_pair_tests.cpp)
    # src/common/include and src/m2/include: still_pair_text.hpp reads the capture stage sentences (through the agreement's JSON
    # header) and the fixed composite sentences (m2 headers). Headers only; no library is added.
    target_include_directories(a0_still_pair_tests PRIVATE src/phase0/include src/common/include src/m2/include)
    if(MSVC)
        # /utf-8: the operator sentences of a stopped preflight (still_pair_text.hpp, #430) are Japanese.
        target_compile_options(a0_still_pair_tests PRIVATE /utf-8)
    endif()
    add_test(NAME still_pair_contracts COMMAND a0_still_pair_tests)
    # Observation-policy regression belongs to the development preview slice,
    # and remains camera-free even when the interactive window is disabled.
    find_program(A0_DUAL_OBSERVATION_PWSH_EXECUTABLE NAMES pwsh powershell REQUIRED)
    add_test(
        NAME dual_live_observation_contracts
        COMMAND "${A0_DUAL_OBSERVATION_PWSH_EXECUTABLE}" -NoProfile -NonInteractive -File
            "${CMAKE_SOURCE_DIR}/scripts/Test-DualLiveObservationContracts.ps1"
            -EvidenceParent "${CMAKE_BINARY_DIR}")
    set_tests_properties(dual_live_observation_contracts PROPERTIES TIMEOUT 60)
    option(A0_BUILD_WPD_RECORDING_DESTINATION_PROBE "Build the separate development recording destination check" OFF)
    if(A0_BUILD_WPD_RECORDING_DESTINATION_PROBE)
        string(TOLOWER "${CMAKE_BINARY_DIR}" a0_recording_probe_binary_dir)
        if(a0_recording_probe_binary_dir MATCHES "(^|/)build/reference(/|$)")
            message(FATAL_ERROR "Build the recording destination check outside build/reference")
        endif()
        add_executable(A0CameraStitcher.WpdRecordingDestinationProbe EXCLUDE_FROM_ALL
            src/phase0/experimental/wpd_recording_destination_probe_main.cpp
            src/phase0/hardware_process_lease.cpp
            src/phase0/wpd_identity.cpp)
        target_include_directories(A0CameraStitcher.WpdRecordingDestinationProbe PRIVATE src/phase0/include src/common/include)
        target_link_libraries(A0CameraStitcher.WpdRecordingDestinationProbe PRIVATE
            a0_phase0_base a0_wpd_live_view_transfer user32 advapi32 bcrypt ole32 shell32 windowscodecs PortableDeviceGuids)
        target_compile_definitions(A0CameraStitcher.WpdRecordingDestinationProbe PRIVATE
            UNICODE _UNICODE NOMINMAX A0_ENABLE_WPD_RECORDING_DESTINATION_PROBE=1)
        if(MSVC)
            target_compile_options(A0CameraStitcher.WpdRecordingDestinationProbe PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()
        # The measured Live View map is refused to this probe by the end-of-configure check of cmake/a0_live_view_map.cmake (it is not in
        # A0_LIVE_VIEW_MAP_MEASURED_USERS); its name stays off this line because only the linking lines of the users may spell it.
        a0_defer_to_end_of_configure(a0_assert_no_link_dependency A0CameraStitcher.WpdRecordingDestinationProbe
            FORBIDDEN_LIBRARIES a0_phase0_core a0_phase0_record_store_test_root)
    endif()
    if(A0_BUILD_WPD_RECORDING_DESTINATION_PROBE OR A0_BUILD_WPD_CAMERA_AGENT_RECORDING_DESTINATION)
        add_executable(a0_wpd_recording_destination_probe_port_tests tests/wpd_recording_destination_probe_port_tests.cpp)
        target_link_libraries(a0_wpd_recording_destination_probe_port_tests PRIVATE
            a0_wpd_live_view_transfer ole32 PortableDeviceGuids)
        target_compile_definitions(a0_wpd_recording_destination_probe_port_tests PRIVATE
            UNICODE _UNICODE NOMINMAX A0_ENABLE_WPD_RECORDING_DESTINATION_PROBE=1)
        if(MSVC)
            target_compile_options(a0_wpd_recording_destination_probe_port_tests PRIVATE /W4 /permissive- /EHsc)
        endif()
        add_test(NAME wpd_recording_destination_probe_port_contracts COMMAND a0_wpd_recording_destination_probe_port_tests)
    endif()
    option(A0_BUILD_WPD_DUAL_PREVIEW "Build development-only real WPD A/B Live View window (#330)" OFF)
    if(A0_BUILD_WPD_DUAL_PREVIEW)
        if(A0_NIKON_SDK_AVAILABLE)
            message(FATAL_ERROR "WPD dual preview requires an SDK-free build")
        endif()
        target_link_libraries(a0_m2_offline_stitcher PRIVATE a0_m2_overlap_estimation a0_m2_seam_blend a0_m2_fixed_composite a0_m2_fixed_composite_v2 a0_m2_capture_registration)
        # The setters of the still review writer's own test hooks: tests and the development window only (defined here, where testing is on).
        add_library(a0_m2_still_review_test_hooks tests/still_review_test_hooks.cpp)
        target_include_directories(a0_m2_still_review_test_hooks PRIVATE src/m2)
        target_link_libraries(a0_m2_still_review_test_hooks PUBLIC a0_m2_still_review)
        target_compile_definitions(a0_m2_still_review_test_hooks PRIVATE UNICODE _UNICODE NOMINMAX)
        # The shared file tools in both folder shapes (the window's and the camera agent's), inside the test's temporary folder; the
        # source contracts of the split (reads the sources; runs nothing); and the setters' absence from the product libraries' objects.
        add_executable(a0_review_io_tests tests/review_io_tests.cpp)
        target_include_directories(a0_review_io_tests PRIVATE src/m2)
        target_link_libraries(a0_review_io_tests PRIVATE a0_m2_review_io a0_m2_still_review_folder_existing ole32 windowscodecs)
        target_compile_definitions(a0_review_io_tests PRIVATE UNICODE _UNICODE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_review_io_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()
        add_test(NAME review_io_contracts COMMAND a0_review_io_tests)
        set_tests_properties(review_io_contracts PROPERTIES TIMEOUT 120)
        add_test(NAME still_review_source_contracts
            COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/still_review_source_tests.cmake")
        set_tests_properties(still_review_source_contracts PROPERTIES TIMEOUT 120)
        if(MSVC)
            get_filename_component(a0_linker_directory "${CMAKE_LINKER}" DIRECTORY)
            find_program(A0_DUMPBIN_EXECUTABLE dumpbin HINTS "${a0_linker_directory}" REQUIRED)
            add_test(NAME still_review_setter_symbol_contracts
                COMMAND "${CMAKE_COMMAND}" "-DDUMPBIN=${A0_DUMPBIN_EXECUTABLE}"
                    "-DPRODUCT_LIBRARIES=$<TARGET_FILE:a0_m2_still_review>|$<TARGET_FILE:a0_m2_review_io>|$<TARGET_FILE:a0_m2_still_review_folder_reserve>|$<TARGET_FILE:a0_m2_still_review_folder_existing>"
                    "-DTEST_HOOK_LIBRARY=$<TARGET_FILE:a0_m2_still_review_test_hooks>"
                    -P "${CMAKE_SOURCE_DIR}/tests/still_review_symbol_tests.cmake")
            set_tests_properties(still_review_setter_symbol_contracts PROPERTIES TIMEOUT 120)
        endif()
        add_executable(a0_still_review_tests tests/still_review_tests.cpp)
        target_link_libraries(a0_still_review_tests PRIVATE a0_m2_offline_stitcher a0_m2_fixed_composite a0_phase0_core ole32 windowscodecs a0_m2_fixed_composite_condition_writer a0_m2_still_review_folder_reserve)
        target_compile_definitions(a0_still_review_tests PRIVATE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_still_review_tests PRIVATE /utf-8)
        endif()
        add_test(NAME still_review_contracts COMMAND a0_still_review_tests)
        set_tests_properties(still_review_contracts PROPERTIES TIMEOUT 1500)
        # The JPEG path of the lens-aware fixed composite (#405 W4): v2 condition + profile, the real tile estimator,
        # the v7 report. Full-size synthetic frames, no camera.
        add_executable(a0_still_review_lens_tests tests/still_review_lens_tests.cpp)
        target_include_directories(a0_still_review_lens_tests PRIVATE src/phase0/include)
        target_link_libraries(a0_still_review_lens_tests PRIVATE a0_m2_offline_stitcher a0_m2_fixed_composite a0_m2_fixed_composite_v2 ole32 windowscodecs a0_m2_fixed_composite_condition_writer a0_live_view_map_nominal a0_m2_still_review_folder_reserve)
        target_compile_definitions(a0_still_review_lens_tests PRIVATE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_still_review_lens_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()
        # The second argument opens the v7 report it wrote in the inspector (--smoke), so the inspector is built first.
        add_dependencies(a0_still_review_lens_tests A0CameraStitcher.StillReview)
        add_test(NAME still_review_lens_contracts COMMAND a0_still_review_lens_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2" $<TARGET_FILE:A0CameraStitcher.StillReview>)
        set_tests_properties(still_review_lens_contracts PROPERTIES TIMEOUT 3000)
        # The JPEG path of the registered fixed composite (#417 J8): a condition v3 revision and its profile, the capture
        # registration (estimate, layer 2, level, composite, gate), the v8 report. Full-size synthetic frames, no camera, no window. The
        # result screen's preview of a remake is held to the raster the remake encodes, which the writer's raster hook gives (test hooks).
        add_executable(a0_still_review_registration_tests tests/still_review_registration_tests.cpp)
        target_link_libraries(a0_still_review_registration_tests PRIVATE a0_m2_offline_stitcher a0_m2_fixed_composite a0_m2_fixed_composite_v2 a0_m2_capture_registration a0_m2_rig_profile_v2 ole32 windowscodecs a0_m2_fixed_composite_condition_writer a0_m2_still_review_folder_reserve a0_m2_still_review_test_hooks)
        target_compile_definitions(a0_still_review_registration_tests PRIVATE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_still_review_registration_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()
        add_test(NAME still_review_registration_contracts COMMAND a0_still_review_registration_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
        set_tests_properties(still_review_registration_contracts PROPERTIES TIMEOUT 3000)
        # The report v14 of a composite whose arrangement is not today's (#463): written and read back, the picture follows the sides,
        # the inputs stay in alias order, and a v14 that does not fit its inputs is refused. Full-size synthetic frames, no camera.
        add_executable(a0_rig_layout_review_tests tests/rig_layout_review_tests.cpp)
        target_link_libraries(a0_rig_layout_review_tests PRIVATE a0_m2_offline_stitcher a0_m2_fixed_composite a0_m2_fixed_composite_v2 a0_m2_capture_registration a0_m2_rig_profile_v2 ole32 windowscodecs a0_m2_fixed_composite_condition_writer a0_m2_still_review_folder_reserve)
        target_compile_definitions(a0_rig_layout_review_tests PRIVATE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_rig_layout_review_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()
        add_test(NAME rig_layout_review_contracts COMMAND a0_rig_layout_review_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
        set_tests_properties(rig_layout_review_contracts PROPERTIES TIMEOUT 3000)
        # The mat path of the recalibration job with the bodies swapped (#463): what is stored is keyed by the body's alias, and the
        # confirmation stops when the arrangement is no longer the candidate's. Synthetic frames, a temporary settings folder, no camera.
        add_executable(a0_rig_layout_job_tests tests/rig_layout_job_tests.cpp)
        target_include_directories(a0_rig_layout_job_tests PRIVATE src/phase0/include src/common/include)
        target_link_libraries(a0_rig_layout_job_tests PRIVATE a0_m2_offline_stitcher a0_m2_fixed_composite a0_m2_fixed_composite_v2 a0_m2_capture_registration
            a0_m2_rig_profile_v2 a0_m2_fixed_composite_recalibration ole32 windowscodecs a0_m2_fixed_composite_condition_writer a0_m2_still_review_folder_reserve)
        target_compile_definitions(a0_rig_layout_job_tests PRIVATE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_rig_layout_job_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        endif()
        add_test(NAME rig_layout_job_contracts COMMAND a0_rig_layout_job_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
        set_tests_properties(rig_layout_job_contracts PROPERTIES TIMEOUT 900)
        # The pair capture's composite with a condition v3 and what is said after the shot (#417 J8w): the revision in force, the
        # registered composite through the function SavePairReview calls, a short window that drops stages, the sentences and log
        # lines made from a real report. Full-size synthetic frames, no camera, no window.
        add_executable(a0_pair_review_registration_tests tests/pair_review_registration_tests.cpp)
        target_include_directories(a0_pair_review_registration_tests PRIVATE src/phase0/include)
        target_link_libraries(a0_pair_review_registration_tests PRIVATE a0_m2_offline_stitcher a0_m2_fixed_composite a0_m2_fixed_composite_v2 a0_m2_capture_registration a0_m2_rig_profile_v2 ole32 windowscodecs a0_m2_fixed_composite_condition_writer a0_live_view_map_nominal a0_m2_still_review_folder_reserve a0_m2_still_review_test_hooks)
        target_compile_definitions(a0_pair_review_registration_tests PRIVATE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_pair_review_registration_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()
        add_test(NAME pair_review_registration_contracts COMMAND a0_pair_review_registration_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
        # The contract sets a short window on a clock (45 s and 70 s) and expects the stages that the time holds to run: it must run alone. With
        # another heavy check beside it a composite takes longer, the plan finds no time for the gate and the expectation of the late checks fails.
        set_tests_properties(pair_review_registration_contracts PROPERTIES TIMEOUT 3000 RUN_SERIAL TRUE)
        # The cheap check of a hand step of the confirmed position and the one a capture makes on the same mapping (#437 stage 2): both are
        # CheckRegisteredMappingCover, and near the edges of the output, on mappings that pass and mappings that fail, they answer alike and as the
        # check made before on full-size blank frames did. No camera, no window.
        add_executable(a0_confirmed_position_cover_tests tests/confirmed_position_cover_tests.cpp)
        target_include_directories(a0_confirmed_position_cover_tests PRIVATE src/phase0/include src/common/include)
        target_link_libraries(a0_confirmed_position_cover_tests PRIVATE a0_m2_offline_stitcher a0_m2_fixed_composite a0_m2_fixed_composite_v2 a0_m2_capture_registration a0_m2_confirmed_position a0_m2_rig_profile_v2 ole32 windowscodecs a0_m2_still_review_folder_reserve)
        target_compile_definitions(a0_confirmed_position_cover_tests PRIVATE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_confirmed_position_cover_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()
        add_test(NAME pair_review_cover_check_contracts COMMAND a0_confirmed_position_cover_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
        set_tests_properties(pair_review_cover_check_contracts PROPERTIES TIMEOUT 1800)
        # The hand steps of the live C without a window (live_hand_lane.hpp): the window's code as it was before the move, written out again and run beside the lane
        # through scripts of presses, ticks, bakes, draws, captures, drains, stops and passes of time; the situations of the design one by one; the judgement of the
        # serial of the picture that a press was made on; the checks the runtime is given; and the header read as a file (no word of an Agent's check, no #if, no
        # window word). No camera, no window.
        add_executable(a0_live_hand_lane_tests tests/live_hand_lane_tests.cpp)
        target_include_directories(a0_live_hand_lane_tests PRIVATE src/phase0/include src/common/include)
        target_link_libraries(a0_live_hand_lane_tests PRIVATE a0_m2_offline_stitcher a0_m2_fixed_composite a0_m2_fixed_composite_v2 a0_m2_capture_registration a0_m2_confirmed_position a0_m2_rig_profile_v2 a0_m2_seam_blend a0_m2_content_registration a0_m2_registration_pose a0_m2_render ole32 windowscodecs a0_live_view_map_nominal)
        target_compile_definitions(a0_live_hand_lane_tests PRIVATE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_live_hand_lane_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()
        add_test(NAME live_hand_lane_contracts COMMAND a0_live_hand_lane_tests "${CMAKE_SOURCE_DIR}")
        set_tests_properties(live_hand_lane_contracts PROPERTIES TIMEOUT 1800)
        # The seam's top, middle and bottom at native size (#418 stage 0): the row and column decisions, the crops against
        # the composite's pixels, the PNG record, and the inspector (--export-seam-crops, --seam-crops-smoke). No camera.
        add_executable(a0_seam_crops_tests tests/seam_crops_tests.cpp)
        target_include_directories(a0_seam_crops_tests PRIVATE src/phase0/include)
        target_link_libraries(a0_seam_crops_tests PRIVATE a0_m2_offline_stitcher a0_m2_fixed_composite a0_m2_fixed_composite_v2 a0_m2_capture_registration a0_m2_rig_profile_v2 a0_phase0_core ole32 windowscodecs a0_m2_fixed_composite_condition_writer a0_m2_still_review_folder_reserve psapi)
        target_compile_definitions(a0_seam_crops_tests PRIVATE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_seam_crops_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()
        add_dependencies(a0_seam_crops_tests A0CameraStitcher.StillReview)
        # The seam view is made once in shared C++ and every window only shows it (#418): read from the sources, runs nothing.
        add_test(NAME seam_view_source_contracts
            COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/seam_view_source_tests.cmake")
        set_tests_properties(seam_view_source_contracts PROPERTIES TIMEOUT 120)
        # Argument 1 is the StillReview executable, 2 the shared rig profile v2 fixture folder: with it the test writes registered
        # (report v8) reviews with the real writer and opens them in the window and in the export (#418).
        add_test(NAME seam_crops_contracts COMMAND a0_seam_crops_tests $<TARGET_FILE:A0CameraStitcher.StillReview> "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
        set_tests_properties(seam_crops_contracts PROPERTIES TIMEOUT 1500)
        # The window of a registered report (v8, v9) on a narrow, tall screen, and the window that opens with the seam crops: the same
        # executable, run with the third argument "open", does only that section.
        add_test(NAME still_review_open_contracts COMMAND a0_seam_crops_tests $<TARGET_FILE:A0CameraStitcher.StillReview> "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2" open)
        set_tests_properties(still_review_open_contracts PROPERTIES TIMEOUT 900)
        # The arguments of the inspector, read and written (still_review_launch.hpp): a window for a person and a test run are told apart by the
        # flags, never by the number of arguments; the command line a caller writes reads back as the same paths. Pure: no window, no file.
        add_executable(a0_still_review_launch_tests tests/still_review_launch_tests.cpp)
        target_include_directories(a0_still_review_launch_tests PRIVATE src/phase0/include)
        target_link_libraries(a0_still_review_launch_tests PRIVATE shell32)
        target_compile_definitions(a0_still_review_launch_tests PRIVATE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_still_review_launch_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()
        add_test(NAME still_review_launch_contracts COMMAND a0_still_review_launch_tests)
        set_tests_properties(still_review_launch_contracts PROPERTIES TIMEOUT 120)
        # The command line of StillReview that makes and revises the fixed composite condition v3 (#417 SRV): the argument reader, the report,
        # the progress notice and the real executable on temporary folders; the third argument is the policy file template of docs/examples.
        # Camera and window free.
        add_executable(a0_still_review_condition_v3_tests tests/still_review_condition_v3_tests.cpp)
        target_include_directories(a0_still_review_condition_v3_tests PRIVATE src/phase0/include src/common/include)
        target_link_libraries(a0_still_review_condition_v3_tests PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite_condition_writer)
        target_compile_definitions(a0_still_review_condition_v3_tests PRIVATE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_still_review_condition_v3_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        endif()
        add_dependencies(a0_still_review_condition_v3_tests A0CameraStitcher.StillReview)
        add_test(NAME still_review_condition_v3_contracts COMMAND a0_still_review_condition_v3_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2"
            $<TARGET_FILE:A0CameraStitcher.StillReview> "${CMAKE_SOURCE_DIR}/docs/examples/wpd-registration-policy.example.json")
        set_tests_properties(still_review_condition_v3_contracts PROPERTIES TIMEOUT 1200)
        # Recalibration of camera B from one pair (#434): the development command line of StillReview (--recalibrate-from-pair) and, in the
        # preview, the button. OFF by default: with it OFF neither has an entrance (the sources are not compiled in and the library is not linked).
        option(A0_BUILD_WPD_RECALIBRATION "Build the recalibration of camera B from one pair into StillReview and the development preview (#434)" OFF)
        # The recalibration of camera B from one pair (#434 lane B): the words (sentences for every reason, the numbers of the result screen, the
        # directions of the drawing), and the job and its confirmation with a stand-in for the computation (settings folder untouched by the job,
        # what a confirmation writes and in what order, the unchecked calibration and its acknowledgement, the command line). Camera and window free.
        # The third argument says whether StillReview was built with A0_BUILD_WPD_RECALIBRATION (on) or not (off).
        add_executable(a0_recalibration_text_tests tests/recalibration_text_tests.cpp)
        target_include_directories(a0_recalibration_text_tests PRIVATE src/phase0/include src/common/include)
        target_link_libraries(a0_recalibration_text_tests PRIVATE a0_m2_capture_registration a0_m2_fixed_composite_recalibration)
        if(MSVC)
            target_compile_options(a0_recalibration_text_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        endif()
        add_test(NAME recalibration_text_contracts COMMAND a0_recalibration_text_tests)
        set_tests_properties(recalibration_text_contracts PROPERTIES TIMEOUT 120)
        add_executable(a0_recalibration_job_tests tests/recalibration_job_tests.cpp)
        target_include_directories(a0_recalibration_job_tests PRIVATE src/phase0/include src/common/include)
        target_link_libraries(a0_recalibration_job_tests PRIVATE a0_m2_offline_stitcher a0_m2_fixed_composite a0_m2_fixed_composite_v2 a0_m2_capture_registration
            a0_m2_rig_profile_v2 a0_m2_fixed_composite_recalibration ole32 windowscodecs a0_m2_fixed_composite_condition_writer a0_m2_still_review_folder_reserve)
        target_compile_definitions(a0_recalibration_job_tests PRIVATE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_recalibration_job_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        endif()
        add_dependencies(a0_recalibration_job_tests A0CameraStitcher.StillReview)
        if(A0_BUILD_WPD_RECALIBRATION)
            set(a0_recalibration_cli_mode on)
        else()
            set(a0_recalibration_cli_mode off)
        endif()
        add_test(NAME recalibration_job_contracts COMMAND a0_recalibration_job_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2"
            $<TARGET_FILE:A0CameraStitcher.StillReview> ${a0_recalibration_cli_mode})
        set_tests_properties(recalibration_job_contracts PROPERTIES TIMEOUT 900)
        # The job core with a record sink of its own (recalibration_job_core.hpp): the same executable in its own mode, so that it is listed apart from the
        # job of the window. Its source check reads the core and the seam crop encoder and runs nothing.
        add_test(NAME recalibration_job_core_contracts COMMAND a0_recalibration_job_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2"
            $<TARGET_FILE:A0CameraStitcher.StillReview> ${a0_recalibration_cli_mode} core)
        set_tests_properties(recalibration_job_core_contracts PROPERTIES TIMEOUT 600)
        add_test(NAME recalibration_job_core_source_contracts
            COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/recalibration_job_core_source_tests.cmake")
        set_tests_properties(recalibration_job_core_source_contracts PROPERTIES TIMEOUT 60)
        # The confirmation core with a sink of its own (recalibration_confirm_core.hpp), the mark of the calibration (recalibration_mark.hpp) and its one
        # reader (recalibration_mark_reader.hpp): again the same executable in its own mode. Its source check reads the three headers and runs nothing.
        add_test(NAME recalibration_confirm_core_contracts COMMAND a0_recalibration_job_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2"
            $<TARGET_FILE:A0CameraStitcher.StillReview> ${a0_recalibration_cli_mode} confirm)
        set_tests_properties(recalibration_confirm_core_contracts PROPERTIES TIMEOUT 600)
        add_test(NAME recalibration_confirm_core_source_contracts
            COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/recalibration_confirm_core_source_tests.cmake")
        set_tests_properties(recalibration_confirm_core_source_contracts PROPERTIES TIMEOUT 60)
        # The placement of the two cameras in the calibration (#463): the job and the confirmation with a camera on the other side, the start from
        # the provisional condition, the refusal of the path of one pair, and the report v14. Made-up data and temporary settings folders only.
        # The path of the mat after a quarter turn reads drawn full-size mats with the real grid reading (a0_recalibration_grid_reading; the target
        # is named in A0_GRID_SHEET_TILT_ALLOWED_USERS), so the test runs longer than the other calibration tests.
        add_executable(a0_recalibration_rig_layout_tests tests/recalibration_rig_layout_tests.cpp)
        target_include_directories(a0_recalibration_rig_layout_tests PRIVATE src/phase0/include src/common/include)
        target_link_libraries(a0_recalibration_rig_layout_tests PRIVATE a0_m2_offline_stitcher a0_m2_fixed_composite a0_m2_fixed_composite_v2 a0_m2_capture_registration
            a0_m2_rig_profile_v2 a0_m2_fixed_composite_recalibration ole32 windowscodecs a0_m2_fixed_composite_condition_writer a0_m2_still_review_folder_reserve
            a0_recalibration_grid_reading a0_m2_seam_blend a0_m2_registration_pose a0_m2_render a0_live_view_map_nominal)
        target_compile_definitions(a0_recalibration_rig_layout_tests PRIVATE NOMINMAX)
        if(MSVC)
            target_compile_options(a0_recalibration_rig_layout_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        endif()
        add_test(NAME recalibration_rig_layout_contracts COMMAND a0_recalibration_rig_layout_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
        # The whole path runs on every placement, and since #470 the range is decided anew in each of them (more runs of the path): about 30 minutes.
        set_tests_properties(recalibration_rig_layout_contracts PROPERTIES TIMEOUT 3000)
        # The words of the calibration window for the layout (#463, recalibration_text.hpp). Header only on top of the shared libraries.
        add_executable(a0_rig_layout_text_tests tests/rig_layout_text_tests.cpp)
        target_include_directories(a0_rig_layout_text_tests PRIVATE src/phase0/include src/common/include)
        target_link_libraries(a0_rig_layout_text_tests PRIVATE a0_m2_capture_registration a0_m2_fixed_composite_recalibration)
        if(MSVC)
            target_compile_options(a0_rig_layout_text_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        endif()
        add_test(NAME rig_layout_text_contracts COMMAND a0_rig_layout_text_tests)
        set_tests_properties(rig_layout_text_contracts PROPERTIES TIMEOUT 120)
        add_test(NAME rig_layout_source_contracts
            COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/rig_layout_source_tests.cmake")
        set_tests_properties(rig_layout_source_contracts PROPERTIES TIMEOUT 60)
        # The diagnostic file of the camera agent: one shape and head check at both entrances, no removal of any kind, a count of its own
        # files before it makes a new one, nothing a capture line names reaches it. Reads the sources and runs nothing.
        add_test(NAME agent_diagnostics_source_contracts
            COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/agent_diagnostics_source_tests.cmake")
        set_tests_properties(agent_diagnostics_source_contracts PROPERTIES TIMEOUT 60)
        # The window's side of the mark of the calibration in force (the shared reader, the shared words, no memory of a press) and of the decided pair
        # (composed through the window's one function). Reads the sources and runs nothing.
        add_test(NAME recalibration_window_mark_source_contracts
            COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/recalibration_window_mark_source_tests.cmake")
        set_tests_properties(recalibration_window_mark_source_contracts PROPERTIES TIMEOUT 60)

        # The flow of the recalibration (recalibration_flow.hpp), called directly: the stages, the choices, the order of refusals against the index of the v4
        # fixtures, every move with its serials and effects, and a read of the header's text for the words of a window, a camera, a file and a clock.
        # Camera, window and file free (the index and the header are read).
        add_executable(a0_recalibration_flow_tests tests/recalibration_flow_tests.cpp)
        target_include_directories(a0_recalibration_flow_tests PRIVATE src/phase0/include src/common/include)
        target_link_libraries(a0_recalibration_flow_tests PRIVATE a0_m2_capture_registration a0_m2_fixed_composite_recalibration)
        if(MSVC)
            target_compile_options(a0_recalibration_flow_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        endif()
        add_test(NAME recalibration_flow_contracts COMMAND a0_recalibration_flow_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/wpd-camera-agent-v3" "${CMAKE_SOURCE_DIR}")
        set_tests_properties(recalibration_flow_contracts PROPERTIES TIMEOUT 60)
        add_executable(a0_review_viewport_tests tests/review_viewport_tests.cpp)
        target_include_directories(a0_review_viewport_tests PRIVATE src/m2/include)
        target_link_libraries(a0_review_viewport_tests PRIVATE a0_m2_render)
        add_test(NAME review_viewport_contracts COMMAND a0_review_viewport_tests)
        add_executable(a0_review_alignment_tests tests/review_alignment_tests.cpp)
        target_include_directories(a0_review_alignment_tests PRIVATE src/m2/include)
        target_link_libraries(a0_review_alignment_tests PRIVATE a0_m2_render)
        add_test(NAME review_alignment_contracts COMMAND a0_review_alignment_tests)
        add_executable(A0CameraStitcher.StillReview src/phase0/experimental/still_review_main.cpp)
        target_include_directories(A0CameraStitcher.StillReview PRIVATE src/phase0/include)
        target_link_libraries(A0CameraStitcher.StillReview PRIVATE a0_m2_offline_stitcher a0_m2_fixed_composite a0_m2_fixed_composite_v2 user32 gdi32 windowscodecs ole32 comdlg32 a0_m2_fixed_composite_condition_writer a0_m2_still_review_folder_reserve)
        target_compile_definitions(A0CameraStitcher.StillReview PRIVATE UNICODE _UNICODE NOMINMAX)
        if(A0_BUILD_WPD_RECALIBRATION)
            target_link_libraries(A0CameraStitcher.StillReview PRIVATE a0_m2_fixed_composite_recalibration a0_recalibration_grid_reading)
            target_compile_definitions(A0CameraStitcher.StillReview PRIVATE A0_ENABLE_WPD_RECALIBRATION=1)
        endif()
        if(A0_BUILD_STITCH_EVAL)
            add_dependencies(m2_stitch_eval_contracts A0CameraStitcher.StillReview)
            add_test(NAME saved_review_evaluation_contracts COMMAND m2_stitch_eval_contracts
                "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2"
                $<TARGET_FILE:A0CameraStitcher.StitchEval> $<TARGET_FILE:A0CameraStitcher.M2Adapter>
                "${CMAKE_BINARY_DIR}" --review-evaluation-only $<TARGET_FILE:A0CameraStitcher.StillReview>
                "${CMAKE_SOURCE_DIR}/scripts/Invoke-StillPairCorrection.ps1" "${A0_STITCH_CORRECTION_PWSH_EXECUTABLE}")
            set_tests_properties(saved_review_evaluation_contracts PROPERTIES TIMEOUT 300)
        endif()
        a0_defer_to_end_of_configure(a0_assert_no_link_dependency A0CameraStitcher.StillReview
            FORBIDDEN_LIBRARIES a0_phase0_core a0_wpd_live_view_transfer portabledeviceguids
            FORBIDDEN_SOURCES "/wpd_.*\\.cpp$" "/nikon_.*\\.cpp$")
        if(MSVC)
            target_compile_options(A0CameraStitcher.StillReview PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()
        add_executable(A0CameraStitcher.WpdDualPreview src/phase0/experimental/wpd_dual_preview_main.cpp)
        add_dependencies(A0CameraStitcher.WpdDualPreview A0CameraStitcher.StillReview)
        # The libraries the preview's main links; the test binary of the confirmation screen uses the same list, so a library
        # added to the preview is added to both here.
        set(a0_wpd_dual_preview_link_libraries a0_phase0_core a0_wpd_live_view_transfer a0_m2_render a0_m2_overlap_estimation a0_m2_offline_stitcher a0_m2_fixed_composite a0_m2_fixed_composite_v2 a0_m2_fixed_composite_condition_writer a0_m2_content_registration a0_m2_confirmed_position a0_m2_grid_sheet_tilt user32 gdi32 windowscodecs ole32 PortableDeviceGuids a0_m2_still_review_folder_reserve a0_m2_still_review_test_hooks a0_phase0_record_store_system_root)
        target_link_libraries(A0CameraStitcher.WpdDualPreview PRIVATE ${a0_wpd_dual_preview_link_libraries})
        a0_defer_to_end_of_configure(a0_assert_no_link_dependency A0CameraStitcher.WpdDualPreview
            FORBIDDEN_LIBRARIES a0_phase0_record_store_test_root)
        # The window is the one program that reads the values of a body (S): the generated header of the measured folder.
        target_link_libraries(A0CameraStitcher.WpdDualPreview PRIVATE a0_live_view_map_measured)
        target_compile_definitions(A0CameraStitcher.WpdDualPreview PRIVATE UNICODE _UNICODE NOMINMAX)
        add_test(NAME preview_level_ui_contracts COMMAND A0CameraStitcher.WpdDualPreview --level-ui-smoke)
        set_tests_properties(preview_level_ui_contracts PROPERTIES TIMEOUT 15)
        # The tilt against the mat from saved JPEG originals (#440): full-size pictures of a grid sheet drawn by the test generator
        # are read through the preview's own file reading and measured to the camera's record (slow: the pictures are drawn).
        add_test(NAME mat_tilt_jpeg_agreement COMMAND A0CameraStitcher.WpdDualPreview --mat-tilt-jpeg-smoke)
        set_tests_properties(mat_tilt_jpeg_agreement PROPERTIES TIMEOUT 900 LABELS slow)
        # AF frame display (#426): the body's frame over each picture, on synthetic cameras and our own bitmap.
        add_test(NAME preview_af_point_ui_contracts COMMAND A0CameraStitcher.WpdDualPreview --af-point-ui-smoke)
        set_tests_properties(preview_af_point_ui_contracts PROPERTIES TIMEOUT 30)
        add_test(NAME preview_lifecycle_ui_contracts COMMAND A0CameraStitcher.WpdDualPreview --lifecycle-ui-smoke)
        set_tests_properties(preview_lifecycle_ui_contracts PROPERTIES TIMEOUT 15)
        # C drawn with the fixed composite condition (#401): the real merge worker, Paint, position buttons and
        # seam checkbox on synthetic frames and an in-memory condition. No camera, no settings file.
        add_test(NAME preview_fixed_c_ui_contracts COMMAND A0CameraStitcher.WpdDualPreview --fixed-c-ui-smoke)
        set_tests_properties(preview_fixed_c_ui_contracts PROPERTIES TIMEOUT 60)
        # The registered live C (condition v3, #417 LC): the worker of the live registration beside the merge worker, the plan swap, the two
        # rows above the picture, with a scripted estimator and an in-memory condition. No camera, no settings file.
        add_test(NAME preview_live_c_ui_contracts COMMAND A0CameraStitcher.WpdDualPreview --live-c-ui-smoke)
        set_tests_properties(preview_live_c_ui_contracts PROPERTIES TIMEOUT 180)
        # Read-only settings table (#416 stage A): the real window procedure with a synthetic backend.
        add_test(NAME preview_settings_ui_contracts COMMAND A0CameraStitcher.WpdDualPreview --settings-ui-smoke)
        set_tests_properties(preview_settings_ui_contracts PROPERTIES TIMEOUT 60)
        # The pair capture's saving path with the conditions of a setup (#417 J8w): the real SavePairReview and the status row on a
        # synthetic pair and temporary folders. A condition v3, a damaged chain, a v2 file with a revision, v2 alone, none, the other mounting.
        add_test(NAME preview_pair_v3_ui_contracts COMMAND A0CameraStitcher.WpdDualPreview --pair-v3-ui-smoke "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
        set_tests_properties(preview_pair_v3_ui_contracts PROPERTIES TIMEOUT 1800)
        # Camera settings write (#416 stage B, ADR-0038). OFF by default and separate from the preview option: only with
        # it ON may the preview include the write path (its entry, src/phase0/experimental/wpd_settings_write_preview_entry.hpp,
        # refuses to compile otherwise; preview_settings_write_entry_source_contracts keeps every other preview file from including
        # the shared parts), so an OFF build carries neither the write channel nor a copy button. Keep it OFF in any build used on the real bodies until
        # the AGENTS.md exception is in place.
        option(A0_BUILD_WPD_SETTINGS_WRITE "Build the camera settings write path into the development preview (#416 stage B)" OFF)
        if(A0_BUILD_WPD_SETTINGS_WRITE)
            message(WARNING "A0_BUILD_WPD_SETTINGS_WRITE=ON: the development preview carries the camera settings write path "
                "(#416 stage B, ADR-0038; its window title and first log line say so). The fixed product table enables a few CAM-B rows (see kD810ProductWriteTable), "
                "so it can write only those settings, after a confirmation on the screen. Keep this OFF in any build used on the real bodies until "
                "the AGENTS.md exception is in place.")
            target_compile_definitions(A0CameraStitcher.WpdDualPreview PRIVATE A0_ENABLE_WPD_SETTINGS_WRITE=1)
            target_link_libraries(A0CameraStitcher.WpdDualPreview PRIVATE shell32)
            # The screen of the write with the product table and a temporary record folder; opens no camera.
            add_test(NAME preview_settings_write_ui_contracts COMMAND A0CameraStitcher.WpdDualPreview --settings-write-ui-smoke)
            set_tests_properties(preview_settings_write_ui_contracts PROPERTIES TIMEOUT 60)
            # The confirmation screen (#416): the preview's own window code with the controller that takes a table, so that a
            # confirmation can be put up and drawn (the product table enables one row only and the product build has no such
            # controller). A0_SETTINGS_WRITE_TEST_TABLES makes its main read the tests' access (tests/d810_settings_write_test_access.hpp),
            # the one way to such a controller. A test binary only: its main runs --settings-write-confirm-smoke and nothing else (it opens no
            # camera, no lease), it is not installed, and it exists only in a build with the option ON.
            add_executable(a0_preview_settings_write_confirm_tests src/phase0/experimental/wpd_dual_preview_main.cpp)
            target_link_libraries(a0_preview_settings_write_confirm_tests PRIVATE ${a0_wpd_dual_preview_link_libraries} shell32 a0_live_view_map_nominal)
            a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_preview_settings_write_confirm_tests
                FORBIDDEN_LIBRARIES a0_phase0_record_store_test_root)
            target_compile_definitions(a0_preview_settings_write_confirm_tests PRIVATE UNICODE _UNICODE NOMINMAX A0_ENABLE_WPD_SETTINGS_WRITE=1 A0_SETTINGS_WRITE_TEST_TABLES=1)
            if(MSVC)
                target_compile_options(a0_preview_settings_write_confirm_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
            endif()
            add_test(NAME preview_settings_write_confirm_contracts COMMAND a0_preview_settings_write_confirm_tests --settings-write-confirm-smoke)
            set_tests_properties(preview_settings_write_confirm_contracts PROPERTIES TIMEOUT 60)
            # The settings panel (#416, ADR-0041): its drop-downs, picks and buttons in the window's own code, with a table of the test's own.
            add_test(NAME preview_settings_write_chosen_contracts COMMAND a0_preview_settings_write_confirm_tests --settings-write-chosen-smoke)
            set_tests_properties(preview_settings_write_chosen_contracts PROPERTIES TIMEOUT 60)
            # The AF frame (#426) while the settings panel is up: no picture is selectable and no frame is drawn over the panel.
            add_test(NAME preview_af_point_panel_contracts COMMAND a0_preview_settings_write_confirm_tests --af-point-panel-smoke)
            set_tests_properties(preview_af_point_panel_contracts PROPERTIES TIMEOUT 60)
            # The test binary carries its own entries (the preview itself must not: see preview_settings_write_binary_contracts).
            add_test(NAME preview_settings_write_test_binary_contracts
                COMMAND "${CMAKE_COMMAND}" "-DBINARY=$<TARGET_FILE:a0_preview_settings_write_confirm_tests>" "-DEXPECT=present" "-DTEST_STRINGS=present"
                    -P "${CMAKE_SOURCE_DIR}/tests/settings_write_binary_tests.cmake")
            set_tests_properties(preview_settings_write_test_binary_contracts PROPERTIES TIMEOUT 30)
            # The one-shot capture reaches the shutter only through RunCaptureOnce (a call that skips it is not seen by the smokes).
            add_test(NAME preview_settings_write_capture_once_source_contracts
                COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${CMAKE_SOURCE_DIR}/src/phase0/experimental/wpd_dual_preview_ui.hpp"
                    -P "${CMAKE_SOURCE_DIR}/tests/settings_write_capture_once_source_tests.cmake")
            set_tests_properties(preview_settings_write_capture_once_source_contracts PROPERTIES TIMEOUT 30)
            set(a0_settings_write_binary_expect present)
        else()
            set(a0_settings_write_binary_expect absent)
        endif()
        add_test(NAME preview_settings_write_binary_contracts
            COMMAND "${CMAKE_COMMAND}" "-DBINARY=$<TARGET_FILE:A0CameraStitcher.WpdDualPreview>" "-DEXPECT=${a0_settings_write_binary_expect}"
                -P "${CMAKE_SOURCE_DIR}/tests/settings_write_binary_tests.cmake")
        set_tests_properties(preview_settings_write_binary_contracts PROPERTIES TIMEOUT 30)
        # The shared parts of the write path have no #if and no #error (the camera agent reads them); the guard stands in the
        # preview's entry. In both settings of the option, the preview reads those parts through that entry alone, inside the
        # A0_ENABLE_WPD_SETTINGS_WRITE branch, and no source of the repository defines the tests' access. Reads the files only.
        add_test(NAME preview_settings_write_entry_source_contracts
            COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/preview_settings_write_entry_source_tests.cmake")
        set_tests_properties(preview_settings_write_entry_source_contracts PROPERTIES TIMEOUT 60)
        # The calibration button (#434): the option A0_BUILD_WPD_RECALIBRATION is declared above, beside StillReview. With it ON the preview carries
        # the button, its screens and a camera-free smoke of them (the job's computation replaced by a stand-in that returns at once); with it
        # OFF the preview carries none of that, and the binary check below looks for it in the file.
        if(A0_BUILD_WPD_RECALIBRATION)
            # The settings write screen sets a minimum window width that the calibration screen's checks at a narrower width cannot meet
            # (the calibration smoke fails at its first width check), so the two are not built together until that is settled.
            if(A0_BUILD_WPD_SETTINGS_WRITE)
                message(FATAL_ERROR "A0_BUILD_WPD_RECALIBRATION and A0_BUILD_WPD_SETTINGS_WRITE must not both be ON: the settings write screen "
                    "keeps the window wider than the width the calibration screen is checked at.")
            endif()
            target_link_libraries(A0CameraStitcher.WpdDualPreview PRIVATE a0_m2_fixed_composite_recalibration a0_recalibration_grid_reading a0_m2_capture_registration a0_m2_rig_profile_v2)
            target_compile_definitions(A0CameraStitcher.WpdDualPreview PRIVATE A0_ENABLE_WPD_RECALIBRATION=1)
            add_test(NAME preview_recalibration_ui_contracts COMMAND A0CameraStitcher.WpdDualPreview --recalibration-ui-smoke "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
            set_tests_properties(preview_recalibration_ui_contracts PROPERTIES TIMEOUT 600)
            set(a0_recalibration_binary_expect present)
        else()
            set(a0_recalibration_binary_expect absent)
        endif()
        add_test(NAME preview_recalibration_binary_contracts
            COMMAND "${CMAKE_COMMAND}" "-DBINARY=$<TARGET_FILE:A0CameraStitcher.WpdDualPreview>" "-DEXPECT=${a0_recalibration_binary_expect}"
                -P "${CMAKE_SOURCE_DIR}/tests/recalibration_binary_tests.cmake")
        set_tests_properties(preview_recalibration_binary_contracts PROPERTIES TIMEOUT 60)
        # Live-open capture probe (#426 stage 4, ADR-0044 stage P). OFF by default and separate from every other option: only with
        # it ON does the preview include the probe headers (they refuse to compile otherwise), so an OFF build carries neither the
        # probe's gate nor its button nor its smoke entry. Build it in its own folder (for example build-probe-on), never in
        # build/reference, and never together with A0_BUILD_WPD_SETTINGS_WRITE (that screen stops and restarts Live; the probe's
        # observation must not be mixed with it). Keep it OFF in any build used on the real bodies until the AGENTS.md item
        # for ADR-0044 is in place and the owner has approved the camera, the count (one) and the stop conditions.
        option(A0_BUILD_WPD_LIVE_CAPTURE_PROBE "Build the one-shot Live-open capture probe into the development preview (#426 stage 4, ADR-0044)" OFF)
        if(A0_BUILD_WPD_LIVE_CAPTURE_PROBE)
            if(A0_BUILD_WPD_SETTINGS_WRITE)
                message(FATAL_ERROR "A0_BUILD_WPD_LIVE_CAPTURE_PROBE and A0_BUILD_WPD_SETTINGS_WRITE must not both be ON: the settings screen "
                    "stops and restarts Live View, which would mix another cause into the probe's observation (ADR-0044).")
            endif()
            if(A0_BUILD_WPD_RECALIBRATION)
                message(FATAL_ERROR "A0_BUILD_WPD_LIVE_CAPTURE_PROBE and A0_BUILD_WPD_RECALIBRATION must not both be ON: the calibration "
                    "screen stops Live View and takes its own capture, which would mix another cause into the probe's observation (ADR-0044).")
            endif()
            # The probe never goes into the reference build folder (the AGENTS.md item for ADR-0044).
            # Compared in lower case (the file system ignores case) and as a path component, so build/Reference and
            # build/reference/<sub> are stopped as well, while build-probe-on and build/reference-x are not.
            file(TO_CMAKE_PATH "${CMAKE_BINARY_DIR}" a0_probe_binary_dir)
            string(TOLOWER "${a0_probe_binary_dir}" a0_probe_binary_dir)
            if(a0_probe_binary_dir MATCHES "(^|/)build/reference(/|$)")
                message(FATAL_ERROR "A0_BUILD_WPD_LIVE_CAPTURE_PROBE=ON must not be used in a build folder named build/reference "
                    "(${CMAKE_BINARY_DIR}). Configure the probe in its own folder, for example build-probe-on (ADR-0044).")
            endif()
            message(WARNING "A0_BUILD_WPD_LIVE_CAPTURE_PROBE=ON: this executable carries a probe that sends the shutter once with Live View open "
                "(#426 stage 4, ADR-0044; its window title and first log line say so). Do not use it on the real bodies until the owner's approval "
                "and the AGENTS.md item are in place.")
            target_compile_definitions(A0CameraStitcher.WpdDualPreview PRIVATE A0_ENABLE_WPD_LIVE_CAPTURE_PROBE=1)
            # The window side of the probe on synthetic cameras and a synthetic backend. Opens no camera, no lease.
            add_test(NAME preview_live_capture_probe_ui_contracts COMMAND A0CameraStitcher.WpdDualPreview --live-capture-probe-ui-smoke)
            set_tests_properties(preview_live_capture_probe_ui_contracts PROPERTIES TIMEOUT 60)
            set(a0_live_capture_probe_binary_expect present)
        else()
            set(a0_live_capture_probe_binary_expect absent)
        endif()
        add_test(NAME preview_live_capture_probe_binary_contracts
            COMMAND "${CMAKE_COMMAND}" "-DBINARY=$<TARGET_FILE:A0CameraStitcher.WpdDualPreview>" "-DEXPECT=${a0_live_capture_probe_binary_expect}"
                -P "${CMAKE_SOURCE_DIR}/tests/live_capture_probe_binary_tests.cmake")
        set_tests_properties(preview_live_capture_probe_binary_contracts PROPERTIES TIMEOUT 60)
        # The one shutter reaches the transport only through ShutterOnce of the probe header, and the probe button is clicked
        # by a synthetic message only in the camera-free smoke (reads the sources; runs nothing).
        add_test(NAME preview_live_capture_probe_source_contracts
            COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/live_capture_probe_source_tests.cmake")
        set_tests_properties(preview_live_capture_probe_source_contracts PROPERTIES TIMEOUT 30)
        # S, the Live View-to-capture correspondence of each body (#309): the cache values and the generated header are in
        # cmake/a0_live_view_map.cmake (included above). This window links the measured folder's target; the log of the window carries a label of
        # eight hex digits (none without values, synthetic for the made-up values of the tests), never the values.
        # A tilt against the mat is marked old when the body says near horizontal (#440): the Live worker must call the one function
        # that does it, after the frame's level is stored (reads the source; runs nothing).
        add_test(NAME preview_mat_tilt_body_level_source_contracts
            COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${CMAKE_SOURCE_DIR}/src/phase0/experimental/wpd_dual_preview_camera.hpp"
                "-DCORE=${CMAKE_SOURCE_DIR}/src/phase0/include/a0/phase0/experimental/wpd_live_camera_core.hpp"
                -P "${CMAKE_SOURCE_DIR}/tests/mat_tilt_body_level_source_tests.cmake")
        set_tests_properties(preview_mat_tilt_body_level_source_contracts PROPERTIES TIMEOUT 30)
        # The presses and the button states of the session are in a header with no window, no way to send a command to a camera, no
        # environment variable and none of the preview's test replacements (reads the sources; runs nothing).
        add_test(NAME preview_session_source_contracts
            COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}/src/phase0/experimental"
                -P "${CMAKE_SOURCE_DIR}/tests/preview_session_source_tests.cmake")
        set_tests_properties(preview_session_source_contracts PROPERTIES TIMEOUT 30)
        # The common core of the Live worker has no send port of its own: Dispatch is final and hands the request to the derived camera's
        # Send, no hook has a default, and none of the development preview's own words are in it (reads the sources; runs nothing).
        add_test(NAME live_camera_core_source_contracts
            COMMAND "${CMAKE_COMMAND}"
                "-DCORE=${CMAKE_SOURCE_DIR}/src/phase0/include/a0/phase0/experimental/wpd_live_camera_core.hpp"
                "-DCAMERA=${CMAKE_SOURCE_DIR}/src/phase0/experimental/wpd_dual_preview_camera.hpp"
                -P "${CMAKE_SOURCE_DIR}/tests/live_camera_core_source_tests.cmake")
        set_tests_properties(live_camera_core_source_contracts PROPERTIES TIMEOUT 30)
        # Live View frame record of a pair capture (#309 stage 1a, ADR-0036 decision 1 items 2 and 4). OFF by default and separate from
        # every other option: only with it ON does the preview include the record header (it refuses to compile otherwise). When the pair
        # capture is pressed, the window copies the last decoded Live View frame it already holds for each body and, after both originals
        # are saved, writes two PNG files and one JSON record into that capture's private run folder. No camera command is added and no
        # Live View, capture, settings or calibration step changes. The frames are measurement data only: never an original, never an
        # input of the composite, the estimate, the position or a profile. It can be built together with A0_BUILD_WPD_RECALIBRATION (the
        # calibration's own pair is never recorded). Build it in its own folder, never in build/reference.
        option(A0_BUILD_WPD_LIVE_FRAME_RECORD "Build the Live View frame record of a pair capture into the development preview (#309 stage 1a)" OFF)
        if(A0_BUILD_WPD_LIVE_FRAME_RECORD)
            # Compared in lower case and as a path component, like the probe option above.
            file(TO_CMAKE_PATH "${CMAKE_BINARY_DIR}" a0_frame_record_binary_dir)
            string(TOLOWER "${a0_frame_record_binary_dir}" a0_frame_record_binary_dir)
            if(a0_frame_record_binary_dir MATCHES "(^|/)build/reference(/|$)")
                message(FATAL_ERROR "A0_BUILD_WPD_LIVE_FRAME_RECORD=ON must not be used in a build folder named build/reference "
                    "(${CMAKE_BINARY_DIR}). Configure it in its own folder.")
            endif()
            message(WARNING "A0_BUILD_WPD_LIVE_FRAME_RECORD=ON: this executable saves the last Live View frame of each body, as PNG files, into the "
                "private folder of every pair capture (measurement data, never an original). Do not use it on the real bodies until the owner has "
                "approved the bodies, the count and the stop conditions.")
            target_compile_definitions(A0CameraStitcher.WpdDualPreview PRIVATE A0_ENABLE_WPD_LIVE_FRAME_RECORD=1)
        endif()
        # The writer and its log line on synthetic frames and temporary folders (the test binary defines the macro itself), and the
        # source contracts that keep the record out of a build without the option (reads the sources; runs nothing).
        add_executable(a0_live_frame_record_tests tests/live_frame_record_tests.cpp)
        target_include_directories(a0_live_frame_record_tests PRIVATE src/phase0/include)
        target_compile_definitions(a0_live_frame_record_tests PRIVATE A0_ENABLE_WPD_LIVE_FRAME_RECORD=1 NOMINMAX)
        target_link_libraries(a0_live_frame_record_tests PRIVATE a0_m2_offline_stitcher a0_m2_fixed_composite a0_m2_fixed_composite_v2 a0_m2_capture_registration a0_m2_rig_profile_v2 a0_phase0_core ole32 windowscodecs)
        if(MSVC)
            target_compile_options(a0_live_frame_record_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()
        add_test(NAME live_frame_record_contracts COMMAND a0_live_frame_record_tests)
        set_tests_properties(live_frame_record_contracts PROPERTIES TIMEOUT 120)
        add_test(NAME preview_live_frame_record_source_contracts
            COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/live_frame_record_source_tests.cmake")
        set_tests_properties(preview_live_frame_record_source_contracts PROPERTIES TIMEOUT 30)
        if(MSVC)
            target_compile_options(A0CameraStitcher.WpdDualPreview PRIVATE /W4 /permissive- /EHsc /utf-8 /bigobj)
        endif()
    endif()
    # The stage 2 Camera Agent's tests (#351) are built in the development preview's build folder and in the Agent's own build folder (which
    # takes no development option), with the libraries the Agent links (cmake/a0_wpd_camera_agent_isolation.cmake) and one live view map, and
    # with what only the tests use: the condition writer (the fixtures are made by the development tool, through MakeToolCondition in
    # tests/agent_stage2_harness.hpp; the writer is there only to make those files), the transfer library and the operating system's libraries.
    # Not the estimator, the capture's decision or the offline stitcher (checked at the end of configure).
    if(A0_BUILD_WPD_DUAL_PREVIEW OR A0_BUILD_WPD_CAMERA_AGENT)
        set(a0_agent_stage2_libraries a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_rig_profile_v2 a0_m2_seam_blend a0_m2_fixed_composite_maps
            a0_m2_registration_pose a0_m2_render a0_m2_confirmed_position a0_m2_registration_components)
        set(a0_agent_stage2_test_libraries a0_wpd_live_view_transfer a0_m2_fixed_composite_condition_writer advapi32 ole32 shell32 windowscodecs PortableDeviceGuids)
        # The lanes of the stage 2 Camera Agent (#351), driven through the real stage 2 dispatcher and session (with the stage 1 session under
        # it), on fake cameras, a fake backend, a temporary settings folder with a condition v3 made by the development tool, a stand-in JPEG
        # encoder and a synthetic S; and the sources read as files (where the folders are named, the judgement of a press, the Agent's main).
        # No camera, no pipe, no window.
        add_executable(a0_agent_stage2_host_tests tests/agent_stage2_host_tests.cpp)
        target_include_directories(a0_agent_stage2_host_tests PRIVATE src/phase0/include src/common/include tests)
        target_compile_definitions(a0_agent_stage2_host_tests PRIVATE UNICODE _UNICODE NOMINMAX)
        target_link_libraries(a0_agent_stage2_host_tests PRIVATE ${a0_agent_stage2_libraries} ${a0_agent_stage2_test_libraries} a0_live_view_map_nominal)
        if(MSVC)
            target_compile_options(a0_agent_stage2_host_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
            # The test reads its own map: the entrance of the live estimate is not in the lanes.
            target_link_options(a0_agent_stage2_host_tests PRIVATE /MAP)
        endif()
        add_test(NAME agent_stage2_host_contracts COMMAND a0_agent_stage2_host_tests "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
        set_tests_properties(agent_stage2_host_contracts PROPERTIES TIMEOUT 1800)
        # The same lock measurement on the real stage 2 lanes: compositeFrame, StartLive and a press behind a running hand check (#304; no add_test).
        add_executable(a0_agent_lock_hold_bench_stage2 EXCLUDE_FROM_ALL tests/agent_lock_hold_bench_stage2.cpp)
        target_include_directories(a0_agent_lock_hold_bench_stage2 PRIVATE src/phase0/include src/common/include tests)
        target_compile_definitions(a0_agent_lock_hold_bench_stage2 PRIVATE UNICODE _UNICODE NOMINMAX)
        target_link_libraries(a0_agent_lock_hold_bench_stage2 PRIVATE ${a0_agent_stage2_libraries} ${a0_agent_stage2_test_libraries} a0_live_view_map_nominal)
        if(MSVC)
            target_compile_options(a0_agent_lock_hold_bench_stage2 PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        endif()
        # What the stage 2 Camera Agent says is what the development preview says (#351): the picture of C, the position after the same presses, what a
        # capture is given, the level rows and the band's rows, a new session and the serial of the picture a press was made on, the long run of step
        # presses, a condition that cannot be read, the names of the folder and the files, a press that sends nothing to a body, and the two stages that
        # refuse each other. The real dispatcher and session, fake cameras, a temporary settings folder. No camera, no pipe, no window.
        add_executable(a0_agent_stage2_agreement_tests tests/agent_stage2_agreement_tests.cpp)
        target_include_directories(a0_agent_stage2_agreement_tests PRIVATE src/phase0/include src/common/include tests)
        target_compile_definitions(a0_agent_stage2_agreement_tests PRIVATE UNICODE _UNICODE NOMINMAX)
        target_link_libraries(a0_agent_stage2_agreement_tests PRIVATE ${a0_agent_stage2_libraries} ${a0_agent_stage2_test_libraries} a0_live_view_map_nominal)
        if(MSVC)
            target_compile_options(a0_agent_stage2_agreement_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        endif()
        add_test(NAME agent_stage2_agreement_contracts COMMAND a0_agent_stage2_agreement_tests "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
        set_tests_properties(agent_stage2_agreement_contracts PROPERTIES TIMEOUT 1800)
        # The placement of the two cameras in the stage 2 Camera Agent (#463): the layout record read at the start, the order of the frames, the
        # refusals, and what the log says. The real dispatcher and session on fake cameras and a temporary settings folder. It links the library
        # of the calibration for the maker of the provisional condition that the calibration build gives the session (the standard Agent has none).
        add_executable(a0_agent_rig_layout_tests tests/agent_rig_layout_tests.cpp)
        target_include_directories(a0_agent_rig_layout_tests PRIVATE src/phase0/include src/common/include tests)
        target_compile_definitions(a0_agent_rig_layout_tests PRIVATE UNICODE _UNICODE NOMINMAX)
        target_link_libraries(a0_agent_rig_layout_tests PRIVATE ${a0_agent_stage2_libraries} ${a0_agent_stage2_test_libraries} a0_live_view_map_nominal
            a0_m2_fixed_composite_recalibration)
        if(MSVC)
            target_compile_options(a0_agent_rig_layout_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        endif()
        add_test(NAME agent_rig_layout_contracts COMMAND a0_agent_rig_layout_tests "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
        set_tests_properties(agent_rig_layout_contracts PROPERTIES TIMEOUT 1800)
        # The tables that the Agent bakes for P against the JPEG maker's mapping with a made-up S, for the condition's position and after hand steps in both mount orientations and at the edge of the range in the normal one; where S
        # comes from in the log and the band; and a canary run that looks for the numbers of S in everything that leaves the Agent. One source, two programs:
        # the first links the made-up S (the synthetic folder of the build folder), the second the nominal S, and must fail the same comparison. The
        # third argument names the kind of S, and the program checks that it is the one it was built with.
        foreach(a0_live_capture_agreement_kind synthetic nominal)
            if(a0_live_capture_agreement_kind STREQUAL "synthetic")
                set(a0_live_capture_agreement_target a0_agent_stage2_live_capture_agreement_tests)
                set(a0_live_capture_agreement_test agent_live_capture_agreement_contracts)
            else()
                set(a0_live_capture_agreement_target a0_agent_stage2_live_capture_agreement_control_tests)
                set(a0_live_capture_agreement_test agent_live_capture_agreement_control_contracts)
            endif()
            add_executable(${a0_live_capture_agreement_target} tests/agent_stage2_live_capture_agreement_tests.cpp)
            target_include_directories(${a0_live_capture_agreement_target} PRIVATE src/phase0/include src/common/include tests)
            target_compile_definitions(${a0_live_capture_agreement_target} PRIVATE UNICODE _UNICODE NOMINMAX)
            target_link_libraries(${a0_live_capture_agreement_target} PRIVATE ${a0_agent_stage2_libraries} ${a0_agent_stage2_test_libraries} a0_live_view_map_${a0_live_capture_agreement_kind})
            if(MSVC)
                target_compile_options(${a0_live_capture_agreement_target} PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
            endif()
            add_test(NAME ${a0_live_capture_agreement_test} COMMAND ${a0_live_capture_agreement_target} "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2"
                ${a0_live_capture_agreement_kind})
            set_tests_properties(${a0_live_capture_agreement_test} PROPERTIES TIMEOUT 1800)
        endforeach()
        foreach(a0_agent_stage2_test a0_agent_stage2_host_tests a0_agent_stage2_agreement_tests a0_agent_stage2_live_capture_agreement_tests
                a0_agent_stage2_live_capture_agreement_control_tests)
            a0_defer_to_end_of_configure(a0_assert_no_link_dependency ${a0_agent_stage2_test}
                FORBIDDEN_LIBRARIES a0_m2_content_registration a0_m2_capture_registration a0_m2_offline_stitcher)
        endforeach()
        # The development preview and the camera agent place the live C the same way from the same Live View (#351, #437, the agreement (b)): the
        # window's assembly of the shared functions against the real stage 2 dispatcher and session, with the scripted entrance and with the real
        # estimator (this test links the estimator; the stage 2 tests above do not). No camera, no pipe, no window.
        add_executable(a0_live_estimate_dev_operator_agreement_tests tests/live_estimate_dev_operator_agreement_tests.cpp)
        target_include_directories(a0_live_estimate_dev_operator_agreement_tests PRIVATE src/phase0/include src/common/include tests)
        target_compile_definitions(a0_live_estimate_dev_operator_agreement_tests PRIVATE UNICODE _UNICODE NOMINMAX)
        target_link_libraries(a0_live_estimate_dev_operator_agreement_tests PRIVATE ${a0_agent_stage2_libraries} ${a0_agent_stage2_test_libraries}
            a0_m2_content_registration a0_live_view_map_nominal)
        if(MSVC)
            target_compile_options(a0_live_estimate_dev_operator_agreement_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        endif()
        add_test(NAME live_estimate_dev_operator_agreement_contracts COMMAND a0_live_estimate_dev_operator_agreement_tests "${CMAKE_SOURCE_DIR}"
            "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
        set_tests_properties(live_estimate_dev_operator_agreement_contracts PROPERTIES TIMEOUT 1800)

        # The one-button recalibration of the camera agent, without a camera (#434): the agent's tables against the flow, the text and the samples;
        # the job and the confirmation through the window's sink and the agent's sink; the mark that the shared reader answers; the desk through its
        # whole way on the agent's sinks; and the place of the settings (the agent writes where both screens read). The program reads the temporary
        # folder of its own and the samples of the pipe; it never calls the product's boundaries (they read the real settings folder). It calls the
        # still review writer, so the target has to be named in A0_M2_STILL_REVIEW_ALLOWED_USERS (the allow-list is not changed here; until the name is
        # in it the target is not made, and the configure step says so). The source check reads files only.
        if(A0_BUILD_WPD_CAMERA_AGENT)
            set(a0_agent_stage4_test_libraries ${a0_agent_stage2_libraries} a0_m2_still_review a0_m2_still_review_folder_existing
                a0_m2_fixed_composite_condition_writer a0_m2_fixed_composite_recalibration a0_m2_recalibration_mat a0_phase0_record_store_test_root
                a0_phase0_record_store_settings a0_wpd_live_view_transfer a0_live_view_map_nominal advapi32 ole32 shell32 windowscodecs PortableDeviceGuids)
            if("a0_agent_stage4_recalibration_tests" IN_LIST A0_M2_STILL_REVIEW_ALLOWED_USERS)
                # Two sources: the desk's way and the tables, with main, and the rows at the head of the answer to `calibration` (the refusal row,
                # a failed shot's rows, #439), which main runs as RunRecalibrationRowsScenes. No new target is made.
                add_executable(a0_agent_stage4_recalibration_tests tests/agent_stage4_recalibration_tests.cpp
                    tests/agent_recalibration_rows_tests.cpp)
                target_include_directories(a0_agent_stage4_recalibration_tests PRIVATE src/phase0/include src/m2/include src/common/include tests)
                target_compile_definitions(a0_agent_stage4_recalibration_tests PRIVATE UNICODE _UNICODE NOMINMAX)
                target_link_libraries(a0_agent_stage4_recalibration_tests PRIVATE ${a0_agent_stage4_test_libraries})
                if(MSVC)
                    target_compile_options(a0_agent_stage4_recalibration_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
                endif()
                add_test(NAME agent_stage4_recalibration_contracts COMMAND a0_agent_stage4_recalibration_tests "${CMAKE_SOURCE_DIR}"
                    "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
                set_tests_properties(agent_stage4_recalibration_contracts PROPERTIES TIMEOUT 3600)
            else()
                message(STATUS "a0_agent_stage4_recalibration_tests is not made: it calls the still review writer and is not named in A0_M2_STILL_REVIEW_ALLOWED_USERS")
            endif()
            if("a0_agent_stage4_live_agreement_tests" IN_LIST A0_M2_STILL_REVIEW_ALLOWED_USERS)
                # Three sources: the scenes of the capture path, with main; the scenes after a calibration, which run the stage 2 session of
                # tests/agent_stage2_harness.hpp (a source of its own: that header opens its own anonymous namespace); and the scenes of the mark of
                # the calibration on a composite and of the code of the holds while the calibration holds the cameras, which main runs as
                # RunRecalibrationMarkScenes. No new target is made.
                add_executable(a0_agent_stage4_live_agreement_tests tests/agent_stage4_live_agreement_tests.cpp
                    tests/agent_stage4_live_agreement_calibrated_tests.cpp tests/agent_recalibration_mark_tests.cpp)
                target_include_directories(a0_agent_stage4_live_agreement_tests PRIVATE src/phase0/include src/m2/include src/common/include tests)
                target_compile_definitions(a0_agent_stage4_live_agreement_tests PRIVATE UNICODE _UNICODE NOMINMAX)
                target_link_libraries(a0_agent_stage4_live_agreement_tests PRIVATE ${a0_agent_stage4_test_libraries})
                if(MSVC)
                    target_compile_options(a0_agent_stage4_live_agreement_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
                endif()
                add_test(NAME agent_stage4_live_agreement_contracts COMMAND a0_agent_stage4_live_agreement_tests "${CMAKE_SOURCE_DIR}"
                    "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
                set_tests_properties(agent_stage4_live_agreement_contracts PROPERTIES TIMEOUT 3600)
            else()
                message(STATUS "a0_agent_stage4_live_agreement_tests is not made: it calls the still review writer and is not named in A0_M2_STILL_REVIEW_ALLOWED_USERS")
            endif()
        endif()
        add_test(NAME settings_root_source_contracts
            COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/settings_root_source_tests.cmake")
        set_tests_properties(settings_root_source_contracts PROPERTIES TIMEOUT 120)
    endif()

    add_executable(a0_dual_bound_live_view_tests
        tests/dual_bound_live_view_tests.cpp)
    target_link_libraries(a0_dual_bound_live_view_tests PRIVATE a0_phase0_core)
    if(MSVC)
        target_compile_options(a0_dual_bound_live_view_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_dual_bound_live_view_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME dual_bound_live_view_contracts
        COMMAND a0_dual_bound_live_view_tests)

    # Codec for the WPD dual Camera Agent protocol (#351). Header only: it reads the shared protocol JSON header and nothing
    # that opens a camera, a pipe or a process, so the test does not link a0_phase0_core. It reads the shared fixtures that
    # the C# tests read.
    add_executable(a0_wpd_camera_agent_protocol_tests tests/wpd_camera_agent_protocol_tests.cpp)
    target_include_directories(a0_wpd_camera_agent_protocol_tests PRIVATE src/phase0/include src/common/include)
    if(MSVC)
        target_compile_options(a0_wpd_camera_agent_protocol_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    else()
        target_compile_options(a0_wpd_camera_agent_protocol_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME wpd_camera_agent_protocol_contracts
        COMMAND a0_wpd_camera_agent_protocol_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/wpd-camera-agent-v1")
    set_tests_properties(wpd_camera_agent_protocol_contracts PROPERTIES TIMEOUT 60)

    # Codec for the WPD dual Camera Agent protocol v2 (#351, stage 2). Header only, on top of the v1 header (which it does not
    # change). It reads the v2 samples that the C# tests read too, and the v1 samples (which it must refuse). Nothing links it to the
    # Agent: the Agent's source test holds that the v2 schema and the v2 header are not in the Agent's translation units yet.
    add_executable(a0_wpd_camera_agent_protocol_v2_tests tests/wpd_camera_agent_protocol_v2_tests.cpp)
    target_include_directories(a0_wpd_camera_agent_protocol_v2_tests PRIVATE src/phase0/include src/common/include)
    if(MSVC)
        target_compile_options(a0_wpd_camera_agent_protocol_v2_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    else()
        target_compile_options(a0_wpd_camera_agent_protocol_v2_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME wpd_camera_agent_protocol_v2_contracts
        COMMAND a0_wpd_camera_agent_protocol_v2_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/wpd-camera-agent-v2"
            "${CMAKE_SOURCE_DIR}/tests/fixtures/wpd-camera-agent-v1")
    set_tests_properties(wpd_camera_agent_protocol_v2_contracts PROPERTIES TIMEOUT 60)

    add_executable(a0_capture_stage_text_tests tests/capture_stage_text_tests.cpp)
    target_include_directories(a0_capture_stage_text_tests PRIVATE src/phase0/include src/common/include)
    if(MSVC)
        target_compile_options(a0_capture_stage_text_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    else()
        target_compile_options(a0_capture_stage_text_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME capture_stage_text_contracts
        COMMAND a0_capture_stage_text_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/wpd-camera-agent-v3")
    set_tests_properties(capture_stage_text_contracts PROPERTIES TIMEOUT 60)

    # Stage 3 protocol contract shared with the C# reader. This target needs no camera or Agent process.
    add_executable(a0_wpd_camera_agent_protocol_v3_tests tests/wpd_camera_agent_protocol_v3_tests.cpp)
    target_include_directories(a0_wpd_camera_agent_protocol_v3_tests PRIVATE src/phase0/include src/m2/include src/common/include)
    if(MSVC)
        target_compile_options(a0_wpd_camera_agent_protocol_v3_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    else()
        target_compile_options(a0_wpd_camera_agent_protocol_v3_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME wpd_camera_agent_protocol_v3_contracts
        COMMAND a0_wpd_camera_agent_protocol_v3_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/wpd-camera-agent-v3"
            "${CMAKE_SOURCE_DIR}/tests/fixtures/wpd-camera-agent-v2")
    set_tests_properties(wpd_camera_agent_protocol_v3_contracts PROPERTIES TIMEOUT 60)

    # The layout record's messages of the agent protocol (#463): the codec and the samples the C# reader reads too. Header only.
    add_executable(a0_wpd_camera_agent_rig_layout_protocol_tests tests/wpd_camera_agent_rig_layout_protocol_tests.cpp)
    target_include_directories(a0_wpd_camera_agent_rig_layout_protocol_tests PRIVATE src/phase0/include src/m2/include src/common/include)
    if(MSVC)
        target_compile_options(a0_wpd_camera_agent_rig_layout_protocol_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    else()
        target_compile_options(a0_wpd_camera_agent_rig_layout_protocol_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME wpd_camera_agent_rig_layout_protocol_contracts
        COMMAND a0_wpd_camera_agent_rig_layout_protocol_tests "${CMAKE_SOURCE_DIR}/tests/fixtures/wpd-camera-agent-v3")
    set_tests_properties(wpd_camera_agent_rig_layout_protocol_contracts PROPERTIES TIMEOUT 60)

    add_executable(a0_wpd_product_capture_gate_tests tests/wpd_product_capture_gate_tests.cpp)
    target_link_libraries(a0_wpd_product_capture_gate_tests PRIVATE a0_wpd_live_view_codec ole32 PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_wpd_product_capture_gate_tests PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME wpd_product_capture_gate_contracts COMMAND a0_wpd_product_capture_gate_tests)
    set_tests_properties(wpd_product_capture_gate_contracts PROPERTIES TIMEOUT 60)

    # The JPEG of the live C of the camera program (#351, stage 2): a header of its own with the imaging component (encoder) and nothing of the
    # window, the offline stitcher or the pipe agreement. Camera free, window free, no file: the size, the one JFIF segment, the same bytes for the
    # same pixels, the limit of 256 KiB, and each refusal. The second test reads the header and holds the words and conditionals that the camera
    # program's source test also forbids. Nothing links the header to the Agent yet.
    add_executable(a0_composite_jpeg_tests tests/composite_jpeg_tests.cpp)
    target_include_directories(a0_composite_jpeg_tests PRIVATE src/phase0/include)
    target_compile_definitions(a0_composite_jpeg_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    target_link_libraries(a0_composite_jpeg_tests PRIVATE ole32 windowscodecs)
    if(MSVC)
        target_compile_options(a0_composite_jpeg_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    else()
        target_compile_options(a0_composite_jpeg_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME composite_jpeg_contracts COMMAND a0_composite_jpeg_tests)
    set_tests_properties(composite_jpeg_contracts PROPERTIES TIMEOUT 120)
    add_test(NAME composite_jpeg_source_contracts
        COMMAND "${CMAKE_COMMAND}" "-DHEADER=${CMAKE_SOURCE_DIR}/src/phase0/include/a0/phase0/experimental/agent_stage2_jpeg.hpp"
            -P "${CMAKE_SOURCE_DIR}/tests/composite_jpeg_source_tests.cmake")
    set_tests_properties(composite_jpeg_source_contracts PROPERTIES TIMEOUT 60)

    # Dispatcher and pipe host entry of the WPD Camera Agent (#351). Header only plus the shared pipe loop header: it does not link
    # a0_phase0_core. A fake session and a real in-process named pipe; no camera, no lease, no identity map.
    add_executable(a0_wpd_camera_agent_dispatcher_tests tests/wpd_camera_agent_dispatcher_tests.cpp)
    target_include_directories(a0_wpd_camera_agent_dispatcher_tests PRIVATE src/phase0/include src/common/include)
    target_compile_definitions(a0_wpd_camera_agent_dispatcher_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    target_link_libraries(a0_wpd_camera_agent_dispatcher_tests PRIVATE advapi32)
    if(MSVC)
        target_compile_options(a0_wpd_camera_agent_dispatcher_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    else()
        target_compile_options(a0_wpd_camera_agent_dispatcher_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME wpd_camera_agent_dispatcher_contracts COMMAND a0_wpd_camera_agent_dispatcher_tests)
    set_tests_properties(wpd_camera_agent_dispatcher_contracts PROPERTIES TIMEOUT 180)

    # Session of the WPD Camera Agent (#351): state, press, frame, tick and ending, on a fake camera and a fake backend. No device, no
    # camera, no lease and no identity map file; the template is instantiated here and in the Agent, never with a replacement at run time.
    add_executable(a0_wpd_camera_agent_session_tests tests/wpd_camera_agent_session_tests.cpp)
    target_include_directories(a0_wpd_camera_agent_session_tests PRIVATE src/phase0/include src/common/include)
    target_compile_definitions(a0_wpd_camera_agent_session_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    target_link_libraries(a0_wpd_camera_agent_session_tests PRIVATE a0_wpd_live_view_transfer advapi32 ole32 shell32 windowscodecs PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_wpd_camera_agent_session_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    else()
        target_compile_options(a0_wpd_camera_agent_session_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME wpd_camera_agent_session_behavior_contracts COMMAND a0_wpd_camera_agent_session_tests)
    set_tests_properties(wpd_camera_agent_session_behavior_contracts PROPERTIES TIMEOUT 120)

    # Parts of the Agent that the session tests do not cover: the COM apartment of the starter thread, a start that fails while the
    # cameras are made, and the log filter (checked against the common core, which is read as text). Fake cameras; no device.
    add_executable(a0_wpd_camera_agent_fixes_tests tests/wpd_camera_agent_fixes_tests.cpp)
    target_include_directories(a0_wpd_camera_agent_fixes_tests PRIVATE src/phase0/include src/common/include)
    target_compile_definitions(a0_wpd_camera_agent_fixes_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    target_link_libraries(a0_wpd_camera_agent_fixes_tests PRIVATE a0_wpd_live_view_transfer advapi32 ole32 shell32 windowscodecs PortableDeviceGuids)
    if(MSVC)
        target_compile_options(a0_wpd_camera_agent_fixes_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    else()
        target_compile_options(a0_wpd_camera_agent_fixes_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME wpd_camera_agent_fixes_contracts COMMAND a0_wpd_camera_agent_fixes_tests
        "${CMAKE_SOURCE_DIR}/src/phase0/include/a0/phase0/experimental/wpd_live_camera_core.hpp")
    set_tests_properties(wpd_camera_agent_fixes_contracts PROPERTIES TIMEOUT 120)

    # The Agent and the development preview work the identity map and the settings folder out from the same known folder, through the same
    # functions. Links the core: it compares them with DefaultIdentityMapPath of the Phase 0 command line, which the Agent itself may not link.
    # Only paths are worked out.
    add_executable(a0_wpd_agent_identity_map_path_tests tests/wpd_agent_identity_map_path_tests.cpp)
    target_include_directories(a0_wpd_agent_identity_map_path_tests PRIVATE src/phase0/include src/common/include)
    target_compile_definitions(a0_wpd_agent_identity_map_path_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    target_link_libraries(a0_wpd_agent_identity_map_path_tests PRIVATE a0_phase0_core ole32 shell32)
    if(MSVC)
        target_compile_options(a0_wpd_agent_identity_map_path_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    else()
        target_compile_options(a0_wpd_agent_identity_map_path_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME wpd_agent_identity_map_path_contracts COMMAND a0_wpd_agent_identity_map_path_tests)
    set_tests_properties(wpd_agent_identity_map_path_contracts PROPERTIES TIMEOUT 60)

    # The development preview's sources call those functions and read no environment variable to place its settings and records. Reads the source.
    add_test(NAME wpd_preview_settings_folder_source_contracts
        COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/wpd_preview_settings_folder_source_tests.cmake")
    set_tests_properties(wpd_preview_settings_folder_source_contracts PROPERTIES TIMEOUT 60)

    # Source order of the Agent's end: a session that is not confirmed closed ends the process with the lease still held. Reads the source.
    add_test(NAME wpd_camera_agent_exit_order_contracts
        COMMAND "${CMAKE_COMMAND}" "-DAGENT_MAIN=${CMAKE_SOURCE_DIR}/src/phase0/wpd_camera_agent_main.cpp"
            -P "${CMAKE_SOURCE_DIR}/tests/wpd_camera_agent_exit_order_tests.cmake")
    set_tests_properties(wpd_camera_agent_exit_order_contracts PROPERTIES TIMEOUT 60)

    if(A0_BUILD_DUAL_PREVIEW_POC)
        add_executable(a0_dual_live_worker_poc_tests tests/dual_live_worker_poc_tests.cpp)
    endif()
    add_executable(a0_single_worker_preview_tests tests/single_worker_preview_tests.cpp)
    target_link_libraries(a0_single_worker_preview_tests PRIVATE a0_phase0_core)
    if(MSVC)
        target_compile_options(a0_single_worker_preview_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME single_worker_preview_contracts COMMAND a0_single_worker_preview_tests)
    set_tests_properties(single_worker_preview_contracts PROPERTIES TIMEOUT 10)

    add_executable(a0_worker_preview_selection_tests tests/worker_preview_selection_tests.cpp)
    add_executable(a0_preview_run_journal_tests tests/preview_run_journal_tests.cpp)
    target_include_directories(a0_preview_run_journal_tests PRIVATE src/phase0/include)
    target_compile_definitions(a0_preview_run_journal_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    add_test(NAME preview_run_journal_contracts COMMAND a0_preview_run_journal_tests)
    set_tests_properties(preview_run_journal_contracts PROPERTIES TIMEOUT 10)
    # Everything in this block is the two-worker Live View preview POC: it builds
    # PreviewWorker/PreviewCommissioning and spawns them as real child processes.
    # See the A0_BUILD_DUAL_PREVIEW_POC option above for the gate rationale.
    if(A0_BUILD_DUAL_PREVIEW_POC)
        add_executable(a0_preview_commissioning_tests tests/preview_commissioning_tests.cpp)
        target_link_libraries(a0_preview_commissioning_tests PRIVATE a0_phase0_core)
        add_test(NAME preview_commissioning_contracts COMMAND a0_preview_commissioning_tests)
        set_tests_properties(preview_commissioning_contracts PROPERTIES TIMEOUT 10)
        add_test(NAME preview_commissioning_describe COMMAND A0CameraStitcher.PreviewCommissioning --describe)
        set_tests_properties(preview_commissioning_describe PROPERTIES TIMEOUT 10 PASS_REGULAR_EXPRESSION "\"experimental\":true")
        add_executable(a0_worker_preview_dispatcher_tests tests/worker_preview_dispatcher_tests.cpp)
        target_link_libraries(a0_worker_preview_dispatcher_tests PRIVATE a0_phase0_core)
        add_test(NAME worker_preview_dispatcher_contracts COMMAND a0_worker_preview_dispatcher_tests)
        set_tests_properties(worker_preview_dispatcher_contracts PROPERTIES TIMEOUT 10)
        # These four executables are written for the SDK-less stub build only (see
        # the header comment of each source file). Keep them out of every
        # SDK-enabled build, including one configured with the POC option ON.
        if(NOT A0_NIKON_SDK_AVAILABLE)
            add_executable(a0_preview_display_failure_tests tests/preview_display_failure_tests.cpp)
            target_link_libraries(a0_preview_display_failure_tests PRIVATE a0_phase0_core user32 gdi32 ole32 shell32 windowscodecs)
            target_compile_definitions(a0_preview_display_failure_tests PRIVATE UNICODE _UNICODE NOMINMAX)
            if(MSVC)
                target_compile_options(a0_preview_display_failure_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
            endif()
            add_test(NAME preview_display_failure_contracts COMMAND a0_preview_display_failure_tests)
            set_tests_properties(preview_display_failure_contracts PROPERTIES TIMEOUT 10)
            add_executable(a0_worker_delegation_authorization_tests tests/worker_delegation_authorization_tests.cpp)
            target_link_libraries(a0_worker_delegation_authorization_tests PRIVATE a0_phase0_core)
            add_dependencies(a0_worker_delegation_authorization_tests A0CameraStitcher.PreviewWorker)
            add_test(NAME worker_delegation_authorization_contracts COMMAND a0_worker_delegation_authorization_tests)
            set_tests_properties(worker_delegation_authorization_contracts PROPERTIES TIMEOUT 30)
            add_executable(a0_preview_worker_owner_tests tests/preview_worker_owner_tests.cpp)
            target_link_libraries(a0_preview_worker_owner_tests PRIVATE a0_phase0_core)
            add_dependencies(a0_preview_worker_owner_tests A0CameraStitcher.PreviewWorker)
            add_test(NAME preview_worker_owner_contracts COMMAND a0_preview_worker_owner_tests)
            set_tests_properties(preview_worker_owner_contracts PROPERTIES TIMEOUT 30)
            add_test(NAME preview_worker_owner_reply_contracts COMMAND a0_preview_worker_owner_tests --reply-contract)
            set_tests_properties(preview_worker_owner_reply_contracts PROPERTIES TIMEOUT 30)
            add_test(NAME preview_worker_owner_ack_failure_contracts
                     COMMAND a0_preview_worker_owner_tests --ack-failure-contract)
            set_tests_properties(preview_worker_owner_ack_failure_contracts PROPERTIES TIMEOUT 20)
            add_test(NAME preview_worker_failure_journal_contracts COMMAND a0_preview_worker_owner_tests --journal-contract)
            set_tests_properties(preview_worker_failure_journal_contracts PROPERTIES TIMEOUT 60)
            add_test(NAME preview_worker_failure_category_table COMMAND a0_preview_worker_owner_tests --category-table)
            set_tests_properties(preview_worker_failure_category_table PROPERTIES TIMEOUT 20)
            add_test(NAME preview_worker_failure_journal_vocabulary
                     COMMAND a0_preview_worker_owner_tests --journal-vocabulary)
            set_tests_properties(preview_worker_failure_journal_vocabulary PROPERTIES TIMEOUT 20)
            add_test(NAME preview_worker_exit_recheck_contracts COMMAND a0_preview_worker_owner_tests --exit-recheck)
            set_tests_properties(preview_worker_exit_recheck_contracts PROPERTIES TIMEOUT 30)
            add_test(NAME preview_worker_exchange_deadline_contracts
                     COMMAND a0_preview_worker_owner_tests --exchange-deadline)
            set_tests_properties(preview_worker_exchange_deadline_contracts PROPERTIES TIMEOUT 60)
            add_test(NAME preview_worker_close_window_contracts COMMAND a0_preview_worker_owner_tests --close-windows)
            set_tests_properties(preview_worker_close_window_contracts PROPERTIES TIMEOUT 90)
            add_test(NAME preview_worker_serving_lifetime_contracts
                     COMMAND a0_preview_worker_owner_tests --serving-lifetime)
            set_tests_properties(preview_worker_serving_lifetime_contracts PROPERTIES TIMEOUT 60)
            add_test(NAME preview_worker_bootstrap_limit_contracts COMMAND a0_preview_worker_owner_tests --bootstrap-limits)
            set_tests_properties(preview_worker_bootstrap_limit_contracts PROPERTIES TIMEOUT 30)
            add_test(NAME preview_worker_reply_diag_table COMMAND a0_preview_worker_owner_tests --reply-diag-table)
            set_tests_properties(preview_worker_reply_diag_table PROPERTIES TIMEOUT 20)
            add_test(NAME preview_worker_reply_diag_contracts COMMAND a0_preview_worker_owner_tests --reply-diag-contract)
            set_tests_properties(preview_worker_reply_diag_contracts PROPERTIES TIMEOUT 120)
            add_test(NAME preview_worker_topology_journal COMMAND a0_preview_worker_owner_tests --topology-journal)
            set_tests_properties(preview_worker_topology_journal PROPERTIES TIMEOUT 120)
            add_executable(a0_worker_preview_pipe_tests tests/worker_preview_pipe_tests.cpp)
            target_link_libraries(a0_worker_preview_pipe_tests PRIVATE a0_phase0_core)
            add_test(NAME worker_preview_pipe_contracts COMMAND a0_worker_preview_pipe_tests)
            set_tests_properties(worker_preview_pipe_contracts PROPERTIES TIMEOUT 30)
        endif()
    endif()
    # Header-only topology counters of the preview worker: built in every
    # configuration, like the selection tests below.
    add_executable(a0_worker_topology_counters_tests tests/worker_topology_counters_tests.cpp)
    target_include_directories(a0_worker_topology_counters_tests PRIVATE src/phase0/include src/common/include)
    if(MSVC)
        target_compile_options(a0_worker_topology_counters_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    else()
        target_compile_options(a0_worker_topology_counters_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME worker_topology_counters_contracts COMMAND a0_worker_topology_counters_tests)
    set_tests_properties(worker_topology_counters_contracts PROPERTIES TIMEOUT 10)
    target_link_libraries(a0_worker_preview_selection_tests PRIVATE a0_phase0_core)
    target_include_directories(a0_worker_preview_selection_tests PRIVATE src/phase0/include)
    if(MSVC)
        target_compile_options(a0_worker_preview_selection_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    else()
        target_compile_options(a0_worker_preview_selection_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME worker_preview_selection_contracts COMMAND a0_worker_preview_selection_tests)
    set_tests_properties(worker_preview_selection_contracts PROPERTIES TIMEOUT 10)
    add_executable(a0_hardware_process_lease_delegation_tests tests/hardware_process_lease_delegation_tests.cpp)
    target_link_libraries(a0_hardware_process_lease_delegation_tests PRIVATE a0_phase0_core)
    if(NOT A0_NIKON_SDK_AVAILABLE)
        add_dependencies(a0_hardware_process_lease_delegation_tests A0CameraStitcher.MarkerDiagnostic)
        target_compile_definitions(a0_hardware_process_lease_delegation_tests PRIVATE
            A0_MARKER_DIAGNOSTIC_TEST_ROOT=1)
    endif()
    if(MSVC)
        target_compile_options(a0_hardware_process_lease_delegation_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME hardware_process_lease_delegation_contracts COMMAND a0_hardware_process_lease_delegation_tests)
    # Read-only marker diagnostic contracts, including the single foreign-session marker case.
    add_test(NAME hardware_process_lease_delegation_diagnostic COMMAND a0_hardware_process_lease_delegation_tests --diagnostic)
    set_tests_properties(hardware_process_lease_delegation_diagnostic PROPERTIES TIMEOUT 30)
    # Dual-worker Live View preview POC test registration (see the
    # A0_BUILD_DUAL_PREVIEW_POC option above). a0_dual_live_worker_poc_tests
    # spawns itself as fake CAM-A/CAM-B workers; the dual_live_session_* tests
    # exercise the same experimental grant/session contract.
    if(A0_BUILD_DUAL_PREVIEW_POC)
        target_include_directories(a0_dual_live_worker_poc_tests PRIVATE src/phase0/include)
        if(MSVC)
            target_compile_options(a0_dual_live_worker_poc_tests PRIVATE /W4 /permissive- /EHsc)
        else()
            target_compile_options(a0_dual_live_worker_poc_tests PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME dual_live_worker_poc_contracts COMMAND a0_dual_live_worker_poc_tests)
        set_tests_properties(dual_live_worker_poc_contracts PROPERTIES TIMEOUT 60)

        add_executable(a0_dual_live_session_contract_tests tests/dual_live_session_contract_tests.cpp)
        target_include_directories(a0_dual_live_session_contract_tests PRIVATE src/phase0/include)
        if(MSVC)
            target_compile_options(a0_dual_live_session_contract_tests PRIVATE /W4 /permissive- /EHsc)
        else()
            target_compile_options(a0_dual_live_session_contract_tests PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME dual_live_session_contracts COMMAND a0_dual_live_session_contract_tests)
        set_tests_properties(dual_live_session_contracts PROPERTIES TIMEOUT 10)

        add_executable(a0_dual_live_session_integration_tests tests/dual_live_session_integration_tests.cpp)
        target_link_libraries(a0_dual_live_session_integration_tests PRIVATE a0_phase0_core)
        if(MSVC)
            target_compile_options(a0_dual_live_session_integration_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        else()
            target_compile_options(a0_dual_live_session_integration_tests PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME dual_live_session_integration COMMAND a0_dual_live_session_integration_tests)
        set_tests_properties(dual_live_session_integration PROPERTIES TIMEOUT 120)
    endif()

    add_executable(a0_dual_hardware_camera_agent_pipe_tests
        tests/dual_hardware_camera_agent_pipe_tests.cpp)
    target_link_libraries(a0_dual_hardware_camera_agent_pipe_tests PRIVATE a0_phase0_core)
    if(MSVC)
        target_compile_options(a0_dual_hardware_camera_agent_pipe_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_dual_hardware_camera_agent_pipe_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME dual_hardware_camera_agent_pipe_contracts
        COMMAND a0_dual_hardware_camera_agent_pipe_tests)

    add_executable(a0_m2_tests tests/m2_tests.cpp)
    target_link_libraries(a0_m2_tests PRIVATE a0_m2_optical)
    if(MSVC)
        target_compile_options(a0_m2_tests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_m2_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME m2_optical_contracts COMMAND a0_m2_tests)

    add_executable(m2_setup_assessment_contracts tests/setup_assessment_tests.cpp)
    target_link_libraries(m2_setup_assessment_contracts PRIVATE a0_m2_setup)
    if(MSVC)
        target_compile_options(m2_setup_assessment_contracts PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(m2_setup_assessment_contracts PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME m2_setup_assessment_contracts COMMAND m2_setup_assessment_contracts)

    add_executable(m2_synthetic_measurement_contracts tests/synthetic_measurement_tests.cpp)
    target_link_libraries(m2_synthetic_measurement_contracts PRIVATE a0_m2_measurement)
    if(MSVC)
        target_compile_options(m2_synthetic_measurement_contracts PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(m2_synthetic_measurement_contracts PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME m2_synthetic_measurement_contracts COMMAND m2_synthetic_measurement_contracts)

    add_executable(m2_stitch_metric_contracts tests/stitch_metrics_tests.cpp)
    target_link_libraries(m2_stitch_metric_contracts PRIVATE a0_m2_stitch_metrics)
    target_compile_definitions(m2_stitch_metric_contracts PRIVATE
        A0_SOURCE_ROOT="${CMAKE_SOURCE_DIR}")
    if(MSVC)
        target_compile_options(m2_stitch_metric_contracts PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(m2_stitch_metric_contracts PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME m2_stitch_metric_contracts COMMAND m2_stitch_metric_contracts)

    add_executable(m2_offline_stitcher_contracts tests/offline_stitcher_tests.cpp)
    add_executable(a0_published_stitch_command_tests tests/published_stitch_command_tests.cpp)
    target_link_libraries(a0_published_stitch_command_tests PRIVATE a0_m2_offline_stitcher ole32 windowscodecs)
    target_compile_definitions(a0_published_stitch_command_tests PRIVATE UNICODE _UNICODE NOMINMAX)
    add_test(NAME published_stitch_command_contracts COMMAND a0_published_stitch_command_tests)
    set_tests_properties(published_stitch_command_contracts PROPERTIES TIMEOUT 15)
    target_link_libraries(m2_offline_stitcher_contracts PRIVATE a0_m2_offline_stitcher ole32 windowscodecs)
    target_compile_definitions(m2_offline_stitcher_contracts PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(m2_offline_stitcher_contracts PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(m2_offline_stitcher_contracts PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME m2_offline_stitcher_contracts COMMAND m2_offline_stitcher_contracts)

    add_executable(m2_offline_stitcher_v2_contracts tests/offline_stitcher_v2_tests.cpp)
    target_link_libraries(m2_offline_stitcher_v2_contracts PRIVATE a0_m2_offline_stitcher ole32 windowscodecs)
    target_compile_definitions(m2_offline_stitcher_v2_contracts PRIVATE UNICODE _UNICODE NOMINMAX)
    add_dependencies(m2_offline_stitcher_v2_contracts A0CameraStitcher.M2Adapter)
    if(MSVC)
        target_compile_options(m2_offline_stitcher_v2_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_offline_stitcher_v2_contracts COMMAND m2_offline_stitcher_v2_contracts
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2"
        $<TARGET_FILE:A0CameraStitcher.M2Adapter>)
    set_tests_properties(m2_offline_stitcher_v2_contracts PROPERTIES TIMEOUT 1800)

    add_executable(m2_render_contracts tests/render_tests.cpp)
    target_link_libraries(m2_render_contracts PRIVATE a0_m2_render)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency m2_render_contracts)
    if(MSVC)
        target_compile_options(m2_render_contracts PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(m2_render_contracts PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME m2_render_contracts COMMAND m2_render_contracts)

    add_executable(m2_rig_profile_v2_contracts tests/rig_profile_v2_tests.cpp)
    target_include_directories(m2_rig_profile_v2_contracts PRIVATE src/common/include)
    target_link_libraries(m2_rig_profile_v2_contracts PRIVATE a0_m2_rig_profile_v2)
    if(MSVC)
        target_compile_options(m2_rig_profile_v2_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_rig_profile_v2_contracts COMMAND m2_rig_profile_v2_contracts
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")

    add_executable(a0_fixed_composite_condition_v2_tests tests/fixed_composite_condition_v2_tests.cpp)
    target_link_libraries(a0_fixed_composite_condition_v2_tests PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite_condition_writer)
    if(MSVC)
        target_compile_options(a0_fixed_composite_condition_v2_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME m2_fixed_composite_condition_v2_contracts COMMAND a0_fixed_composite_condition_v2_tests
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
    set_tests_properties(m2_fixed_composite_condition_v2_contracts PROPERTIES TIMEOUT 60)
    # The link closure of a program that reads a condition and writes none: the readers of the condition v2 and v3 are linked without
    # a0_m2_fixed_composite_condition_writer, and the map of the link has no object or name of a writer. Camera free, window free.
    add_executable(a0_condition_reader_closure_tests tests/condition_reader_closure_tests.cpp)
    target_link_libraries(a0_condition_reader_closure_tests PRIVATE a0_m2_fixed_composite_v2)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency a0_condition_reader_closure_tests
        FORBIDDEN_LIBRARIES a0_m2_fixed_composite_condition_writer
        FORBIDDEN_SOURCES "/fixed_composite_condition_write[a-z0-9_]*\\.cpp$")
    if(MSVC)
        target_compile_options(a0_condition_reader_closure_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        # /OPT:NOREF keeps every function of a linked object in the map, so a writer's name is seen in Release as it is in Debug.
        target_link_options(a0_condition_reader_closure_tests PRIVATE "/MAP:$<TARGET_FILE_DIR:a0_condition_reader_closure_tests>/a0_condition_reader_closure_tests.map" /OPT:NOREF)
    endif()
    add_test(NAME condition_reader_closure
        COMMAND "${CMAKE_COMMAND}" "-DEXE=$<TARGET_FILE:a0_condition_reader_closure_tests>"
            "-DMAP=$<TARGET_FILE_DIR:a0_condition_reader_closure_tests>/a0_condition_reader_closure_tests.map"
            -P "${CMAKE_SOURCE_DIR}/tests/condition_reader_closure_tests.cmake")
    set_tests_properties(condition_reader_closure PROPERTIES TIMEOUT 60)

    # Mappings, scale centre and the creation checks of the v2 condition (#405 W6).
    add_executable(a0_fixed_composite_creation_tests tests/fixed_composite_creation_tests.cpp)
    target_link_libraries(a0_fixed_composite_creation_tests PRIVATE a0_m2_fixed_composite_v2)
    if(MSVC)
        target_compile_options(a0_fixed_composite_creation_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME m2_fixed_composite_creation_contracts COMMAND a0_fixed_composite_creation_tests
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
    set_tests_properties(m2_fixed_composite_creation_contracts PROPERTIES TIMEOUT 600)

    # The per-capture scale of the v2 composite (#405 W3): the fit in document mm, the
    # tile frame, the decision against the limit, and the drawn correction. Camera and file free.
    add_executable(a0_fixed_scale_correction_v2_tests tests/fixed_scale_correction_v2_tests.cpp)
    target_link_libraries(a0_fixed_scale_correction_v2_tests PRIVATE a0_m2_fixed_composite_v2)
    if(MSVC)
        target_compile_options(a0_fixed_scale_correction_v2_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME m2_fixed_scale_correction_v2_contracts COMMAND a0_fixed_scale_correction_v2_tests
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
    set_tests_properties(m2_fixed_scale_correction_v2_contracts PROPERTIES TIMEOUT 600)

    # The development entry that makes the v2 condition (#405 W6): refusals, no overwrite,
    # the profile copy, the policy limit and the recorded mount orientation.
    add_executable(a0_fixed_composite_tool_v2_tests tests/fixed_composite_tool_v2_tests.cpp)
    target_include_directories(a0_fixed_composite_tool_v2_tests PRIVATE src/phase0/include src/common/include)
    target_link_libraries(a0_fixed_composite_tool_v2_tests PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite_condition_writer)
    if(MSVC)
        target_compile_options(a0_fixed_composite_tool_v2_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME m2_fixed_composite_tool_v2_contracts COMMAND a0_fixed_composite_tool_v2_tests
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
    set_tests_properties(m2_fixed_composite_tool_v2_contracts PROPERTIES TIMEOUT 600)

    add_executable(m2_document_render_contracts tests/document_render_tests.cpp)
    add_executable(m2_evaluation_render_conditions_contracts tests/evaluation_render_conditions_tests.cpp)
    target_link_libraries(m2_evaluation_render_conditions_contracts PRIVATE a0_m2_render)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency m2_evaluation_render_conditions_contracts)
    if(MSVC)
        target_compile_options(m2_evaluation_render_conditions_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_evaluation_render_conditions_contracts COMMAND m2_evaluation_render_conditions_contracts)
    add_executable(m2_document_correction_contracts tests/document_correction_tests.cpp)
    target_link_libraries(m2_document_correction_contracts PRIVATE a0_m2_document_correction)
    if(MSVC)
        target_compile_options(m2_document_correction_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_document_correction_contracts COMMAND m2_document_correction_contracts)
    add_executable(m2_color_correction_contracts tests/color_correction_tests.cpp)
    target_link_libraries(m2_color_correction_contracts PRIVATE a0_m2_color_correction a0_m2_document_correction)
    if(MSVC)
        target_compile_options(m2_color_correction_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_color_correction_contracts COMMAND m2_color_correction_contracts)
    add_executable(m2_raw_document_correction_contracts tests/raw_document_correction_tests.cpp)
    target_link_libraries(m2_raw_document_correction_contracts PRIVATE a0_m2_document_correction)
    if(MSVC)
        target_compile_options(m2_raw_document_correction_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_raw_document_correction_contracts COMMAND m2_raw_document_correction_contracts)
    add_executable(m2_image_patch_correction_contracts tests/image_patch_correction_tests.cpp)
    target_link_libraries(m2_image_patch_correction_contracts PRIVATE a0_m2_image_patch_correction ole32 windowscodecs)
    target_compile_definitions(m2_image_patch_correction_contracts PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(m2_image_patch_correction_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_image_patch_correction_contracts COMMAND m2_image_patch_correction_contracts)
    add_executable(m2_image_patch_refinement_contracts tests/image_patch_refinement_tests.cpp)
    target_link_libraries(m2_image_patch_refinement_contracts PRIVATE a0_m2_image_patch_correction)
    if(MSVC)
        target_compile_options(m2_image_patch_refinement_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_image_patch_refinement_contracts COMMAND m2_image_patch_refinement_contracts)
    # The scene generator (tests/seam_gate_scene.hpp) uses no gate header; the
    # composites for the blend-independence check come from the renderers.
    add_executable(m2_seam_gate_contracts tests/seam_gate_tests.cpp)
    target_link_libraries(m2_seam_gate_contracts PRIVATE a0_m2_seam_gate a0_m2_seam_blend)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency m2_seam_gate_contracts)
    if(MSVC)
        target_compile_options(m2_seam_gate_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_seam_gate_contracts COMMAND m2_seam_gate_contracts)
    set_tests_properties(m2_seam_gate_contracts PROPERTIES TIMEOUT 1800)
    # Full-size timing (7360x4912 pair); Release only, it is not a contract.
    add_test(NAME m2_seam_gate_timing CONFIGURATIONS Release COMMAND m2_seam_gate_contracts --timing)
    set_tests_properties(m2_seam_gate_timing PROPERTIES TIMEOUT 1800)
    # Registration model probe (#417 P0): pose algebra, model fits on synthetic fields, and a rendered
    # synthetic pair with a known pose change of camera B. Camera and file free.
    add_executable(m2_registration_probe_contracts tests/registration_probe_tests.cpp)
    target_link_libraries(m2_registration_probe_contracts PRIVATE a0_m2_registration_probe a0_m2_seam_gate a0_m2_render)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency m2_registration_probe_contracts)
    if(MSVC)
        target_compile_options(m2_registration_probe_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_registration_probe_contracts COMMAND m2_registration_probe_contracts)
    set_tests_properties(m2_registration_probe_contracts PROPERTIES TIMEOUT 1800)
    # Content registration (#417 P2): the pose mapping of the fixed composite (bit for bit at the zero pose), the estimator on
    # rendered synthetic pairs with a known pose of camera B, and the states it must refuse to trust. Camera and file free.
    add_executable(m2_content_registration_contracts tests/content_registration_tests.cpp)
    target_link_libraries(m2_content_registration_contracts PRIVATE a0_m2_content_registration a0_m2_fixed_composite_maps a0_m2_seam_blend a0_m2_seam_gate a0_m2_render)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency m2_content_registration_contracts)
    if(MSVC)
        target_compile_options(m2_content_registration_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_content_registration_contracts COMMAND m2_content_registration_contracts)
    set_tests_properties(m2_content_registration_contracts PROPERTIES TIMEOUT 1800)
    # The present output of the estimator, bit for bit, on synthetic scenes: the capture path (EstimateRegistration) and the entrance of the
    # live estimate with one pair of frames. The expected values are what the code produced when the test was added
    # (tests/estimator_pinning_expected.hpp; `m2_estimator_pinning_contracts --print` writes them). Camera, window and file free.
    # The values were made with the MSVC runtime's math functions, so the test is registered for MSVC only.
    if(MSVC)
        add_executable(m2_estimator_pinning_contracts tests/estimator_pinning_tests.cpp)
        target_include_directories(m2_estimator_pinning_contracts PRIVATE src/phase0/include src/common/include tests)
        target_link_libraries(m2_estimator_pinning_contracts PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_seam_blend a0_m2_content_registration a0_m2_registration_pose a0_m2_render a0_live_view_map_nominal)
        target_compile_options(m2_estimator_pinning_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        add_test(NAME m2_estimator_pinning_contracts COMMAND m2_estimator_pinning_contracts)
        set_tests_properties(m2_estimator_pinning_contracts PROPERTIES TIMEOUT 600)
    endif()
    # The mat stage of the one-button recalibration (#434): scenes made from a true pose and a true mat shape, the numbering, the shared shape and the fixed
    # point, the frame, the numbers of each camera, the stop lines, the right edge's measurement, and the numbers of a second implementation (the fixture).
    # Camera and file free apart from reading the fixture.
    add_executable(m2_recalibration_mat_contracts tests/recalibration_mat_tests.cpp)
    target_include_directories(m2_recalibration_mat_contracts PRIVATE src/common/include)
    target_link_libraries(m2_recalibration_mat_contracts PRIVATE a0_m2_recalibration_mat a0_m2_content_registration a0_m2_render)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency m2_recalibration_mat_contracts)
    if(MSVC)
        target_compile_options(m2_recalibration_mat_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
    endif()
    add_test(NAME m2_recalibration_mat_contracts COMMAND m2_recalibration_mat_contracts "${CMAKE_SOURCE_DIR}/tests/fixtures/recalibration-mat")
    set_tests_properties(m2_recalibration_mat_contracts PROPERTIES TIMEOUT 300)
    # Tilt against a flat square-grid sheet (#440 stage 2): the stages and the result on pictures drawn from known poses, and the cases that must
    # be refused. Camera and file free; the test sources draw their own pictures and read nothing.
    add_executable(m2_grid_sheet_tilt_contracts tests/grid_sheet_tilt_tests.cpp)
    target_include_directories(m2_grid_sheet_tilt_contracts PRIVATE src/m2)
    target_link_libraries(m2_grid_sheet_tilt_contracts PRIVATE a0_m2_grid_sheet_tilt a0_m2_content_registration a0_m2_render)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency m2_grid_sheet_tilt_contracts)
    if(MSVC)
        target_compile_options(m2_grid_sheet_tilt_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
    endif()
    add_test(NAME m2_grid_sheet_tilt_contracts COMMAND m2_grid_sheet_tilt_contracts)
    # Several minutes: it draws and measures many pictures, some at full size. `ctest -LE slow` leaves it out.
    set_tests_properties(m2_grid_sheet_tilt_contracts PROPERTIES TIMEOUT 1800 LABELS slow)
    # What the level area says about the tilt against the mat (#440): the display lines, the direction words, the texts and the record of
    # the last value (fast), and that the shown value is the component's value bit for bit on pictures drawn at full size (slow).
    add_executable(m2_grid_sheet_tilt_display_tests tests/grid_sheet_tilt_display_tests.cpp)
    target_link_libraries(m2_grid_sheet_tilt_display_tests PRIVATE a0_m2_grid_sheet_tilt a0_m2_render)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency m2_grid_sheet_tilt_display_tests)
    if(MSVC)
        target_compile_options(m2_grid_sheet_tilt_display_tests PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
    endif()
    add_test(NAME grid_sheet_tilt_display_contracts COMMAND m2_grid_sheet_tilt_display_tests)
    set_tests_properties(grid_sheet_tilt_display_contracts PROPERTIES TIMEOUT 60)
    add_test(NAME grid_sheet_tilt_display_agreement COMMAND m2_grid_sheet_tilt_display_tests agreement)
    set_tests_properties(grid_sheet_tilt_display_agreement PROPERTIES TIMEOUT 1800 LABELS slow)
    # The grid reading of the one-button recalibration (#434): what it copies from the measurement, on a drawn mat and on a picture without a grid.
    add_executable(m2_recalibration_grid_reading_contracts tests/recalibration_grid_reading_tests.cpp)
    target_link_libraries(m2_recalibration_grid_reading_contracts PRIVATE a0_recalibration_grid_reading a0_m2_render)
    if(MSVC)
        target_compile_options(m2_recalibration_grid_reading_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
    endif()
    add_test(NAME m2_recalibration_grid_reading_contracts COMMAND m2_recalibration_grid_reading_contracts)
    set_tests_properties(m2_recalibration_grid_reading_contracts PROPERTIES TIMEOUT 600)
    # The lanes of #417 after the contracts commit (docs/design/fixed-composite-registration.md 11.12, 11.27). Each test source is
    # an empty stub that returns 77 (Skipped) until the lane that owns it writes the tests; the lane edits only its own source file
    # and, if it needs another library, its own target_link_libraries line below. tests/parallax_scene_tests.cpp is registered by
    # its own lane, and the StillReview v8 and preview v3 tests go into the A0_BUILD_WPD_DUAL_PREVIEW block later.
    macro(a0_add_registration_lane_test name source)
        add_executable(${name} ${source})
        if(MSVC)
            target_compile_options(${name} PRIVATE /W4 /permissive- /EHsc /fp:precise /utf-8)
        endif()
        add_test(NAME ${name} COMMAND ${name} ${ARGN})
        set_tests_properties(${name} PROPERTIES TIMEOUT 1800 SKIP_RETURN_CODE 77)
    endmacro()
    a0_add_registration_lane_test(m2_fixed_composite_maps_registration_contracts tests/fixed_composite_maps_registration_tests.cpp)
    target_link_libraries(m2_fixed_composite_maps_registration_contracts PRIVATE a0_m2_fixed_composite_maps a0_m2_seam_blend a0_m2_registration_pose a0_m2_render)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency m2_fixed_composite_maps_registration_contracts)
    a0_add_registration_lane_test(m2_registration_gate_contracts tests/registration_gate_tests.cpp)
    target_link_libraries(m2_registration_gate_contracts PRIVATE a0_m2_registration_gate a0_m2_seam_gate a0_m2_seam_blend a0_m2_render)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency m2_registration_gate_contracts)
    a0_add_registration_lane_test(m2_parallax_correction_contracts tests/parallax_correction_tests.cpp)
    target_link_libraries(m2_parallax_correction_contracts PRIVATE a0_m2_parallax_correction a0_m2_seam_gate a0_m2_registration_pose a0_m2_render)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency m2_parallax_correction_contracts)
    a0_add_registration_lane_test(m2_fast_seam_measurer_contracts tests/fast_seam_measurer_tests.cpp)
    target_link_libraries(m2_fast_seam_measurer_contracts PRIVATE a0_m2_fast_seam_measurer a0_m2_parallax_correction a0_m2_seam_gate a0_m2_render)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency m2_fast_seam_measurer_contracts)
    a0_add_registration_lane_test(m2_fixed_composite_condition_v3_contracts tests/fixed_composite_condition_v3_tests.cpp
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
    target_link_libraries(m2_fixed_composite_condition_v3_contracts PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite_condition_writer)
    a0_add_registration_lane_test(m2_fixed_composite_tool_v3_contracts tests/fixed_composite_tool_v3_tests.cpp
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
    target_include_directories(m2_fixed_composite_tool_v3_contracts PRIVATE src/phase0/include src/common/include)
    target_link_libraries(m2_fixed_composite_tool_v3_contracts PRIVATE a0_m2_fixed_composite_v2 a0_m2_fixed_composite_condition_writer)
    # The placement of the two cameras (#463): the quarter turn (header only), the placement and the forms that carry it (condition v4, profile
    # 2.1.0, the provisional condition), and the layout record's reader. Camera and file free (the settings are temporary folders).
    a0_add_registration_lane_test(m2_quarter_turn_contracts tests/quarter_turn_tests.cpp)
    target_include_directories(m2_quarter_turn_contracts PRIVATE src/m2/include src/common/include)
    a0_add_registration_lane_test(m2_rig_placement_contracts tests/rig_placement_tests.cpp
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
    target_include_directories(m2_rig_placement_contracts PRIVATE src/phase0/include src/common/include)
    target_link_libraries(m2_rig_placement_contracts PRIVATE a0_m2_fixed_composite_recalibration a0_m2_fixed_composite_v2 a0_m2_fixed_composite_condition_writer
        ole32 windowscodecs a0_live_view_map_nominal)
    a0_add_registration_lane_test(m2_rig_layout_record_contracts tests/rig_layout_record_tests.cpp)
    target_include_directories(m2_rig_layout_record_contracts PRIVATE src/phase0/include src/common/include)
    target_link_libraries(m2_rig_layout_record_contracts PRIVATE a0_m2_fixed_composite_v2)
    # Recalibration of camera B from one pair (#434): the kind recalibrated of the condition v3, the pose baked into a new draft profile, the
    # candidate revision and its checks, and the whole path on rendered synthetic pairs. Camera and file free (the settings are a temporary folder).
    a0_add_registration_lane_test(m2_fixed_composite_recalibration_contracts tests/fixed_composite_recalibration_tests.cpp
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
    target_include_directories(m2_fixed_composite_recalibration_contracts PRIVATE src/phase0/include src/common/include)
    target_link_libraries(m2_fixed_composite_recalibration_contracts PRIVATE a0_m2_fixed_composite_recalibration ole32 windowscodecs a0_m2_fixed_composite_condition_writer a0_live_view_map_nominal)
    a0_add_registration_lane_test(m2_capture_registration_contracts tests/capture_registration_tests.cpp)
    target_link_libraries(m2_capture_registration_contracts PRIVATE a0_m2_capture_registration a0_m2_fixed_composite_v2)
    if(MSVC)
        # The report v11's checks keep many whole records on the stack of one function at a time; with the frames of what they call, the
        # default 1 MB stack overflows. 8 MB for this test only.
        target_link_options(m2_capture_registration_contracts PRIVATE /STACK:8388608)
    endif()
    # The pure parts of the confirmed position (#437 stage 2): the one written form of a number, the entered amounts and the expression that turns them
    # into a position (against the condition tool's earlier expression), the difference at the seam, and the envelope and cover checks of a hand step.
    a0_add_registration_lane_test(m2_confirmed_position_contracts tests/confirmed_position_tests.cpp
        "${CMAKE_SOURCE_DIR}/tests/fixtures/rig-profile-v2")
    target_link_libraries(m2_confirmed_position_contracts PRIVATE a0_m2_fixed_composite_condition_writer)
    target_include_directories(m2_confirmed_position_contracts PRIVATE src/phase0/include src/common/include)
    target_link_libraries(m2_confirmed_position_contracts PRIVATE a0_m2_confirmed_position a0_m2_fixed_composite_v2)
    # The decision of the photo correction (#437): the table of rows that says whether a position found from the photographs replaces the confirmed
    # one, with its edges, its order and its codes. Header only and linked to no library of the project.
    a0_add_registration_lane_test(m2_photo_correction_contracts tests/photo_correction_tests.cpp)
    target_include_directories(m2_photo_correction_contracts PRIVATE src/m2/include)
    # No caller of the product declares that its live view takes a position corrected from the photos (#437): the declaration keeps its false
    # default until the change that makes a caller's live view take it, with that caller's live/JPEG agreement test (reads the sources; runs nothing).
    add_test(NAME m2_photo_correction_caller_source_contracts
        COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/tests/photo_correction_caller_source_tests.cmake")
    set_tests_properties(m2_photo_correction_caller_source_contracts PROPERTIES TIMEOUT 120)
    a0_add_registration_lane_test(m2_fixed_composite_registration_text_contracts tests/fixed_composite_registration_text_tests.cpp)
    target_include_directories(m2_fixed_composite_registration_text_contracts PRIVATE src/phase0/include)
    target_link_libraries(m2_fixed_composite_registration_text_contracts PRIVATE a0_m2_capture_registration)
    # The live and capture mappings apply the same surface (#434): the live outcome, the capture's level and their drawing, on synthetic scenes;
    # and the rule against the synthetic values of an independent implementation (the fixture's folder is the argument).
    a0_add_registration_lane_test(m2_live_capture_agreement_contracts tests/live_capture_agreement_tests.cpp "${CMAKE_SOURCE_DIR}/tests/fixtures/surface-applied")
    target_include_directories(m2_live_capture_agreement_contracts PRIVATE src/phase0/include src/common/include)
    target_link_libraries(m2_live_capture_agreement_contracts PRIVATE a0_m2_capture_registration a0_m2_fixed_composite_v2 a0_m2_fixed_composite a0_m2_seam_blend a0_m2_content_registration a0_m2_registration_pose a0_m2_render a0_live_view_map_nominal)

    # Parallax scene generator (#417 S3, docs/design/fixed-composite-registration.md, parallax correction 11.10): paper-height
    # fields to the raw images of A and B and their truth, and the checks of the generator itself. Test-only (tests/parallax_scene.hpp
    # is not included by product code). It links the render types and the pose model only: never the estimator, the seam gate or the
    # fixed-composite mappings. Camera and file free.
    add_executable(m2_parallax_scene_contracts tests/parallax_scene_tests.cpp)
    target_link_libraries(m2_parallax_scene_contracts PRIVATE a0_m2_registration_pose a0_m2_render)
    a0_defer_to_end_of_configure(a0_assert_no_link_dependency m2_parallax_scene_contracts
        FORBIDDEN_LIBRARIES ole32 windowscodecs bcrypt a0_m2_content_registration a0_m2_seam_gate a0_m2_fixed_composite_maps)
    if(MSVC)
        target_compile_options(m2_parallax_scene_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_parallax_scene_contracts COMMAND m2_parallax_scene_contracts)
    set_tests_properties(m2_parallax_scene_contracts PROPERTIES TIMEOUT 1800)
    add_executable(m2_stitch_correction_job_contracts tests/stitch_correction_job_tests.cpp)
    target_link_libraries(m2_stitch_correction_job_contracts PRIVATE a0_m2_stitch_correction_job)
    if(MSVC)
        target_compile_options(m2_stitch_correction_job_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_stitch_correction_job_contracts COMMAND m2_stitch_correction_job_contracts
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/stitch-correction")
    target_link_libraries(m2_document_render_contracts PRIVATE a0_m2_render)
    add_executable(m2_document_render_mtf_contracts tests/document_render_mtf_tests.cpp)
    target_link_libraries(m2_document_render_mtf_contracts PRIVATE a0_m2_render)
    if(MSVC)
        target_compile_options(m2_document_render_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
        target_compile_options(m2_document_render_mtf_contracts PRIVATE /W4 /permissive- /EHsc /fp:precise)
    endif()
    add_test(NAME m2_document_render_contracts COMMAND m2_document_render_contracts)
    add_test(NAME m2_document_render_mtf_contracts COMMAND m2_document_render_mtf_contracts)
    # Synthetic pair generator contracts (issue #269). The generator and the
    # adapter run as separate processes; the test itself links only the generator.
    add_executable(m2_synthetic_pair_contracts tests/synthetic_pair_tests.cpp)
    target_link_libraries(m2_synthetic_pair_contracts PRIVATE a0_m2_synthetic_pair)
    # The publish contract test calls the internal PublishAll.
    target_include_directories(m2_synthetic_pair_contracts PRIVATE src/m2)
    target_compile_definitions(m2_synthetic_pair_contracts PRIVATE UNICODE _UNICODE NOMINMAX)
    add_dependencies(m2_synthetic_pair_contracts
        A0CameraStitcher.SyntheticPairGenerator A0CameraStitcher.M2Adapter)
    if(MSVC)
        target_compile_options(m2_synthetic_pair_contracts PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(m2_synthetic_pair_contracts PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    a0_defer_to_end_of_configure(a0_assert_no_product_stitch_dependency m2_synthetic_pair_contracts)
    find_program(A0_POWERSHELL_EXECUTABLE NAMES pwsh powershell REQUIRED)
    add_test(NAME m2_synthetic_pair_contracts
        COMMAND m2_synthetic_pair_contracts
            --generator $<TARGET_FILE:A0CameraStitcher.SyntheticPairGenerator>
            --adapter $<TARGET_FILE:A0CameraStitcher.M2Adapter>
            --spec "${CMAKE_SOURCE_DIR}/tests/fixtures/synthetic-pair/two-camera-bodies-rotated.spec.json"
            --powershell "${A0_POWERSHELL_EXECUTABLE}"
            --profile-schema "${CMAKE_SOURCE_DIR}/docs/schemas/rig-profile.v2.schema.json")
    set_tests_properties(m2_synthetic_pair_contracts PROPERTIES TIMEOUT 1800)
    add_test(NAME m2_link_isolation_contracts
        COMMAND "${CMAKE_COMMAND}"
            "-DISOLATION_MODULE=${CMAKE_SOURCE_DIR}/cmake/a0_link_isolation.cmake"
            "-DTEST_ROOT=${CMAKE_BINARY_DIR}/link-isolation-contracts"
            -P "${CMAKE_SOURCE_DIR}/tests/link_isolation_tests.cmake")
    # The measured Live View map S: the check at the end of configure on small configure-only projects (an ALIAS, an IMPORTED target, a /I
    # or /FI option, a precompiled header, the flags, a path in another case or with backslashes, a subdirectory and a value with a leading
    # zero are refused; the window's private link and the nominal and synthetic folders pass), and where the tracked files may name it.
    add_test(NAME m2_live_view_map_isolation_contracts
        COMMAND "${CMAKE_COMMAND}"
            "-DLIVE_VIEW_MAP_MODULE=${CMAKE_SOURCE_DIR}/cmake/a0_live_view_map.cmake"
            "-DTEST_ROOT=${CMAKE_BINARY_DIR}/live-view-map-isolation-contracts"
            -P "${CMAKE_SOURCE_DIR}/tests/live_view_map_isolation_tests.cmake")
    # The check configures a series of small projects, one after another, and takes minutes while another heavy check runs beside it, so the
    # limit leaves room for that. The same holds for the Agent's one below.
    set_tests_properties(m2_live_view_map_isolation_contracts PROPERTIES TIMEOUT 900)
    find_package(Git QUIET)
    add_test(NAME live_view_map_lexical_contracts
        COMMAND "${CMAKE_COMMAND}" "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}" "-DGIT=${GIT_EXECUTABLE}"
            -P "${CMAKE_SOURCE_DIR}/tests/live_view_map_lexical_tests.cmake")
    set_tests_properties(live_view_map_lexical_contracts PROPERTIES TIMEOUT 300)
    # The configure-time stops of the WPD Camera Agent on small configure-only projects (made-up values; nothing is compiled).
    add_test(NAME wpd_camera_agent_isolation_contracts
        COMMAND "${CMAKE_COMMAND}"
            "-DAGENT_MODULE=${CMAKE_SOURCE_DIR}/cmake/a0_wpd_camera_agent_isolation.cmake"
            "-DLIVE_VIEW_MAP_MODULE=${CMAKE_SOURCE_DIR}/cmake/a0_live_view_map.cmake"
            "-DTEST_ROOT=${CMAKE_BINARY_DIR}/wpd-camera-agent-isolation-contracts"
            -P "${CMAKE_SOURCE_DIR}/tests/wpd_camera_agent_isolation_tests.cmake")
    set_tests_properties(wpd_camera_agent_isolation_contracts PROPERTIES TIMEOUT 900)

    find_program(A0_POWERSHELL_EXECUTABLE NAMES pwsh powershell REQUIRED)
    add_executable(a0_pc_direct_summary_v2_fixture
        src/phase0/main.cpp)
    target_link_libraries(a0_pc_direct_summary_v2_fixture PRIVATE
        a0_phase0_core)
    target_compile_definitions(a0_pc_direct_summary_v2_fixture PRIVATE
        A0_PC_DIRECT_SUMMARY_V2_E2E_FIXTURE=1)
    if(MSVC)
        target_compile_options(a0_pc_direct_summary_v2_fixture PRIVATE
            /W4 /permissive- /EHsc)
    else()
        target_compile_options(a0_pc_direct_summary_v2_fixture PRIVATE
            -Wall -Wextra -Wpedantic)
    endif()
    add_test(
        NAME pc_direct_summary_v2_e2e
        COMMAND "${A0_POWERSHELL_EXECUTABLE}" -NoProfile -File
            "${CMAKE_SOURCE_DIR}/scripts/Test-PcDirectSummaryV2E2e.ps1"
            -FixtureExe $<TARGET_FILE:a0_pc_direct_summary_v2_fixture>)
    add_test(
        NAME m2_pregate_assets
        COMMAND "${A0_POWERSHELL_EXECUTABLE}" -NoProfile -File "${CMAKE_SOURCE_DIR}/scripts/Test-M2PreGateAssets.ps1")
    add_test(
        NAME m2_corpus_contracts
        COMMAND "${A0_POWERSHELL_EXECUTABLE}" -NoProfile -File "${CMAKE_SOURCE_DIR}/scripts/Test-M2CorpusContracts.ps1")
    add_test(
        NAME m2_rig_profile_v2_schema
        COMMAND "${A0_POWERSHELL_EXECUTABLE}" -NoProfile -File "${CMAKE_SOURCE_DIR}/scripts/Test-RigProfileV2Schema.ps1")
    add_test(
        NAME m2_calibration_observation_session_schema
        COMMAND "${A0_POWERSHELL_EXECUTABLE}" -NoProfile -File "${CMAKE_SOURCE_DIR}/scripts/Test-CalibrationObservationSessionSchema.ps1")
endif()

# Source, link and entry checks of the production WPD Camera Agent (#351). They read files and the linker map; the one that runs the Agent
# runs it with wrong arguments only, so it ends in the argument check and never takes the camera-control lease.
#  - Custom targets preprocess every source that is compiled into the Agent (the sources of the executable and of the static libraries it
#    links; the lists are in cmake/a0_wpd_camera_agent_isolation.cmake, and configure stops when the Agent has a source that is not on them)
#    and tests/wpd_camera_agent_product_path_probe.cpp (the product camera, its core and its gate), with the definitions, include paths and
#    options of the Agent target. They run on every build, so the text that the checks read is never older than the headers.
#  - wpd_camera_agent_source_contracts: forbidden words, #if, environment and registry reads, and the one send port behind the gate, over all
#    of those translation units; the names of the estimate of the live C at their fixed paths and counts only (the main gives its entrance).
#  - wpd_camera_agent_map_contracts: the linker map of the Agent holds no development, SDK, card-deletion or environment-reading symbol, no
#    condition writer or development capture path, the estimate of the live C from the main object only, and holds the stage 3 dispatcher.
#  - wpd_camera_agent_entry_contracts: three options only, arguments checked before the lease, the stage 3 dispatcher and session in the
#    main; bad invocations exit with 2.
#  - wpd_camera_agent_session_contracts: the session source does not call a function that sends to the camera, and the files of the
#    estimate's path name nothing of the way to the camera (the frame, hand lane, placement and stage 2 hand headers included).
#  - wpd_camera_agent_estimate_header_contracts: the estimate header holds its nine directives and its three definitions only, the body of
#    its entrance is the fixed one, and it names no word of the file system or the record writer; it reads that one file.
#  - wpd_camera_agent_settings_write_binary_contracts: the strings of the built Agent hold the lines of the camera settings write in the
#    opt-in build and none in the standard one, and the development preview's lines of that write in neither.
#  The camera settings write of the Agent (A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE) is read by the source, map and object checks through
#  -DSETTINGS_WRITE_ENABLED: its files, words, counts and whole functions (tests/wpd_camera_agent_settings_write_source.cmake and the blind
#  copies in tests/wpd_camera_agent_settings_write_blind.cmake), the one object that may hold its symbols and record-file calls, and the
#  isolation check that refuses the units of the wrong option. The one-button recalibration (A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION) is read
#  the same way through -DRECALIBRATION_ENABLED: the unit of its option, its words and headers, and the objects of its two units.
if(BUILD_TESTING AND A0_BUILD_WPD_CAMERA_AGENT AND MSVC)
    set(a0_agent_check_dir "${CMAKE_BINARY_DIR}/wpd_camera_agent_source_check")
    set(a0_agent_definitions "$<TARGET_PROPERTY:A0CameraStitcher.WpdCameraAgent,COMPILE_DEFINITIONS>")
    set(a0_agent_includes "$<TARGET_PROPERTY:A0CameraStitcher.WpdCameraAgent,INCLUDE_DIRECTORIES>")
    set(a0_agent_options "$<TARGET_PROPERTY:A0CameraStitcher.WpdCameraAgent,COMPILE_OPTIONS>")
    set(a0_agent_preprocess_flags /nologo /P /utf-8 /std:c++20
        "${a0_agent_options}"
        "$<$<BOOL:${a0_agent_definitions}>:-D$<JOIN:${a0_agent_definitions},$<SEMICOLON>-D>>"
        "$<$<BOOL:${a0_agent_includes}>:-I$<JOIN:${a0_agent_includes},$<SEMICOLON>-I>>")
    add_custom_target(A0CameraStitcher.WpdCameraAgent.Preprocess ALL
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${a0_agent_check_dir}"
        COMMAND "${CMAKE_CXX_COMPILER}" ${a0_agent_preprocess_flags} "/Fi${a0_agent_check_dir}/agent_main.i"
            "${CMAKE_SOURCE_DIR}/${A0_WPD_CAMERA_AGENT_MAIN_SOURCE}"
        COMMAND "${CMAKE_CXX_COMPILER}" ${a0_agent_preprocess_flags} "/Fi${a0_agent_check_dir}/product_path.i"
            "${CMAKE_SOURCE_DIR}/tests/wpd_camera_agent_product_path_probe.cpp"
        COMMAND_EXPAND_LISTS VERBATIM
        COMMENT "Preprocessing the Agent sources for the source checks")
    # The other sources of the executable and the sources of the libraries it links (the libraries are preprocessed with the options of the
    # Agent: the checks read words and conditionals, which do not depend on the library's own options).
    set(a0_agent_other_units ${A0_WPD_CAMERA_AGENT_ALLOWED_SOURCES} ${A0_WPD_CAMERA_AGENT_ALLOWED_LIBRARY_SOURCES})
    set(a0_agent_unit_names "")
    list(REMOVE_ITEM a0_agent_other_units "${A0_WPD_CAMERA_AGENT_MAIN_SOURCE}")
    set(a0_agent_unit_list "")
    foreach(a0_unit IN LISTS a0_agent_other_units)
        get_filename_component(a0_unit_name "${a0_unit}" NAME_WE)
        if(a0_unit_name IN_LIST a0_agent_unit_names)
            message(FATAL_ERROR "Duplicate Agent preprocessing output name: ${a0_unit_name}")
        endif()
        list(APPEND a0_agent_unit_names "${a0_unit_name}")
        add_custom_command(TARGET A0CameraStitcher.WpdCameraAgent.Preprocess POST_BUILD
            COMMAND "${CMAKE_CXX_COMPILER}" ${a0_agent_preprocess_flags} "/Fi${a0_agent_check_dir}/unit_${a0_unit_name}.i"
                "${CMAKE_SOURCE_DIR}/${a0_unit}"
            COMMAND_EXPAND_LISTS VERBATIM)
        list(APPEND a0_agent_unit_list "${a0_agent_check_dir}/unit_${a0_unit_name}.i")
    endforeach()
    list(LENGTH a0_agent_other_units a0_agent_unit_count)
    string(REPLACE ";" "|" a0_agent_unit_list "${a0_agent_unit_list}")
    add_test(NAME wpd_camera_agent_source_contracts
        COMMAND "${CMAKE_COMMAND}"
            "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}"
            "-DAGENT_PP=${a0_agent_check_dir}/agent_main.i"
            "-DUNIT_PP_LIST=${a0_agent_unit_list}"
            "-DUNIT_COUNT=${a0_agent_unit_count}"
            "-DRECORDING_DESTINATION_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_RECORDING_DESTINATION}"
            "-DLIVE_FOCUS_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS}"
            "-DLIVE_AF_AREA_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA}"
            "-DLIVE_AF_AREA_JOINED_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED}"
            "-DLIVE_OPEN_CAPTURE_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE}"
            "-DSETTINGS_WRITE_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE}"
            "-DRECALIBRATION_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION}"
            "-DBINARY_ROOT=${CMAKE_BINARY_DIR}"
            "-DPRODUCT_PP=${a0_agent_check_dir}/product_path.i"
            "-DCAMERA_HEADER=${CMAKE_SOURCE_DIR}/${A0_WPD_CAMERA_AGENT_CAMERA_HEADER}"
            "-DWORK_DIR=${a0_agent_check_dir}/source_copies"
            -P "${CMAKE_SOURCE_DIR}/tests/wpd_camera_agent_source_tests.cmake")
    set_tests_properties(wpd_camera_agent_source_contracts PROPERTIES TIMEOUT 900)
    add_test(NAME wpd_camera_agent_map_contracts
        COMMAND "${CMAKE_COMMAND}"
            "-DMAP=$<TARGET_FILE_DIR:A0CameraStitcher.WpdCameraAgent>/$<TARGET_FILE_BASE_NAME:A0CameraStitcher.WpdCameraAgent>.map"
            "-DAGENT_PP=${a0_agent_check_dir}/agent_main.i"
            "-DRECORDING_DESTINATION_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_RECORDING_DESTINATION}"
            "-DLIVE_FOCUS_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS}"
            "-DLIVE_AF_AREA_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA}"
            "-DLIVE_AF_AREA_JOINED_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED}"
            "-DLIVE_OPEN_CAPTURE_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE}"
            "-DSETTINGS_WRITE_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE}"
            "-DRECALIBRATION_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION}"
            "-DWORK_DIR=${a0_agent_check_dir}/map_copies"
            -P "${CMAKE_SOURCE_DIR}/tests/wpd_camera_agent_map_tests.cmake")
    # The check reads the whole map once and again for every blindness copy, so its time follows the size of the map: the map of a Debug build
    # is about five times the size of a Release one, which takes about an hour (one run of the Debug set took 56 minutes; four runs stopped at 30 minutes). It runs alone: the checks that configure small projects and the one
    # that reads the objects would otherwise share the time with it and reach their limits.
    set_tests_properties(wpd_camera_agent_map_contracts PROPERTIES TIMEOUT 5400 RUN_SERIAL TRUE)
    get_filename_component(a0_agent_linker_directory "${CMAKE_LINKER}" DIRECTORY)
    find_program(A0_DUMPBIN_EXECUTABLE dumpbin HINTS "${a0_agent_linker_directory}" REQUIRED)
    set(a0_agent_object_targets A0CameraStitcher.WpdCameraAgent ${A0_WPD_CAMERA_AGENT_ALLOWED_LIBRARIES})
    set(a0_agent_object_units "")
    foreach(a0_template_target IN LISTS a0_agent_object_targets)
        get_target_property(a0_native_sources "${a0_template_target}" SOURCES)
        foreach(a0_native_source IN LISTS a0_native_sources)
            get_filename_component(a0_source_file "${a0_native_source}" NAME)
            list(APPEND a0_agent_object_units "${a0_template_target}/${a0_source_file}")
        endforeach()
    endforeach()
    string(REPLACE ";" "|" a0_agent_object_units "${a0_agent_object_units}")
    add_test(NAME wpd_camera_agent_object_contracts
        COMMAND "${CMAKE_COMMAND}"
            "-DDUMPBIN=${A0_DUMPBIN_EXECUTABLE}"
            "-DBINARY_ROOT=${CMAKE_BINARY_DIR}"
            "-DCONFIG=$<CONFIG>"
            "-DOBJECT_UNITS=${a0_agent_object_units}"
            "-DSETTINGS_WRITE_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE}"
            "-DRECALIBRATION_ENABLED=${A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION}"
            -P "${CMAKE_SOURCE_DIR}/tests/wpd_camera_agent_object_tests.cmake")
    set_tests_properties(wpd_camera_agent_object_contracts PROPERTIES TIMEOUT 900)
    add_test(NAME wpd_camera_agent_entry_contracts
        COMMAND "${CMAKE_COMMAND}"
            "-DAGENT_MAIN=${CMAKE_SOURCE_DIR}/src/phase0/wpd_camera_agent_main.cpp"
            "-DAGENT_EXE=$<TARGET_FILE:A0CameraStitcher.WpdCameraAgent>"
            "-DWORK_DIR=${a0_agent_check_dir}/entry_copies"
            -P "${CMAKE_SOURCE_DIR}/tests/wpd_camera_agent_entry_tests.cmake")
    set_tests_properties(wpd_camera_agent_entry_contracts PROPERTIES TIMEOUT 300)
    add_test(NAME wpd_camera_agent_session_contracts
        COMMAND "${CMAKE_COMMAND}"
            "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}"
            "-DWORK_DIR=${a0_agent_check_dir}/session_copies"
            -P "${CMAKE_SOURCE_DIR}/tests/wpd_camera_agent_session_source_tests.cmake")
    set_tests_properties(wpd_camera_agent_session_contracts PROPERTIES TIMEOUT 120)
    # The shape of the estimate header of the live C (#351, #437): its directives, its three definitions and the body of its entrance.
    # It reads that one file, so it needs no build product.
    add_test(NAME wpd_camera_agent_estimate_header_contracts
        COMMAND "${CMAKE_COMMAND}"
            "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}"
            -P "${CMAKE_SOURCE_DIR}/tests/wpd_camera_agent_estimate_header_tests.cmake")
    set_tests_properties(wpd_camera_agent_estimate_header_contracts PROPERTIES TIMEOUT 300)
    # The strings of the built Agent: the camera settings write has its own lines in the opt-in build and none in the standard one, and the
    # development preview's strings of that write stand in neither (#351, #416). It reads the executable, so it runs after the build.
    if(A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE)
        set(a0_settings_write_expect present)
    else()
        set(a0_settings_write_expect absent)
    endif()
    add_test(NAME wpd_camera_agent_settings_write_binary_contracts
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:A0CameraStitcher.WpdCameraAgent>"
            "-DEXPECT=${a0_settings_write_expect}"
            -P "${CMAKE_SOURCE_DIR}/tests/wpd_camera_agent_settings_write_binary_tests.cmake")
    set_tests_properties(wpd_camera_agent_settings_write_binary_contracts PROPERTIES TIMEOUT 300)
endif()
