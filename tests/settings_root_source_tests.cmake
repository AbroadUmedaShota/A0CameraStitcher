# Source checks of where the settings folder comes from. Reads files only; runs nothing.
#
#   1. The folder of the application data is asked of the system in one function (WpdAppDataFolder, wpd_agent_paths.hpp); the one other asker
#      in the files of the Agent and the development window is the settings write's own (wpd_settings_write.hpp), named here so that a third
#      one is seen. No file of the window or the Agent reads an environment variable for a place.
#   2. The store's answer for the known folder (KnownFolderBase in record_root_system.cpp) is WpdAppDataFolder() and nothing else.
#   3. The settings folder is WpdPhase0Folder() (WpdAppDataFolder() / "phase0"); the Agent's AgentSettingsFolder() is that function; the
#      window's RecalibrationSettingsFolder() is that function unless a test gives another folder; the window's confirmation is given that
#      folder and no other.
#   4. A TrustedSettingsRoot is made in one place (settings_root.cpp, from a TrustedRecordRoot), and the one caller of that maker is the
#      product's boundaries of the recalibration.
#   Blindness: each check is run on a text with one change made on purpose and must see it.
#
# -DSOURCE_ROOT=<repo>
if(NOT DEFINED SOURCE_ROOT OR "${SOURCE_ROOT}" STREQUAL "")
    message(FATAL_ERROR "settings root source check: SOURCE_ROOT is not given")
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
        message(FATAL_ERROR "settings root source check: ${relative} does not exist")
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

# The text of one function: from the regex of its head to the first line that starts with "}" (the files here close a function at the margin
# or one level in; the head regexes below end in the opening brace).
function(a0_body_after text head_regex out)
    string(REGEX MATCH "${head_regex}[^}]*}" found "${text}")
    set(${out} "${found}" PARENT_SCOPE)
endfunction()

# ---------------------------------------------------------------------------------------------------------------------------
# The files of the Agent and the window that a place could be asked in.
set(place_files)
file(GLOB window_files "${root_path}/src/phase0/experimental/wpd_*")
file(GLOB agent_files "${root_path}/src/phase0/include/a0/phase0/experimental/wpd_*")
file(GLOB agent_other_files "${root_path}/src/phase0/include/a0/phase0/experimental/agent_*")
foreach(absolute IN LISTS window_files agent_files agent_other_files)
    file(RELATIVE_PATH relative "${root_path}" "${absolute}")
    list(APPEND place_files "${relative}")
endforeach()
list(LENGTH place_files place_count)
if(place_count LESS 20)
    list(APPEND violations "the files of the window and the Agent were not found (${place_count})")
endif()

# ---------------------------------------------------------------------------------------------------------------------------
# 1. Who asks the system.
set(known_folder_asker_expected
    "src/phase0/include/a0/phase0/experimental/wpd_agent_paths.hpp|1"
    "src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|1")
set(environment_regex "getenv|_dupenv|GetEnvironmentVariable|ExpandEnvironmentStrings|_wenviron|_environ|LOCALAPPDATA|DefaultIdentityMapPath")
foreach(relative IN LISTS place_files)
    if(relative MATCHES "[.](hpp|cpp|h)$")
        a0_read_source("${relative}" source)
        a0_count("${source}" "SHGetKnownFolderPath" asks)
        set(expected 0)
        foreach(entry IN LISTS known_folder_asker_expected)
            string(REPLACE "|" ";" parts "${entry}")
            list(GET parts 0 entry_path)
            list(GET parts 1 entry_count)
            if(entry_path STREQUAL relative)
                set(expected ${entry_count})
            endif()
        endforeach()
        if(NOT asks EQUAL expected)
            list(APPEND violations "${relative}: SHGetKnownFolderPath is named ${asks} times (expected ${expected})")
        endif()
        # The window reads one environment variable that is not a place of the settings or the records: the folder its layout screenshots go
        # to (a development aid of the window's own layout check). It is named here, so that a second one is seen.
        if(relative STREQUAL "src/phase0/experimental/wpd_dual_preview_ui.hpp")
            string(REPLACE "GetEnvironmentVariableW(L\"A0_LAYOUT_SHOT_DIR\"" "" source "${source}")
        endif()
        if(source MATCHES "${environment_regex}")
            list(APPEND violations "${relative}: an environment variable or a default place is read for a path")
        endif()
    endif()
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# 2. The store's answer.
a0_read_source("src/phase0/record_store/record_root_system.cpp" system_root)
a0_body_after("${system_root}" "std::filesystem::path[ \t\n]+KnownFolderBase[ \t\n]*[(][ \t\n]*[)][ \t\n]*{" known_body)
if("${known_body}" STREQUAL "")
    list(APPEND violations "record_root_system.cpp: KnownFolderBase() was not found")
