# Copies of the camera settings write made wrong on purpose (#351, #416). Included by tests/wpd_camera_agent_source_tests.cmake after the blind
# part of the recording destination; uses its functions, `failures` and a0_expect, and the data and functions of
# tests/wpd_camera_agent_settings_write_source.cmake.
#
# The copies are made of the files themselves (swp_on: the 22 files of the unit of the option, swp_off: the 8 of the disabled unit), so they run
# in both builds. Each copy has one change; the check that is meant to see it is run on the copy and must report it (the pattern). The
# unchanged files are run through the same checks first and must be clean (the control), so a check that reports everything proves nothing.
# Rows: name~~parts~~file~~append~~from~~to~~pattern. `;` is written @SC@. `file` is an alias (cpp, write, access, screen, boundary, offcpp) or a
# path relative to the repository root. `append` is added after the text of the file (@DROP@: the file is left out of the copy, and a file that
# is not among the sections is added as a section of its own); `from` is replaced by `to`. parts: files, names, unit (the checks of the unit
# of the option), raw (the call expressions, defines, directives, calls and whole functions of its files).

set(sw_alias_cpp "${settings_write_enabled_cpp}")
set(sw_alias_write "${settings_write_write_header}")
set(sw_alias_access "${settings_write_access_header}")
set(sw_alias_screen src/phase0/include/a0/phase0/experimental/d810_settings_write_screen.hpp)
set(sw_alias_boundary "${settings_write_boundary_header}")
set(sw_alias_offcpp "${settings_write_disabled_cpp}")

# The sections of `base` with one change made (see above) as ${prefix}_*; out_applied is FALSE when the change found nothing to change.
function(a0_settings_write_variant base prefix relative append from to out_applied)
    set(applied FALSE)
    set(found FALSE)
    set(count 0)
    if(${base}_COUNT GREATER 0)
        foreach(section RANGE 1 ${${base}_COUNT})
            set(path "${${base}_PATH_${section}}")
            set(raw "${${base}_RAW_${section}}")
            set(text "${${base}_TEXT_${section}}")
            if("${path}" STREQUAL "${root_lower}/${relative}")
                set(found TRUE)
                if("${append}" STREQUAL "@DROP@")
                    set(applied TRUE)
                    continue()
                endif()
                if(NOT "${from}" STREQUAL "")
                    string(REPLACE "${from}" "${to}" changed "${text}")
                    if(NOT "${changed}" STREQUAL "${text}")
                        set(text "${changed}")
                        set(applied TRUE)
                    endif()
                endif()
                if(NOT "${append}" STREQUAL "")
                    string(APPEND text "\n${append}\n")
                    set(applied TRUE)
                endif()
            endif()
            math(EXPR count "${count}+1")
            set(${prefix}_PATH_${count} "${path}" PARENT_SCOPE)
            set(${prefix}_RAW_${count} "${raw}" PARENT_SCOPE)
            set(${prefix}_TEXT_${count} "${text}" PARENT_SCOPE)
        endforeach()
    endif()
    if(NOT found AND NOT "${relative}" STREQUAL "" AND NOT "${append}" STREQUAL "" AND NOT "${append}" STREQUAL "@DROP@")
        math(EXPR count "${count}+1")
        set(${prefix}_PATH_${count} "${root_lower}/${relative}" PARENT_SCOPE)
        set(${prefix}_RAW_${count} "${root_path}/${relative}" PARENT_SCOPE)
        set(${prefix}_TEXT_${count} "${append}" PARENT_SCOPE)
        set(applied TRUE)
    endif()
    set(${prefix}_COUNT ${count} PARENT_SCOPE)
    set(${out_applied} ${applied} PARENT_SCOPE)
endfunction()

# The control: the unchanged files report nothing.
a0_settings_write_on_violations(swp_on "${settings_write_all_parts}" sw_control_on)
a0_settings_write_raw_violations(swp_on sw_control_on_raw)
a0_settings_write_off_violations(swp_off "files;unit" sw_control_off)
a0_settings_write_off_raw_violations(swp_off sw_control_off_raw)
foreach(sw_control sw_control_on sw_control_on_raw sw_control_off sw_control_off_raw)
    if(${sw_control})
        list(APPEND failures "the settings write check reports the files as they are (${sw_control}: ${${sw_control}})")
    endif()
endforeach()

