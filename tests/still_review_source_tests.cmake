# The split of the still review writer out of the offline stitcher, read from the sources (runs nothing):
#   1. review_io (src/m2/review_io.{hpp,cpp}) has no word that creates a folder, and its file deletions are inside the named functions
#      only (WriteBytesToNewFile, FlushGeneratedPartial, LockedReadFile::RenameToWithoutReplace, the NewJpegStream constructor and
#      RemoveReportlessReviewComposite), with at least one there.
#   2. The writer's unit (still_review.cpp, the three files it includes and its two private headers) has no word that writes a file or
#      creates a folder: it writes through review_io and reserves its folder through still_review_folder_reserve.hpp, whose four
#      functions it calls once each.
#   3. The words that create a folder are in still_review_folder_reserve.cpp only, 4 of them (the two reservations of the writer as they
#      were). Both reservation variants define the four functions and the shared header declares them.
#      The variant for existing directories has no direct write or folder creation.
#   4. None of review_io, the writer, the reservation or the hook setters has #if, LoadLibrary, GetProcAddress or a BCrypt call.
#   5. offline_stitcher.cpp has no #if, no A0_ENABLE_UNCALIBRATED_REVIEW and no definition of a tool that moved to review_io.
#   6. The setters of the writer's own hooks are defined in tests/still_review_test_hooks.cpp, once each, and in no source of src/m2.
#   7. The checks are not blind: each one fails on a copy with one line added, and all pass on the copies left as they are.
# -DSOURCE_ROOT=<the repository>
if(NOT DEFINED SOURCE_ROOT OR NOT IS_DIRECTORY "${SOURCE_ROOT}/src/m2")
    message(FATAL_ERROR "still review source check: SOURCE_ROOT is not given")
endif()

set(a0_files
    review_io_hpp=src/m2/review_io.hpp
    review_io_cpp=src/m2/review_io.cpp
    writer_cpp=src/m2/still_review.cpp
    writer_impl=src/m2/uncalibrated_review_impl.hpp
    writer_session=src/m2/review_session_impl.hpp
    writer_report=src/m2/still_review_report_impl.hpp
    writer_hooks=src/m2/still_review_hooks.hpp
    reserve_hpp=src/m2/still_review_folder_reserve.hpp
    reserve_cpp=src/m2/still_review_folder_reserve.cpp
    existing_cpp=src/m2/still_review_folder_existing.cpp
    setters=tests/still_review_test_hooks.cpp
    offline=src/m2/offline_stitcher.cpp)
foreach(a0_entry IN LISTS a0_files)
    string(REPLACE "=" ";" a0_pair "${a0_entry}")
    list(GET a0_pair 0 a0_key)
    list(GET a0_pair 1 a0_path)
    if(NOT EXISTS "${SOURCE_ROOT}/${a0_path}")
        message(FATAL_ERROR "still review source check: ${a0_path} is missing")
    endif()
    file(READ "${SOURCE_ROOT}/${a0_path}" a0_text)
    string(REPLACE "\r\n" "\n" a0_text "${a0_text}")
    set("orig_${a0_key}" "${a0_text}")
    list(APPEND a0_keys ${a0_key})
endforeach()

set(a0_writer_keys writer_cpp writer_impl writer_session writer_report writer_hooks reserve_hpp)
set(a0_folder_words "create_director|CreateDirectory")
set(a0_write_words "ofstream|fopen|_wfopen|CreateFileW|CreateFile2|MoveFileEx|MoveFileW|ReplaceFile|CopyFile|CreateDirectory|create_director|fs::rename|filesystem::rename|fs::remove|filesystem::remove|remove_all|DeleteFile|RemoveDirectory|WriteFile|SetFileInformationByHandle")
set(a0_delete_words "fs::remove|filesystem::remove|remove_all|DeleteFile|RemoveDirectory")
set(a0_reserve_functions ValidateReviewDirectoryBeforeRead ReserveNewReviewDirectory ReserveSessionParentDirectories ReserveNewSessionDirectory)
set(a0_setters SetAfterReviewJpegTestHook SetBeforeReviewReturnTestHook SetReviewDeadlineExpiresAtCheckTestHook SetBeforeReviewJpegRasterTestHook)
set(a0_moved_definitions "class LockedReadFile" "class V2PathPins" "class NewJpegStream" "class ComApartment" "struct JpegSnapshot"
    "struct EncodedJpegIdentity" "struct JpegDimensions" "void InvokeTestHook(" "bool SameFileIdentity(" "void CheckHresult("
    "ComPtr<IWICImagingFactory> CreateFactory(" "ComPtr<IWICBitmapFrameDecode> OpenJpegFrame(" "Image DecodeJpegSnapshot("
    "JpegDimensions ValidateJpegDimensions(" "JpegSnapshot ReadJpegSnapshot(" "JpegSnapshot ReadJpegSnapshotStructureOnly("
    "void ValidateSnapshotHash(" "void WriteBytesToNewFile(" "std::string ToLowerHex(" "void ValidateCanonicalPath("
    "void FlushGeneratedPartial(" "std::filesystem::path NormalizedAbsolute(" "template <typename T>\nstruct ComReleaser")
