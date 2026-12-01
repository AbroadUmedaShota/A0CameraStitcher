# The confirmation core of the recalibration (recalibration_confirm_core.hpp), the mark of the calibration (recalibration_mark.hpp) and the one reader
# of the mark (recalibration_mark_reader.hpp) are written to be read by more than the development window: the camera program runs the same code. So
# none of the three may make a file, the one object through which the confirmation writes anything is its sink, only the confirmation core places a
# mark, and none of them works out a place on the machine. Reads the sources and runs nothing.
#   1. None of the three has a word of the family that makes, writes, copies, moves or removes a file or a folder (CreateFile, MoveFile, WriteFile, the
#      C runtime's open and rename functions, ofstream, the filesystem functions that copy, create, rename, remove or change a file), with the //
#      comments taken out. The one read of a file (std::ifstream in ReadSmallFile of the reader) is counted: it is there once, and not in the other two.
#   2. None of the three has a preprocessor conditional of any kind.
#   3. None of them includes the window's side (the job's header of the window, the writer of the seam crops, the development window, the SDK
#      transport, the development tool of a condition, the made-up pair of the tests) or the header that asks the known folder.
#   4. None of them names a place of the machine: no function of the known folder, no environment variable, and the confirmation core has no path in
#      its code at all.
#   5. The sink of the confirmation has exactly five virtual functions (ReadActiveRevision, PublishMark, PublishProfile, PublishRevision,
#      WriteConfirmationRecord) and none has a path in its signature; PublishMark takes a name and bytes. The source of the reader has exactly
#      three (ReadRevisionChain, ReadMarkText, FindEarlierConfirmation) and none has a path in its signature.
#   6. The confirmation core has one function that decides a confirmation, RunRecalibrationConfirmCore, and the window's ConfirmRecalibration calls it.
#   7. The mark is placed by the confirmation core and nowhere else: exactly one call of sink.PublishMark in the core, and no PublishMark in the
#      mark header or in the reader.
#   8. The checks are not blind: each fails on a text with the thing added, and stays quiet on a comment that names it.
# -DSOURCE_ROOT=<the repository>
cmake_minimum_required(VERSION 3.24)
if(NOT DEFINED SOURCE_ROOT OR NOT IS_DIRECTORY "${SOURCE_ROOT}/src")
    message(FATAL_ERROR "recalibration confirm core source check: SOURCE_ROOT is not given")
endif()

set(core_header "src/phase0/include/a0/phase0/experimental/recalibration_confirm_core.hpp")
set(mark_header "src/phase0/include/a0/phase0/experimental/recalibration_mark.hpp")
set(reader_header "src/phase0/include/a0/phase0/experimental/recalibration_mark_reader.hpp")
set(window_header "src/phase0/include/a0/phase0/experimental/recalibration_job.hpp")

# A word is looked for at the start of an identifier, so that CreateFile also covers CreateFileW, and staging_made does not look like _creat.
set(name_start "(^|[^A-Za-z0-9_])")
set(name_end "([^A-Za-z0-9_]|$)")
set(family_words
    CreateFile MoveFile CopyFile ReplaceFile DeleteFile RemoveDirectory CreateDirectory WriteFile SetFileInformationByHandle SetEndOfFile
    SetFileAttributes CreateHardLink CreateSymbolicLink DeviceIoControl NtCreateFile ZwCreateFile NtSetInformationFile
    SHFileOperation IFileOperation SHCreateDirectory
    fopen _wfopen _fsopen _wfsopen freopen _wfreopen _open _wopen _sopen _wsopen _creat _wcreat _wrename _wremove _unlink _wunlink _chsize tmpfile
    ofstream wofstream filebuf
    copy_file copy_symlink create_director create_hard_link create_symlink resize_file remove_all last_write_time)
set(family_patterns "")
foreach(word IN LISTS family_words)
    list(APPEND family_patterns "${name_start}${word}")
endforeach()
list(APPEND family_patterns
    "${name_start}rename[ \t]*[(]"
    "${name_start}permissions[ \t]*[(]"
    "${name_start}std::w?fstream${name_end}"
    "(filesystem|fs)::(copy|remove|rename)[ \t]*[(]")
