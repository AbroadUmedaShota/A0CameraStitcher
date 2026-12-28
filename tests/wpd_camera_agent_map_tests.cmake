# Link check of the production WPD Camera Agent (link map). Reads the linker map of the built Agent and runs nothing.
#
# The source checks (wpd_camera_agent_source_tests.cmake) see the Agent's own translation unit. They cannot see what a linked library or
# an object file brings along, so this reads the map of the executable that came out:
#   - no symbol of a development path (the development allowlists, the AF and focus drive, the still and settings paths, the probe, the
#     Nikon SDK, the card deletion, the development identity map location, an environment read) is linked in;
#   - no object file of a development or SDK source (wpd_transport, nikon_*, wpd_dual_preview_*, wpd_settings_*, wpd_recalibration_*) is linked
#     in, and no object of phase0.cpp at all (the identity map has its own source);
#   - no condition writer and no identity-map writer is linked; the estimate of the live C (#351, #437) is linked from the Agent's main
#     object only: every symbol that names one of estimate_symbols comes from wpd_camera_agent_main.obj, and the entrance is seen (the
#     main unit alone reads the estimate header; the source checks fix where its names stand). The development preview's follow-up tracker
#     and its uncalibrated translation candidate are not linked;
#   - the stage 3 dispatcher and the real record root provider are in the map;
#   - the check is not blind: the executable's own entry and the process lease are seen, and the check fails on a copy of the map with one
#     forbidden symbol or object added. Copies are written to a temporary folder and removed afterwards.
# The names are looked for in the map of either configuration (Debug keeps functions that nothing calls, Release drops them; a name that is
# not linked is in neither).
# The Agent holds the product camera, so a symbol of the product gate must be in the map too (a map that shows no product symbol proves
# nothing about the product path). Whether the Agent holds it is read from the preprocessed main unit, not from the map or the source text:
# the main unit must show the gate type.
#
# -DMAP=<A0CameraStitcher.WpdCameraAgent.map> -DAGENT_PP=<the preprocessed main unit> -DWORK_DIR=<temporary folder>
# -DRECORDING_DESTINATION_ENABLED, -DLIVE_FOCUS_ENABLED, -DSETTINGS_WRITE_ENABLED: the three opt-in parts of the dedicated Agent build (all OFF
# in the standard build).
# -DLIVE_OPEN_CAPTURE_ENABLED: the capture with Live View open, which stands on the focus press (OFF in the standard build; see below).
# The camera settings write (#351, #416): the standard build links the disabled object of it and no symbol of its words (WpdSettings...,
# D810SettingsWrite...); the opt-in build links the enabled object, and every symbol that names one of those words comes from that object
# alone, like the estimate from the main object. The factory is the anchor of both: it is seen, and from the object of the option.
if(NOT DEFINED SETTINGS_WRITE_ENABLED)
    set(SETTINGS_WRITE_ENABLED OFF)
endif()
# The one-button recalibration (#351, #439; -DRECALIBRATION_ENABLED): the standard build links the disabled object of it and no symbol of the
# calibration's parts (recalibration_symbols); the opt-in build links the enabled object and not the disabled one.
if(NOT DEFINED RECALIBRATION_ENABLED)
    set(RECALIBRATION_ENABLED OFF)
endif()
# The move of the AF frame (-DLIVE_AF_AREA_ENABLED, from A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA; it needs the focus press): its functions are
# inline like the focus press's, so the build with it is not asked to show them and no rule of this file is loosened for it. The checks below
# that a build without the focus press links none of the AF frame's symbols (the standard build) are unchanged.
if(NOT DEFINED LIVE_AF_AREA_ENABLED)
    set(LIVE_AF_AREA_ENABLED OFF)
endif()
# The move of both AF frames from the merged picture (-DLIVE_AF_AREA_JOINED_ENABLED, from A0_BUILD_WPD_CAMERA_AGENT_LIVE_AF_AREA_JOINED; #442; it needs
# the move of the AF frame). Its functions are inline or templates like the others, so a build with it is not asked to show them; a build without
# it must link none of its symbols (the product-side names only: the protocol, the session and the dispatcher carry the word AfAreaJoined in every
# build). The second press of a double click on that picture was withdrawn (#444) and removed (#456): no build links its names.
if(NOT DEFINED LIVE_AF_AREA_JOINED_ENABLED)
    set(LIVE_AF_AREA_JOINED_ENABLED OFF)
endif()
if(LIVE_AF_AREA_JOINED_ENABLED AND NOT LIVE_AF_AREA_ENABLED)
    message(FATAL_ERROR "wpd camera agent map check: LIVE_AF_AREA_JOINED_ENABLED needs LIVE_AF_AREA_ENABLED")
endif()
# The capture with Live View open (-DLIVE_OPEN_CAPTURE_ENABLED, from A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE; #426 stage 4, ADR-0044; it needs
# the focus press). The function that installs the hold of the Live View sessions (InstallWpdAgentLiveOpenCapture) and the stage 2 session's
# request of the hold (BeginStillHold) are templates that only the header of the option's folder on reaches, so a build with the option is not
# asked to show them, and a build without it must link neither. The loan of a session itself (wpd_product_live_loan.hpp) comes with the
# cameras of the focus builds: the standard build links none of it.
if(NOT DEFINED LIVE_OPEN_CAPTURE_ENABLED)
    set(LIVE_OPEN_CAPTURE_ENABLED OFF)
endif()
if(LIVE_OPEN_CAPTURE_ENABLED AND NOT LIVE_FOCUS_ENABLED)
    message(FATAL_ERROR "wpd camera agent map check: LIVE_OPEN_CAPTURE_ENABLED needs LIVE_FOCUS_ENABLED")
