# The seam view is made once, in shared C++, and every window only shows it (#351, #418; ADR-0050 (f)). Read from the sources (runs nothing):
#   1. Every sentence held in seam_view_text.hpp (a constant of 3 or more characters) is in no other place that shows the seam view: not in the
#      inspector's main unit, not in the camera agent's capture answer, not in the files of the operator app's seam window nor in the cells of
#      the crops that the seam window and the result screen share (#446, Themes/SeamCrops.xaml): they show what the answer carries.
#   2. The words and numbers are made by the shared functions: the Agent's capture answer calls MakeSeamView once and does not plan the crops, find
#      the seam column or write a crop label itself; the inspector's main unit takes its title, summary line and numbers from the shared functions.
#   3. The shared headers (seam_view.hpp, seam_view_text.hpp, seam_crops.hpp) have no #if, no Windows header, no library loading and no file API.
#   4. The checks are not blind: each one fails on a copy with one line added, and all pass on the copies left as they are.
# -DSOURCE_ROOT=<the repository>
if(NOT DEFINED SOURCE_ROOT OR NOT IS_DIRECTORY "${SOURCE_ROOT}/src/phase0")
    message(FATAL_ERROR "seam view source check: SOURCE_ROOT is not given")
endif()

set(a0_files
    text_hpp=src/phase0/include/a0/phase0/experimental/seam_view_text.hpp
    view_hpp=src/phase0/include/a0/phase0/experimental/seam_view.hpp
    crops_hpp=src/m2/include/a0/m2/experimental/seam_crops.hpp
    capture_hpp=src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_capture.hpp
    inspector_cpp=src/phase0/experimental/still_review_main.cpp
    shell_model=src/m3/OperatorShell/ViewModels/WpdSeamReviewViewModel.cs
    shell_xaml=src/m3/OperatorShell/WpdSeamReviewWindow.xaml
    shell_crops=src/m3/OperatorShell/Themes/SeamCrops.xaml
    shell_code=src/m3/OperatorShell/WpdSeamReviewWindow.xaml.cs)
foreach(a0_entry IN LISTS a0_files)
    string(REPLACE "=" ";" a0_pair "${a0_entry}")
    list(GET a0_pair 0 a0_key)
    list(GET a0_pair 1 a0_path)
    if(NOT EXISTS "${SOURCE_ROOT}/${a0_path}")
        message(FATAL_ERROR "seam view source check: ${a0_path} is missing")
    endif()
    file(READ "${SOURCE_ROOT}/${a0_path}" a0_text)
    string(REPLACE "\r\n" "\n" a0_text "${a0_text}")
    set("orig_${a0_key}" "${a0_text}")
endforeach()

# Where a sentence of the shared text must not be written again: the keys of the files above.
set(a0_no_sentence_keys capture_hpp inspector_cpp shell_model shell_xaml shell_crops shell_code)
set(a0_shared_header_keys text_hpp view_hpp crops_hpp)
set(a0_header_words "#[ \t]*if|#[ \t]*ifdef|#[ \t]*ifndef|<windows.h>|<Windows.h>|LoadLibrary|GetProcAddress|ofstream|ifstream|fopen|_wfopen|CreateFile|<filesystem>|<fstream>|std::filesystem")
# What the Agent's capture answer must leave to MakeSeamView.
set(a0_agent_forbidden "PlanSeamCrops(" "SeamColumnAtRow(" "SeamFocusPoint(" "CropLabel(" "MakeSeamViewPanel(" "SeamViewPanelLines(")
# What the inspector's main unit must take from the shared functions.
set(a0_inspector_required "RegisteredWindowTitle(" "SeamViewSummaryLine(" "SeamViewPanelLines(" "seam_view_text")