else()
    a0_count("${known_body}" "[(]" paren_count)
    a0_count("${known_body}" "WpdAppDataFolder[ \t\n]*[(][ \t\n]*[)]" folder_calls)
    string(REGEX REPLACE "WpdAppDataFolder[ \t\n]*[(][ \t\n]*[)]" "" without_call "${known_body}")
    a0_count("${without_call}" "[A-Za-z_]+[ \t\n]*[(]" other_calls)
    # The signature "KnownFolderBase()" is the one other name followed by a parenthesis.
    if(NOT folder_calls EQUAL 1 OR NOT other_calls EQUAL 1)
        list(APPEND violations "record_root_system.cpp: KnownFolderBase() is not WpdAppDataFolder() alone (calls ${folder_calls}, other names ${other_calls})")
    endif()
endif()
a0_count("${system_root}" "KnownFolderBase" known_names)
if(NOT known_names EQUAL 1)
    list(APPEND violations "record_root_system.cpp: KnownFolderBase is named ${known_names} times (expected 1)")
endif()

# ---------------------------------------------------------------------------------------------------------------------------
# 3. The settings folder of the Agent and of the window.
a0_read_source("src/phase0/include/a0/phase0/experimental/wpd_agent_paths.hpp" paths)
a0_count("${paths}" "WpdAppDataFolder[ \t\n]*[(][ \t\n]*[)][ \t\n]*/[ \t\n]*L\"phase0\"" phase0_makers)
if(NOT phase0_makers EQUAL 1)
    list(APPEND violations "wpd_agent_paths.hpp: the phase0 folder is made ${phase0_makers} times from WpdAppDataFolder() (expected 1: WpdPhase0Folder)")
endif()
a0_read_source("src/phase0/include/a0/phase0/experimental/agent_stage2_condition.hpp" condition)
a0_count("${condition}" "AgentSettingsFolder[ \t\n]*[(][ \t\n]*[)][ \t\n]*{[ \t\n]*return[ \t\n]+WpdPhase0Folder[ \t\n]*[(][ \t\n]*[)]" agent_folder)
if(NOT agent_folder EQUAL 1)
    list(APPEND violations "agent_stage2_condition.hpp: AgentSettingsFolder() is not WpdPhase0Folder() alone")
endif()
a0_read_source("src/phase0/experimental/wpd_recalibration_ui.hpp" window)
a0_count("${window}" "RecalibrationSettingsFolder[ \t\n]*[(][ \t\n]*[)][ \t\n]*{[ \t\n]*return[ \t\n]+recalibration_settings_override[ \t\n]*[?][ \t\n]*[*]recalibration_settings_override[ \t\n]*:[ \t\n]*WpdPhase0Folder[ \t\n]*[(][ \t\n]*[)]" window_folder)
if(NOT window_folder EQUAL 1)
    list(APPEND violations "wpd_recalibration_ui.hpp: RecalibrationSettingsFolder() is not the test's folder or WpdPhase0Folder()")