endif()
foreach(required MAP AGENT_PP WORK_DIR)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "wpd camera agent map check: ${required} is not given")
    endif()
endforeach()
foreach(input MAP AGENT_PP)
    if(NOT EXISTS "${${input}}")
        message(FATAL_ERROR "wpd camera agent map check: ${input} does not exist (${${input}}); build the Agent and its check target first (the map is written by the link)")
    endif()
endforeach()

set(forbidden_symbols
    AllowedD810PreviewRequest AdmitD810PreviewDispatch DispatchAfPoint PreviewFocus AllowedWpdStillRequest LiveCaptureProbe
    PreviewSessionOwner DeleteRecoveredObject NikonSdk Maid DefaultIdentityMapPath EnvironmentValue RealEnvironmentVariable
    ApplyTimeoutEnvironmentOverrides
    # The development window's AF point words.
    AllowedPreviewAfPointRequest AdmitPreviewAfPointDispatch BuildPreviewAfPointRequest RunPreviewAfPoint
    # Functions that read the environment. The Agent never reads it; a symbol of one of them in the map means the Agent or something it
    # links calls it (the C runtime of the Agent is the dynamic one and brings none of these into the map).
    GetEnvironmentVariableW GetEnvironmentVariableA GetEnvironmentStringsW GetEnvironmentStringsA ExpandEnvironmentStringsW
    ExpandEnvironmentStringsA getenv _wgetenv _dupenv_s _wdupenv_s
    # The writers of a condition: the Agent reads conditions. The development preview's follow-up tracker and its uncalibrated translation
    # candidate: the Agent's estimate is the entrance below, nothing that follows or guesses the position in the background.
    LiveRegistrationTracker EstimatePreviewTranslation
    @caller@record_store@ @test_seam@record_store@
    SetAfterReviewJpegTestHook SetBeforeReviewReturnTestHook SetReviewDeadlineExpiresAtCheckTestHook SetBeforeReviewJpegRasterTestHook
    WriteFixedCompositeCondition CopyFixedCompositeProfile
    # The writing half of the identity map (wpd_identity_write.cpp), by its decorated names.
    ?Save@IdentityMap@phase0@a0@@ ?Bind@IdentityMap@phase0@a0@@)
# The words of the camera settings write (the shared write path of the development preview and the Agent's unit of the option): forbidden
# symbols in the standard build, allowed from the object of the option only in the opt-in build.
set(settings_write_symbols WpdSettings D810SettingsWrite)
if(NOT SETTINGS_WRITE_ENABLED)
    list(APPEND forbidden_symbols ${settings_write_symbols})
endif()
# The names of the calibration's parts (the flow, the job, the confirmation, the reader of the mark, the desk, its sinks and the layer of the
# boundary over it): forbidden symbols in the standard build.
set(recalibration_symbols RecalibrationFlowApply RunRecalibrationJobCore RunRecalibrationConfirmCore ReadRecalibrationMark
    WpdAgentRecalibrationDesk WpdAgentRecalibrationOver WpdAgentRecalibrationRecordSink WpdAgentRecalibrationConfirmSink)
if(NOT RECALIBRATION_ENABLED)
    list(APPEND forbidden_symbols ${recalibration_symbols})
endif()
set(settings_write_alternatives "WpdSettings|D810SettingsWrite|kSetDevicePropValue")
set(settings_write_object_regex "[ \t]wpd_agent_settings_write([.]cpp)?[.]obj[ \t]*$")
set(settings_write_disabled_regex "[ \t]wpd_agent_settings_write_disabled([.]cpp)?[.]obj[ \t]*$")
# Object files that must not be linked (lower case; the object column of the map is `library:object` or `object`).
set(forbidden_object_regex "[ :](wpd_transport|nikon_[a-z0-9_]*|wpd_dual_preview_[a-z0-9_]*|wpd_settings_[a-z0-9_]*|wpd_recalibration_[a-z0-9_]*|caller_paths|record_root_test_seam|still_review_folder_reserve|still_review_test_hooks|offline_stitcher)([.]cpp)?[.]obj")
# The condition and identity writers are absent; the content estimator is used for still capture.
set(writer_object_regex "[ :](fixed_composite_condition_write[a-z0-9_]*|wpd_identity_write)([.]cpp)?[.]obj")
set(phase0_object_regex "[ :]phase0([.]cpp)?[.]obj")
# The names of the estimate of the live C, each allowed from the Agent's main object only (named here one by one; the estimate on a grid,
# EstimateRegistrationOnGrid, is the content estimator's own and comes from its library as before).
set(estimate_symbols EstimateLiveRegistration LiveEstimateDetail ConnectedLiveEstimatorEntrance)
set(estimate_object_regex "[ \t]wpd_camera_agent_main([.]cpp)?[.]obj[ \t]*$")