# What names a place of the machine: the known folder, the environment, the helpers that return a place.
set(place_words
    SHGetKnownFolderPath FOLDERID_ KnownFolder LOCALAPPDATA getenv _wgetenv _dupenv_s _wdupenv_s GetEnvironmentVariable ExpandEnvironmentStrings
    WpdAppDataFolder WpdPhase0Folder AgentIdentityMapPath AgentSettingsFolder)
set(place_patterns "")
foreach(word IN LISTS place_words)
    list(APPEND place_patterns "${name_start}${word}")
endforeach()
set(conditional_pattern "(^|\n)[ \t]*#[ \t]*(if|ifdef|ifndef|elif|elifdef|elifndef)([^A-Za-z0-9_]|$)")
set(forbidden_includes
    "/recalibration_job[.]hpp\"" "/seam_crops_export[.]hpp\"" "/experimental/wpd_" "/phase0/phase0[.]hpp\"" "/wpd_transport[.]hpp\""
    "/fixed_composite_tool" "/pair_review_synthetic[.]hpp\"" "/live_registration_estimate[.]hpp\"" "/live_frame_record[.]hpp\""
    "/wpd_agent_paths[.]hpp\"")

# The text without its // comments (a comment runs to the end of its line).
function(a0_code_of text out)
    string(REGEX REPLACE "//[^\n]*" "" code "${text}")
    set(${out} "${code}" PARENT_SCOPE)
endfunction()

# What is wrong in a text: a word of the family, a place, a conditional, an include that is not allowed. Empty when nothing.
function(a0_file_problems text out)
    a0_code_of("${text}" code)
    set(found "")
    foreach(pattern IN LISTS family_patterns place_patterns)
        if("${code}" MATCHES "${pattern}")
            string(STRIP "${CMAKE_MATCH_0}" matched)
            list(APPEND found "the word ${matched}")
        endif()
    endforeach()
    if("${code}" MATCHES "${conditional_pattern}")
        list(APPEND found "a preprocessor conditional")
    endif()
    string(REGEX MATCHALL "#[ \t]*include[ \t]*\"[^\"]*\"" includes "${code}")
    foreach(include IN LISTS includes)
        foreach(forbidden IN LISTS forbidden_includes)
            if("${include}" MATCHES "${forbidden}")
                list(APPEND found "the include ${include}")
            endif()
        endforeach()
    endforeach()
    set(${out} "${found}" PARENT_SCOPE)
endfunction()

# What is wrong with the virtual functions of the class `class_name` in a text: their names are exactly `expected`, and none has a path in its
# signature. Empty when nothing. The body of a class here has no brace of its own.
function(a0_virtual_problems text class_name expected out)
    a0_code_of("${text}" code)
    set(problems "")
    if(NOT "${code}" MATCHES "class ${class_name} [{]([^}]*)[}]")
        set(${out} "the class ${class_name} is not there" PARENT_SCOPE)
        return()
    endif()
    set(body "${CMAKE_MATCH_1}")
    string(REGEX MATCHALL "virtual[^;]*" declarations "${body}")
    set(names "")
    foreach(declaration IN LISTS declarations)
        if("${declaration}" MATCHES "~")
            continue()
        endif()
        if(NOT "${declaration}" MATCHES "([A-Za-z0-9_]+)[ \t]*[(]")
            list(APPEND problems "a virtual function without a name")
            continue()
        endif()
        set(function_name "${CMAKE_MATCH_1}")
        list(APPEND names "${function_name}")
        if("${declaration}" MATCHES "path")
            list(APPEND problems "${function_name} has a path in its signature")
        endif()
    endforeach()
    set(wanted ${expected})
    list(SORT names)
    list(SORT wanted)
    if(NOT "${names}" STREQUAL "${wanted}")
        list(APPEND problems "the virtual functions of ${class_name} are ${names}, not ${wanted}")
    endif()
    set(${out} "${problems}" PARENT_SCOPE)
endfunction()

