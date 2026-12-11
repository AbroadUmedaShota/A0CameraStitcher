# The job core of the recalibration (recalibration_job_core.hpp) and the seam crop encoder that it uses (seam_crops_encode.hpp) are written to be
# read by more than the development window: the camera program runs the same job. So neither file may make a file, and the one object through
# which the job keeps anything is the record sink. Reads the sources and runs nothing.
#   1. Neither file has a word of the family that makes, writes, copies, moves or removes a file or a folder (CreateFile, MoveFile, WriteFile, the C runtime's open
#      and rename functions, ofstream, the filesystem functions that copy, create, rename, remove or change a file), with the // comments taken out.
#      The one read of a file (std::ifstream in ReadPlainFile of the core) is counted: it is there once, and not in the encoder.
#   2. Neither file has a preprocessor conditional of any kind.
#   3. Neither file includes the window's side: the writer of the seam crops, the window's recalibration header, the development window, the
#      SDK transport, the development tool of a condition or the made-up pair of the tests.
#   4. The record sink has exactly five virtual functions (CreateStaging, WriteRecord, SampleOriginals, SampleReviewFolder, Log). WriteRecord
#      takes a name and bytes. Only SampleOriginals (the two files to copy from) and SampleReviewFolder (the answer) have a path in their
#      signature: no function that takes a path to write to.
#   5. The core has one job function, RunRecalibrationJobCore, and the window's RunRecalibrationJob calls it.
#   6. The checks are not blind: each fails on the core's text with a word of the family, an ofstream, a filesystem call, an #ifdef, a second
#      sink function, a sink function that takes a path to write to or a WriteRecord that takes a path added, and stays quiet on a comment that
#      names a word of the family.
# -DSOURCE_ROOT=<the repository>
cmake_minimum_required(VERSION 3.24)
if(NOT DEFINED SOURCE_ROOT OR NOT IS_DIRECTORY "${SOURCE_ROOT}/src")
    message(FATAL_ERROR "recalibration job core source check: SOURCE_ROOT is not given")
endif()

set(core_header "src/phase0/include/a0/phase0/experimental/recalibration_job_core.hpp")
set(encode_header "src/phase0/include/a0/phase0/experimental/seam_crops_encode.hpp")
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
set(conditional_pattern "(^|\n)[ \t]*#[ \t]*(if|ifdef|ifndef|elif|elifdef|elifndef)([^A-Za-z0-9_]|$)")
set(forbidden_includes
    "/recalibration_job[.]hpp\"" "/seam_crops_export[.]hpp\"" "/experimental/wpd_" "/phase0/phase0[.]hpp\"" "/wpd_transport[.]hpp\""
    "/fixed_composite_tool" "/pair_review_synthetic[.]hpp\"" "/live_registration_estimate[.]hpp\"" "/live_frame_record[.]hpp\"")

# The text without its // comments (a comment runs to the end of its line).
function(a0_code_of text out)
    string(REGEX REPLACE "//[^\n]*" "" code "${text}")
    set(${out} "${code}" PARENT_SCOPE)
endfunction()

# What is wrong in a text: a word of the family, a conditional, an include that is not allowed. Empty when nothing.
function(a0_file_problems text out)
    a0_code_of("${text}" code)
    set(found "")
    foreach(pattern IN LISTS family_patterns)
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

# What is wrong with the sink class of a text. Empty when nothing.
function(a0_sink_problems text out)
    a0_code_of("${text}" code)
    set(problems "")
    if(NOT "${code}" MATCHES "class RecalibrationRecordSink [{]([^}]*)[}]")
        set(${out} "the class RecalibrationRecordSink is not there" PARENT_SCOPE)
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
        if("${declaration}" MATCHES "path" AND NOT "${function_name}" STREQUAL "SampleOriginals" AND NOT "${function_name}" STREQUAL "SampleReviewFolder")
            list(APPEND problems "${function_name} has a path in its signature")
        endif()
    endforeach()
    set(expected CreateStaging WriteRecord SampleOriginals SampleReviewFolder Log)
    list(SORT names)
    list(SORT expected)
    if(NOT "${names}" STREQUAL "${expected}")
        list(APPEND problems "the virtual functions are ${names}, not ${expected}")
    endif()
    if(NOT "${body}" MATCHES "WriteRecord[(]std::string_view name,const std::vector<std::uint8_t>& bytes[)]")
        list(APPEND problems "WriteRecord does not take a name and bytes")
    endif()
    set(${out} "${problems}" PARENT_SCOPE)
endfunction()

# What is wrong with the job functions of a text (the core's) and of the window's header. Empty when nothing.
function(a0_job_problems core_text window_text out)
    a0_code_of("${core_text}" core_code)
    a0_code_of("${window_text}" window_code)
    set(problems "")
    string(REGEX MATCHALL "RecalibrationJobOutcome[ \t]+Run[A-Za-z0-9_]*[(]" runners "${core_code}")
    list(LENGTH runners runner_count)
    if(NOT runner_count EQUAL 1 OR NOT "${runners}" MATCHES "RunRecalibrationJobCore[(]")
        list(APPEND problems "the core does not have RunRecalibrationJobCore as its one job function (${runners})")
    endif()
    if(NOT "${window_code}" MATCHES "RunRecalibrationJobCore[(]request,sink[)]")
        list(APPEND problems "the window's RunRecalibrationJob does not call RunRecalibrationJobCore with a sink")
    endif()
    string(REGEX MATCHALL "ifstream" reads "${core_code}")
    list(LENGTH reads read_count)
    if(NOT read_count EQUAL 1)
        list(APPEND problems "the core has ${read_count} std::ifstream, not the one read of ReadPlainFile")
    endif()
    set(${out} "${problems}" PARENT_SCOPE)