# Returns the violations of one map text.
function(a0_check_map text engaged out)
    set(violations "")
    string(REPLACE "\r\n" "\n" text "${text}")
    string(REPLACE ";" "@SC@" text "${text}")
    string(REPLACE "[" "@LB@" text "${text}")
    string(REPLACE "]" "@RB@" text "${text}")
    string(LENGTH "${text}" total)
    if(total LESS 20000)
        list(APPEND violations "the map is too short (${total} characters): the check may be blind")
    endif()
    foreach(symbol IN LISTS forbidden_symbols)
        string(FIND "${text}" "${symbol}" at)
        if(NOT at EQUAL -1)
            list(APPEND violations "the map names ${symbol}")
        endif()
    endforeach()
    # The estimate: every line that names it ends with the main object (the lines hold no list syntax: ; [ ] are replaced above and a line
    # with a backslash is read with it turned into /).
    string(REPLACE "\\" "/" estimate_text "${text}")
    list(JOIN estimate_symbols "|" estimate_alternatives)
    string(REGEX MATCHALL "\n[^\n]*(${estimate_alternatives})[^\n]*" estimate_lines "${estimate_text}")
    set(estimate_reported "")
    foreach(line IN LISTS estimate_lines)
        if(NOT line MATCHES "${estimate_object_regex}")
            string(REGEX MATCH "${estimate_alternatives}" symbol "${line}")
            if(NOT symbol IN_LIST estimate_reported)
                list(APPEND estimate_reported "${symbol}")
                list(APPEND violations "the map names ${symbol} from an object other than the Agent's main")
            endif()
        endif()
    endforeach()
    if(NOT "${text}" MATCHES "ConnectedLiveEstimatorEntrance")
        list(APPEND violations "the entrance of the estimate is not in the map: the check of where the estimate comes from may be blind")
    endif()
    string(TOLOWER "${text}" lower)
    set(line_start "\n [0-9a-f][0-9a-f][0-9a-f][0-9a-f]:[0-9a-f]+[^\n]*")
    set(recording_destination_object "${line_start}[ :]wpd_agent_recording_destination([.]cpp)?[.]obj")
    if(RECORDING_DESTINATION_ENABLED)
        if(NOT lower MATCHES "${recording_destination_object}" OR lower MATCHES "[ :]wpd_agent_recording_destination_disabled([.]cpp)?[.]obj")
            list(APPEND violations "the opt-in recording destination build must link only its enabled implementation")
        endif()
    elseif(lower MATCHES "${recording_destination_object}" OR lower MATCHES "wpdrecordingdestinationport|recordingdestinationcameraaccess")
        list(APPEND violations "the standard build links recording destination preparation hardware access")
    endif()
    # The camera settings write (#351, #416). The factory (MakeWpdAgentSettingsWrite) is the anchor: the main calls it in both builds, so a map
    # without it proves nothing about where the settings write comes from. The objects are named in the map by their own source.
    set(settings_write_enabled_line "${line_start}[ :]wpd_agent_settings_write([.]cpp)?[.]obj")
    set(settings_write_disabled_line "${line_start}[ :]wpd_agent_settings_write_disabled([.]cpp)?[.]obj")
    string(REGEX MATCHALL "\n[^\n]*MakeWpdAgentSettingsWrite[^\n]*" factory_lines "${estimate_text}")
    if(NOT factory_lines)
        list(APPEND violations "the factory of the settings write is not in the map: the check of where its symbols come from may be blind")
    endif()
    if(SETTINGS_WRITE_ENABLED)
        if(NOT lower MATCHES "${settings_write_enabled_line}" OR lower MATCHES "${settings_write_disabled_line}")
            list(APPEND violations "the opt-in settings write build must link only its enabled settings write implementation")
        endif()
        # Every line that names a word of the settings write ends with the object of the option (the lines hold no list syntax: ; [ ] are
        # replaced above and a line with a backslash is read with it turned into /).
        string(REGEX MATCHALL "\n[^\n]*(${settings_write_alternatives})[^\n]*" settings_write_lines "${estimate_text}")
        set(settings_write_reported "")
        foreach(line IN LISTS settings_write_lines)
            if(NOT line MATCHES "${settings_write_object_regex}")
                string(REGEX MATCH "${settings_write_alternatives}" symbol "${line}")
                if(NOT symbol IN_LIST settings_write_reported)
                    list(APPEND settings_write_reported "${symbol}")
                    list(APPEND violations "the map names ${symbol} from an object other than the settings write source")
                endif()
            endif()
        endforeach()
        foreach(line IN LISTS factory_lines)
            if(NOT line MATCHES "${settings_write_object_regex}")
                list(APPEND violations "the factory of the settings write comes from an object other than the settings write source")
                break()
            endif()
        endforeach()
    else()
        if(lower MATCHES "${settings_write_enabled_line}")
            list(APPEND violations "the standard build links the camera settings write")
        endif()
        if(NOT lower MATCHES "${settings_write_disabled_line}")
            list(APPEND violations "the standard build must link its disabled settings write implementation")
        endif()
        foreach(line IN LISTS factory_lines)
            if(NOT line MATCHES "${settings_write_disabled_regex}")
                list(APPEND violations "the factory of the settings write comes from an object other than the disabled settings write source")
                break()
            endif()
        endforeach()
    endif()
    # The entrance over a given record and access (MakeWpdAgentSettingsWriteOver, #351, #416): the factory is its only caller. The opt-in build links
    # it from the object of the option alone and the map shows it; the standard build links it from no object.
    string(REGEX MATCHALL "\n[^\n]*MakeWpdAgentSettingsWriteOver[^\n]*" over_lines "${estimate_text}")
    if(SETTINGS_WRITE_ENABLED)
        if(NOT over_lines)
            list(APPEND violations "the entrance of the settings write over a given record is not in the map: the check of where it comes from may be blind")
        endif()
        foreach(line IN LISTS over_lines)
            if(NOT line MATCHES "${settings_write_object_regex}")
                list(APPEND violations "the entrance of the settings write over a given record comes from an object other than the settings write source")
                break()
            endif()
        endforeach()
    elseif(over_lines)
        list(APPEND violations "the standard build links the entrance of the settings write over a given record")
    endif()
    # The focus press is linked only in the build with A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON. Its functions are inline, so the focus
    # build is not asked to show them (the source checks read that build's text); the standard build must not show any of them.
    if(NOT LIVE_FOCUS_ENABLED AND "${text}" MATCHES "AdmitFocus|ProductLiveFocusTurn|ProductLiveFocusBetweenFrames|BuildLiveFocusRequest|RunLiveFocus|InstallProductLiveFocus")
        list(APPEND violations "the standard build links the focus press")
    endif()
    # The AF frame is not in the standard build either: the gate declares its entrance and nothing defines it.
    if(NOT LIVE_FOCUS_ENABLED AND "${text}" MATCHES "AdmitAfArea|ReserveAfArea|RunAfAreaReservation|AfAreaBetweenFrames|BuildLiveAfAreaRequest|RunLiveAfArea|ReserveProductLiveAfArea|FollowAfAreaWithFocus|ProductLiveAfAreaMarksOf|ProductLiveAfAreaFocusMarkOf|BuildProductLiveAfAreaMarksAnswer|WpdAgentV3AfAreaMarks")
        list(APPEND violations "the standard build links the AF frame")
    endif()
    # The capture with Live View open (#426 stage 4) is linked only in the build of its option: without it nothing reaches the function that
    # installs the hold or the stage 2 session's request of the hold. The loan of a session is not in the standard build at all.
    if(NOT LIVE_OPEN_CAPTURE_ENABLED AND "${text}" MATCHES "InstallWpdAgentLiveOpenCapture|BeginStillHold")
        list(APPEND violations "a build without the capture with Live View open links the request of the hold of the Live View sessions")
    endif()
    if(NOT LIVE_FOCUS_ENABLED AND "${text}" MATCHES "ProductLiveLoan|LiveLoanHold")
        list(APPEND violations "the standard build links the loan of a Live View session")
    endif()
    # The merged picture (#442) is linked only in the build of its option; the second press of a double click on it is linked in no build.
    if(NOT LIVE_AF_AREA_JOINED_ENABLED AND "${text}" MATCHES "ProductLiveAfAreaJoined|WpdAgentV3AfAreaJoined|WpdAgentV3AfClick")
        list(APPEND violations "a build without the move on the merged picture links it")
    endif()
    if("${text}" MATCHES "FollowAfAreaWithFocus|FollowProductLiveAfAreaJoined|ProductLiveAfAreaJoinedFollow")
        list(APPEND violations "a build links the second press of the merged picture, which was removed")
    endif()
    # The one-button recalibration: the object of the option is linked, and not the other one (the main calls the factory in both builds).
    set(recalibration_enabled_line "${line_start}[ :]wpd_agent_recalibration([.]cpp)?[.]obj")
    set(recalibration_disabled_line "${line_start}[ :]wpd_agent_recalibration_disabled([.]cpp)?[.]obj")
    if(RECALIBRATION_ENABLED)
        if(NOT lower MATCHES "${recalibration_enabled_line}" OR lower MATCHES "${recalibration_disabled_line}")
            list(APPEND violations "the opt-in recalibration build must link only its enabled recalibration implementation")
        endif()
    else()
        if(lower MATCHES "${recalibration_enabled_line}")
            list(APPEND violations "the standard build links the one-button recalibration")
        endif()
        if(NOT lower MATCHES "${recalibration_disabled_line}")
            list(APPEND violations "the standard build must link its disabled recalibration implementation")
        endif()
    endif()
    string(REGEX MATCHALL "${line_start}${forbidden_object_regex}" development_lines "${lower}")
    if(development_lines)
        list(APPEND violations "an object of a development or SDK source is linked (wpd_transport, nikon_*, wpd_dual_preview_*, wpd_settings_*, wpd_recalibration_*)")
    endif()
    string(REGEX MATCHALL "${line_start}${writer_object_regex}" writer_lines "${lower}")
    if(writer_lines)
        list(APPEND violations "an object of a condition or identity writer is linked")
    endif()
    string(REGEX MATCHALL "${line_start}${phase0_object_regex}" phase0_lines "${lower}")
    if(phase0_lines)
        list(APPEND violations "an object of phase0.cpp is linked")
    endif()
    string(REGEX MATCHALL "\n [0-9a-f][0-9a-f][0-9a-f][0-9a-f]:" symbol_lines "${lower}")
    # Anchors: the entry and the process lease are product symbols that must be seen.
    list(LENGTH symbol_lines symbol_count)
    if(symbol_count LESS 500)
        list(APPEND violations "the map has ${symbol_count} symbol lines: the check may be blind")
    endif()
    if(NOT "${text}" MATCHES "wmain")
        list(APPEND violations "the entry function is not in the map: the check may be blind")
    endif()
    if(NOT "${text}" MATCHES "HardwareProcessLease")
        list(APPEND violations "the process lease is not in the map: the check may be blind")
    endif()
    if(NOT "${text}" MATCHES "WpdCameraAgentV3Dispatcher")
        list(APPEND violations "the stage 3 dispatcher is not in the map")
    endif()
    # Test and real providers export the same names. The defining object is the distinction.
    foreach(provider KnownFolderBase DriveTypeOf)
        string(REGEX MATCHALL "\n [0-9A-Fa-f]+:[0-9A-Fa-f]+[ \t]+[?]${provider}@detail@record_store@[^\n]*" providers "${text}")
        list(LENGTH providers count)
        if(NOT count EQUAL 1 OR NOT providers MATCHES "[ :]+record_root_system([.]cpp)?[.]obj([ \t\r]|$)")
            list(APPEND violations "${provider} must come from the system record root object")
        endif()
    endforeach()
    if(engaged)
        if(NOT "${text}" MATCHES "WpdProductLiveGate")
            list(APPEND violations "the Agent includes the product camera but no symbol of the product gate is in the map")
        endif()
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

