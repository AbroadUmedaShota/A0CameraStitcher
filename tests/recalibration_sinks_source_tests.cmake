# Source checks of the entrance into the settings folder and of the camera agent's sinks of the recalibration. Reads files only; runs nothing.
#
#   1. The entrance (agent_settings.hpp, settings_root.cpp, settings_publish.cpp) and the sinks and the product's boundaries (the two
#      wpd_agent_*recalibration headers) carry no file function of the system, no file stream, no environment variable, no known folder
#      question and no #if.
#   2. The functions of the entrance that write take no path and no string: a root, a checked number or hash, and bytes.
#   3. The root of the settings folder is made in one place only (settings_root.cpp), and settings_root.cpp and settings_publish.cpp call
#      the store's guards and nothing else of the store's private names.
#   4. The number of places that write, move or make a folder in the store did not move with this entrance: the counts of the Agent source
#      check (tests/wpd_camera_agent_source_tests.cmake) still hold for the store's own sources.
#   Blindness: each check is run on a text with one change made on purpose and must see it.
#
# -DSOURCE_ROOT=<repo>
if(NOT DEFINED SOURCE_ROOT OR "${SOURCE_ROOT}" STREQUAL "")
    message(FATAL_ERROR "recalibration sinks source check: SOURCE_ROOT is not given")
endif()
file(TO_CMAKE_PATH "${SOURCE_ROOT}" root_path)

set(violations "")

function(a0_strip_comments text out)
    string(REGEX REPLACE "/[*]([^*]|[*]+[^*/])*[*]+/" "" text "${text}")
    string(REGEX REPLACE "//[^\n]*" "" text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

function(a0_read_source relative out)
    set(path "${root_path}/${relative}")
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "recalibration sinks source check: ${relative} does not exist")
    endif()
    file(READ "${path}" raw)
    string(REPLACE "\r\n" "\n" raw "${raw}")
    string(REPLACE ";" "@SC@" raw "${raw}")
    string(REPLACE "[" "@LB@" raw "${raw}")
    string(REPLACE "]" "@RB@" raw "${raw}")
    a0_strip_comments("${raw}" stripped)
    set(${out} "${stripped}" PARENT_SCOPE)
endfunction()

function(a0_count text regex out)
    string(REGEX MATCHALL "${regex}" found "${text}")
    list(LENGTH found count)
    set(${out} ${count} PARENT_SCOPE)
endfunction()

set(entrance_files
    src/phase0/include/a0/phase0/record_store/agent_settings.hpp
    src/phase0/record_store/settings_root.cpp
    src/phase0/record_store/settings_publish.cpp)
set(sink_files
    src/phase0/include/a0/phase0/experimental/wpd_agent_recalibration_sinks.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_product_recalibration.hpp)

# ---------------------------------------------------------------------------------------------------------------------------
# 1. Words that these files must not carry: label|regex|a text that carries it.
set(forbidden_label "")
set(forbidden_regex "")
set(forbidden_sample "")
macro(a0_forbid label regex sample)
    list(APPEND forbidden_label "${label}")
    list(APPEND forbidden_regex "${regex}")
    string(REPLACE ";" "@SC@" a0_escaped_sample "${sample}")
    list(APPEND forbidden_sample "${a0_escaped_sample}")