endfunction()

set(failures "")
foreach(path "${core_header}" "${encode_header}" "${window_header}")
    if(NOT EXISTS "${SOURCE_ROOT}/${path}")
        list(APPEND failures "${path} is not there")
    endif()
endforeach()
if(failures)
    message(FATAL_ERROR "recalibration job core source check:\n  ${failures}")
endif()
file(READ "${SOURCE_ROOT}/${core_header}" core_text)
file(READ "${SOURCE_ROOT}/${encode_header}" encode_text)
file(READ "${SOURCE_ROOT}/${window_header}" window_text)

# 1 to 3
a0_file_problems("${core_text}" core_found)
if(NOT "${core_found}" STREQUAL "")
    list(APPEND failures "the core: ${core_found}")
endif()
a0_file_problems("${encode_text}" encode_found)
if(NOT "${encode_found}" STREQUAL "")
    list(APPEND failures "the encoder: ${encode_found}")
endif()
a0_code_of("${encode_text}" encode_code)
if("${encode_code}" MATCHES "ifstream")
    list(APPEND failures "the encoder reads a file")
endif()
# 4
a0_sink_problems("${core_text}" sink_found)
if(NOT "${sink_found}" STREQUAL "")
    list(APPEND failures "the sink: ${sink_found}")
endif()
# 5 and the count of reads
a0_job_problems("${core_text}" "${window_text}" job_found)
if(NOT "${job_found}" STREQUAL "")
    list(APPEND failures "the job: ${job_found}")
endif()

# 6. The checks are not blind.
foreach(injected
    "\nvoid injected(){CreateFileW(0)@SC@}\n"
    "\nvoid injected(){MoveFileExW(0,0,0)@SC@}\n"
    "\nvoid injected(){std::ofstream out(path)@SC@}\n"
    "\nvoid injected(){fs::copy_file(a,b)@SC@}\n"
    "\nvoid injected(){std::filesystem::create_directories(p)@SC@}\n"
    "\nvoid injected(){fs::remove(p)@SC@}\n"
    "\nvoid injected(){std::rename(a,b)@SC@}\n"
    "\nvoid injected(){_wfopen(a,b)@SC@}\n"
    "\n#ifdef A0_INJECTED\n#endif\n"
    "\n#include \"a0/phase0/experimental/seam_crops_export.hpp\"\n"
    "\n#include \"a0/phase0/experimental/recalibration_job.hpp\"\n")
    string(REPLACE "@SC@" ";" injected_text "${injected}")
    a0_file_problems("${core_text}${injected_text}" blind_found)
    if("${blind_found}" STREQUAL "")
        list(APPEND failures "the file check does not see: ${injected}")
    endif()
endforeach()
a0_file_problems("${core_text}\n// CreateFileW(0) and std::ofstream and #ifdef are named in this comment\n" quiet_found)
if(NOT "${quiet_found}" STREQUAL "")
    list(APPEND failures "the file check reports a comment: ${quiet_found}")
endif()

string(REPLACE "virtual void Log(std::string line)=0;"
    "virtual void Log(std::string line)=0;\n    virtual void Extra()=0;" with_extra "${core_text}")
a0_sink_problems("${with_extra}" extra_found)
if("${extra_found}" STREQUAL "")
    list(APPEND failures "the sink check does not see a sixth virtual function")
endif()
string(REPLACE "virtual void Log(std::string line)=0;"
    "virtual void Log(std::string line)=0;\n    virtual void WriteRecordTo(const std::filesystem::path& file,const std::vector<std::uint8_t>& bytes)=0;" with_path "${core_text}")
a0_sink_problems("${with_path}" path_found)
if("${path_found}" STREQUAL "")
    list(APPEND failures "the sink check does not see a function that takes a path to write to")
endif()
string(REPLACE "WriteRecord(std::string_view name,const std::vector<std::uint8_t>& bytes)"
    "WriteRecord(const std::filesystem::path& name,const std::vector<std::uint8_t>& bytes)" with_path_name "${core_text}")
a0_sink_problems("${with_path_name}" path_name_found)
if("${path_name_found}" STREQUAL "")
    list(APPEND failures "the sink check does not see a WriteRecord that takes a path")
endif()
string(REPLACE "RecalibrationJobOutcome RunRecalibrationJobCore(" "RecalibrationJobOutcome RunRecalibrationJob(" renamed_core "${core_text}")
a0_job_problems("${renamed_core}" "${window_text}" renamed_found)
if("${renamed_found}" STREQUAL "")
    list(APPEND failures "the job check does not see a core without RunRecalibrationJobCore")
endif()

if(failures)
    string(REPLACE ";" "\n  " failure_text "${failures}")
    message(FATAL_ERROR "recalibration job core source check failed:\n  ${failure_text}")
endif()
message(STATUS "recalibration job core source check: ok")