# The definitions in review_io.cpp inside which a file deletion is allowed.
set(a0_delete_allowed "void WriteBytesToNewFile(" "void FlushGeneratedPartial(" "void LockedReadFile::RenameToWithoutReplace("
    "NewJpegStream::NewJpegStream(" "ReportlessCompositeRemoval RemoveReportlessReviewComposite(")

function(a0_count text regex out)
    string(REGEX MATCHALL "${regex}" a0_matches "${text}")
    list(LENGTH a0_matches a0_n)
    set(${out} ${a0_n} PARENT_SCOPE)
endfunction()

function(a0_count_literal text literal out)
    set(a0_n 0)
    set(a0_rest "${text}")
    string(LENGTH "${literal}" a0_length)
    while(1)
        string(FIND "${a0_rest}" "${literal}" a0_at)
        if(a0_at EQUAL -1)
            break()
        endif()
        math(EXPR a0_n "${a0_n} + 1")
        math(EXPR a0_after "${a0_at} + ${a0_length}")
        string(SUBSTRING "${a0_rest}" ${a0_after} -1 a0_rest)
    endwhile()
    set(${out} ${a0_n} PARENT_SCOPE)
endfunction()

# Every check on the texts held in <prefix>_<key>; the number of failures goes to <out>, the messages to <out>_messages.
function(a0_check prefix out)
    set(a0_failures 0)
    set(a0_messages "")
    macro(a0_fail message)
        math(EXPR a0_failures "${a0_failures} + 1")
        string(APPEND a0_messages "  ${message}\n")
    endmacro()
    # 1. review_io: no folder creation; deletions only inside the named functions.
    foreach(a0_key review_io_hpp review_io_cpp)
        a0_count("${${prefix}_${a0_key}}" "${a0_folder_words}" a0_n)
        if(NOT a0_n EQUAL 0)
            a0_fail("${a0_key}: ${a0_n} word(s) that create a folder")
        endif()
    endforeach()
    a0_count("${${prefix}_review_io_hpp}" "${a0_delete_words}" a0_n)
    if(NOT a0_n EQUAL 0)
        a0_fail("review_io_hpp: ${a0_n} file deletion(s)")
    endif()
    set(a0_rest "${${prefix}_review_io_cpp}")
    set(a0_inside 0)
    foreach(a0_header IN LISTS a0_delete_allowed)
        string(FIND "${a0_rest}" "${a0_header}" a0_begin)
        if(a0_begin EQUAL -1)
            a0_fail("review_io_cpp: the definition '${a0_header}' is missing")
            continue()
        endif()
        string(SUBSTRING "${a0_rest}" ${a0_begin} -1 a0_tail)
        string(FIND "${a0_tail}" "\n}\n" a0_end)
        if(a0_end EQUAL -1)
            a0_fail("review_io_cpp: the end of '${a0_header}' is not found")
            continue()
        endif()
        math(EXPR a0_end "${a0_end} + 3")
        string(SUBSTRING "${a0_tail}" 0 ${a0_end} a0_body)
        a0_count("${a0_body}" "${a0_delete_words}" a0_n)
        math(EXPR a0_inside "${a0_inside} + ${a0_n}")
        string(SUBSTRING "${a0_rest}" 0 ${a0_begin} a0_before)
        string(SUBSTRING "${a0_tail}" ${a0_end} -1 a0_after)
        set(a0_rest "${a0_before}${a0_after}")
    endforeach()
    a0_count("${a0_rest}" "${a0_delete_words}" a0_n)
    if(NOT a0_n EQUAL 0)
        a0_fail("review_io_cpp: ${a0_n} file deletion(s) outside the named functions")
    endif()
    if(a0_inside EQUAL 0)
        a0_fail("review_io_cpp: no file deletion inside the named functions (the check would read nothing)")
    endif()
    # 2. The writer's unit: no direct writes or folder creation; every reservation function is called once.
    foreach(a0_key IN LISTS a0_writer_keys)
        a0_count("${${prefix}_${a0_key}}" "${a0_write_words}" a0_n)
        if(NOT a0_n EQUAL 0)
            a0_fail("${a0_key}: ${a0_n} word(s) that write a file or create a folder")
        endif()
    endforeach()
    foreach(a0_function IN LISTS a0_reserve_functions)
        set(a0_calls 0)
        foreach(a0_key writer_impl writer_session)
            a0_count_literal("${${prefix}_${a0_key}}" "${a0_function}(job,pins);" a0_n)
            math(EXPR a0_calls "${a0_calls} + ${a0_n}")
        endforeach()
        if(NOT a0_calls EQUAL 1)
            a0_fail("the writer calls ${a0_function} ${a0_calls} time(s), not once")
        endif()
        foreach(a0_key IN LISTS a0_writer_keys ITEMS review_io_cpp)
            a0_count_literal("${${prefix}_${a0_key}}" "void ${a0_function}(const std::filesystem::path& job, review_io::V2PathPins& pins){" a0_n)
            if(NOT a0_n EQUAL 0)
                a0_fail("${a0_key}: defines ${a0_function}")
            endif()
        endforeach()
        # 3. Each reservation variant defines the linker seam; their common header declares it.
        a0_count_literal("${${prefix}_reserve_cpp}" "void ${a0_function}(const std::filesystem::path& job, review_io::V2PathPins& pins){" a0_n)
        if(NOT a0_n EQUAL 1)
            a0_fail("reserve_cpp: ${a0_function} is defined ${a0_n} time(s), not once")
        endif()
        a0_count_literal("${${prefix}_existing_cpp}" "void ${a0_function}(" a0_n)
        if(NOT a0_n EQUAL 1)
            a0_fail("existing_cpp: ${a0_function} is defined ${a0_n} time(s), not once")
        endif()
        a0_count_literal("${${prefix}_reserve_hpp}" "void ${a0_function}(const std::filesystem::path& job, review_io::V2PathPins& pins);" a0_n)
        if(NOT a0_n EQUAL 1)
            a0_fail("reserve_hpp: ${a0_function} is declared ${a0_n} time(s), not once")
        endif()
    endforeach()
    a0_count("${${prefix}_reserve_cpp}" "${a0_folder_words}" a0_n)
    if(NOT a0_n EQUAL 4)
        a0_fail("reserve_cpp: ${a0_n} word(s) that create a folder, not 4")
    endif()
    a0_count("${${prefix}_existing_cpp}" "${a0_write_words}" a0_n)
    if(NOT a0_n EQUAL 0)
        a0_fail("existing_cpp: ${a0_n} word(s) that write a file or create a folder")
    endif()
    # 4. No #if, no provider loading, no SHA-256 of their own.
    foreach(a0_key review_io_hpp review_io_cpp ${a0_writer_keys} reserve_cpp existing_cpp setters)
        a0_count("${${prefix}_${a0_key}}" "#[ \t]*if|LoadLibrary|GetProcAddress|BCrypt" a0_n)
        if(NOT a0_n EQUAL 0)
            a0_fail("${a0_key}: ${a0_n} #if, LoadLibrary, GetProcAddress or BCrypt")
        endif()
    endforeach()
    # 5. The offline stitcher.
    a0_count("${${prefix}_offline}" "#[ \t]*if|A0_ENABLE_UNCALIBRATED_REVIEW" a0_n)
    if(NOT a0_n EQUAL 0)
        a0_fail("offline: ${a0_n} #if or A0_ENABLE_UNCALIBRATED_REVIEW")
    endif()
    foreach(a0_definition IN LISTS a0_moved_definitions)
        a0_count_literal("${${prefix}_offline}" "${a0_definition}" a0_n)
        if(NOT a0_n EQUAL 0)
            a0_fail("offline: '${a0_definition}' is still defined")
        endif()
    endforeach()
    # 6. The setters of the writer's own hooks.
    foreach(a0_setter IN LISTS a0_setters)
        a0_count_literal("${${prefix}_setters}" "void ${a0_setter}(" a0_n)
        if(NOT a0_n EQUAL 1)
            a0_fail("setters: ${a0_setter} is defined ${a0_n} time(s), not once")
        endif()
        foreach(a0_key review_io_cpp ${a0_writer_keys} reserve_cpp existing_cpp offline)
            a0_count_literal("${${prefix}_${a0_key}}" "void ${a0_setter}(" a0_n)
            if(NOT a0_n EQUAL 0)
                a0_fail("${a0_key}: defines ${a0_setter}")
            endif()
        endforeach()
    endforeach()
    set(${out} ${a0_failures} PARENT_SCOPE)
    set(${out}_messages "${a0_messages}" PARENT_SCOPE)