endif()
# Every confirmation of the window is given RecalibrationSettingsFolder() as its settings folder, and the window makes no settings folder of
# its own from the application data folder.
a0_count("${window}" "ConfirmRecalibration[ \t\n]*[(]" confirm_calls)
a0_count("${window}" "ConfirmRecalibration[ \t\n]*[(][ \t\n]*[*]?[A-Za-z_.>-]+[ \t\n]*,[ \t\n]*RecalibrationSettingsFolder[ \t\n]*[(][ \t\n]*[)]" confirm_with_folder)
if(NOT confirm_calls EQUAL confirm_with_folder OR confirm_calls LESS 1)
    list(APPEND violations "wpd_recalibration_ui.hpp: ${confirm_calls} confirmations, ${confirm_with_folder} of them given RecalibrationSettingsFolder()")
endif()
a0_count("${window}" "WpdAppDataFolder[ \t\n]*[(][ \t\n]*[)][ \t\n]*/[ \t\n]*(L)?\"phase0\"" window_own_phase0)
if(NOT window_own_phase0 EQUAL 0)
    list(APPEND violations "wpd_recalibration_ui.hpp: the window makes the phase0 folder itself")
endif()

# ---------------------------------------------------------------------------------------------------------------------------
# 4. The root of the settings folder: one maker, one caller.
set(src_files)
file(GLOB_RECURSE found_sources "${root_path}/src/*.cpp" "${root_path}/src/*.hpp" "${root_path}/src/*.h")
foreach(absolute IN LISTS found_sources)
    file(RELATIVE_PATH relative "${root_path}" "${absolute}")
    list(APPEND src_files "${relative}")
endforeach()
set(maker_total 0)
set(maker_caller_total 0)
foreach(relative IN LISTS src_files)
    a0_read_source("${relative}" source)
    if(NOT source MATCHES "TrustedSettingsRoot")
        continue()
    endif()
    # An object made: the name followed by ( or { that is not the head of a function or a declaration of the class.
    a0_count("${source}" "(return|=|,|[(])[ \t\n]*TrustedSettingsRoot[ \t\n]*[({]" made)
    a0_count("${source}" "TrustedSettingsRoot[ \t\n]*::[ \t\n]*ForSameKnownFolder[ \t\n]*[(]" caller)
    if(NOT made EQUAL 0)
        if(relative STREQUAL "src/phase0/record_store/settings_root.cpp")
            math(EXPR maker_total "${maker_total}+${made}")
        else()
            list(APPEND violations "${relative}: a TrustedSettingsRoot is made here (${made})")
        endif()
    endif()
    if(NOT caller EQUAL 0)
        if(relative STREQUAL "src/phase0/include/a0/phase0/experimental/wpd_agent_product_recalibration.hpp")
            math(EXPR maker_caller_total "${maker_caller_total}+${caller}")
        elseif(NOT relative STREQUAL "src/phase0/record_store/settings_root.cpp")
            list(APPEND violations "${relative}: ForSameKnownFolder is called here (${caller})")
        endif()
    endif()
endforeach()
if(NOT maker_total EQUAL 1)
    list(APPEND violations "settings_root.cpp: ${maker_total} places make a TrustedSettingsRoot (expected 1, in ForSameKnownFolder)")
endif()
if(NOT maker_caller_total EQUAL 1)
    list(APPEND violations "the product's boundaries call ForSameKnownFolder ${maker_caller_total} times (expected 1)")
endif()
a0_read_source("src/phase0/include/a0/phase0/record_store/agent_settings.hpp" entrance)
a0_count("${entrance}" "static[ \t\n]+TrustedSettingsRoot[ \t\n]+[A-Za-z_]+[ \t\n]*[(]" makers_declared)
if(NOT makers_declared EQUAL 1)
    list(APPEND violations "agent_settings.hpp: ${makers_declared} static makers of the root are declared (expected 1)")
endif()
a0_count("${entrance}" "static_assert[ \t\n]*[(][ \t\n]*![ \t\n]*std::is_constructible_v[ \t\n]*<[ \t\n]*TrustedSettingsRoot[ \t\n]*,[ \t\n]*std::filesystem::path" constructible_asserts)
if(NOT constructible_asserts EQUAL 1)
    list(APPEND violations "agent_settings.hpp: the root is not asserted to be unconstructible from a path")