endmacro()
a0_forbid("CreateFile" "CreateFile" "void f(){CreateFileW(0);}")
a0_forbid("CreateDirectory" "CreateDirectory[AW]?[ \t\n]*[(]" "void f(){CreateDirectoryW(0);}")
a0_forbid("MoveFile" "MoveFile" "void f(){MoveFileExW(0);}")
a0_forbid("CopyFile" "CopyFile" "void f(){CopyFile2(0);}")
a0_forbid("ReplaceFile" "ReplaceFile" "void f(){ReplaceFileW(0);}")
a0_forbid("DeleteFile" "DeleteFile" "void f(){DeleteFileW(0);}")
a0_forbid("RemoveDirectory" "RemoveDirectory" "void f(){RemoveDirectoryW(0);}")
a0_forbid("WriteFile" "WriteFile" "void f(){WriteFileEx(0);}")
a0_forbid("ReadFile" "ReadFile" "void f(){ReadFile(0);}")
a0_forbid("FlushFileBuffers" "FlushFileBuffers" "void f(){FlushFileBuffers(0);}")
a0_forbid("SetEndOfFile" "SetEndOfFile" "void f(){SetEndOfFile(0);}")
a0_forbid("SetFileAttributes" "SetFileAttributes" "void f(){SetFileAttributesW(0);}")
a0_forbid("SetFileInformationByHandle" "SetFileInformationByHandle" "void f(){SetFileInformationByHandle(0);}")
a0_forbid("DeviceIoControl" "DeviceIoControl" "void f(){DeviceIoControl(0);}")
a0_forbid("fstream" "(^|[^A-Za-z0-9_])[io]?w?fstream" "std::ofstream out;")
a0_forbid("filebuf" "filebuf" "std::filebuf out;")
a0_forbid("fopen" "(^|[^A-Za-z0-9_])_?w?fopen(_s)?[ \t\n]*[(]" "void f(){fopen(0,0);}")
a0_forbid("_open" "(^|[^A-Za-z0-9_])_w?open[ \t\n]*[(]" "void f(){_open(0,0);}")
a0_forbid("create_director" "create_director" "void f(){fs::create_directories(a);}")
a0_forbid("copy_file" "copy_file" "void f(){fs::copy_file(a,b);}")
a0_forbid("fs::rename" "(fs|filesystem)[ \t\n]*::[ \t\n]*rename" "void f(){fs::rename(a,b);}")
a0_forbid("fs::remove" "(fs|filesystem)[ \t\n]*::[ \t\n]*remove" "void f(){fs::remove(a);}")
a0_forbid("last_write_time" "last_write_time" "void f(){fs::last_write_time(a);}")
a0_forbid("permissions" "permissions" "void f(){fs::permissions(a,b);}")
a0_forbid("getenv" "getenv|_dupenv|GetEnvironmentVariable|GetEnvironmentStrings|ExpandEnvironmentStrings|_wenviron|_environ" "void f(){getenv(0);}")
a0_forbid("LOCALAPPDATA" "LOCALAPPDATA" "const char* k=\"LOCALAPPDATA\";")
a0_forbid("SHGetKnownFolderPath" "SHGetKnownFolderPath" "void f(){SHGetKnownFolderPath(0);}")
a0_forbid("KnownFolderBase" "KnownFolderBase" "void f(){KnownFolderBase();}")
a0_forbid("#if" "(^|\n)[ \t]*#[ \t]*if" "\n#ifdef A\n")

# The sinks and the product's boundaries may name the known-folder functions of the Agent's own paths header (the condition's folder); the
# entrance may not. SHGetKnownFolderPath and KnownFolderBase are asked of the entrance only.
set(entrance_only_labels "SHGetKnownFolderPath" "KnownFolderBase")

function(a0_first_hit text label_list regex_list out)
    list(LENGTH label_list total)
    set(found "")
    math(EXPR last "${total}-1")
    foreach(index RANGE 0 ${last})
        list(GET label_list ${index} label)
        list(GET regex_list ${index} regex)
        if("${text}" MATCHES "${regex}")
            list(APPEND found "${label}")
        endif()
    endforeach()
    set(${out} "${found}" PARENT_SCOPE)
endfunction()

