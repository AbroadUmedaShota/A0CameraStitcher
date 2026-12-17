# The common core of the Live worker (wpd_live_camera_core.hpp) is shared by the development preview's camera and by the product camera
# agent, so it must not carry a send port of its own, a default for what a camera decides, or anything that only the development
# preview may use. -DCORE=<wpd_live_camera_core.hpp> -DCAMERA=<wpd_dual_preview_camera.hpp>. Reads the files only; runs nothing.
#  1. The core names none of the development send port, the development allowlists, the focus drive, the AF frame, the probe, the
#     settings write, the environment, the identity map location, a test replacement, or a request kind that a product camera must not send.
#  2. Dispatch is declared once, is final, and does nothing but hand the request to Derived::Send; Send is called in that one place only.
#  3. Every hook is only called on the derived type (Self().Hook(...)); the core does not define one, so no hook has a default.
#  4. The development camera derives from the core, writes every hook, and does not declare Dispatch again.
#  5. The core holds the strict pairing and look for the registered bodies beside the pairing and look that leave out a registered body
#     that is not on the bus (#460), each defined once; each look calls its own pairing, and the strict pairing still refuses an alias
#     without a body. The refusal of a D810 that no alias names is in the strict pairing alone (#462): the pairing of the Live look puts
#     only a body with a registered identity into its result, and the Live look leaves out a D810 that cannot be read (ReadLiveBodyIdentity,
#     called once) while the strict look still ends on one (its own read and close, once).
#  6. The check is not blind: the same check fails on a copy of the core with one forbidden word added, one default hook added, or the
#     Dispatch body changed, and on a copy in which the strict pairing leaves a body out.
if(NOT DEFINED CORE OR NOT EXISTS "${CORE}" OR NOT DEFINED CAMERA OR NOT EXISTS "${CAMERA}")
    message(FATAL_ERROR "live camera core source check: missing CORE or CAMERA")
endif()

set(hooks Send IdentityMapPath RunCleanupOnly BetweenFrames OnTransferFailed OnTransferEnded OnFrame OnFirstFrameLocked OnFrameStored OnLoopEnd
    OnWorkerEnd)
set(forbidden_words
    "SendCommand"
    "AllowedD810PreviewRequest|AdmitD810PreviewDispatch|DispatchAfPoint|ApplyAfPoint|PreviewFocusMailbox|BuildPreviewFocus|AdmitPreviewAfPoint|PreviewAf"
    "AllowedWpdStillRequest|PreviewSessionOwner|LiveCaptureProbe|WpdSettings|DeleteRecoveredObject|DefaultIdentityMapPath"
    "GetEnvironmentVariable|getenv|_wgetenv|_dupenv"
    "[A-Za-z0-9]_override"
    "[-]>Delete[(]|EnumObjects|CreateObjectWithPropertiesAndData|SetValues[(]|Resources[(]"
    "(^|[^A-Za-z])[Gg]ate([^A-Za-z]|$)"
    "focus_mailbox|cleanup_only|recovery_workflow_mutex|A0_ENABLE|A0_SETTINGS")
set(forbidden_opcodes "0x9205|0x9204|0x90c1|0x90c0|0x1016|0x9207|0x90c2|0x90cb")

# Puts every violation of 1 to 3 into ${out}.
function(check_core text out)
    set(violations "")
    foreach(pattern IN LISTS forbidden_words)
        if(text MATCHES "${pattern}")
            list(APPEND violations "forbidden word: ${pattern}")
        endif()
    endforeach()
    string(TOLOWER "${text}" lower)
    if(lower MATCHES "${forbidden_opcodes}")
        list(APPEND violations "forbidden opcode: ${forbidden_opcodes}")
    endif()
    # 2.
    string(REGEX MATCHALL "WpdLiveViewExchange[ \t]+Dispatch[(]" declarations "${text}")
    list(LENGTH declarations declaration_count)
    if(NOT declaration_count EQUAL 1)
        list(APPEND violations "Dispatch is declared ${declaration_count} times")
    endif()
    string(FIND "${text}" "WpdLiveViewExchange Dispatch(IPortableDeviceValues* request) final {return Self().Send(request);}" exact_at)
    if(exact_at EQUAL -1)
        list(APPEND violations "Dispatch is not the final one-line hand-over to Self().Send(request)")
    endif()
    string(REGEX MATCHALL "[^A-Za-z_]Send[(]" send_calls "${text}")
    list(LENGTH send_calls send_call_count)
    if(NOT send_call_count EQUAL 1)
        list(APPEND violations "Send( appears ${send_call_count} times, not once")
    endif()
    # 3.
    foreach(hook IN LISTS hooks)
        string(REGEX MATCHALL "${hook}[(]" all_uses "${text}")
        string(REGEX MATCHALL "Self[(][)][.]${hook}[(]" self_uses "${text}")
        list(LENGTH all_uses all_count)
        list(LENGTH self_uses self_count)
        if(self_count EQUAL 0)
            list(APPEND violations "hook ${hook} is never called on the derived type")
        endif()
        if(NOT all_count EQUAL self_count)
            list(APPEND violations "hook ${hook} is named without Self(). in the core (a default or a direct call)")
        endif()
    endforeach()
    if(NOT text MATCHES "template<class Derived>[ \t\r\n]*struct LiveCameraCore:WpdLiveViewCommandChannel")
        list(APPEND violations "the core is not template<class Derived> struct LiveCameraCore")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