file(READ "${AGENT_PP}" main_text)
file(READ "${MAP}" map_text)
# The Agent must hold the product camera: the preprocessed main unit shows the gate type and the camera type. No pending state.
set(engaged TRUE)
if(NOT "${main_text}" MATCHES "WpdProductLiveGate" OR NOT "${main_text}" MATCHES "struct ProductLiveCamera")
    list(APPEND failures_early "the preprocessed main unit does not show the product camera and its gate: the check may be blind")
endif()

set(failures ${failures_early})
a0_check_map("${map_text}" ${engaged} violations)
foreach(violation IN LISTS violations)
    list(APPEND failures "${violation}")
endforeach()

# Blindness: a copy of the map with one thing added or removed must be reported.
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(counter 0)
function(a0_expect_blind name copy_text pattern)
    math(EXPR index "${counter}+1")
    set(counter ${index} PARENT_SCOPE)
    set(file "${WORK_DIR}/map_copy_${index}.map")
    file(WRITE "${file}" "${copy_text}")
    file(READ "${file}" read_back)
    a0_check_map("${read_back}" ${engaged} copy_violations)
    list(JOIN copy_violations "\n" joined)
    if(NOT joined MATCHES "${pattern}")
        set(failures "${failures};blind: the map check does not see '${name}'" PARENT_SCOPE)
    endif()