foreach(relative IN LISTS entrance_files sink_files)
    a0_read_source("${relative}" source)
    a0_first_hit("${source}" "${forbidden_label}" "${forbidden_regex}" hits)
    foreach(hit IN LISTS hits)
        list(FIND sink_files "${relative}" in_sinks)
        if(NOT in_sinks EQUAL -1 AND hit IN_LIST entrance_only_labels)
            continue()
        endif()
        list(APPEND violations "${relative} carries ${hit}")
    endforeach()
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# 2. The functions of the entrance that write: no path, no string among their arguments.
a0_read_source("src/phase0/include/a0/phase0/record_store/agent_settings.hpp" settings_header)
string(REGEX MATCHALL "Publish[A-Za-z]*Exclusive[ \t\n]*[(][^)]*[)]" publish_declarations "${settings_header}")
list(LENGTH publish_declarations publish_count)
if(NOT publish_count EQUAL 3)
    list(APPEND violations "agent_settings.hpp declares ${publish_count} functions that write, not 3")
endif()
foreach(declaration IN LISTS publish_declarations)
    string(REGEX REPLACE "^[^(]*[(]" "" arguments "${declaration}")
    if(arguments MATCHES "path|string|wstring|char[ \t]*[*]")
        list(APPEND violations "a function that writes takes a path or a string: ${declaration}")
    endif()
endforeach()
# Blindness.
string(REGEX MATCHALL "Publish[A-Za-z]*Exclusive[ \t\n]*[(][^)]*[)]" blind_declarations "void PublishThingExclusive(const std::filesystem::path& where, int x);")
list(GET blind_declarations 0 blind_declaration)
string(REGEX REPLACE "^[^(]*[(]" "" blind_arguments "${blind_declaration}")
if(NOT blind_arguments MATCHES "path|string|wstring|char[ \t]*[*]")
    list(APPEND violations "blindness: the argument check does not see a path")
endif()

# ---------------------------------------------------------------------------------------------------------------------------
# 3. One maker of the root, and only the store's guards.
file(GLOB_RECURSE maker_candidates "${root_path}/src/*.cpp" "${root_path}/src/*.hpp" "${root_path}/tests/*.cpp" "${root_path}/tests/*.hpp")
set(maker_files "")
foreach(path IN LISTS maker_candidates)
    file(READ "${path}" probe_text)
    if(NOT probe_text MATCHES "TrustedSettingsRoot")
        continue()
    endif()
    get_filename_component(file_name "${path}" NAME)
    string(REPLACE "\r\n" "\n" probe_text "${probe_text}")
    a0_strip_comments("${probe_text}" probe_stripped)
    a0_count("${probe_stripped}" "(^|[^:A-Za-z0-9_])TrustedSettingsRoot[ \t]*[({]" made)
    if(made GREATER 0)
        list(APPEND maker_files "${file_name}:${made}")
    endif()
endforeach()
list(SORT maker_files)
if(NOT "${maker_files}" STREQUAL "agent_settings.hpp:1;settings_root.cpp:1")
    list(APPEND violations "TrustedSettingsRoot is made in another place or not once: [${maker_files}]")
endif()
a0_count("TrustedSettingsRoot root(path);" "(^|[^:A-Za-z0-9_])TrustedSettingsRoot[ \t]*[({]" blind_made_a)
a0_count("auto r = TrustedSettingsRoot(path);" "(^|[^:A-Za-z0-9_])TrustedSettingsRoot[ \t]*[({]" blind_made_b)
a0_count("TrustedSettingsRoot::TrustedSettingsRoot(fs::path p) : path_(p) {}" "(^|[^:A-Za-z0-9_])TrustedSettingsRoot[ \t]*[({]" blind_made_c)
if(NOT blind_made_a EQUAL 0 OR NOT blind_made_b EQUAL 1 OR NOT blind_made_c EQUAL 0)
    list(APPEND violations "blindness: the maker check does not count as intended (${blind_made_a} ${blind_made_b} ${blind_made_c})")
endif()

set(allowed_guards
    Guarded CheckPathLength RequireReparseFreeDirectory RequireReparseFreeChain WriteBytesExclusive PublishWithoutReplace
    CreateDirectoryExclusive ReadBytesNoFollow IsReparsePoint CheckRootText CheckRootPlace kMaxRootChars kMaxSettingsRootChars
    kSettingsTagChars kSettingsDigestChars)