endif()

# ---------------------------------------------------------------------------------------------------------------------------
# 5. The names that make the places: the records root is <known folder>\operator-wpd, the settings root is the sibling phase0 (made from
# the parent of the records root), and phase0 is the name WpdPhase0Folder() gives. So the root that the agent writes is the folder that the two
# screens read, by the paths alone (the test of the same name in the program holds the paths).
a0_read_source("src/phase0/record_store/record_root_known_folder.cpp" known_root)
a0_count("${known_root}" "kRootFolderName@LB@@RB@[ \t\n]*=[ \t\n]*L\"operator-wpd\"" root_name)
a0_count("${known_root}" "detail::KnownFolderBase[ \t\n]*[(][ \t\n]*[)][ \t\n]*/[ \t\n]*kRootFolderName" root_made)
if(NOT root_name EQUAL 1 OR NOT root_made EQUAL 1)
    list(APPEND violations "record_root_known_folder.cpp: the records root is not KnownFolderBase() / L\"operator-wpd\"")
endif()
a0_read_source("src/phase0/record_store/settings_root.cpp" settings_root_source)
a0_count("${settings_root_source}" "kSettingsFolderName@LB@@RB@[ \t\n]*=[ \t\n]*L\"phase0\"" settings_name)
a0_count("${settings_root_source}" "records_path[.]parent_path[ \t\n]*[(][ \t\n]*[)]" parent_of_records)
a0_count("${settings_root_source}" "parent[ \t\n]*/[ \t\n]*kSettingsFolderName" settings_made)
if(NOT settings_name EQUAL 1 OR NOT parent_of_records EQUAL 1 OR NOT settings_made EQUAL 1)
    list(APPEND violations "settings_root.cpp: the settings root is not the phase0 sibling of the records root")
endif()
# The test override of the window's settings folder is set in the window's smoke only; any other assignment would move the folder that the
# window reads and writes away from WpdPhase0Folder().
foreach(relative IN LISTS place_files)
    if(relative MATCHES "[.](hpp|cpp|h)$")
        a0_read_source("${relative}" source)
        a0_count("${source}" "recalibration_settings_override[ \t\n]*=[^=]" assigned)
        if(assigned GREATER 0 AND NOT relative STREQUAL "src/phase0/experimental/wpd_recalibration_smoke.hpp")
            list(APPEND violations "${relative}: recalibration_settings_override is assigned outside the window's smoke")
        endif()
    endif()
endforeach()
# The tests of the one-button recalibration do not call the product's boundaries of the desk: they work out the known folder and so read the
# real settings folder. They may name the function (the sinks test checks its type).
foreach(relative tests/agent_stage4_recalibration_tests.cpp tests/agent_stage4_live_agreement_tests.cpp tests/agent_stage4_session_tests.cpp
        tests/agent_recalibration_sinks_tests.cpp)
    if(EXISTS "${root_path}/${relative}")
        a0_read_source("${relative}" source)
        a0_count("${source}" "MakeWpdAgentProductRecalibrationBoundaries[ \t\n]*[(]" product_calls)
        if(NOT product_calls EQUAL 0)
            list(APPEND violations "${relative}: the product's boundaries of the desk are called (they read the real settings folder)")
        endif()
    endif()
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# Blindness: the same checks, on a text changed on purpose, must see the change.
a0_count("auto b = MakeWpdAgentProductRecalibrationBoundaries(root, host)@SC@" "MakeWpdAgentProductRecalibrationBoundaries[ \t\n]*[(]" blind_product)
a0_count("static_assert(std::is_same_v<decltype(&MakeWpdAgentProductRecalibrationBoundaries), X>)@SC@" "MakeWpdAgentProductRecalibrationBoundaries[ \t\n]*[(]" blind_product_named)
if(NOT blind_product EQUAL 1 OR NOT blind_product_named EQUAL 0)
    list(APPEND violations "blindness: the check of a call of the product's boundaries does not tell a call from a name")
