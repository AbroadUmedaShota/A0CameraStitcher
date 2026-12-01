cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED SOURCE_ROOT)
    message(FATAL_ERROR "Capture block reader source check requires SOURCE_ROOT")
endif()
file(READ "${SOURCE_ROOT}/src/phase0/include/a0/phase0/experimental/d810_capture_block_reader.hpp" reader)

function(find_forbidden text result)
    string(TOLOWER "${text}" lower)
    string(REGEX MATCH
        "#[ \t]*if|wpdsettings|settings_write|getenvironmentvariable|getenv|dupenv|environmentvalue|expandenvironmentstrings|getenvironmentstrings|_wenviron|_environ|getprocaddress|loadlibrary"
        found "${lower}")
    set("${result}" "${found}" PARENT_SCOPE)
endfunction()

find_forbidden("${reader}" actual)
if(NOT actual STREQUAL "")
    message(FATAL_ERROR "Capture block reader contains forbidden source: ${actual}")
endif()

foreach(sample IN ITEMS
        "# if defined(INJECTED)"
        "struct WpdSettings{}"
        "#include \"settings_write.hpp\""
        "GetEnvironmentVariableW(nullptr, nullptr, 0)"
        "_wgetenv(nullptr)"
        "_dupenv_s(nullptr, nullptr, nullptr)"
        "GetProcAddress(nullptr, nullptr)"
        "LoadLibraryW(nullptr)")
    find_forbidden("${reader}\n${sample}" detected)
    if(detected STREQUAL "")
        message(FATAL_ERROR "Capture block reader source check failed to detect: ${sample}")
    endif()
endforeach()