function(a0_count_literal text literal out)
    set(a0_n 0)
    set(a0_rest "${text}")
    string(LENGTH "${literal}" a0_length)
    if(a0_length EQUAL 0)
        set(${out} 0 PARENT_SCOPE)
        return()
    endif()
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

    # The sentences of the shared text: the string constants of seam_view_text.hpp.
    string(REGEX MATCHALL "std::string_view k[A-Za-z]+=\"[^\"]*\"" a0_constants "${${prefix}_text_hpp}")
    set(a0_sentences "")
    foreach(a0_constant IN LISTS a0_constants)
        string(REGEX REPLACE "^[^=]+=\"(.*)\"$" "\\1" a0_sentence "${a0_constant}")
        string(LENGTH "${a0_sentence}" a0_bytes)
        # 9 bytes: three characters of Japanese text, so that "200%" and the like are not looked for in other words.
        if(a0_bytes GREATER_EQUAL 9)
            list(APPEND a0_sentences "${a0_sentence}")
        endif()
    endforeach()
    list(LENGTH a0_sentences a0_sentence_count)
    if(a0_sentence_count LESS 20)
        a0_fail("seam_view_text.hpp: ${a0_sentence_count} sentence(s) found, at least 20 are there")
    endif()

    # 1. No sentence of the shared text written again.
    foreach(a0_key IN LISTS a0_no_sentence_keys)
        foreach(a0_sentence IN LISTS a0_sentences)
            a0_count_literal("${${prefix}_${a0_key}}" "${a0_sentence}" a0_n)
            if(NOT a0_n EQUAL 0)
                a0_fail("${a0_key}: the sentence '${a0_sentence}' of seam_view_text.hpp is written again (${a0_n} time(s))")
            endif()
        endforeach()
    endforeach()

    # 2. The Agent's capture answer: MakeSeamView once, none of the pieces it is made of.
    a0_count_literal("${${prefix}_capture_hpp}" "MakeSeamView(" a0_n)
    if(NOT a0_n EQUAL 1)
        a0_fail("capture_hpp: MakeSeamView( is called ${a0_n} time(s), once is the answer")
    endif()
    foreach(a0_word IN LISTS a0_agent_forbidden)
        a0_count_literal("${${prefix}_capture_hpp}" "${a0_word}" a0_n)
        if(NOT a0_n EQUAL 0)
            a0_fail("capture_hpp: '${a0_word}' is used ${a0_n} time(s); the shared view is made by MakeSeamView")
        endif()
    endforeach()
    foreach(a0_word IN LISTS a0_inspector_required)
        a0_count_literal("${${prefix}_inspector_cpp}" "${a0_word}" a0_n)
        if(a0_n EQUAL 0)
            a0_fail("inspector_cpp: '${a0_word}' is not used; the window takes it from the shared text")
        endif()
    endforeach()

    # 3. The shared headers are plain C++.
    foreach(a0_key IN LISTS a0_shared_header_keys)
        string(REGEX MATCHALL "${a0_header_words}" a0_hits "${${prefix}_${a0_key}}")
        list(LENGTH a0_hits a0_n)
        if(NOT a0_n EQUAL 0)
            a0_fail("${a0_key}: ${a0_n} use(s) of a preprocessor condition, a Windows header, library loading or a file API")
        endif()
    endforeach()
    set(${out} ${a0_failures} PARENT_SCOPE)
    set(${out}_messages "${a0_messages}" PARENT_SCOPE)
endfunction()

# The copies as they are: every check passes.
foreach(a0_key text_hpp view_hpp crops_hpp capture_hpp inspector_cpp shell_model shell_xaml shell_crops shell_code)
    set("plain_${a0_key}" "${orig_${a0_key}}")
endforeach()
a0_check(plain a0_plain_failures)
if(NOT a0_plain_failures EQUAL 0)
    message(FATAL_ERROR "seam view source check: ${a0_plain_failures} failure(s)\n${a0_plain_failures_messages}")
endif()

# The checks are not blind: each copy below has one thing added, and the check has to fail on it.
function(a0_must_fail name key addition)
    foreach(a0_other text_hpp view_hpp crops_hpp capture_hpp inspector_cpp shell_model shell_xaml shell_crops shell_code)
        set("bad_${a0_other}" "${orig_${a0_other}}")
    endforeach()
    string(APPEND bad_${key} "\n${addition}\n")
    a0_check(bad a0_failures)
    if(a0_failures EQUAL 0)
        message(FATAL_ERROR "seam view source check is blind: '${name}' was not caught")
    endif()
endfunction()
a0_must_fail("a button label written in the inspector" inspector_cpp "const wchar_t* label=L\"継ぎ目を表示\";")
a0_must_fail("a button label written in the Agent" capture_hpp "const char* label=\"全体表示に戻る\";")
a0_must_fail("a notice written in the model" shell_model "// \"画像をドラッグして移動できます。\"")
a0_must_fail("the title written in the window" shell_xaml "<Window Title=\"A0 保存JPEGの確認（継ぎ目・原寸）\"/>")
a0_must_fail("a notice written in the shared cells of the crops" shell_crops "<TextBlock Text=\"画像をドラッグして移動できます。\"/>")
a0_must_fail("a second MakeSeamView in the Agent" capture_hpp "const auto again = MakeSeamView(saved, true);")
a0_must_fail("the Agent plans the crops itself" capture_hpp "const auto plan = PlanSeamCrops(saved, 1, 1, 481, 640);")
a0_must_fail("a crop label written in the Agent" capture_hpp "const auto label = seam_view_text::CropLabel(0, 0, 1, 1);")
a0_must_fail("a condition in the shared text" text_hpp "#if defined(_WIN32)")
a0_must_fail("a Windows header in the shared view" view_hpp "#include <windows.h>")
a0_must_fail("a file API in the shared crops" crops_hpp "std::ofstream out;")

message(STATUS "seam view source check: ok")