endif()
a0_count("recalibration_settings_override=folder@SC@" "recalibration_settings_override[ \t\n]*=[^=]" blind_assigned)
a0_count("return recalibration_settings_override?*recalibration_settings_override:x@SC@" "recalibration_settings_override[ \t\n]*=[^=]" blind_not_assigned)
if(NOT blind_assigned EQUAL 1 OR NOT blind_not_assigned EQUAL 0)
    list(APPEND violations "blindness: the check of an assignment of the override does not tell it from a read")
endif()
set(blind_known "std::filesystem::path KnownFolderBase() { return experimental::WpdAppDataFolder(); }")
a0_body_after("${blind_known}" "std::filesystem::path[ \t\n]+KnownFolderBase[ \t\n]*[(][ \t\n]*[)][ \t\n]*{" blind_body)
string(REGEX REPLACE "WpdAppDataFolder[ \t\n]*[(][ \t\n]*[)]" "" blind_without "${blind_body}")
a0_count("${blind_without}" "[A-Za-z_]+[ \t\n]*[(]" blind_others)
if(NOT blind_others EQUAL 1)
    list(APPEND violations "blindness: the check of KnownFolderBase does not read the untouched text (${blind_others})")
endif()
set(blind_known_changed "std::filesystem::path KnownFolderBase() { return Other(); }")
a0_body_after("${blind_known_changed}" "std::filesystem::path[ \t\n]+KnownFolderBase[ \t\n]*[(][ \t\n]*[)][ \t\n]*{" blind_changed_body)
a0_count("${blind_changed_body}" "WpdAppDataFolder[ \t\n]*[(][ \t\n]*[)]" blind_changed_calls)
if(NOT blind_changed_calls EQUAL 0)
    list(APPEND violations "blindness: the check of KnownFolderBase did not see the changed function")
endif()
a0_count("a = TrustedSettingsRoot(path)@SC@" "(return|=|,|[(])[ \t\n]*TrustedSettingsRoot[ \t\n]*[({]" blind_made)
a0_count("return TrustedSettingsRoot(root)@SC@" "(return|=|,|[(])[ \t\n]*TrustedSettingsRoot[ \t\n]*[({]" blind_made_return)
a0_count("TrustedSettingsRoot::TrustedSettingsRoot(fs::path path) : path_(path) {}" "(return|=|,|[(])[ \t\n]*TrustedSettingsRoot[ \t\n]*[({]" blind_head)
if(NOT blind_made EQUAL 1 OR NOT blind_made_return EQUAL 1 OR NOT blind_head EQUAL 0)
    list(APPEND violations "blindness: the check of a made root reads an assignment ${blind_made}, a return ${blind_made_return}, a function head ${blind_head}")
endif()
a0_count("auto root = TrustedSettingsRoot::ForSameKnownFolder(records)@SC@" "TrustedSettingsRoot[ \t\n]*::[ \t\n]*ForSameKnownFolder[ \t\n]*[(]" blind_caller)
if(NOT blind_caller EQUAL 1)
    list(APPEND violations "blindness: the check of the caller of the maker does not see a call")
endif()
a0_count("void f(){SHGetKnownFolderPath(0)@SC@}" "SHGetKnownFolderPath" blind_ask)
if(NOT blind_ask EQUAL 1)
    list(APPEND violations "blindness: the check of the known folder question does not see it")
endif()
if(NOT "void f(){getenv(0)@SC@}" MATCHES "${environment_regex}" OR NOT "const char* k=\"LOCALAPPDATA\"@SC@" MATCHES "${environment_regex}")
    list(APPEND violations "blindness: the check of the environment does not see it")
endif()

if(violations)
    string(REPLACE ";" "\n  " text "${violations}")
    message(FATAL_ERROR "settings root source check failed:\n  ${text}")
endif()
message(STATUS "settings root source check passed")
