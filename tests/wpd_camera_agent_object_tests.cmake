cmake_minimum_required(VERSION 3.24)
# Read each object that can reach the product Agent, even if the linker discarded
# a function. The preprocessed source check separately verifies call counts and modes.
# -DSETTINGS_WRITE_ENABLED: the opt-in build of the camera settings write (#351, #416). Its unit is on the lists of the record files and of the
# folder below in that build only, and in neither build is it allowed a move, a delete, a stream, a copy or a resize.
if(NOT DEFINED SETTINGS_WRITE_ENABLED)
    set(SETTINGS_WRITE_ENABLED OFF)
endif()
# -DRECALIBRATION_ENABLED: the opt-in build of the one-button recalibration (#351, #439). Its disabled unit is on no list in either build; the
# object of the unit of the option is inspected like every other object.
if(NOT DEFINED RECALIBRATION_ENABLED)
    set(RECALIBRATION_ENABLED OFF)
endif()
foreach(required DUMPBIN BINARY_ROOT CONFIG OBJECT_UNITS)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "Agent object check: ${required} is required")
    endif()
endforeach()

set(lease "A0CameraStitcher.WpdCameraAgent/hardware_process_lease")
set(main "A0CameraStitcher.WpdCameraAgent/wpd_camera_agent_main")
set(identity "A0CameraStitcher.WpdCameraAgent/wpd_identity")
set(record "a0_phase0_record_store")
set(review "a0_m2_review_io/review_io")
set(root "a0_phase0_record_store_system_root/record_root_system")
set(open_objects "${lease};${main};${record}/agent_records;${record}/record_write;${record}/transport_retire;${review}")
set(read_objects "${lease};${main};${record}/agent_records;${record}/transport_retire;${review}")
set(write_objects "${lease};${main};${record}/record_write;${review}")
# a0_m2_fixed_composite_v2/rig_placement (#463) reads the profile file of a v3 or v4 condition through the same read-only reader as the units
# of condition v2 and v3 (condition_v2_io::ReadRegularFile: a regular file only, at most kMaximumFixedCompositeProfileBytes, one ifstream
# in fixed_composite_condition_v2_io.hpp, which tests/wpd_camera_agent_source_tests.cmake counts). The stream open of that reader is
# compiled into its object. It holds no write, delete, move, copy or resize call of its own, and those stay refused to it as to every unit.
set(stream_objects "${identity};${main};${record}/original_persist;a0_m2_fixed_composite_v2/fixed_composite_condition_v2;a0_m2_fixed_composite_v2/fixed_composite_condition_v3;a0_m2_fixed_composite_v2/rig_placement")
# The camera settings write: the unit of the option reads and appends its record files and makes its folder (the shared write path, as
# often as tests/wpd_camera_agent_settings_write_source.cmake counts), and asks for the known folder through wpd_agent_paths.hpp. The disabled
# unit is on no list.
set(settings_write "A0CameraStitcher.WpdCameraAgent/wpd_agent_settings_write")
set(settings_write_disabled "A0CameraStitcher.WpdCameraAgent/wpd_agent_settings_write_disabled")
set(recalibration_disabled "A0CameraStitcher.WpdCameraAgent/wpd_agent_recalibration_disabled")
# The one-button recalibration (opt-in build only): the job reads the two originals and the reader of the mark reads the mark and the earlier
# confirmation records through one ifstream each (read only, with limits; tests/wpd_camera_agent_source_tests.cmake allows exactly those
# two ifstream in the headers of the unit). Their stream open (_Fiopen) is compiled into the object of the unit of the option, and into no
# other object that is not already on the list of the streams. Writes (ofstream, _wfopen, fopen, ...) stay refused to it like to every unit.
set(recalibration_enabled "A0CameraStitcher.WpdCameraAgent/wpd_agent_recalibration")
if(RECALIBRATION_ENABLED)
    set(stream_objects "${stream_objects};${recalibration_enabled}")