function(a0_confirm_sink_problems text out)
    a0_virtual_problems("${text}" RecalibrationConfirmSink "ReadActiveRevision;PublishMark;PublishProfile;PublishRevision;WriteConfirmationRecord" problems)
    a0_code_of("${text}" code)
    if(NOT "${code}" MATCHES "PublishMark[(]std::string_view name,const std::vector<std::uint8_t>& bytes[)]=0")
        list(APPEND problems "PublishMark does not take a name and bytes")
    endif()
    set(${out} "${problems}" PARENT_SCOPE)
endfunction()

# What is wrong with the functions that decide a confirmation, and with the one that places the mark. Empty when nothing.
function(a0_confirm_problems core_text mark_text reader_text window_text out)
    a0_code_of("${core_text}" core_code)
    a0_code_of("${mark_text}" mark_code)
    a0_code_of("${reader_text}" reader_code)
    a0_code_of("${window_text}" window_code)
    set(problems "")
    string(REGEX MATCHALL "RecalibrationConfirmResult[ \t]+Run[A-Za-z0-9_]*[(]" runners "${core_code}")
    list(LENGTH runners runner_count)
    if(NOT runner_count EQUAL 1 OR NOT "${runners}" MATCHES "RunRecalibrationConfirmCore[(]")
        list(APPEND problems "the core does not have RunRecalibrationConfirmCore as its one function (${runners})")
    endif()
    if(NOT "${window_code}" MATCHES "RunRecalibrationConfirmCore[(]outcome,hash,options,RecalibrationMarkWrite::keep,sink[)]")
        list(APPEND problems "the window's ConfirmRecalibration does not call RunRecalibrationConfirmCore with a sink")
    endif()
    string(REGEX MATCHALL "sink[.]PublishMark[(]" placed "${core_code}")
    list(LENGTH placed placed_count)
    if(NOT placed_count EQUAL 1)
        list(APPEND problems "the core places the mark ${placed_count} times, not once")
    endif()
    if("${mark_code}" MATCHES "PublishMark")
        list(APPEND problems "the mark header places a mark")
    endif()
    if("${reader_code}" MATCHES "PublishMark")
        list(APPEND problems "the reader places a mark")
    endif()
    string(REGEX MATCHALL "ifstream" core_reads "${core_code}")
    string(REGEX MATCHALL "ifstream" mark_reads "${mark_code}")
    string(REGEX MATCHALL "ifstream" reader_reads "${reader_code}")
    list(LENGTH core_reads core_read_count)
    list(LENGTH mark_reads mark_read_count)
    list(LENGTH reader_reads reader_read_count)
    if(NOT core_read_count EQUAL 0 OR NOT mark_read_count EQUAL 0)
        list(APPEND problems "the core or the mark header reads a file (${core_read_count}, ${mark_read_count})")
    endif()
    if(NOT reader_read_count EQUAL 1)
        list(APPEND problems "the reader has ${reader_read_count} std::ifstream, not the one read of ReadSmallFile")
    endif()
    # The confirmation core holds no path: where a write goes is the sink's.
    if("${core_code}" MATCHES "filesystem|fs::|[^A-Za-z0-9_]path[^A-Za-z0-9_]")
        list(APPEND problems "the core has a path in its code")
    endif()
    # The five states and their spellings are in one place.
    foreach(word notCalibrated checked unchecked lineNotMet unknown not_calibrated line_not_met)
        if(NOT "${mark_code}" MATCHES "${word}")
            list(APPEND problems "the mark header does not say ${word}")
        endif()
    endforeach()
    foreach(word "a0.pair-recalibration-mark.v1" "wpd-recalibration-marks" "profileSha256" "unverifiedKind")
        if(NOT "${mark_code}" MATCHES "${word}")
            list(APPEND problems "the mark header does not have ${word}")
        endif()
    endforeach()
    set(${out} "${problems}" PARENT_SCOPE)
endfunction()

set(failures "")
foreach(path "${core_header}" "${mark_header}" "${reader_header}" "${window_header}")
    if(NOT EXISTS "${SOURCE_ROOT}/${path}")
        list(APPEND failures "${path} is not there")
    endif()
endforeach()
if(failures)
    message(FATAL_ERROR "recalibration confirm core source check:\n  ${failures}")