endfunction()

# The sources as they are.
a0_check(orig a0_result)
if(NOT a0_result EQUAL 0)
    message(FATAL_ERROR "still review source check: ${a0_result} failure(s)\n${a0_result_messages}")
endif()

# 7. Each check fails on a copy with one line added.
set(a0_faults
    "writer_cpp|std::filesystem::create_directory(job)@SC@"
    "writer_report|HANDLE h=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,0,nullptr)@SC@"
    "review_io_cpp|CreateDirectoryW(path.c_str(),nullptr)@SC@"
    "review_io_cpp|void Stray(const std::filesystem::path& p){std::error_code e@SC@std::filesystem::remove(p,e)@SC@}"
    "reserve_cpp|void Extra(const std::filesystem::path& job){std::filesystem::create_directory(job)@SC@}"
    "existing_cpp|void Extra(const std::filesystem::path& job){std::filesystem::create_directory(job)@SC@}"
    "writer_impl|void ReserveNewReviewDirectory(const std::filesystem::path& job, review_io::V2PathPins& pins){}"
    "writer_session|#if defined(A0_ENABLE_UNCALIBRATED_REVIEW)"
    "review_io_cpp|HMODULE m=LoadLibraryExW(L\"bcrypt.dll\",nullptr,0)@SC@"
    "writer_cpp|NTSTATUS s=BCryptHash(nullptr,nullptr,0,nullptr,0,nullptr,0)@SC@"
    "offline|class LockedReadFile final {}@SC@"
    "offline|#if defined(A0_ENABLE_UNCALIBRATED_REVIEW)"
    "writer_cpp|void SetAfterReviewJpegTestHook(void (*hook)()) noexcept {}"
    "setters|void SetReviewDeadlineExpiresAtCheckTestHook(unsigned) noexcept {}")