endfunction()
string(REPLACE "\r\n" "\n" base "${map_text}")
foreach(symbol IN LISTS forbidden_symbols)
    string(REGEX REPLACE "^[?]" "" a0_plain "${symbol}")
    string(REGEX REPLACE "@+$" "" a0_plain "${a0_plain}")
    a0_expect_blind("${symbol} added" "${base}\n 0001:00000000       ?${a0_plain}@@YAXXZ 0000000140000000 f   wpd_camera_agent_main.obj\n" "names [?]?${a0_plain}")
endforeach()
foreach(object fixed_composite_condition_write_v3 wpd_identity_write)
    a0_expect_blind("an object of ${object} added" "${base}\n 0001:00000000       ?Other@@YAXXZ 0000000140000000 f   a0_lib:${object}.obj\n" "object of a condition or identity writer")
endforeach()
string(REGEX REPLACE "WpdCameraAgentV3Dispatcher" "WpdCameraAgentV3Dispatche" without_v3 "${base}")
a0_expect_blind("the stage 3 dispatcher removed" "${without_v3}" "stage 3 dispatcher is not in the map")
foreach(object caller_paths record_root_test_seam still_review_folder_reserve still_review_test_hooks offline_stitcher)
    a0_expect_blind("forbidden object ${object} added"
        "${base}\n 0001:00000000       ?Other@@YAXXZ 0000000140000000 f   ${object}.obj\n" "object of a development or SDK source")
endforeach()
string(REGEX REPLACE "record_root_system([.]cpp)?[.]obj" "record_root_other.obj" without_system_root "${base}")
a0_expect_blind("the record root provider replaced" "${without_system_root}" "must come from the system record root object")
a0_expect_blind("a development object added" "${base}\n 0001:00000000       ?Other@@YAXXZ 0000000140000000 f   wpd_dual_preview_main.obj\n" "development or SDK source")
a0_expect_blind("a transport object added" "${base}\n 0001:00000000       ?Other@@YAXXZ 0000000140000000 f   wpd_transport.obj\n" "development or SDK source")
a0_expect_blind("an SDK object added" "${base}\n 0001:00000000       ?Other@@YAXXZ 0000000140000000 f   nikon_sdk_transport.obj\n" "development or SDK source")
a0_expect_blind("a phase0 symbol added" "${base}\n 0001:00000000       ?Other@phase0@a0@@YAXXZ 0000000140000000 f   phase0.obj\n" "object of phase0.cpp")
a0_expect_blind("an identity-map symbol of phase0 added" "${base}\n 0001:00000000       ?Load@IdentityMap@phase0@a0@@QEAAXXZ 0000000140000000 f   phase0.obj\n" "object of phase0.cpp")
a0_expect_blind("a symbol of the phase0 core library added" "${base}\n 0001:00000000       ?Other@phase0@a0@@YAXXZ 0000000140000000 f   a0_phase0_core.lib:phase0.cpp.obj\n" "object of phase0.cpp")
string(REGEX REPLACE "HardwareProcessLease" "HardwareProcessLeas" without_lease "${base}")
a0_expect_blind("the lease symbols removed" "${without_lease}" "process lease is not in the map")
string(REGEX REPLACE "wmain" "wmai" without_entry "${base}")
a0_expect_blind("the entry removed" "${without_entry}" "entry function is not in the map")
# The recording destination (the write of a camera setting): the standard build links neither the enabled object nor a symbol of its port
# or of its camera access; the opt-in build links the enabled object and not the disabled one.
if(RECORDING_DESTINATION_ENABLED)
    a0_expect_blind("the disabled recording destination object added to the opt-in build"
        "${base}\n 0001:00000000       ?Other@@YAXXZ 0000000140000000 f   wpd_agent_recording_destination_disabled.obj\n" "only its enabled implementation")
    string(REGEX REPLACE "wpd_agent_recording_destination([.]cpp)?[.]obj" "wpd_agent_recording_other.obj" without_destination "${base}")
    a0_expect_blind("the enabled recording destination object removed from the opt-in build" "${without_destination}" "only its enabled implementation")
else()
    a0_expect_blind("the enabled recording destination object added to the standard build"
        "${base}\n 0001:00000000       ?Other@@YAXXZ 0000000140000000 f   wpd_agent_recording_destination.obj\n"
        "links recording destination preparation hardware access")
    foreach(a0_destination_symbol "?Prepare@WpdRecordingDestinationPort@experimental@phase0@a0@@QEAAXXZ"
            "?Discover@RecordingDestinationCameraAccess@experimental@phase0@a0@@QEAAXXZ")
        a0_expect_blind("a recording destination symbol added to the standard build (${a0_destination_symbol})"
            "${base}\n 0001:00000000       ${a0_destination_symbol} 0000000140000000 f   wpd_camera_agent_main.obj\n"
            "links recording destination preparation hardware access")
    endforeach()