endif()
# The objects that are units of the record store and so may name its detail functions: the store library and, in the opt-in build only, the two
# units of the entrance into the settings folder (a0_phase0_record_store_settings, ADR-0050 (d)), which place their files through the store's
# own detail functions and call no file function of their own (the lists above hold no object of theirs).
set(store_units "^a0_phase0_record_store/")
if(RECALIBRATION_ENABLED)
    set(store_units "^(a0_phase0_record_store/|a0_phase0_record_store_settings/settings_(root|publish)$)")
endif()
set(folder_objects "${lease};${main};${root}")
set(directory_objects "${lease};${record}/record_paths")
if(SETTINGS_WRITE_ENABLED)
    set(open_objects "${open_objects};${settings_write}")
    set(read_objects "${read_objects};${settings_write}")
    set(write_objects "${write_objects};${settings_write}")
    set(folder_objects "${folder_objects};${settings_write}")
    set(directory_objects "${directory_objects};${settings_write}")
endif()

function(a0_check_agent_object unit symbols out)
    set(violations "")
    string(REGEX MATCHALL "[^\r\n]*UNDEF[^\r\n]*External[^\r\n]*" refs "${symbols}")
    foreach(row IN LISTS refs)
        string(REGEX REPLACE "^.*[|][ \t]*" "" name "${row}")
        string(REGEX REPLACE "^(__imp_|_?__imp_)" "" name "${name}")
        string(REGEX REPLACE "[ \t(].*$" "" name "${name}")
        if(name MATCHES "@(caller|test_seam)@record_store@" OR
                (name MATCHES "@detail@record_store@" AND NOT unit MATCHES "${store_units}"))
            list(APPEND violations "private record store reference")
            continue()
        endif()
        unset(allowed)
        if(name MATCHES "^CreateFile(A|W|2|TransactedA|TransactedW)?$")
            set(allowed "${open_objects}")
        elseif(name MATCHES "^ReadFile(Ex|Scatter)?$")
            set(allowed "${read_objects}")
        elseif(name MATCHES "^(WriteFile(Ex|Gather)?|FlushFileBuffers)$")
            set(allowed "${write_objects}")
        elseif(name MATCHES "^SHGetKnownFolderPath$")
            set(allowed "${folder_objects}")
        elseif(name MATCHES "^CreateDirectory(Ex|Transacted)?[AW]?$")
            set(allowed "${directory_objects}")
        elseif(name MATCHES "^MoveFile(Ex|Transacted|WithProgress)?[AW]?$")
            set(allowed "${record}/record_write")
        elseif(name MATCHES "^SetEndOfFile$")
            set(allowed "${lease};${review}")
        elseif(name MATCHES "^SetFileInformationByHandle$")
            # The review folder renames through a handle. The one unit of the record store that takes a file away does it through the handle that
            # it compared (#469); it has no removing call that takes a path.
            set(allowed "${review};${record}/transport_retire")
        elseif(name MATCHES "^DeleteFile[AW]?$")
            set(allowed "${lease}")
        elseif(name MATCHES "^__std_fs_create_directory$")
            set(allowed "${record}/record_paths")
        elseif(name MATCHES "^__std_fs_remove$")
            set(allowed "${review}")
        elseif(name MATCHES "^[?]_Fiopen@")
            set(allowed "${stream_objects}")
        elseif(name MATCHES "^(__std_fs_(create|rename|remove|copy|resize|change_permissions|set_).*|_?(fopen|wfopen|freopen|wfreopen|sopen|wsopen|open|wopen|creat|wcreat|rename|wrename|remove|wremove|unlink|wunlink|chmod|wchmod|utime|wutime)(_s)?|CopyFile.*|ReplaceFile.*|RemoveDirectory.*|SetFileAttributes.*|CreateHardLink.*|CreateSymbolicLink.*|DeviceIoControl|NtCreateFile|ZwCreateFile|NtSetInformationFile|ZwSetInformationFile)$")
            set(allowed "")
        endif()
        if(DEFINED allowed AND NOT unit IN_LIST allowed)
            list(APPEND violations "unapproved external ${name}")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES violations)
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# A defined symbol is not a reference. Synthetic UNDEF lines exercise the
# foreign object, private entry and read-only stream boundaries.
set(fixture "00A 00000000 UNDEF notype () External | __imp_CreateFileW")
a0_check_agent_object("${main}" "${fixture}" main_result)
a0_check_agent_object("a0_m2_render/render" "${fixture}" unexpected)
a0_check_agent_object("${main}" "00A 00000000 UNDEF notype () External | ?OpenExclusiveFile@detail@record_store@phase0@a0@@" private)
a0_check_agent_object("${main}" "00A 00000000 SECT1 notype () External | ?OpenExclusiveFile@detail@record_store@phase0@a0@@" defined)
if(main_result OR NOT unexpected MATCHES "CreateFileW" OR NOT private MATCHES "private record store" OR defined)
    message(FATAL_ERROR "Agent object check: the synthetic symbol table did not distinguish allowed and forbidden references")