endif()
file(READ "${SOURCE_ROOT}/${core_header}" core_text)
file(READ "${SOURCE_ROOT}/${mark_header}" mark_text)
file(READ "${SOURCE_ROOT}/${reader_header}" reader_text)
file(READ "${SOURCE_ROOT}/${window_header}" window_text)

# 1 to 4
a0_file_problems("${core_text}" core_found)
if(NOT "${core_found}" STREQUAL "")
    list(APPEND failures "the core: ${core_found}")
endif()
a0_file_problems("${mark_text}" mark_found)
if(NOT "${mark_found}" STREQUAL "")
    list(APPEND failures "the mark header: ${mark_found}")
endif()
a0_file_problems("${reader_text}" reader_found)
if(NOT "${reader_found}" STREQUAL "")
    list(APPEND failures "the reader: ${reader_found}")
endif()
# 5
a0_confirm_sink_problems("${core_text}" sink_found)
if(NOT "${sink_found}" STREQUAL "")
    list(APPEND failures "the sink: ${sink_found}")
endif()
a0_virtual_problems("${reader_text}" RecalibrationMarkSource "ReadRevisionChain;ReadMarkText;FindEarlierConfirmation" source_found)
if(NOT "${source_found}" STREQUAL "")
    list(APPEND failures "the source of the reader: ${source_found}")
endif()
# 6 and 7
a0_confirm_problems("${core_text}" "${mark_text}" "${reader_text}" "${window_text}" confirm_found)
if(NOT "${confirm_found}" STREQUAL "")
    list(APPEND failures "the confirmation: ${confirm_found}")
endif()

# 8. The checks are not blind. (A text goes through a function, never through a foreach: a text holds semicolons, which a foreach would split.)
function(a0_blind_problems text label out)
    set(missed "")
    foreach(injected
        "\nvoid injected(){CreateFileW(0)@SC@}\n"
        "\nvoid injected(){MoveFileExW(0,0,0)@SC@}\n"
        "\nvoid injected(){std::ofstream out(path)@SC@}\n"
        "\nvoid injected(){fs::copy_file(a,b)@SC@}\n"
        "\nvoid injected(){std::filesystem::create_directories(p)@SC@}\n"
        "\nvoid injected(){fs::remove(p)@SC@}\n"
        "\nvoid injected(){std::rename(a,b)@SC@}\n"
        "\nvoid injected(){_wfopen(a,b)@SC@}\n"
        "\nvoid injected(){SHGetKnownFolderPath(0,0,0,0)@SC@}\n"
        "\nvoid injected(){WpdPhase0Folder()@SC@}\n"
        "\nvoid injected(){_wgetenv(L\"LOCALAPPDATA\")@SC@}\n"
        "\n#ifdef A0_INJECTED\n#endif\n"
        "\n#include \"a0/phase0/experimental/seam_crops_export.hpp\"\n"
        "\n#include \"a0/phase0/experimental/recalibration_job.hpp\"\n"
        "\n#include \"a0/phase0/experimental/wpd_agent_paths.hpp\"\n")
        string(REPLACE "@SC@" ";" injected_text "${injected}")
        a0_file_problems("${text}${injected_text}" blind_found)
        if("${blind_found}" STREQUAL "")
            list(APPEND missed "${label}: the file check does not see ${injected}")
        endif()
    endforeach()
    a0_file_problems("${text}\n// CreateFileW(0) and std::ofstream and #ifdef and SHGetKnownFolderPath are named in this comment\n" quiet_found)
    if(NOT "${quiet_found}" STREQUAL "")
        list(APPEND missed "${label}: the file check reports a comment: ${quiet_found}")
    endif()
    set(${out} "${missed}" PARENT_SCOPE)
endfunction()
a0_blind_problems("${core_text}" "the core" blind_core)
a0_blind_problems("${mark_text}" "the mark header" blind_mark)
a0_blind_problems("${reader_text}" "the reader" blind_reader)
list(APPEND failures ${blind_core} ${blind_mark} ${blind_reader})

string(REPLACE "virtual bool WriteConfirmationRecord(const std::vector<std::uint8_t>& bytes)=0;"
    "virtual bool WriteConfirmationRecord(const std::vector<std::uint8_t>& bytes)=0;\n    virtual void Extra()=0;" with_extra "${core_text}")