endif()
# The one-button recalibration: the object of the other option added, or the object of the option removed.
if(RECALIBRATION_ENABLED)
    a0_expect_blind("the disabled recalibration object added to the opt-in build"
        "${base}\n 0001:00000000       ?Other@@YAXXZ 0000000140000000 f   wpd_agent_recalibration_disabled.obj\n" "only its enabled recalibration implementation")
    string(REGEX REPLACE "wpd_agent_recalibration([.]cpp)?[.]obj" "wpd_agent_recalibration_other.obj" without_recalibration "${base}")
    a0_expect_blind("the enabled recalibration object removed from the opt-in build" "${without_recalibration}" "only its enabled recalibration implementation")
else()
    a0_expect_blind("the enabled recalibration object added to the standard build"
        "${base}\n 0001:00000000       ?Other@@YAXXZ 0000000140000000 f   wpd_agent_recalibration.obj\n" "the standard build links the one-button recalibration")
    string(REGEX REPLACE "wpd_agent_recalibration_disabled([.]cpp)?[.]obj" "wpd_agent_recalibration_other.obj" without_recalibration "${base}")
    a0_expect_blind("the disabled recalibration object removed from the standard build" "${without_recalibration}"
        "must link its disabled recalibration implementation")
endif()
# The camera settings write (the standard build: no symbol of its words, the enabled object, or the factory from another object; the opt-in
# build: the disabled object, a symbol of its words from another object, and the factory from another object). The same symbols from the
# object of the option are not reported.
string(REGEX REPLACE "MakeWpdAgentSettingsWrite" "MakeWpdAgentSettingsWrit" without_factory "${base}")
a0_expect_blind("the factory of the settings write removed" "${without_factory}" "factory of the settings write is not in the map")
if(SETTINGS_WRITE_ENABLED)
    a0_expect_blind("the disabled settings write object added to the opt-in build"
        "${base}\n 0001:00000000       ?Other@@YAXXZ 0000000140000000 f   wpd_agent_settings_write_disabled.obj\n" "only its enabled settings write implementation")
    string(REGEX REPLACE "wpd_agent_settings_write([.]cpp)?[.]obj" "wpd_agent_settings_other.obj" without_settings_write "${base}")
    a0_expect_blind("the enabled settings write object removed from the opt-in build" "${without_settings_write}" "only its enabled settings write implementation")
    foreach(a0_settings_object "wpd_camera_agent_main.obj" "a0_phase0_core.lib:wpd_settings_write_helper.obj" "wpd_agent_settings_write_disabled.obj"
            "wpd_agent_recording_destination.obj")
        foreach(a0_settings_symbol "?Open@WpdSettingsWriteSession@experimental@phase0@a0@@QEAAXXZ|WpdSettings"
                "?Execute@D810SettingsWriteController@experimental@phase0@a0@@QEAAXXZ|D810SettingsWrite"
                "?kSetDevicePropValue@experimental@phase0@a0@@3KB|kSetDevicePropValue")
            string(REPLACE "|" ";" a0_settings_fields "${a0_settings_symbol}")
            list(GET a0_settings_fields 0 a0_settings_symbol_text)
            list(GET a0_settings_fields 1 a0_settings_word)
            a0_expect_blind("${a0_settings_word} from ${a0_settings_object}"
                "${base}\n 0001:00000000       ${a0_settings_symbol_text} 0000000140000000 f   ${a0_settings_object}\n"
                "names ${a0_settings_word} from an object other than the settings write source")
        endforeach()
    endforeach()
    a0_expect_blind("the factory of the settings write from another object"
        "${base}\n 0001:00000000       ?MakeWpdAgentSettingsWrite@experimental@phase0@a0@@YAXXZ 0000000140000000 f   wpd_camera_agent_main.obj\n"
        "factory of the settings write comes from an object other than the settings write source")
    a0_expect_blind("the entrance of the settings write over a given record from another object"
        "${base}\n 0001:00000000       ?MakeWpdAgentSettingsWriteOver@experimental@phase0@a0@@YAXXZ 0000000140000000 f   wpd_camera_agent_main.obj\n"
        "entrance of the settings write over a given record comes from an object other than the settings write source")
    a0_expect_blind("the entrance of the settings write over a given record from the disabled object"
        "${base}\n 0001:00000000       ?MakeWpdAgentSettingsWriteOver@experimental@phase0@a0@@YAXXZ 0000000140000000 f   wpd_agent_settings_write_disabled.obj\n"
        "entrance of the settings write over a given record comes from an object other than the settings write source")
    string(REGEX REPLACE "MakeWpdAgentSettingsWriteOver" "MakeWpdAgentSettingsWriteOve" without_over "${base}")
    a0_expect_blind("the entrance of the settings write over a given record removed" "${without_over}"
        "entrance of the settings write over a given record is not in the map")
    set(a0_settings_from_object "${base}")
    foreach(a0_settings_symbol "?Open@WpdSettingsWriteSession@experimental@phase0@a0@@QEAAXXZ 0000000140000000 f   wpd_agent_settings_write.cpp.obj"
            "?Execute@D810SettingsWriteController@experimental@phase0@a0@@QEAAXXZ 0000000140000000 f i wpd_agent_settings_write.obj"
            "$unwind$?Open@WpdSettingsWriteSession@experimental@phase0@a0@@QEAAXXZ 0000000140000000     wpd_agent_settings_write.cpp.obj")
        string(APPEND a0_settings_from_object "\n 0001:00000000       ${a0_settings_symbol}\n")
    endforeach()
    a0_check_map("${a0_settings_from_object}" ${engaged} a0_settings_object_violations)
    # Only what the real map already reports may stand (the real map is reported above on its own).
    foreach(a0_settings_violation IN LISTS a0_settings_object_violations)
        if(a0_settings_violation MATCHES "from an object other than the settings write source" AND NOT a0_settings_violation IN_LIST violations)
            list(APPEND failures "the map check reports the settings write from the object of its option (${a0_settings_violation})")
        endif()
    endforeach()