endif()

# The units of the camera settings write, with synthetic symbol tables (both builds): the unit of the option has the record-file calls and
# the folder only in the opt-in build; neither unit has any other file function; the disabled unit has none.
function(a0_expect_object unit name wanted label)
    a0_check_agent_object("${unit}" "00A 00000000 UNDEF notype () External | ${name}" result)
    if(wanted STREQUAL "refused" AND NOT result MATCHES "unapproved external")
        message(FATAL_ERROR "Agent object check: ${label}: ${name} from ${unit} is not refused")
    endif()
    if(wanted STREQUAL "allowed" AND result)
        message(FATAL_ERROR "Agent object check: ${label}: ${name} from ${unit} is refused (${result})")
    endif()
endfunction()
foreach(a0_name __imp_CreateFileW __imp_ReadFile __imp_WriteFile __imp_FlushFileBuffers __imp_CreateDirectoryW __imp_SHGetKnownFolderPath)
    if(SETTINGS_WRITE_ENABLED)
        a0_expect_object("${settings_write}" "${a0_name}" allowed "the unit of the option")
    else()
        a0_expect_object("${settings_write}" "${a0_name}" refused "the standard build holds no settings write unit")
    endif()
    a0_expect_object("${settings_write_disabled}" "${a0_name}" refused "the disabled unit")
    a0_expect_object("${recalibration_disabled}" "${a0_name}" refused "the disabled recalibration unit")
endforeach()
foreach(a0_name __imp_MoveFileW __imp_MoveFileExW __imp_DeleteFileW __imp_SetEndOfFile __imp_SetFileInformationByHandle __imp_CopyFileW
        __std_fs_remove __std_fs_create_directory __std_fs_rename __std_fs_copy_file __std_fs_copy __std_fs_create __std_fs_resize __std_fs_change_permissions _wfopen fopen "?_Fiopen@std@@YAPEAU_iobuf@@PEB_WHH@Z"
        __imp_CreateHardLinkW __imp_DeviceIoControl)
    a0_expect_object("${settings_write}" "${a0_name}" refused "the unit of the option")
    a0_expect_object("${settings_write_disabled}" "${a0_name}" refused "the disabled unit")
endforeach()

# The recalibration unit and the stream open: allowed to the unit of the option in the opt-in build only; no other unit that is not on the list of
# the streams (the disabled recalibration unit, the settings write units) gets it, and no write call of the file functions is allowed to the
# unit of the option in either build.
if(RECALIBRATION_ENABLED)
    a0_expect_object("${recalibration_enabled}" "?_Fiopen@std@@YAPEAU_iobuf@@PEB_WHH@Z" allowed "the unit of the recalibration option")
else()
    a0_expect_object("${recalibration_enabled}" "?_Fiopen@std@@YAPEAU_iobuf@@PEB_WHH@Z" refused "the standard build holds no recalibration unit")