a0_confirm_sink_problems("${with_extra}" extra_found)
if("${extra_found}" STREQUAL "")
    list(APPEND failures "the sink check does not see a sixth virtual function")
endif()
string(REPLACE "virtual bool WriteConfirmationRecord(const std::vector<std::uint8_t>& bytes)=0;"
    "virtual bool WriteConfirmationRecord(const std::vector<std::uint8_t>& bytes)=0;\n    virtual void PublishMarkTo(const std::filesystem::path& file,const std::vector<std::uint8_t>& bytes)=0;" with_path "${core_text}")
a0_confirm_sink_problems("${with_path}" path_found)
if("${path_found}" STREQUAL "")
    list(APPEND failures "the sink check does not see a function that takes a path to write to")
endif()
string(REPLACE "PublishMark(std::string_view name,const std::vector<std::uint8_t>& bytes)=0"
    "PublishMark(const std::filesystem::path& name,const std::vector<std::uint8_t>& bytes)=0" with_path_name "${core_text}")
a0_confirm_sink_problems("${with_path_name}" path_name_found)
if("${path_name_found}" STREQUAL "")
    list(APPEND failures "the sink check does not see a PublishMark that takes a path")
endif()
string(REPLACE "virtual std::optional<bool> FindEarlierConfirmation(std::string_view revision_sha256)=0;"
    "virtual std::optional<bool> FindEarlierConfirmation(std::string_view revision_sha256)=0;\n    virtual void Extra(const std::filesystem::path& file)=0;" reader_extra "${reader_text}")
a0_virtual_problems("${reader_extra}" RecalibrationMarkSource "ReadRevisionChain;ReadMarkText;FindEarlierConfirmation" reader_extra_found)
if("${reader_extra_found}" STREQUAL "")
    list(APPEND failures "the source check does not see a fourth virtual function")
endif()

string(REPLACE "RecalibrationConfirmResult RunRecalibrationConfirmCore(" "RecalibrationConfirmResult RunRecalibrationConfirm(" renamed_core "${core_text}")
a0_confirm_problems("${renamed_core}" "${mark_text}" "${reader_text}" "${window_text}" renamed_found)
if("${renamed_found}" STREQUAL "")
    list(APPEND failures "the confirmation check does not see a core without RunRecalibrationConfirmCore")
endif()
a0_confirm_problems("${core_text}\nvoid injected(){sink.PublishMark(a,b);}\n" "${mark_text}" "${reader_text}" "${window_text}" second_mark_found)
if("${second_mark_found}" STREQUAL "")
    list(APPEND failures "the confirmation check does not see a second place where the core places the mark")
endif()
a0_confirm_problems("${core_text}" "${mark_text}" "${reader_text}\nvoid injected(){source.PublishMark(a,b);}\n" "${window_text}" reader_mark_found)
if("${reader_mark_found}" STREQUAL "")
    list(APPEND failures "the confirmation check does not see a reader that places a mark")
endif()
a0_confirm_problems("${core_text}\nvoid injected(){std::ifstream in(x);}\n" "${mark_text}" "${reader_text}" "${window_text}" core_read_found)
if("${core_read_found}" STREQUAL "")
    list(APPEND failures "the confirmation check does not see a core that reads a file")
endif()
a0_confirm_problems("${core_text}\nvoid injected(const std::filesystem::path& p){}\n" "${mark_text}" "${reader_text}" "${window_text}" core_path_found)
if("${core_path_found}" STREQUAL "")
    list(APPEND failures "the confirmation check does not see a path in the core")
endif()
string(REPLACE "RecalibrationMarkWrite::keep,sink" "RecalibrationMarkWrite::skip,sink" window_skip "${window_text}")
a0_confirm_problems("${core_text}" "${mark_text}" "${reader_text}" "${window_skip}" window_skip_found)
if("${window_skip_found}" STREQUAL "")
    list(APPEND failures "the confirmation check does not see a window that no longer calls the core with the mark kept")
endif()

if(failures)
    string(REPLACE ";" "\n  " failure_text "${failures}")
    message(FATAL_ERROR "recalibration confirm core source check failed:\n  ${failure_text}")
endif()
message(STATUS "recalibration confirm core source check: ok")