else()
    a0_expect_blind("the enabled settings write object added to the standard build"
        "${base}\n 0001:00000000       ?Other@@YAXXZ 0000000140000000 f   wpd_agent_settings_write.cpp.obj\n" "standard build links the camera settings write")
    string(REGEX REPLACE "wpd_agent_settings_write_disabled([.]cpp)?[.]obj" "wpd_agent_settings_other.obj" without_disabled_settings_write "${base}")
    a0_expect_blind("the disabled settings write object removed from the standard build" "${without_disabled_settings_write}"
        "must link its disabled settings write implementation")
    a0_expect_blind("the entrance of the settings write over a given record from the enabled object in the standard build"
        "${base}\n 0001:00000000       ?MakeWpdAgentSettingsWriteOver@experimental@phase0@a0@@YAXXZ 0000000140000000 f   wpd_agent_settings_write.obj\n"
        "standard build links the entrance of the settings write over a given record")
    a0_expect_blind("the entrance of the settings write over a given record from the main object in the standard build"
        "${base}\n 0001:00000000       ?MakeWpdAgentSettingsWriteOver@experimental@phase0@a0@@YAXXZ 0000000140000000 f   wpd_camera_agent_main.obj\n"
        "standard build links the entrance of the settings write over a given record")
    a0_expect_blind("the factory of the settings write from the enabled object in the standard build"
        "${base}\n 0001:00000000       ?MakeWpdAgentSettingsWrite@experimental@phase0@a0@@YAXXZ 0000000140000000 f   wpd_agent_settings_write.obj\n"
        "factory of the settings write comes from an object other than the disabled settings write source")
    foreach(a0_settings_symbol "?Open@WpdSettingsWriteSession@experimental@phase0@a0@@QEAAXXZ|WpdSettings"
            "?Execute@D810SettingsWriteController@experimental@phase0@a0@@QEAAXXZ|D810SettingsWrite"
            "?Admit@D810SettingsWriteGate@experimental@phase0@a0@@QEAAXXZ|D810SettingsWrite")
        string(REPLACE "|" ";" a0_settings_fields "${a0_settings_symbol}")
        list(GET a0_settings_fields 0 a0_settings_symbol_text)
        list(GET a0_settings_fields 1 a0_settings_word)
        foreach(a0_settings_object "wpd_agent_settings_write_disabled.cpp.obj" "wpd_camera_agent_main.obj")
            a0_expect_blind("${a0_settings_word} added to the standard build (${a0_settings_object})"
                "${base}\n 0001:00000000       ${a0_settings_symbol_text} 0000000140000000 f   ${a0_settings_object}\n" "names ${a0_settings_word}")
        endforeach()
    endforeach()