set(settings_write_on_changes
    [==[0x1016 written again in the camera access~~unit~~access~~constexpr unsigned kInjected = 0x1016@SC@~~~~~~forbidden opcode 0x1016]==]
    [==[the operation code as the decimal 4118 in the camera access~~unit~~access~~constexpr unsigned kInjected = 4118@SC@~~~~~~settings write operation code]==]
    [==[the operation code with a leading zero in the camera access~~unit~~access~~constexpr unsigned kInjected = 0x01016@SC@~~~~~~settings write operation code]==]
    [==[the operation code as an octal literal in the write header~~unit~~write~~constexpr unsigned kInjected = 010026@SC@~~~~~~settings write operation code]==]
    [==[the operation code statement doubled in the write header~~names,unit~~write~~inline constexpr DWORD kSetDevicePropValue = 0x1016@SC@~~~~~~operation code of the settings write stands 2 times]==]
    [==[a second send of the settings channel in the camera access~~names,unit~~access~~void injected(){reply.status = s->device->SendCommand(0, request, &reply.results)@SC@}~~~~~~send of the settings write stands 2 times]==]
    [==[another send in the camera access~~unit~~access~~void injected(IPortableDevice* d){d->SendCommand(0, 0, 0)@SC@}~~~~~~holds a send port]==]
    [==[the known folder asked for in the write header~~unit~~write~~void injected(){SHGetKnownFolderPath(0, 0, 0, 0)@SC@}~~~~~~SHGetKnownFolderPath stands in wpd_settings_write[.]hpp, which is not allowed it]==]
    [==[a record file function in the camera access~~names,unit~~access~~void injected(){CreateFileW(0, 0, 0, 0, 0, 0, 0)@SC@}~~~~~~CreateFile stands in wpd_settings_write_camera_access[.]hpp, which is not allowed it]==]
    [==[a third CreateFileW in the write header~~names,unit~~write~~void injected(){CreateFileW(0, 0, 0, 0, 0, 0, 0)@SC@}~~~~~~CreateFile stands 3 times in wpd_settings_write[.]hpp]==]
    [==[a file move in the write header~~unit~~write~~void injected(){MoveFileW(0, 0)@SC@}~~~~~~MoveFile stands in wpd_settings_write[.]hpp, which is not allowed it]==]
    [==[a stream in the write header~~unit~~write~~void injected(){std::ofstream out@SC@}~~~~~~ofstream stands in wpd_settings_write[.]hpp]==]
    [==[the writer of a condition in the camera access~~unit~~access~~void injected(){WriteFixedCompositeCondition(0)@SC@}~~~~~~WriteFixedCompositeCondition stands in]==]
    [==[the estimate named in the camera access~~unit~~access~~void injected(){EstimateLiveRegistration(0)@SC@}~~~~~~EstimateLiveRegistration stands 1 times in wpd_settings_write_camera_access[.]hpp, which is not allowed it]==]
    [==[the hatch defined in the settings write source~~names~~cpp~~struct D810SettingsWriteTestAccess{}@SC@~~~~~~D810SettingsWriteTestAccess stands in wpd_agent_settings_write[.]cpp, which is not allowed it]==]
    [==[the hatch named a second time in the screen~~names~~screen~~using Hatch = D810SettingsWriteTestAccess@SC@~~~~~~D810SettingsWriteTestAccess stands 2 times in d810_settings_write_screen[.]hpp]==]
    [==[a new word of the shared write path in the camera access~~names~~access~~WpdSettingsWriteExtra extra@SC@~~~~~~WpdSettingsWriteExtra stands in wpd_settings_write_camera_access[.]hpp, which is not allowed it]==]
    [==[the session of the shared write path named in the settings write source~~names~~cpp~~WpdSettingsWriteSession* session@SC@~~~~~~WpdSettingsWriteSession stands in wpd_agent_settings_write[.]cpp, which is not allowed it]==]
    [==[the gate named in the settings write source~~names~~cpp~~D810SettingsWriteGate* gate@SC@~~~~~~D810SettingsWriteGate stands in wpd_agent_settings_write[.]cpp, which is not allowed it]==]
    [==[a word of the shared write path in a file that does not hold it~~names~~src/phase0/include/a0/phase0/experimental/wpd_attached_d810s.hpp~~WpdSettingsReadSession* reader@SC@~~~~~~WpdSettingsReadSession stands in wpd_attached_d810s[.]hpp, which is not allowed it]==]
    [==[the window's settings screen read~~files,unit~~src/phase0/experimental/wpd_settings_write_ui.hpp~~int injected@SC@~~~~~~reads src/phase0/experimental/wpd_settings_write_ui[.]hpp, which is not on its list of files]==]
    [==[the window's settings screen read (the include rule)~~unit~~src/phase0/experimental/wpd_settings_write_ui.hpp~~int injected@SC@~~~~~~the translation unit reads /experimental/wpd_settings_]==]
    [==[the preview entry of the settings write read~~unit~~src/phase0/experimental/wpd_settings_write_preview_entry.hpp~~int injected@SC@~~~~~~the translation unit reads /experimental/wpd_settings_]==]
    [==[the dual preview read~~unit~~src/phase0/experimental/wpd_dual_preview_ui.hpp~~int injected@SC@~~~~~~the translation unit reads /experimental/wpd_dual_preview_]==]
    [==[a file that is not on the list~~files~~src/phase0/include/a0/phase0/experimental/wpd_still_pair.hpp~~int injected@SC@~~~~~~reads src/phase0/include/a0/phase0/experimental/wpd_still_pair[.]hpp, which is not on its list of files]==]
    [==[a file of the list no longer read~~files~~src/phase0/include/a0/phase0/experimental/wpd_attached_d810s.hpp~~@DROP@~~~~~~no longer reads src/phase0/include/a0/phase0/experimental/wpd_attached_d810s[.]hpp]==]
    [==[the private path of the record store read~~unit~~src/phase0/include/a0/phase0/record_store/caller_paths.hpp~~int injected@SC@~~~~~~the translation unit reads /record_store/caller_paths[.]hpp]==])
set(settings_write_on_raw_changes
    [==[an access to write in the open of the record read~~raw~~write~~~~CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,~~CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,~~of the settings write stands 0 times]==]
    [==[the reparse point flag taken out of the open of the record append~~raw~~write~~~~FILE_FLAG_WRITE_THROUGH | FILE_FLAG_OPEN_REPARSE_POINT~~FILE_FLAG_WRITE_THROUGH~~of the settings write stands 0 times]==]
    [==[another first argument of the send~~raw~~access~~~~SendCommand(0, request, &reply.results)~~SendCommand(1, request, &reply.results)~~of the settings write stands 0 times]==]
    [==[a #define in the write header~~raw~~write~~#define A0_INJECTED 1~~~~~~wpd_settings_write[.]hpp has 1 #define]==]
    [==[a #undef in the camera access~~raw~~access~~#undef A0_INJECTED~~~~~~has 0 #define and 1 #undef]==]
    [==[an include added to the settings write source~~raw~~cpp~~#include <fstream>~~~~~~directive '#include <fstream>', which is not on its list]==]
    [==[an include taken out of the settings write source~~raw~~cpp~~~~#include <thread>~~~~directive '#include <thread>' 0 times]==]
    [==[a call of a write entrance of the controller in the source~~raw~~cpp~~void injected(){controller_->WriteSteps()@SC@}~~~~~~WriteSteps stands 1 times in the settings write source]==]
    [==[the confirmation asked twice~~raw~~cpp~~~~screen_->ConfirmShownPlan(ready)~~screen_->ConfirmShownPlan(ready) && screen_->ConfirmShownPlan(ready)~~ConfirmShownPlan stands 2 times in the settings write source]==]
    [==[the press that ignores a running capture~~raw~~cpp~~~~if (cond.capture_running) return refuse(Code::CaptureRunning)@SC@~~~~the press is not the fixed function]==]
    [==[a second press function~~raw~~cpp~~WpdAgentSettingsWritePress Press(const WpdAgentV3Request& request, const Conditions& cond, Clock::time_point now) { return {}@SC@ }~~~~~~the press is defined 2 times]==]
    [==[the lookup of the cameras that keeps a foreign camera~~raw~~cpp~~~~if (index > 1U) continue@SC@~~~~the lookup of the cameras is not the fixed function]==]
    [==[the discovery that opens a camera for writing~~raw~~cpp~~~~OpenDevice(candidate, GENERIC_READ)~~OpenDevice(candidate, GENERIC_READ | GENERIC_WRITE)~~the lookup of the cameras is not the fixed function]==]
    [==[the factory without the check of the lease~~raw~~cpp~~~~if (lease.RecoveredAbandonedOwner()) return {}@SC@~~~~the factory is not the fixed function]==]
    [==[the lifetime check that always allows~~raw~~cpp~~~~return Clock::now() + kLongestWrite + close_budget < shared_->expires@SC@~~return true@SC@~~lifetime permits is not the fixed function]==]
    [==[the record that cannot be written made to succeed~~raw~~cpp~~~~bool Append(const std::string&) override { return false@SC@ }~~bool Append(const std::string&) override { return true@SC@ }~~the record that cannot be written is not the fixed function]==]
    [==[the longest write made longer~~raw~~cpp~~~~kLongestWrite{120}~~kLongestWrite{600}~~kLongestWrite.*stands 0 times]==]
    [==[the hold of the capture that ignores the record~~raw~~cpp~~~~bool HoldsCapture() const {~~bool HoldsCapture() const { return false@SC@~~holds capture is not the fixed function]==])
set(settings_write_off_changes
    [==[0x1016 in the disabled source~~files,unit~~offcpp~~constexpr unsigned kInjected = 0x1016@SC@~~~~~~forbidden opcode 0x1016]==]
    [==[the operation code as 4118 in the disabled source~~files,unit~~offcpp~~constexpr unsigned kInjected = 4118@SC@~~~~~~settings write operation code]==]
    [==[the session of the shared write path in the disabled source~~files,unit~~offcpp~~WpdSettingsWriteSession* session@SC@~~~~~~forbidden WpdSettings]==]
    [==[the controller in the disabled source~~files,unit~~offcpp~~D810SettingsWriteController* controller@SC@~~~~~~forbidden D810SettingsWrite]==]
    [==[the hatch in the disabled source~~files,unit~~offcpp~~D810SettingsWriteTestAccess* hatch@SC@~~~~~~forbidden D810SettingsWrite]==]
    [==[the operation code name in the disabled source~~files,unit~~offcpp~~constexpr unsigned kInjected = kSetDevicePropValue@SC@~~~~~~forbidden kSetDevicePropValue]==]
    [==[a send in the disabled source~~files,unit~~offcpp~~void injected(IPortableDevice* d){d->SendCommand(0, 0, 0)@SC@}~~~~~~holds a send port]==]
    [==[a record file function in the disabled source~~files,unit~~offcpp~~void injected(){CreateFileW(0, 0, 0, 0, 0, 0, 0)@SC@}~~~~~~CreateFile stands in wpd_agent_settings_write_disabled[.]cpp, which is not allowed it]==]
    [==[the shared write header read by the disabled unit~~files,unit~~src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp~~int injected@SC@~~~~~~reads src/phase0/include/a0/phase0/experimental/wpd_settings_write[.]hpp, which is not on its list of files]==]
    [==[the shared write header read by the disabled unit (the include rule)~~unit~~src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp~~int injected@SC@~~~~~~the translation unit reads /experimental/wpd_settings_]==]
    [==[the source of the unit of the option read by the disabled unit~~files~~src/phase0/wpd_agent_settings_write.cpp~~int injected@SC@~~~~~~reads src/phase0/wpd_agent_settings_write[.]cpp, which is not on its list of files]==]
    [==[the boundary header with a value to write~~raw~~boundary~~struct WpdAgentInjectedValue { unsigned value@SC@ }@SC@~~~~~~boundary header of the settings write is not the fixed text]==]
    [==[the disabled source that builds a boundary~~raw~~offcpp~~~~return {}@SC@~~return WpdAgentSettingsWriteBoundary{}@SC@~~disabled settings write source is not the fixed text]==]
    [==[the disabled source with an include~~raw~~offcpp~~#include <fstream>~~~~~~disabled settings write source is not the fixed text]==])

# The unit of the option (in both builds: the copies are made of the files).
foreach(sw_change IN LISTS settings_write_on_changes settings_write_on_raw_changes)
    string(REPLACE "~~" ";" sw_fields "${sw_change}")
    list(GET sw_fields 0 sw_name)
    list(GET sw_fields 1 sw_parts)
    list(GET sw_fields 2 sw_relative)
    list(GET sw_fields 3 sw_append)
    list(GET sw_fields 4 sw_from)
    list(GET sw_fields 5 sw_to)
    list(GET sw_fields 6 sw_pattern)
    foreach(sw_text sw_append sw_from sw_to)
        string(REPLACE "@SC@" ";" ${sw_text} "${${sw_text}}")
    endforeach()
    if(DEFINED sw_alias_${sw_relative})
        set(sw_relative "${sw_alias_${sw_relative}}")
    endif()
    string(REPLACE "," ";" sw_parts "${sw_parts}")
    a0_settings_write_variant(swp_on sw_variant "${sw_relative}" "${sw_append}" "${sw_from}" "${sw_to}" sw_applied)
    if(NOT sw_applied)
        list(APPEND failures "the settings write change '${sw_name}' did not apply: the check of it is not exercised")
        continue()
    endif()
    set(sw_result "")
    set(sw_on_parts ${sw_parts})
    list(REMOVE_ITEM sw_on_parts raw)
    if(sw_on_parts)
        a0_settings_write_on_violations(sw_variant "${sw_on_parts}" sw_part_result)
        list(APPEND sw_result ${sw_part_result})
    endif()
    if("raw" IN_LIST sw_parts)
        a0_settings_write_raw_violations(sw_variant sw_part_result)
        list(APPEND sw_result ${sw_part_result})
    endif()
    a0_expect("settings write (unit of the option): ${sw_name}" sw_result "${sw_pattern}")
endforeach()

# The disabled unit and the boundary header.
foreach(sw_change IN LISTS settings_write_off_changes)
    string(REPLACE "~~" ";" sw_fields "${sw_change}")
    list(GET sw_fields 0 sw_name)
    list(GET sw_fields 1 sw_parts)
    list(GET sw_fields 2 sw_relative)
    list(GET sw_fields 3 sw_append)
    list(GET sw_fields 4 sw_from)
    list(GET sw_fields 5 sw_to)
    list(GET sw_fields 6 sw_pattern)
    foreach(sw_text sw_append sw_from sw_to)
        string(REPLACE "@SC@" ";" ${sw_text} "${${sw_text}}")
    endforeach()
    if(DEFINED sw_alias_${sw_relative})
        set(sw_relative "${sw_alias_${sw_relative}}")
    endif()
    string(REPLACE "," ";" sw_parts "${sw_parts}")
    a0_settings_write_variant(swp_off sw_variant "${sw_relative}" "${sw_append}" "${sw_from}" "${sw_to}" sw_applied)
    if(NOT sw_applied)
        list(APPEND failures "the settings write change '${sw_name}' did not apply: the check of it is not exercised")
        continue()
    endif()
    set(sw_result "")
    set(sw_off_parts ${sw_parts})
    list(REMOVE_ITEM sw_off_parts raw)
    if(sw_off_parts)
        a0_settings_write_off_violations(sw_variant "${sw_off_parts}" sw_part_result)
        list(APPEND sw_result ${sw_part_result})
    endif()
    if("raw" IN_LIST sw_parts)
        a0_settings_write_off_raw_violations(sw_variant sw_part_result)
        list(APPEND sw_result ${sw_part_result})
    endif()
    a0_expect("settings write (disabled unit): ${sw_name}" sw_result "${sw_pattern}")
endforeach()

# An #if put back into a file that the unit of the option reads (the shared write path has none; the check reads the files themselves).
foreach(sw_core_path
        src/phase0/include/a0/phase0/experimental/d810_settings_write.hpp
        src/phase0/include/a0/phase0/experimental/d810_settings_write_screen.hpp
        src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp
        src/phase0/include/a0/phase0/experimental/wpd_settings_write_camera_access.hpp
        src/phase0/include/a0/phase0/experimental/wpd_agent_settings_write.hpp
        src/phase0/wpd_agent_settings_write.cpp)
    get_filename_component(sw_core "${sw_core_path}" NAME)
    list(FIND settings_write_on_files "${sw_core_path}" sw_core_at)
    if(sw_core_at EQUAL -1)
        list(APPEND failures "the settings write file ${sw_core} is not on the list: its #if copy is not exercised")
        continue()
    endif()
    math(EXPR sw_core_index "${sw_core_at}+1")
    file(READ "${root_path}/${sw_core_path}" sw_core_text)
    file(WRITE "${WORK_DIR}/settings_write_core_with_if.hpp" "#ifdef A0_INJECTED\n#endif\n${sw_core_text}")
    a0_settings_write_variant(swp_on sw_core_copy "" "" "" "" sw_core_applied)
    set(sw_core_copy_READ_FILE_${sw_core_index} "${WORK_DIR}/settings_write_core_with_if.hpp")
    a0_settings_write_on_violations(sw_core_copy "unit" sw_core_result)
    a0_expect("settings write: an #if in ${sw_core}" sw_core_result "preprocessor conditional")
    unset(sw_core_copy_READ_FILE_${sw_core_index})
endforeach()

# The Agent's main (and every other unit) reads none of the shared write headers, and names none of its words.
set(sw_other_COUNT 1)
set(sw_other_PATH_1 "${root_lower}/${settings_write_write_header}")
set(sw_other_RAW_1 "${root_path}/${settings_write_write_header}")
set(sw_other_TEXT_1 "int injected;")
a0_check_files(sw_other sw_other_result)
a0_expect("settings write: the shared write header read by a unit that has no allowance" sw_other_result "reads /experimental/wpd_settings_")
foreach(sw_word "WpdSettingsWriteSession* injected_session@SC@|forbidden WpdSettings" "D810SettingsWriteController* injected_controller@SC@|forbidden D810SettingsWrite"
        "D810SettingsWriteTestAccess* injected_hatch@SC@|forbidden D810SettingsWrite" "unsigned injected_code = kSetDevicePropValue@SC@|forbidden kSetDevicePropValue"
        "unsigned injected_code = 0x1016@SC@|forbidden opcode 0x1016")
    string(REPLACE "|" ";" sw_word_fields "${sw_word}")
    list(GET sw_word_fields 0 sw_word_text)
    list(GET sw_word_fields 1 sw_word_pattern)
    string(REPLACE "@SC@" ";" sw_word_text "${sw_word_text}")
    foreach(sw_target agent_all agent_live product_all header_text)
        a0_check_forbidden("${${sw_target}}\n${sw_word_text}\n" sw_word_result)
        a0_expect("settings write: '${sw_word_text}' added to ${sw_target}" sw_word_result "${sw_word_pattern}")
    endforeach()
endforeach()
a0_focus_opcode_literals("${agent_all}\nunsigned injected_code = 4118;\n" sw_literal_result)
a0_expect("settings write: the operation code as a decimal in the Agent's main" sw_literal_result "settings write operation code")

# The unit that the option chooses (both builds): the other unit, both units, and neither.
set(sw_names_copy ${unit_names})
list(REMOVE_ITEM sw_names_copy ${settings_write_enabled_unit} ${settings_write_disabled_unit})
if(SETTINGS_WRITE_ENABLED)
    set(sw_wrong_one ${settings_write_disabled_unit})
else()
    set(sw_wrong_one ${settings_write_enabled_unit})
endif()
set(sw_choice_copy ${sw_names_copy})
list(APPEND sw_choice_copy ${sw_wrong_one})
a0_settings_write_choice("${sw_choice_copy}" "${SETTINGS_WRITE_ENABLED}" sw_choice_result)
a0_expect("settings write: the unit of the other option in place of the one of the option" sw_choice_result "settings write source of its option")
set(sw_choice_copy ${unit_names})
list(APPEND sw_choice_copy ${sw_wrong_one})
a0_settings_write_choice("${sw_choice_copy}" "${SETTINGS_WRITE_ENABLED}" sw_choice_result)
a0_expect("settings write: both units" sw_choice_result "settings write source of its option")
a0_settings_write_choice("${sw_names_copy}" "${SETTINGS_WRITE_ENABLED}" sw_choice_result)
a0_expect("settings write: neither unit" sw_choice_result "settings write source of its option")

# The statement of the main that builds the boundary: another argument, a second statement, the factory named elsewhere, another field.
string(REPLACE "if (!registration) return std::nullopt;" "" sw_main_changed "${main_text}")
a0_settings_write_main("${sw_main_changed}" sw_main_result)
a0_expect("settings write: another registration read in the main" sw_main_result "statement that builds the settings write boundary stands 0 times")
a0_settings_write_main("${main_text}\n    ${settings_write_main_statement}\n" sw_main_result)
a0_expect("settings write: the statement of the main twice" sw_main_result "stands 2 times in the main")
a0_settings_write_main("${main_text}\n    auto injected_factory = MakeWpdAgentSettingsWrite;\n" sw_main_result)
a0_expect("settings write: the factory named a second time in the main" sw_main_result "MakeWpdAgentSettingsWrite stands 2 times in the main")
string(REPLACE "boundaries.settings_write = MakeWpdAgentSettingsWrite(" "boundaries.other = MakeWpdAgentSettingsWrite(" sw_main_changed "${main_text}")
a0_settings_write_main("${sw_main_changed}" sw_main_result)
a0_expect("settings write: the boundary given to another field" sw_main_result "statement that builds the settings write boundary stands 0 times")