endif()
foreach(a0_name "?_Fiopen@std@@YAPEAU_iobuf@@PEB_WHH@Z")
    a0_expect_object("${recalibration_disabled}" "${a0_name}" refused "the disabled recalibration unit")
    a0_expect_object("${settings_write}" "${a0_name}" refused "the unit of the settings write option")
    a0_expect_object("${settings_write_disabled}" "${a0_name}" refused "the disabled settings write unit")
    a0_expect_object("a0_phase0_record_store_settings/settings_root" "${a0_name}" refused "the units of the settings entrance")
    a0_expect_object("a0_phase0_record_store_settings/settings_publish" "${a0_name}" refused "the units of the settings entrance")
endforeach()
# The unit of the placement of the two cameras (#463): the read-only stream open is allowed to it as to the units of condition v2 and v3, no
# other unit of the library that is not on the list of the streams gets it (the layout record's reader, the creation units), and none of
# the write, delete, move, copy, resize or open-for-write calls is allowed to it.
a0_expect_object("a0_m2_fixed_composite_v2/rig_placement" "?_Fiopen@std@@YAPEAU_iobuf@@PEB_WHH@Z" allowed "the unit of the placement")
foreach(a0_unit a0_m2_fixed_composite_v2/rig_layout_record a0_m2_fixed_composite_v2/fixed_composite_creation_v3 a0_m2_fixed_composite_v2/fixed_composite_creation)
    a0_expect_object("${a0_unit}" "?_Fiopen@std@@YAPEAU_iobuf@@PEB_WHH@Z" refused "a unit of the library that is not on the list of the streams")
endforeach()
foreach(a0_name _wfopen fopen __imp_CreateFileW __imp_WriteFile __imp_FlushFileBuffers __imp_MoveFileW __imp_MoveFileExW __imp_DeleteFileW
        __imp_CopyFileW __imp_ReplaceFileW __imp_SetEndOfFile __imp_SetFileInformationByHandle __imp_DeviceIoControl __imp_CreateHardLinkW
        __std_fs_remove __std_fs_rename __std_fs_copy_file __std_fs_resize __std_fs_create_directory __std_fs_change_permissions)
    a0_expect_object("a0_m2_fixed_composite_v2/rig_placement" "${a0_name}" refused "the unit of the placement")
endforeach()
# The record store's detail functions: named by the store library, and in the opt-in build by the two units of the settings entrance and by no
# other unit; the caller and test seam entries of the store are named by none.
set(a0_detail "?WriteBytesExclusive@detail@record_store@phase0@a0@@YAXAEBVpath@filesystem@std@@AEBV?$vector@EV?$allocator@E@std@@@7@@Z")
set(a0_caller "?Resolve@caller@record_store@phase0@a0@@YAXXZ")
foreach(a0_unit a0_phase0_record_store_settings/settings_root a0_phase0_record_store_settings/settings_publish)
    if(RECALIBRATION_ENABLED)
        a0_check_agent_object("${a0_unit}" "00A 00000000 UNDEF notype () External | ${a0_detail}" a0_detail_result)
        if(a0_detail_result)
            message(FATAL_ERROR "Agent object check: ${a0_unit} names a detail function of the store and is refused (${a0_detail_result})")
        endif()
    else()
        a0_check_agent_object("${a0_unit}" "00A 00000000 UNDEF notype () External | ${a0_detail}" a0_detail_result)
        if(NOT a0_detail_result MATCHES "private record store")
            message(FATAL_ERROR "Agent object check: the standard build lets ${a0_unit} name a detail function of the store")
        endif()
    endif()
    a0_check_agent_object("${a0_unit}" "00A 00000000 UNDEF notype () External | ${a0_caller}" a0_caller_result)
    if(NOT a0_caller_result MATCHES "private record store")
        message(FATAL_ERROR "Agent object check: ${a0_unit} names a caller entry of the store and is not refused")
    endif()