set(a0_fault_count 0)
foreach(a0_fault IN LISTS a0_faults)
    string(FIND "${a0_fault}" "|" a0_bar)
    string(SUBSTRING "${a0_fault}" 0 ${a0_bar} a0_key)
    math(EXPR a0_after "${a0_bar} + 1")
    string(SUBSTRING "${a0_fault}" ${a0_after} -1 a0_line)
    string(REPLACE "@SC@" ";" a0_line "${a0_line}")
    foreach(a0_copy_key IN LISTS a0_keys)
        set("copy_${a0_copy_key}" "${orig_${a0_copy_key}}")
    endforeach()
    set("copy_${a0_key}" "${orig_${a0_key}}\n${a0_line}\n")
    a0_check(copy a0_fault_result)
    if(a0_fault_result EQUAL 0)
        message(FATAL_ERROR "still review source check: blind to the line added to ${a0_key}: ${a0_line}")
    endif()
    math(EXPR a0_fault_count "${a0_fault_count} + 1")
endforeach()
foreach(a0_copy_key IN LISTS a0_keys)
    set("copy_${a0_copy_key}" "${orig_${a0_copy_key}}")
endforeach()
a0_check(copy a0_clean_result)
if(NOT a0_clean_result EQUAL 0)
    message(FATAL_ERROR "still review source check: the unchanged copies fail\n${a0_clean_result_messages}")
endif()
message(STATUS "still review source check: all checks pass, ${a0_fault_count} added lines are caught")
