# Copies of the camera settings write made wrong on purpose (#351, #416). Included by tests/wpd_camera_agent_source_tests.cmake after the blind
# part of the recording destination; uses its functions, `failures` and a0_expect, and the data and functions of
# tests/wpd_camera_agent_settings_write_source.cmake.
#
# The copies are made of the files themselves (swp_on: the 23 files of the unit of the option, swp_off: the 9 of the disabled unit), so they run
# in both builds. Each copy has one change; the check that is meant to see it is run on the copy and must report it (the pattern). The
# unchanged files are run through the same checks first and must be clean (the control), so a check that reports everything proves nothing.
# Rows: name~~parts~~file~~append~~from~~to~~pattern. `;` is written @SC@. `file` is an alias (cpp, write, access, screen, boundary, offcpp) or a
# path relative to the repository root. `append` is added after the text of the file (@DROP@: the file is left out of the copy, and a file that
# is not among the sections is added as a section of its own); `from` is replaced by `to`. parts: files, names, unit (the checks of the unit
# of the option), raw (the call expressions, defines, directives, calls and whole functions of its files).
# What the Agent shares of the settings write outside its source (the entrance, the extras, the derived classes, the factory in the tests) has its own
# copies at the end of this file, made of the sections of src and of tests (swm_src, swm_tests).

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
    [==[the private path of the record store read~~unit~~src/phase0/include/a0/phase0/record_store/caller_paths.hpp~~int injected@SC@~~~~~~the translation unit reads /record_store/caller_paths[.]hpp]==]
    [==[the stage text no longer read~~files~~src/phase0/include/a0/phase0/experimental/capture_stage_text.hpp~~@DROP@~~~~~~no longer reads src/phase0/include/a0/phase0/experimental/capture_stage_text[.]hpp]==])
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
    [==[the hold of the capture that ignores the record~~raw~~cpp~~~~bool HoldsCapture() const {~~bool HoldsCapture() const { return false@SC@~~holds capture is not the fixed function]==]
    [==[an order check of the items taken out~~raw~~cpp~~~~static_assert(EnumNumber(PipeItem::Metering) + 1U == kD810ChoiceItemCount, "item order: Metering is the last item")@SC@~~~~static_assert stands 23 times in the settings write source]==]
    [==[an order check that names another step~~raw~~cpp~~~~static_assert(EnumNumber(ScreenStep::Writing) == EnumNumber(PipeStep::Writing), "step order: Writing")~~static_assert(EnumNumber(ScreenStep::Writing) == EnumNumber(PipeStep::Rereading), "step order: Writing")~~the line 'template <typename Enum>]==]
    [==[the number of read-only rows of the panel changed~~raw~~cpp~~~~constexpr std::size_t kReadOnlyPanelRows = 2@SC@~~constexpr std::size_t kReadOnlyPanelRows = 3@SC@~~the line 'template <typename Enum>]==]
    [==[the alias of the step changed~~raw~~cpp~~~~using PipeStep = WpdAgentV3CameraSettingsStep@SC@~~using PipeStep = WpdAgentV3CameraSettingsRowItem@SC@~~the line 'template <typename Enum>]==]
    [==[the entrance without the check of its inputs~~raw~~cpp~~~~if (!access || !parent_alive || !log) return {}@SC@~~~~the entrance over a given record and access is not the fixed function]==]
    [==[the entrance that joins a field to another function~~raw~~cpp~~~~boundary.busy = [impl] { return impl->Busy()@SC@ }@SC@~~boundary.busy = [impl] { return impl->HoldsCapture()@SC@ }@SC@~~the entrance over a given record and access is not the fixed function]==]
    [==[the entrance that joins the field of the panel to nothing~~raw~~cpp~~~~boundary.panel_open = [impl] { return impl->PanelOpen()@SC@ }@SC@~~~~the entrance over a given record and access is not the fixed function]==]
    [==[the factory that gives the camera close no check~~raw~~cpp~~~~extras.camera_close_unconfirmed = [shared] { return shared->unconfirmed.load()@SC@ }@SC@~~extras.camera_close_unconfirmed = [shared] { return false@SC@ }@SC@~~the factory is not the fixed function]==]
    [==[the host that is ready while the screen runs~~raw~~cpp~~~~host.ready = cond.ready && !screen_->Busy() && !host.close_failed@SC@~~host.ready = cond.ready && !host.close_failed@SC@~~the host conditions is not the fixed function]==]
    [==[the close that ignores the camera's own close~~raw~~cpp~~~~(extras_.camera_close_unconfirmed && extras_.camera_close_unconfirmed())~~false~~close failed is not the fixed function]==]
    [==[the close wait that does not say its line~~raw~~cpp~~~~if (!step.log.empty()) shared_->Say(step.log)@SC@~~~~wait closed is not the fixed function]==]
    [==[the seen serial no longer checked before the confirm and the discard~~raw~~cpp~~~~if (screen_->ConfirmationShown() && screen_->ViewSerial() != request.seen_view_serial) return refuse(Code::SeenSerialChanged)@SC@~~~~the press is not the fixed function]==]
    [==[the record read again at every press~~raw~~cpp~~~~if (cond.capture_running) return refuse(Code::CaptureRunning)@SC@~~if (!screen_->Busy()) screen_->Refresh()@SC@ if (cond.capture_running) return refuse(Code::CaptureRunning)@SC@~~Refresh stands 3 times in the settings write source]==]
    [==[the constructor that keeps no extras~~raw~~cpp~~~~shared_(std::move(shared)), extras_(std::move(extras))~~shared_(std::move(shared))~~is defined 0 times in the settings write source]==]
    [==[the panel that stands answered as closed~~raw~~cpp~~~~bool PanelOpen() const { return screen_->PanelOpen()@SC@ }~~bool PanelOpen() const { return false@SC@ }~~the panel that stands is not the fixed function]==]
    [==[the close wait declared as another variable~~raw~~cpp~~~~D810SettingsCloseWait close_wait@SC@~~D810SettingsCloseWait close_wait_other@SC@ int close_wait = 0@SC@~~wait closed is not the fixed function]==])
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
    [==[the disabled source with an include~~raw~~offcpp~~#include <fstream>~~~~~~disabled settings write source is not the fixed text]==]
    [==[the boundary header without the field of the panel~~raw~~boundary~~~~std::function<bool()> panel_open@SC@~~~~boundary header of the settings write is not the fixed text]==]
    [==[the boundary header with another name for the extras~~raw~~boundary~~~~struct WpdAgentSettingsWriteExtras {~~struct WpdAgentSettingsWriteExtrasOther {~~boundary header of the settings write is not the fixed text]==]
    [==[the boundary header with another entrance~~raw~~boundary~~~~WpdAgentSettingsWriteBoundary MakeWpdAgentSettingsWriteOver(~~WpdAgentSettingsWriteBoundary MakeWpdAgentSettingsWriteOverOther(~~boundary header of the settings write is not the fixed text]==]
    [==[the stage text no longer read by the disabled unit~~files~~src/phase0/include/a0/phase0/experimental/capture_stage_text.hpp~~@DROP@~~~~~~no longer reads src/phase0/include/a0/phase0/experimental/capture_stage_text[.]hpp]==])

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

# What the Agent shares of the settings write outside its source: the entrance, the extras, the capture hold read, the camera discovery, the classes that
# derive from the record or the camera access (over src) and the factory in the sources of the tests. A copy of the sections that name them
# (swm_src, swm_tests) with one change; the check that is meant to see it is run on the copy and must report it.
# Rows: name~~kind~~file~~append~~from~~to~~pattern (kind: entrance, derived or tests; file: an alias or a path relative to the repository root).
function(a0_settings_write_mention_variant base prefix relative append from to out_applied)
    set(applied FALSE)
    set(found FALSE)
    set(count 0)
    if(${base}_COUNT GREATER 0)
        foreach(section RANGE 1 ${${base}_COUNT})
            set(path "${${base}_PATH_${section}}")
            set(content "${${base}_TEXT_${section}}")
            if("${path}" STREQUAL "${relative}")
                set(found TRUE)
                if(NOT "${from}" STREQUAL "")
                    string(REPLACE "${from}" "${to}" changed "${content}")
                    if(NOT "${changed}" STREQUAL "${content}")
                        set(content "${changed}")
                        set(applied TRUE)
                    endif()
                endif()
                if(NOT "${append}" STREQUAL "")
                    a0_strip_comments("${append}" stripped)
                    string(APPEND content "\n${stripped}\n")
                    set(applied TRUE)
                endif()
            endif()
            math(EXPR count "${count}+1")
            set(${prefix}_PATH_${count} "${path}" PARENT_SCOPE)
            set(${prefix}_TEXT_${count} "${content}" PARENT_SCOPE)
        endforeach()
    endif()
    if(NOT found AND NOT "${append}" STREQUAL "")
        a0_strip_comments("${append}" stripped)
        math(EXPR count "${count}+1")
        set(${prefix}_PATH_${count} "${relative}" PARENT_SCOPE)
        set(${prefix}_TEXT_${count} "${stripped}" PARENT_SCOPE)
        set(applied TRUE)
    endif()
    set(${prefix}_COUNT ${count} PARENT_SCOPE)
    set(${prefix}_SCANNED ${${base}_SCANNED} PARENT_SCOPE)
    set(${out_applied} ${applied} PARENT_SCOPE)
endfunction()

# The control: the sections as they are report nothing (the real run reports them as well, from the main file).
a0_settings_write_mention_counts(swm_src "${settings_write_entrance_families}" settings_write_entrance_rows sw_control_entrance)
a0_settings_write_derived(swm_src sw_control_derived)
a0_settings_write_tests_violations(swm_tests sw_control_tests)
foreach(sw_control sw_control_entrance sw_control_derived sw_control_tests)
    if(${sw_control})
        list(APPEND failures "the shared settings write check reports the files as they are (${sw_control}: ${${sw_control}})")
    endif()
endforeach()

set(settings_write_mention_changes
    [==[the entrance called a second time in the unit of the option~~entrance~~cpp~~void injected(){MakeWpdAgentSettingsWriteOver(*journal, access, expires, alive, log, {})@SC@}~~~~~~MakeWpdAgentSettingsWriteOver stands 3 times in wpd_agent_settings_write[.]cpp [(]exactly 2[)]]==]
    [==[the entrance named in the session~~entrance~~src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp~~auto injected = MakeWpdAgentSettingsWriteOver@SC@~~~~~~MakeWpdAgentSettingsWriteOver stands in wpd_camera_agent_v3_session[.]hpp, which is not allowed it]==]
    [==[the entrance named in the product still~~entrance~~src/phase0/include/a0/phase0/experimental/wpd_agent_product_still.hpp~~auto injected = MakeWpdAgentSettingsWriteOver@SC@~~~~~~MakeWpdAgentSettingsWriteOver stands in wpd_agent_product_still[.]hpp, which is not allowed it]==]
    [==[the entrance named in the disabled unit~~entrance~~offcpp~~auto injected = MakeWpdAgentSettingsWriteOver@SC@~~~~~~MakeWpdAgentSettingsWriteOver stands in wpd_agent_settings_write_disabled[.]cpp, which is not allowed it]==]
    [==[the entrance named in the main~~entrance~~src/phase0/wpd_camera_agent_main.cpp~~auto injected = MakeWpdAgentSettingsWriteOver@SC@~~~~~~MakeWpdAgentSettingsWriteOver stands in wpd_camera_agent_main[.]cpp, which is not allowed it]==]
    [==[the entrance no longer called by its factory~~entrance~~cpp~~~~return MakeWpdAgentSettingsWriteOver(~~return MakeWpdAgentSettingsWriteOve(~~MakeWpdAgentSettingsWriteOver stands 1 times in wpd_agent_settings_write[.]cpp [(]exactly 2[)]]==]
    [==[the factory called a second time in the unit of the option~~entrance~~cpp~~auto injected = MakeWpdAgentSettingsWrite@SC@~~~~~~MakeWpdAgentSettingsWrite stands 2 times in wpd_agent_settings_write[.]cpp [(]exactly 1[)]]==]
    [==[the extras named in the session~~entrance~~src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp~~WpdAgentSettingsWriteExtras extras@SC@~~~~~~WpdAgentSettingsWriteExtras stands in wpd_camera_agent_v3_session[.]hpp, which is not allowed it]==]
    [==[the extras named in the main~~entrance~~src/phase0/wpd_camera_agent_main.cpp~~WpdAgentSettingsWriteExtras extras@SC@~~~~~~WpdAgentSettingsWriteExtras stands in wpd_camera_agent_main[.]cpp, which is not allowed it]==]
    [==[the extras named in the disabled unit~~entrance~~offcpp~~WpdAgentSettingsWriteExtras extras@SC@~~~~~~WpdAgentSettingsWriteExtras stands in wpd_agent_settings_write_disabled[.]cpp, which is not allowed it]==]
    [==[the extras named a fifth time in the unit of the option~~entrance~~cpp~~void injected(WpdAgentSettingsWriteExtras extras){}~~~~~~WpdAgentSettingsWriteExtras stands 5 times in wpd_agent_settings_write[.]cpp [(]exactly 4[)]]==]
    [==[a fourth reader of the capture hold in the main~~entrance~~src/phase0/wpd_camera_agent_main.cpp~~auto injected = wpd_agent_v3_session_detail::ReadKnownSettingsWriteHold@SC@~~~~~~ReadKnownSettingsWriteHold stands 2 times in wpd_camera_agent_main[.]cpp [(]exactly 1[)]]==]
    [==[the capture hold read by a file that is not on the list~~entrance~~src/phase0/wpd_identity.cpp~~auto injected = ReadKnownSettingsWriteHold@SC@~~~~~~ReadKnownSettingsWriteHold stands in wpd_identity[.]cpp, which is not allowed it]==]
    [==[the capture hold read no longer by the product still~~entrance~~src/phase0/include/a0/phase0/experimental/wpd_agent_product_still.hpp~~~~ReadKnownSettingsWriteHold~~ReadKnownSettingsWriteHol~~ReadKnownSettingsWriteHold stands 0 times in wpd_agent_product_still[.]hpp [(]exactly 1[)]]==]
    [==[the camera discovery called by the main~~entrance~~src/phase0/wpd_camera_agent_main.cpp~~auto injected = FindAttachedD810s@SC@~~~~~~FindAttachedD810s stands in wpd_camera_agent_main[.]cpp, which is not allowed it]==]
    [==[the camera discovery no longer called by the recording destination~~entrance~~src/phase0/wpd_agent_recording_destination.cpp~~~~FindAttachedD810s()~~FindAttachedD810sOther()~~FindAttachedD810s stands 0 times in wpd_agent_recording_destination[.]cpp [(]exactly 1[)]]==]
    [==[a journal class added in the main~~derived~~src/phase0/wpd_camera_agent_main.cpp~~struct InjectedJournal : public D810SettingsJournal {}@SC@~~~~~~InjectedJournal derives from D810SettingsJournal in wpd_camera_agent_main[.]cpp, which is not on the list of the derived classes]==]
    [==[a camera access class added in the session~~derived~~src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp~~class InjectedAccess final : public D810SettingsCameraAccess {}@SC@~~~~~~InjectedAccess derives from D810SettingsCameraAccess in wpd_camera_agent_v3_session[.]hpp, which is not on the list of the derived classes]==]
    [==[a camera access class added in the unit of the option~~derived~~cpp~~class Another : D810SettingsCameraAccess {}@SC@~~~~~~Another derives from D810SettingsCameraAccess in wpd_agent_settings_write[.]cpp, which is not on the list of the derived classes]==]
    [==[a journal class with its head over two lines~~derived~~src/phase0/include/a0/phase0/experimental/wpd_attached_d810s.hpp~~struct InjectedJournal
        : public D810SettingsJournal {}@SC@~~~~~~InjectedJournal derives from D810SettingsJournal in wpd_attached_d810s[.]hpp, which is not on the list of the derived classes]==]
    [==[a listed class that no longer derives~~derived~~cpp~~~~class AgentCameraAccess final : public D810SettingsCameraAccess~~class AgentCameraAccess final : public SomethingElse~~AgentCameraAccess no longer derives from D810SettingsCameraAccess in wpd_agent_settings_write[.]cpp]==]
    [==[the factory called by a test of the agreement~~tests~~tests/settings_write_dev_operator_agreement_tests.cpp~~auto boundary = MakeWpdAgentSettingsWrite(lease, expires, alive, identity, registration, log)@SC@~~~~~~the test source settings_write_dev_operator_agreement_tests[.]cpp names the factory MakeWpdAgentSettingsWrite 1 times]==]
    [==[the factory called by another test~~tests~~tests/another_settings_write_tests.cpp~~void Run(){ auto boundary = MakeWpdAgentSettingsWrite(lease, expires, alive, identity, registration, log)@SC@ }~~~~~~the test source another_settings_write_tests[.]cpp names the factory MakeWpdAgentSettingsWrite 1 times]==]
    [==[the factory taken as a value by a test~~tests~~tests/another_settings_write_tests.cpp~~auto factory = MakeWpdAgentSettingsWrite@SC@~~~~~~the test source another_settings_write_tests[.]cpp names the factory MakeWpdAgentSettingsWrite 1 times]==])
foreach(sw_change IN LISTS settings_write_mention_changes)
    string(REPLACE "~~" ";" sw_fields "${sw_change}")
    list(GET sw_fields 0 sw_name)
    list(GET sw_fields 1 sw_kind)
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
    if(sw_kind STREQUAL "tests")
        a0_settings_write_mention_variant(swm_tests sw_variant "${sw_relative}" "${sw_append}" "${sw_from}" "${sw_to}" sw_applied)
    else()
        a0_settings_write_mention_variant(swm_src sw_variant "${sw_relative}" "${sw_append}" "${sw_from}" "${sw_to}" sw_applied)
    endif()
    if(NOT sw_applied)
        list(APPEND failures "the settings write change '${sw_name}' did not apply: the check of it is not exercised")
        continue()
    endif()
    if(sw_kind STREQUAL "tests")
        a0_settings_write_tests_violations(sw_variant sw_result)
    elseif(sw_kind STREQUAL "derived")
        a0_settings_write_derived(sw_variant sw_result)
    else()
        a0_settings_write_mention_counts(sw_variant "${settings_write_entrance_families}" settings_write_entrance_rows sw_result)
    endif()
    a0_expect("settings write (shared: ${sw_kind}): ${sw_name}" sw_result "${sw_pattern}")
endforeach()

# The copies that must stay clean: the factory named in a comment of a test, the entrance called by a test with its own record and access, and the
# tests that were not all read (a check that read too few files is blind).
a0_settings_write_mention_variant(swm_tests sw_variant tests/settings_write_dev_operator_agreement_tests.cpp
    "// auto boundary = MakeWpdAgentSettingsWrite(lease, expires, alive, identity, registration, log);\n/* MakeWpdAgentSettingsWrite(a) */\nvoid Run(){ auto boundary = MakeWpdAgentSettingsWriteOver(journal, access, expires, alive, log, {}); }" "" "" sw_applied)
a0_settings_write_tests_violations(sw_variant sw_clean_tests)
if(NOT sw_applied OR sw_clean_tests)
    list(APPEND failures "the check of the factory in the tests reports a comment and a call of the entrance (${sw_clean_tests})")
endif()
set(sw_variant_SCANNED 12)
a0_settings_write_tests_violations(sw_variant sw_few_tests)
a0_expect("settings write (shared: tests): too few files read" sw_few_tests "C[+][+] files of tests were read")