endforeach()
foreach(a0_unit "${main}" "${recalibration_enabled}" "a0_phase0_record_store_settings/settings_other" "a0_phase0_record_store_system_root/record_root_system")
    a0_check_agent_object("${a0_unit}" "00A 00000000 UNDEF notype () External | ${a0_detail}" a0_detail_result)
    if(NOT a0_detail_result MATCHES "private record store")
        message(FATAL_ERROR "Agent object check: ${a0_unit} names a detail function of the store and is not refused")
    endif()
endforeach()
foreach(a0_name _wfopen fopen __imp_MoveFileW __imp_DeleteFileW __imp_CopyFileW __imp_SetEndOfFile __imp_DeviceIoControl
        __std_fs_remove __std_fs_rename __std_fs_copy_file __std_fs_resize __std_fs_create_directory __std_fs_change_permissions)
    a0_expect_object("${recalibration_enabled}" "${a0_name}" refused "the unit of the recalibration option")
endforeach()

# The diagnostic file (agent_diagnostics.cpp): it removes, replaces, moves, copies, truncates or resizes nothing, and it makes, opens or writes
# nothing through a call of its own (the folder and the stream come from the store's detail functions, which the store library may name).
foreach(a0_name __imp_DeleteFileW __imp_DeleteFileA __imp_RemoveDirectoryW __imp_ReplaceFileW __imp_MoveFileW __imp_MoveFileExW __imp_CopyFileW
        __imp_SetEndOfFile __imp_SetFileInformationByHandle __std_fs_remove __std_fs_remove_all __std_fs_rename __std_fs_copy_file
        __std_fs_resize __std_fs_create_directory _wremove _wunlink _wfopen fopen __imp_CreateFileW __imp_WriteFile __imp_FlushFileBuffers
        __imp_CreateDirectoryW __imp_DeviceIoControl)
    a0_expect_object("${record}/agent_diagnostics" "${a0_name}" refused "the diagnostic file")
endforeach()
foreach(a0_unit "${main}" "${record}/agent_records" "${record}/record_write" "${record}/record_paths" "${record}/original_persist" "${identity}")
    a0_expect_object("${a0_unit}" "__imp_DeleteFileW" refused "no other unit of the Agent removes a file")
endforeach()
# The copy of a verified photograph (transport_retire.cpp, #469): the unit opens and reads the copy and takes it away through its handle, and has
# no other call that writes, moves, copies, resizes or removes. No other unit of the store has the call that takes away through a handle.
foreach(a0_name __imp_CreateFileW __imp_ReadFile __imp_SetFileInformationByHandle)
    a0_expect_object("${record}/transport_retire" "${a0_name}" allowed "the copy of a verified photograph")
endforeach()
foreach(a0_name __imp_DeleteFileW __imp_DeleteFileA __imp_RemoveDirectoryW __imp_WriteFile __imp_FlushFileBuffers __imp_MoveFileW __imp_MoveFileExW
        __imp_CopyFileW __imp_ReplaceFileW __imp_SetEndOfFile __imp_CreateDirectoryW __imp_DeviceIoControl __std_fs_remove __std_fs_remove_all
        __std_fs_rename __std_fs_copy_file __std_fs_resize __std_fs_create_directory _wremove _wunlink _wfopen fopen)
    a0_expect_object("${record}/transport_retire" "${a0_name}" refused "the copy of a verified photograph")
endforeach()
foreach(a0_unit "${main}" "${record}/agent_records" "${record}/record_write" "${record}/record_paths" "${record}/original_persist"
        "${record}/agent_diagnostics" "${record}/jpeg_check" "${record}/record_root_known_folder" "${root}")
    a0_expect_object("${a0_unit}" "__imp_SetFileInformationByHandle" refused "no other unit of the store takes a file away through its handle")
endforeach()