file(READ "${CORE}" core_text)
check_core("${core_text}" core_violations)
if(core_violations)
    string(REPLACE ";" "\n  " shown "${core_violations}")
    message(FATAL_ERROR "live camera core source check: ${CORE}:\n  ${shown}")
endif()

# 4. The development camera.
file(READ "${CAMERA}" camera_text)
if(NOT camera_text MATCHES "struct DevPreviewCamera final:LiveCameraCore<DevPreviewCamera>")
    message(FATAL_ERROR "live camera core source check: DevPreviewCamera does not derive from the core")
endif()
string(FIND "${camera_text}" "struct DevPreviewCamera final:" camera_at)
string(SUBSTRING "${camera_text}" ${camera_at} -1 camera_class)
foreach(hook IN LISTS hooks)
    string(REGEX MATCHALL "[ \t]${hook}[(][^;{]*[{]" definitions "${camera_class}")
    list(LENGTH definitions definition_count)
    if(NOT definition_count EQUAL 1)
        message(FATAL_ERROR "live camera core source check: the development camera defines ${hook} ${definition_count} times, not once")
    endif()
endforeach()
if(camera_class MATCHES "Dispatch[(]IPortableDeviceValues")
    message(FATAL_ERROR "live camera core source check: the development camera declares Dispatch")
endif()

# 5. The look for the bodies (#460). The core holds two pairings and two looks. The strict ones need every registered body and are the
# ones that the development tools keep; the others leave out a registered body that is not on the bus and are the ones that the camera
# agent's backend calls. Each is defined once, each look calls its own pairing, and the strict pairing still refuses a registered alias
# without a body.
# How many times a literal text stands in a text. A replacement is counted instead of a regular expression, so a semicolon in the literal
# cannot split a list.
function(count_literal text literal out)
    string(LENGTH "${text}" total)
    string(REPLACE "${literal}" "" stripped "${text}")
    string(LENGTH "${stripped}" rest)
    string(LENGTH "${literal}" size)
    math(EXPR times "(${total}-${rest})/${size}")
    set(${out} "${times}" PARENT_SCOPE)
endfunction()

function(check_discovery text out)
    set(violations "")
    foreach(name MatchRegisteredCameras MatchRegisteredCamerasPresent DiscoverRegistered DiscoverRegisteredPresent)
        string(REGEX MATCHALL "std::vector<RegisteredCamera>[ \t]+${name}[(]" definitions "${text}")
        list(LENGTH definitions definition_count)
        if(NOT definition_count EQUAL 1)
            list(APPEND violations "${name} is defined ${definition_count} times, not once")
        endif()
    endforeach()
    string(REGEX MATCHALL "auto result=MatchRegisteredCameras[(]registered,found[)]" strict_calls "${text}")
    string(REGEX MATCHALL "auto result=MatchRegisteredCamerasPresent[(]registered,found[)]" present_calls "${text}")
    list(LENGTH strict_calls strict_call_count)
    list(LENGTH present_calls present_call_count)
    if(NOT strict_call_count EQUAL 1 OR NOT present_call_count EQUAL 1)
        list(APPEND violations "each look does not call its own pairing exactly once (strict ${strict_call_count}, present ${present_call_count})")
    endif()
    # The pattern ends before the semicolon of the statement: a match that ends with one is counted as two entries of a list.
    string(REGEX MATCHALL "if[(]!match[)]throw std::runtime_error[(]\"registered camera not found\"[)]" strict_refusals "${text}")
    list(LENGTH strict_refusals strict_refusal_count)
    if(NOT strict_refusal_count EQUAL 1)
        list(APPEND violations "the strict pairing does not refuse an alias without a body exactly once")
    endif()
    string(REGEX MATCHALL "if[(]match[)]result[.]push_back" present_pushes "${text}")
    list(LENGTH present_pushes present_push_count)
    if(NOT present_push_count EQUAL 1)
        list(APPEND violations "the pairing that leaves out a body is not found exactly once")
    endif()
    # #462: only the strict pairing refuses a D810 that no alias names, and only the strict look ends on a D810 that cannot be read.
    count_literal("${text}" "unbound D810" unbound_count)
    string(FIND "${text}" "unbound D810" at_unbound)
    string(FIND "${text}" "std::vector<RegisteredCamera> MatchRegisteredCamerasPresent(" at_present_pairing)
    if(NOT unbound_count EQUAL 1 OR at_present_pairing EQUAL -1 OR NOT at_unbound LESS at_present_pairing)
        list(APPEND violations "the refusal of a D810 that no alias names is not in the strict pairing alone (found ${unbound_count})")
    endif()
    count_literal("${text}" "try{identity=Identity(device.Get());}catch(...){device->Close();throw;}" strict_read_count)
    if(NOT strict_read_count EQUAL 1)
        list(APPEND violations "the strict look does not end on a body that cannot be read exactly once (found ${strict_read_count})")
    endif()
    count_literal("${text}" "ReadLiveBodyIdentity<ComPtr<IPortableDevice>>(" present_read_count)
    if(NOT present_read_count EQUAL 1)
        list(APPEND violations "the look of the Live does not leave out a body that cannot be read through ReadLiveBodyIdentity exactly once (found ${present_read_count})")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()