endif()
if(NOT LIVE_FOCUS_ENABLED)
    foreach(a0_focus_symbol "?AdmitFocus@WpdProductLiveGate@experimental@phase0@a0@@QEAA_NXZ"
            "??$RunReserved@V<lambda_1>@@@ProductLiveFocusTurn@experimental@phase0@a0@@QEAAXXZ"
            "?BuildLiveFocusRequest@experimental@phase0@a0@@YAXXZ")
        a0_expect_blind("a focus symbol added to the standard build"
            "${base}
 0001:00000000       ${a0_focus_symbol} 0000000140000000 f   wpd_camera_agent_main.obj
" "links the focus press")
    endforeach()
    foreach(a0_af_symbol "?AdmitAfArea@WpdProductLiveGate@experimental@phase0@a0@@QEAA_NXZ"
            "?ReserveAfArea@ProductLiveFocusTurn@experimental@phase0@a0@@QEAA_NXZ"
            "?BuildLiveAfAreaRequest@experimental@phase0@a0@@YAXXZ"
            "?RunLiveAfArea@experimental@phase0@a0@@YAXXZ"
            "?FollowAfAreaWithFocus@ProductLiveFocusTurn@experimental@phase0@a0@@QEAAXXZ"
            "?BuildProductLiveAfAreaMarksAnswer@experimental@phase0@a0@@YAXXZ"
            "?BuildWpdAgentV3AfAreaMarksResponse@experimental@phase0@a0@@YAXXZ")
        a0_expect_blind("an AF frame symbol added to the standard build"
            "${base}
 0001:00000000       ${a0_af_symbol} 0000000140000000 f   wpd_camera_agent_main.obj
" "links the AF frame")
    endforeach()
endif()
# The capture with Live View open (#426 stage 4): a symbol of the install or of the request of the hold, added to a build without the option,
# is reported (in the build with the option the same symbols are allowed, so no copy is made there); so is a symbol of the loan added to
# the standard build.
if(NOT LIVE_OPEN_CAPTURE_ENABLED)
    foreach(a0_capture_symbol
            "??$InstallWpdAgentLiveOpenCapture@V?$WpdCameraAgentV2Session@VProductLiveCamera@@@experimental@phase0@a0@@@experimental@phase0@a0@@YAXXZ"
            "?BeginStillHold@?$WpdCameraAgentV2Session@VProductLiveCamera@@@experimental@phase0@a0@@QEAA_NXZ")
        a0_expect_blind("a symbol of the capture with Live View open added to a build without it"
            "${base}
 0001:00000000       ${a0_capture_symbol} 0000000140000000 f   wpd_camera_agent_main.obj
" "without the capture with Live View open links the request of the hold")
    endforeach()
endif()
if(NOT LIVE_FOCUS_ENABLED)
    foreach(a0_loan_symbol "?RequestHold@ProductLiveLoan@experimental@phase0@a0@@QEAA_NXZ" "?LiveLoanHold@ProductLiveCamera@@QEAAXXZ")
        a0_expect_blind("a symbol of the loan added to the standard build"
            "${base}
 0001:00000000       ${a0_loan_symbol} 0000000140000000 f   wpd_camera_agent_main.obj
" "the standard build links the loan of a Live View session")
    endforeach()
endif()
# The merged picture (#442): a symbol of it, added to a build without the option, is reported (in the build with the option the same symbols
# are allowed, so no copy is made there). A symbol of its removed second press is reported in every build.
if(NOT LIVE_AF_AREA_JOINED_ENABLED)
    foreach(a0_joined_symbol "?ReserveProductLiveAfAreaJoined@experimental@phase0@a0@@YAXXZ"
            "?InstallProductLiveAfAreaJoined@experimental@phase0@a0@@YAXXZ"
            "?BuildWpdAgentV3AfAreaJoinedResponse@experimental@phase0@a0@@YAXXZ")
        a0_expect_blind("a symbol of the merged picture added to a build without it"
            "${base}
 0001:00000000       ${a0_joined_symbol} 0000000140000000 f   wpd_camera_agent_main.obj
" "without the move on the merged picture links it")
    endforeach()
endif()
foreach(a0_follow_symbol "?FollowAfAreaWithFocus@ProductLiveFocusTurn@experimental@phase0@a0@@QEAAXXZ"
        "?FollowProductLiveAfAreaJoined@experimental@phase0@a0@@YAXXZ"
        "?InstallProductLiveAfAreaJoinedFollow@experimental@phase0@a0@@YAXXZ")
    a0_expect_blind("a symbol of the removed second press added to a build"
        "${base}
 0001:00000000       ${a0_follow_symbol} 0000000140000000 f   wpd_camera_agent_main.obj
" "links the second press of the merged picture, which was removed")
endforeach()
# The gate symbol is required: a copy of the map without it is reported.
string(REGEX REPLACE "WpdProductLiveGate" "WpdProductLiveGat" without_gate "${base}")
a0_expect_blind("the gate symbols removed" "${without_gate}" "no symbol of the product gate")
# The estimate of the live C: a symbol of each name from another object (a library's object, another object of the Agent, a library object
# whose name ends like the main's) is reported, and so is a map without the entrance. The same symbols from the main object are not.
foreach(a0_estimate_object "a0_m2_content_registration.lib:content_registration.obj" "agent_records.obj"
        "a0_phase0_core.lib:wpd_camera_agent_main.obj")
    foreach(a0_estimate_symbol "?EstimateLiveRegistration@experimental@phase0@a0@@YAXXZ" "?LiveEstimateDetail@experimental@phase0@a0@@YAXXZ"
            "??R<lambda_1>@?0??ConnectedLiveEstimatorEntrance@experimental@phase0@a0@@YAXXZ@QEBAXXZ")
        string(REGEX MATCH "EstimateLiveRegistration|LiveEstimateDetail|ConnectedLiveEstimatorEntrance" a0_estimate_name "${a0_estimate_symbol}")
        a0_expect_blind("${a0_estimate_name} from ${a0_estimate_object}"
            "${base}\n 0001:00000000       ${a0_estimate_symbol} 0000000140000000 f   ${a0_estimate_object}\n"
            "names ${a0_estimate_name} from an object other than the Agent's main")
    endforeach()
endforeach()
string(REGEX REPLACE "ConnectedLiveEstimatorEntrance" "ConnectedLiveEstimatorEntranc" without_entrance "${base}")
a0_expect_blind("the entrance removed" "${without_entrance}" "entrance of the estimate is not in the map")
set(a0_estimate_from_main "${base}")
foreach(a0_estimate_symbol "?EstimateLiveRegistration@experimental@phase0@a0@@YAXXZ 0000000140000000 f   wpd_camera_agent_main.obj"
        "?LiveEstimateDetail@experimental@phase0@a0@@YAXXZ 0000000140000000 f i wpd_camera_agent_main.obj"
        "$unwind$?ConnectedLiveEstimatorEntrance@experimental@phase0@a0@@YAXXZ 0000000140000000     wpd_camera_agent_main.obj")
    string(APPEND a0_estimate_from_main "\n 0001:00000000       ${a0_estimate_symbol}\n")
endforeach()
a0_check_map("${a0_estimate_from_main}" ${engaged} a0_estimate_main_violations)
# Only what the real map already reports may stand (the real map is reported above on its own).
foreach(a0_estimate_violation IN LISTS a0_estimate_main_violations)
    if(a0_estimate_violation MATCHES "from an object other than the Agent's main|entrance of the estimate is not in the map"
            AND NOT a0_estimate_violation IN_LIST violations)
        list(APPEND failures "the map check reports the estimate from the Agent's main object (${a0_estimate_violation})")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
if(failures)
    list(REMOVE_DUPLICATES failures)
    string(REPLACE ";" "\n  " shown "${failures}")
    message(FATAL_ERROR "wpd camera agent map check failed:\n  ${shown}")
endif()
message(STATUS "wpd camera agent map check: no development, SDK or card-deletion symbol and no such object in the map; the check also failed on every copy that was changed on purpose")