foreach(relative src/phase0/record_store/settings_root.cpp src/phase0/record_store/settings_publish.cpp)
    a0_read_source("${relative}" source)
    string(REGEX MATCHALL "detail[ \t\n]*::[ \t\n]*[A-Za-z_0-9]+" used "${source}")
    foreach(use IN LISTS used)
        string(REGEX REPLACE "detail[ \t\n]*::[ \t\n]*" "" function "${use}")
        if(NOT function IN_LIST allowed_guards)
            list(APPEND violations "${relative} uses detail::${function}, which is not a guard of the store that the entrance may call")
        endif()
    endforeach()
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# 4. The counts of the places that write in the store's own sources (the same numbers as the Agent source check's table).
#    file|regex|expected
set(count_rows
    "src/phase0/record_store/record_write.cpp|CreateFile[AW]?[ \t\n]*[(]|2"
    "src/phase0/record_store/record_write.cpp|WriteFile[ \t\n]*[(]|2"
    "src/phase0/record_store/record_write.cpp|FlushFileBuffers[ \t\n]*[(]|2"
    "src/phase0/record_store/record_write.cpp|MoveFile[A-Za-z]*[ \t\n]*[(]|1"
    "src/phase0/record_store/agent_records.cpp|CreateFile[AW]?[ \t\n]*[(]|2"
    "src/phase0/record_store/agent_records.cpp|ReadFile[ \t\n]*[(]|2"
    "src/phase0/record_store/agent_records.cpp|WriteFile[ \t\n]*[(]|0"
    "src/phase0/record_store/agent_records.cpp|MoveFile[A-Za-z]*[ \t\n]*[(]|0"
    "src/phase0/record_store/agent_records.cpp|CreateDirectory[AW]?[ \t\n]*[(]|0"
    "src/phase0/record_store/record_paths.cpp|CreateDirectory[AW]?[ \t\n]*[(]|1"
    "src/phase0/record_store/record_root_known_folder.cpp|CreateFile|0"
    "src/phase0/record_store/record_root_known_folder.cpp|CreateDirectory[AW]?[ \t\n]*[(]|0")
foreach(row IN LISTS count_rows)
    string(REPLACE "|" ";" fields "${row}")
    list(GET fields 0 relative)
    list(GET fields 1 regex)
    list(GET fields 2 expected)
    a0_read_source("${relative}" source)
    a0_count("${source}" "${regex}" count)
    if(NOT count EQUAL expected)
        list(APPEND violations "${relative}: ${count} of ${regex}, expected ${expected}")
    endif()
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# Blindness of the words.
list(LENGTH forbidden_label total_forbidden)
list(LENGTH forbidden_regex total_regex)
list(LENGTH forbidden_sample total_sample)
if(NOT total_regex EQUAL total_forbidden OR NOT total_sample EQUAL total_forbidden)
    list(APPEND violations "blindness: the lists of the words are not the same length (${total_forbidden} labels, ${total_regex} regexes, ${total_sample} samples)")
endif()
math(EXPR last_forbidden "${total_forbidden}-1")
foreach(index RANGE 0 ${last_forbidden})
    list(GET forbidden_label ${index} label)
    list(GET forbidden_sample ${index} sample)
    string(REPLACE "@SC@" ";" sample "${sample}")
    a0_first_hit("${sample}" "${forbidden_label}" "${forbidden_regex}" hits)
    if(NOT label IN_LIST hits)
        list(APPEND violations "blindness: the word check does not see ${label}")
    endif()
endforeach()

if(violations)
    string(REPLACE ";" "\n  " report "${violations}")
    message(FATAL_ERROR "recalibration sinks source check failed:\n  ${report}")
endif()
message(STATUS "recalibration sinks source check: the entrance and the sinks carry no file function, one maker of the root, counts unchanged")