string(REPLACE "|" ";" units "${OBJECT_UNITS}")
set(all_violations "")
set(inspected_units 0)
foreach(entry IN LISTS units)
    string(REGEX MATCH "^([^/]+)/([^/]+)[.]cpp$" descriptor "${entry}")
    if(descriptor STREQUAL "")
        message(FATAL_ERROR "Agent object check: invalid source descriptor")
    endif()
    set(target "${CMAKE_MATCH_1}")
    set(source "${CMAKE_MATCH_2}")
    set(unit "${target}/${source}")
    set(object "${BINARY_ROOT}/${target}.dir/${CONFIG}/${source}.obj")
    if(NOT EXISTS "${object}")
        # Ninja uses the source's suffix as part of the object filename.
        file(GLOB_RECURSE choices "${BINARY_ROOT}/CMakeFiles/${target}.dir/${source}.cpp.obj")
        if(CONFIG)
            list(FILTER choices EXCLUDE REGEX "/(Debug|Release|RelWithDebInfo|MinSizeRel)/")
            file(GLOB_RECURSE config_choices "${BINARY_ROOT}/CMakeFiles/${target}.dir/${CONFIG}/${source}.cpp.obj")
            list(APPEND choices ${config_choices})
        endif()
        list(LENGTH choices count)
        if(NOT count EQUAL 1)
            message(FATAL_ERROR "Agent object check: expected one object for ${unit}; build the Agent in ${CONFIG}")
        endif()
        list(GET choices 0 object)
    endif()
    execute_process(COMMAND "${DUMPBIN}" /NOLOGO /SYMBOLS "${object}"
        RESULT_VARIABLE result OUTPUT_VARIABLE symbols ERROR_VARIABLE error)
    if(NOT result EQUAL 0 OR NOT symbols MATCHES "COFF SYMBOL TABLE")
        message(FATAL_ERROR "Agent object check: cannot read the symbol table for ${unit}")
    endif()
    a0_check_agent_object("${unit}" "${symbols}" violations)
    if(violations)
        # Every unit is read before the check ends, so that one run names every violation and not only the first.
        string(REPLACE ";" ", " shown_violations "${violations}")
        list(APPEND all_violations "${unit}: ${shown_violations}")
    endif()
    math(EXPR inspected_units "${inspected_units} + 1")
endforeach()
if(all_violations)
    string(REPLACE ";" "\n  " shown_all_violations "${all_violations}")
    message(FATAL_ERROR "Agent object check: ${inspected_units} units read, violations:\n  ${shown_all_violations}")
endif()
if(SETTINGS_WRITE_ENABLED AND NOT "${OBJECT_UNITS}" MATCHES "A0CameraStitcher[.]WpdCameraAgent/wpd_agent_settings_write[.]cpp")
    message(FATAL_ERROR "Agent object check: the opt-in build has no object of the settings write unit to inspect")
endif()
if(NOT SETTINGS_WRITE_ENABLED AND NOT "${OBJECT_UNITS}" MATCHES "A0CameraStitcher[.]WpdCameraAgent/wpd_agent_settings_write_disabled[.]cpp")
    message(FATAL_ERROR "Agent object check: the standard build has no object of the disabled settings write unit to inspect")
endif()
if(RECALIBRATION_ENABLED AND NOT "${OBJECT_UNITS}" MATCHES "A0CameraStitcher[.]WpdCameraAgent/wpd_agent_recalibration[.]cpp")
    message(FATAL_ERROR "Agent object check: the opt-in build has no object of the recalibration unit to inspect")
endif()
if(NOT RECALIBRATION_ENABLED AND NOT "${OBJECT_UNITS}" MATCHES "A0CameraStitcher[.]WpdCameraAgent/wpd_agent_recalibration_disabled[.]cpp")
    message(FATAL_ERROR "Agent object check: the standard build has no object of the disabled recalibration unit to inspect")
endif()
message(STATUS "Agent object check: inspected every object and the synthetic symbol table")