check_discovery("${core_text}" discovery_violations)
if(discovery_violations)
    string(REPLACE ";" "\n  " shown "${discovery_violations}")
    message(FATAL_ERROR "live camera core source check: the look for the bodies in ${CORE}:\n  ${shown}")
endif()
string(REPLACE "if(!match)throw std::runtime_error(\"registered camera not found\");" "if(!match)continue;" changed_strict "${core_text}")
check_discovery("${changed_strict}" changed_strict_violations)
if(NOT changed_strict_violations)
    message(FATAL_ERROR "live camera core source check: the check did not see the strict pairing changed to leave a body out")
endif()
string(REPLACE "auto result=MatchRegisteredCamerasPresent(registered,found)" "auto result=MatchRegisteredCameras(registered,found)" changed_look "${core_text}")
check_discovery("${changed_look}" changed_look_violations)
if(NOT changed_look_violations)
    message(FATAL_ERROR "live camera core source check: the check did not see the look that leaves a body out call the strict pairing")
endif()
# The check of #462 is not blind either: each copy below changes one thing on purpose, and each must be seen. The texts hold semicolons,
# so they are passed as quoted arguments and never kept in a list.
function(expect_discovery_violation name from to)
    string(REPLACE "${from}" "${to}" changed_text "${core_text}")
    if(changed_text STREQUAL core_text)
        message(FATAL_ERROR "live camera core source check: the change '${name}' did not apply to the core: its check is not exercised")
    endif()
    check_discovery("${changed_text}" changed_discovery_violations)
    if(NOT changed_discovery_violations)
        message(FATAL_ERROR "live camera core source check: the check did not see the change '${name}'")
    endif()
endfunction()
expect_discovery_violation("a refusal of an unnamed D810 in the pairing of the Live"
    "if(result.empty())throw LiveLookRefused(LiveLookRefusal::NoneFound);"
    "if(result.empty())throw LiveLookRefused(LiveLookRefusal::NoneFound);throw std::runtime_error(\"unbound D810\");")
expect_discovery_violation("a strict look that forgives a body that cannot be read"
    "try{identity=Identity(device.Get());}catch(...){device->Close();throw;}"
    "try{identity=Identity(device.Get());}catch(...){device->Close();}")
expect_discovery_violation("a look of the Live that does not leave out a body that cannot be read"
    "ReadLiveBodyIdentity<ComPtr<IPortableDevice>>("
    "ReadLiveBodyIdentityStrict<ComPtr<IPortableDevice>>(")

# 6. The check is not blind.
# Lines without a semicolon, because a semicolon would split a CMake list element.
set(mutations
    "SendCommand(0,request,&results)"
    "WpdLiveViewExchange Send(IPortableDeviceValues* request){return {}}"
    "bool AllowedD810PreviewRequest(IPortableDeviceValues*)"
    "auto path=DefaultIdentityMapPath()"
    "GetEnvironmentVariableW(L\"X\",nullptr,0)"
    "bool test_override"
    "constexpr unsigned kOpcode=0x9205"
    "constexpr unsigned kOpcode=0X90C1"
    "// the gate of the camera"
    "void BetweenFrames(){}"
    "void OnWorkerEnd(){}")
foreach(mutation IN LISTS mutations)
    check_core("${core_text}\n${mutation}\n" mutated_violations)
    if(NOT mutated_violations)
        message(FATAL_ERROR "live camera core source check: the check did not see an added line: ${mutation}")
    endif()
endforeach()
string(REPLACE "final {return Self().Send(request);}" "final {return {};}" changed_dispatch "${core_text}")
check_core("${changed_dispatch}" changed_violations)
if(NOT changed_violations)
    message(FATAL_ERROR "live camera core source check: the check did not see a changed Dispatch body")
endif()
message(STATUS "live camera core source check: the core has no send port, Dispatch hands over to Send, eleven hooks are called on the derived type only")
