# Source checks of where the settings folder comes from. Reads files only; runs nothing.
#
#   1. The folder of the application data is asked of the system in one function (WpdAppDataFolder, wpd_agent_paths.hpp), and no other file
#      of the Agent or the development window asks (every file not named in the table is expected to ask 0 times, so a second asker is seen).
#      No file of the window or the Agent reads an environment variable for a place.
#   2. The store's answer for the known folder (KnownFolderBase in record_root_system.cpp) is WpdAppDataFolder() and nothing else.
#   3. The settings folder is WpdPhase0Folder() (WpdAppDataFolder() / "phase0"); the Agent's AgentSettingsFolder() is that function; the
#      window's RecalibrationSettingsFolder() is that function unless a test gives another folder; the window's confirmation is given that
#      folder and no other.
#   4. A TrustedSettingsRoot is made in one place (settings_root.cpp, from a TrustedRecordRoot), and the one caller of that maker is the
#      product's boundaries of the recalibration.
#      The product's wrapper of that call (SettingsRootOf) is named in no other source file.
#   5. The names that make the places (the records root, the settings root and phase0).
#   6. The development window's decided pair (the composite that a decision makes of the pair of the drawing): its statements, held as text,
#      and the copies of it that the two tests of the agent make, which repeat the same statements; and the writer's entrance, whose branch of
#      a condition v3 does not read the merge policy that the copies leave out. The same holds for the mark that the window gives that
#      composite (the window's reads of the mark and of the condition, and the statements that WindowSays of the mark tests repeats), and for
#      the mark that it gives an ordinary pair capture (the window's two functions that keep and say the mark of the condition its session reads,
#      which WindowSession of the mark tests writes out again in the same words, and the places where the dual window calls them).
#   7. The places that the product's boundaries read: the root that their confirmation writes into (their one call of the maker, counted in
#      4) and the window's earlier records beside it. The header names no function of wpd_agent_paths.hpp and no phase0 of its own. The wrapper
#      is named four times in the header (its definition and its three uses: the places to read, the confirmation and the keeping of a position
#      set by hand, #471), so another use is seen. The keeping writes through the one write of a revision of the sinks and nothing else.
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
    "src/phase0/include/a0/phase0/experimental/wpd_agent_paths.hpp|1")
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
# SettingsRootOf is the product's wrapper of the one call of ForSameKnownFolder. A file other than the product's header that names it gets a
# settings root without being counted as a caller of the maker, so it is named in no other file of src (a file with no TrustedSettingsRoot in it
# included, which the loop below skips). The tests are not in this walk: the store's contract test has a function of the same name of its own.
set(settings_root_of_regex "SettingsRootOf")
foreach(relative IN LISTS src_files)
    a0_read_source("${relative}" source)
    a0_count("${source}" "${settings_root_of_regex}" root_of_named)
    if(NOT root_of_named EQUAL 0 AND NOT relative STREQUAL "src/phase0/include/a0/phase0/experimental/wpd_agent_product_recalibration.hpp")
        list(APPEND violations "${relative}: SettingsRootOf is named here (${root_of_named}), and only the product's boundaries header may name it")
    endif()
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
# The tests of the one-button recalibration do not call the product's boundaries of the desk: the host that they take holds the camera's
# lease of the real Agent. They may name the function (the sinks test checks its type), and the sinks test runs the places that the
# boundaries read (ReadPlacesOf, 7 below) on the test's known folder.
foreach(relative tests/agent_stage4_recalibration_tests.cpp tests/agent_stage4_live_agreement_tests.cpp tests/agent_stage4_session_tests.cpp
        tests/agent_recalibration_sinks_tests.cpp tests/agent_recalibration_mark_tests.cpp)
    if(EXISTS "${root_path}/${relative}")
        a0_read_source("${relative}" source)
        a0_count("${source}" "MakeWpdAgentProductRecalibrationBoundaries[ \t\n]*[(]" product_calls)
        if(NOT product_calls EQUAL 0)
            list(APPEND violations "${relative}: the product's boundaries of the desk are called (they read the real settings folder)")
        endif()
    endif()
endforeach()

# ---------------------------------------------------------------------------------------------------------------------------
# 6. The development window's decided pair and the copies of it that the tests make. Two tests compose the pair of the drawing "as the window
# does" (agent_stage4_recalibration_tests.cpp and agent_stage4_live_agreement_calibrated_tests.cpp): the geometry and the position that the shot
# was asked for with are kept with the pair, the position is given only while the condition in force is the one it belongs to, and the window's
# one composing call makes the composite. A copy is right only while the window does what the copy does, so the statements of the window are held
# here (as text without spaces and comments), the statements that the copies repeat are the same text, each exactly once, and the one fact that
# lets the copies give no merge policy is held in the writer's entrance: the branch of a condition v3 does not read it.
function(a0_squeeze text out)
    string(REGEX REPLACE "[ \t\r\n]+" "" squeezed "${text}")
    set(${out} "${squeezed}" PARENT_SCOPE)
endfunction()
# How many times a fixed text stands in a text.
function(a0_count_text text needle out)
    string(LENGTH "${needle}" needle_length)
    set(found 0)
    set(rest "${text}")
    while(TRUE)
        string(FIND "${rest}" "${needle}" at)
        if(at EQUAL -1)
            break()
        endif()
        math(EXPR found "${found}+1")
        math(EXPR from "${at}+${needle_length}")
        string(SUBSTRING "${rest}" ${from} -1 rest)
    endwhile()
    set(${out} ${found} PARENT_SCOPE)
endfunction()

# What the window keeps and does (wpd_recalibration_ui.hpp), and the statements that its copies repeat.
set(decided_shared_statements
    "constauto*condition=selection.loaded?std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded):nullptr@SC@"
    "DecidedPairPosition(record.condition_sha256,record.position,condition)@SC@"
    "constboolsurvives_deadline=selection.loaded&&std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded)!=nullptr@SC@")
# The rule of the position itself is one function (DecidedPairPosition, pair_review_registration.hpp), which the window, its copies and the camera
# program's decided composite call. The window and each copy hold it with the same three inputs (the condition of the shot, the position at the shot and
# the condition in force, in decided_shared_statements) and the return of its answer; the function's own text and the Agent's call are held below.
set(decided_window_return_statement
    "returna0::phase0::experimental::DecidedPairPosition(record.condition_sha256,record.position,condition)@SC@")
set(decided_copy_return_statement
    "returnDecidedPairPosition(record.condition_sha256,record.position,condition)@SC@")
set(decided_position_rule_statements
    "DecidedPairPosition(std::string_viewshot_condition_sha256,conststd::optional<a0::m2::experimental::ConfirmedPosition>&position_at_shot,consta0::m2::experimental::LoadedFixedCompositeConditionV3*in_force){if(!in_force)returnstd::nullopt@SC@"
    "conststd::string_viewat_shot=!shot_condition_sha256.empty()?shot_condition_sha256:(position_at_shot?std::string_view(position_at_shot->condition_sha256):std::string_view{})@SC@"
    "if(!at_shot.empty()&&at_shot!=in_force->file_sha256)returnConditionOwnConfirmedPosition(*in_force)@SC@"
    "if(position_at_shot&&position_at_shot->condition_sha256==in_force->file_sha256)returnposition_at_shot@SC@returnstd::nullopt@SC@}")
# The camera program's side of the same rule: the position of its decided composite is the function's answer for the same three inputs, and the
# condition of its shot is the selection that the shot was asked for under (wpd_camera_agent_v3_capture.hpp).
set(decided_agent_statements
    "setup.position=DecidedPairPosition(shot_condition_sha256,at_shot.position,&*used_condition)@SC@"
    "shot.condition_sha256=std::get<m2::LoadedFixedCompositeConditionV3>(*loaded).file_sha256@SC@")
set(decided_window_only_statements
    "autocomposed=ComposeWindowPair(selection,request,RecalibrationDecidedPosition(record,selection),survives_deadline)@SC@"
    "m2e::StillReviewRequestrequest{record.originals@LB@0@RB@,record.originals@LB@1@RB@,review_directory,record.sha@LB@0@RB@,record.sha@LB@1@RB@,record.pair_id,*record.geometry,Clock::now()+a0::phase0::experimental::kRecalibrationSampleWindow}@SC@")
# What the window's pair capture and its calibration shots do (wpd_dual_preview_ui.hpp): the composing call and its declaration, and what is kept
# with a calibration's pair when its shot is asked for.
set(decided_dual_statements
    "autocomposed=ComposePairWithSelection(selection,request,merge_policy,std::move(confirmed_position),composite_survives_deadline,window_live_takes_photo_correction)@SC@"
    "inlineconstexprboolwindow_live_takes_photo_correction=true@SC@"
    "std::optional<a0::m2::experimental::ConfirmedPosition>confirmed=index==2?pending_confirmed:std::nullopt@SC@"
    "calibration_record->geometry=pending_geometry@SC@calibration_record->position=confirmed@SC@"
    "pending_condition_sha256=ConditionFileSha256()@SC@"
    "returnfixed_source.loaded_v3?fixed_source.loaded_v3->file_sha256:std::string{}@SC@"
    "calibration_record->condition_sha256=pending_condition_sha256@SC@")
# The line that names the revision a decided pair was made with: how the window decides which revision it expected and when the line is made (the
# window's block, and the same statements in the copy of tests/agent_stage4_recalibration_tests.cpp, each exactly once), and how the window hands
# the revision that a decision wrote on to its composing and adds the line to its words (the window alone).
set(decided_revision_shared_statements
    "if(constauto*in_force=survives_deadline?std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded):nullptr){"
    "conststd::string&expected_revision=written_revision_sha256.empty()?record.condition_sha256:written_revision_sha256@SC@"
    "RecalibrationDecidedRevisionRow(expected_revision,in_force->file_sha256,in_force->condition.revision.sequence)")
set(decided_revision_window_statements
    "result.calibration_note+=*revision_line@SC@"
    "ComposeDecidedRecalibrationPair(*record,condition_file,compose_mark,written_revision_sha256)@SC@"
    "if(plan.compose_pair)RecalibrationStartDecidedComposite(written?confirmed.revision_sha256:std::string{})@SC@")
# Where a copy takes the condition of the shot: the selection of the shot, as the window does (not the position), one statement in each copy.
set(decided_recalibration_copy_condition_statement "record.condition_sha256=world.ConditionAtShot()@SC@")
set(decided_calibrated_copy_condition_statement "record.condition_sha256=shot.condition_sha256@SC@")
# The one call that a copy makes in place of the window's two (ComposeWindowPair and the call inside it): the same arguments, with the merge policy
# left out and the declaration given.
set(decided_copy_call "ComposePairWithSelection(selection,request,std::nullopt,RecalibrationDecidedPosition(record,selection),survives_deadline,true)")

# The mark of the decided pair (#439, the reading L7): how the window takes the mark of the composite that follows a decision, and the
# statements that the side-by-side scenes of tests/agent_recalibration_mark_tests.cpp (WindowSays) repeat. The window's own statements are held
# so that a change of the window (the mark read in another place, or bound to the revision that the composite is made with) is seen here and
# the copy is read again; the shared statements are the ones that the copy writes out in the same words, each exactly once.
set(decided_mark_window_statements
    "returnRecalibrationComposeMarkOf(RecalibrationReadMarkNow())@SC@"
    "returna0::phase0::experimental::ReadRecalibrationMarkFromFolders(RecalibrationSettingsFolder(),RecalibrationReviewRoot(),"
    "constautocompose_mark=RecalibrationComposeMarkRead()@SC@"
    "constautoselection=m2e::SelectFixedComposite(condition_file,")
set(decided_mark_shared_statements
    "constboolsurvives_deadline=selection.loaded&&std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded)!=nullptr@SC@"
    "if(survives_deadline&&compose_mark&&compose_mark->row){"
    "mark.state_code=std::string(a0::phase0::experimental::RecalibrationMarkStateCode(state))@SC@"
    "mark.row=a0::phase0::experimental::RecalibrationComposedOnUncheckedRow(state)@SC@")

# The mark of an ordinary pair capture (the reading 50, H3): the window keeps the mark of the condition that its session reads (once per
# revision, `mark_sha` with `mark_state`) and says it for a pair capture only while the two are the same condition, `unknown` otherwise, and no mark
# without a condition v3. WindowSession of tests/agent_recalibration_mark_tests.cpp writes those functions out again in the window's names, so the
# statements are the same text, each exactly once in the window and once in that file: the no-condition branch of the session start, the read
# once per revision, and the pair capture's answer. The dual window calls them (and nothing else gives a pair capture its mark): its session
# start reads the mark where the condition is read, and its pair capture takes the mark that its session holds; each stands once. Between the
# line of the condition and that read, the session start only logs the one line of a mount orientation that differs (#464 M-12).
set(pair_mark_shared_statements
    "if(!fixed_source.loaded_v3){r.mark_sha.clear()@SC@r.mark_state=RecalibrationMarkState::not_calibrated@SC@return@SC@}"
    "constauto&sha=fixed_source.loaded_v3->file_sha256@SC@if(sha==r.mark_sha)return@SC@r.mark_sha=sha@SC@r.mark_state=RecalibrationReadMarkNow()@SC@"
    "if(!fixed_source.loaded_v3)returnstd::nullopt@SC@returnRecalibrationComposeMarkOf(recal_ui.mark_sha==fixed_source.loaded_v3->file_sha256?recal_ui.mark_state:a0::phase0::experimental::RecalibrationMarkState::unknown)@SC@")
set(pair_mark_dual_statements
    "#ifdefined(A0_ENABLE_WPD_RECALIBRATION)RecalibrationRefreshUncheckedMark()@SC@note=RecalibrationTitleNote()@SC@#endif"
    "Log(line.str())@SC@try{constautodrawing=WindowDrawingNow()@SC@if(drawing.mount_differs)Log(a0::phase0::experimental::WindowMountDiffersLine(drawing,mount_orientation))@SC@}catch(...){}ApplyCalibrationTexts()@SC@}"
    "if(!cleanup_only){LoadFixedSource()@SC@PrepareLiveRuntime()@SC@}"
    "if(index==2&&!calibration_record)compose_mark=RecalibrationComposeMarkOfWindow()@SC@")

function(a0_check_decided_statements statements text where_label violations_name)
    foreach(statement IN LISTS statements)
        a0_count_text("${text}" "${statement}" times)
        if(NOT times EQUAL 1)
            list(APPEND ${violations_name} "${where_label}: a statement of the decided pair stands ${times} times (expected 1): ${statement}")
        endif()
    endforeach()
    set(${violations_name} "${${violations_name}}" PARENT_SCOPE)
endfunction()

a0_squeeze("${window}" decided_window_text)
a0_check_decided_statements("${decided_shared_statements}" "${decided_window_text}" "wpd_recalibration_ui.hpp" violations)
a0_check_decided_statements("${decided_window_only_statements}" "${decided_window_text}" "wpd_recalibration_ui.hpp" violations)
a0_check_decided_statements("${decided_window_return_statement}" "${decided_window_text}" "wpd_recalibration_ui.hpp" violations)
a0_read_source("src/phase0/experimental/wpd_dual_preview_ui.hpp" decided_dual_raw)
a0_squeeze("${decided_dual_raw}" decided_dual_text)
a0_check_decided_statements("${decided_dual_statements}" "${decided_dual_text}" "wpd_dual_preview_ui.hpp" violations)
a0_check_decided_statements("${decided_revision_shared_statements}" "${decided_window_text}" "wpd_recalibration_ui.hpp" violations)
a0_check_decided_statements("${decided_revision_window_statements}" "${decided_window_text}" "wpd_recalibration_ui.hpp" violations)
foreach(relative tests/agent_stage4_recalibration_tests.cpp tests/agent_stage4_live_agreement_calibrated_tests.cpp)
    a0_read_source("${relative}" decided_copy_raw)
    a0_squeeze("${decided_copy_raw}" decided_copy_text)
    a0_check_decided_statements("${decided_shared_statements}" "${decided_copy_text}" "${relative}" violations)
    a0_check_decided_statements("${decided_copy_call}" "${decided_copy_text}" "${relative}" violations)
    a0_check_decided_statements("${decided_copy_return_statement}" "${decided_copy_text}" "${relative}" violations)
    if(relative STREQUAL "tests/agent_stage4_recalibration_tests.cpp")
        a0_check_decided_statements("${decided_revision_shared_statements}" "${decided_copy_text}" "${relative}" violations)
        a0_check_decided_statements("${decided_recalibration_copy_condition_statement}" "${decided_copy_text}" "${relative}" violations)
    else()
        a0_check_decided_statements("${decided_calibrated_copy_condition_statement}" "${decided_copy_text}" "${relative}" violations)
    endif()
endforeach()
# The mark of the decided pair: the window's statements stand once in the window, the shared ones once in the window and once in the side-by-side
# scenes of the mark tests (the window's side of WindowSays).
a0_check_decided_statements("${decided_mark_window_statements}" "${decided_window_text}" "wpd_recalibration_ui.hpp" violations)
a0_check_decided_statements("${decided_mark_shared_statements}" "${decided_window_text}" "wpd_recalibration_ui.hpp" violations)
a0_read_source("tests/agent_recalibration_mark_tests.cpp" decided_mark_copy_raw)
a0_squeeze("${decided_mark_copy_raw}" decided_mark_copy_text)
a0_check_decided_statements("${decided_mark_shared_statements}" "${decided_mark_copy_text}" "tests/agent_recalibration_mark_tests.cpp" violations)
# The mark of an ordinary pair capture: the shared statements once in the window and once in WindowSession of the mark tests, and the places of
# the dual window that call the window's functions once each (the dual window's text is read and squeezed above).
a0_check_decided_statements("${pair_mark_shared_statements}" "${decided_window_text}" "wpd_recalibration_ui.hpp" violations)
a0_check_decided_statements("${pair_mark_shared_statements}" "${decided_mark_copy_text}" "tests/agent_recalibration_mark_tests.cpp" violations)
a0_check_decided_statements("${pair_mark_dual_statements}" "${decided_dual_text}" "wpd_dual_preview_ui.hpp" violations)
# The merge policy: only the branches of a condition v1 and v2 read it, so a copy that gives none makes the picture that the window makes of a v3.
a0_read_source("src/phase0/include/a0/phase0/experimental/pair_review_registration.hpp" decided_pair_raw)
a0_squeeze("${decided_pair_raw}" decided_pair_text)
a0_check_decided_statements("${decided_position_rule_statements}" "${decided_pair_text}" "pair_review_registration.hpp" violations)
a0_read_source("src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_capture.hpp" decided_agent_raw)
a0_squeeze("${decided_agent_raw}" decided_agent_text)
a0_check_decided_statements("${decided_agent_statements}" "${decided_agent_text}" "wpd_camera_agent_v3_capture.hpp" violations)
string(FIND "${decided_pair_text}" "}elseif(condition_v3){" v3_branch_start)
string(FIND "${decided_pair_text}" "}else{outcome.skip=selection.reason@SC@" v3_branch_end)
if(v3_branch_start EQUAL -1 OR v3_branch_end EQUAL -1 OR v3_branch_end LESS v3_branch_start)
    list(APPEND violations "pair_review_registration.hpp: the branch of a condition v3 was not found")
else()
    math(EXPR v3_branch_length "${v3_branch_end}-${v3_branch_start}")
    string(SUBSTRING "${decided_pair_text}" ${v3_branch_start} ${v3_branch_length} v3_branch)
    if(v3_branch MATCHES "policy|merge")
        list(APPEND violations "pair_review_registration.hpp: the branch of a condition v3 reads the merge policy, and the copies in the tests give none")
    endif()
endif()
# Blindness of this section: a window that gives no position, a call of the rule with the condition in force left out, a copy whose call changed, and
# a v3 branch that reads the policy are each seen; the texts as they are pass.
a0_count_text("autocomposed=ComposeWindowPair(selection,request,RecalibrationDecidedPosition(record,selection),survives_deadline)@SC@"
    "autocomposed=ComposeWindowPair(selection,request,RecalibrationDecidedPosition(record,selection),survives_deadline)@SC@" blind_decided_whole)
a0_count_text("autocomposed=ComposeWindowPair(selection,request,std::nullopt,survives_deadline)@SC@"
    "autocomposed=ComposeWindowPair(selection,request,RecalibrationDecidedPosition(record,selection),survives_deadline)@SC@" blind_decided_no_position)
a0_count_text("DecidedPairPosition(record.condition_sha256,record.position,nullptr)@SC@"
    "DecidedPairPosition(record.condition_sha256,record.position,condition)@SC@" blind_decided_any_condition)
a0_count_text("x=ComposePairWithSelection(selection,request,merge_policy,RecalibrationDecidedPosition(record,selection),survives_deadline,true)@SC@"
    "${decided_copy_call}" blind_decided_policy_call)
a0_count_text("x=${decided_copy_call}@SC@y=${decided_copy_call}@SC@" "${decided_copy_call}" blind_decided_twice)
if(NOT blind_decided_whole EQUAL 1 OR NOT blind_decided_no_position EQUAL 0 OR NOT blind_decided_any_condition EQUAL 0 OR
        NOT blind_decided_policy_call EQUAL 0 OR NOT blind_decided_twice EQUAL 2)
    list(APPEND violations "blindness: the check of the decided pair does not tell the statements from changed ones (${blind_decided_whole} ${blind_decided_no_position} ${blind_decided_any_condition} ${blind_decided_policy_call} ${blind_decided_twice})")
endif()
# The condition of the shot and the line that names the revision: a window that takes the condition from the position (the old assignment), a
# revision that is expected from the position, a revision that is handed on as nothing, and a copy that takes the condition from the position are each
# seen; the texts as they are pass (twice when the text is written twice).
a0_count_text("calibration_record->condition_sha256=confirmed?confirmed->condition_sha256:std::string{}@SC@"
    "calibration_record->condition_sha256=pending_condition_sha256@SC@" blind_condition_from_position)
# The rule of the position and its callers: the condition of the shot taken from the position, the answer not returned, a rule that keeps the position
# whatever the condition, and an Agent that gives the rule other inputs are each seen.
a0_count_text("DecidedPairPosition(record.position?record.position->condition_sha256:std::string{},record.position,condition)@SC@"
    "DecidedPairPosition(record.condition_sha256,record.position,condition)@SC@" blind_call_from_position)
a0_count_text("x=a0::phase0::experimental::DecidedPairPosition(record.condition_sha256,record.position,condition)@SC@"
    "returna0::phase0::experimental::DecidedPairPosition(record.condition_sha256,record.position,condition)@SC@" blind_answer_not_returned)
a0_count_text("if(position_at_shot)returnposition_at_shot@SC@returnstd::nullopt@SC@}"
    "if(position_at_shot&&position_at_shot->condition_sha256==in_force->file_sha256)returnposition_at_shot@SC@returnstd::nullopt@SC@}" blind_rule_any_condition)
a0_count_text("setup.position=DecidedPairPosition(shot_condition_sha256,std::nullopt,&*used_condition)@SC@"
    "setup.position=DecidedPairPosition(shot_condition_sha256,at_shot.position,&*used_condition)@SC@" blind_agent_inputs)
a0_count_text("returnDecidedPairPosition(record.condition_sha256,record.position,condition)@SC@x@SC@returnDecidedPairPosition(record.condition_sha256,record.position,condition)@SC@"
    "returnDecidedPairPosition(record.condition_sha256,record.position,condition)@SC@" blind_return_twice)
a0_count_text("calibration_record->condition_sha256=pending_condition_sha256@SC@x@SC@calibration_record->condition_sha256=pending_condition_sha256@SC@"
    "calibration_record->condition_sha256=pending_condition_sha256@SC@" blind_condition_twice)
a0_count_text("conststd::string&expected_revision=written_revision_sha256.empty()?position_condition_sha256:written_revision_sha256@SC@"
    "conststd::string&expected_revision=written_revision_sha256.empty()?record.condition_sha256:written_revision_sha256@SC@" blind_expected_from_position)
a0_count_text("if(plan.compose_pair)RecalibrationStartDecidedComposite(std::string{})@SC@"
    "if(plan.compose_pair)RecalibrationStartDecidedComposite(written?confirmed.revision_sha256:std::string{})@SC@" blind_written_not_handed_on)
a0_count_text("record.condition_sha256=position_at_shot?position_at_shot->condition_sha256:std::string{}@SC@"
    "record.condition_sha256=shot.condition_sha256@SC@" blind_copy_from_position)
if(NOT blind_condition_from_position EQUAL 0 OR NOT blind_condition_twice EQUAL 2 OR NOT blind_expected_from_position EQUAL 0 OR
        NOT blind_written_not_handed_on EQUAL 0 OR NOT blind_copy_from_position EQUAL 0 OR NOT blind_call_from_position EQUAL 0 OR
        NOT blind_answer_not_returned EQUAL 0 OR NOT blind_rule_any_condition EQUAL 0 OR NOT blind_agent_inputs EQUAL 0 OR NOT blind_return_twice EQUAL 2)
    list(APPEND violations "blindness: the check of the condition of the shot, of the rule of the position and of the line that names the revision does not tell the statements from changed ones (${blind_condition_from_position} ${blind_condition_twice} ${blind_expected_from_position} ${blind_written_not_handed_on} ${blind_copy_from_position} ${blind_call_from_position} ${blind_answer_not_returned} ${blind_rule_any_condition} ${blind_agent_inputs} ${blind_return_twice})")
endif()
a0_count_text("if(survives_deadline&&compose_mark)@SC@" "if(survives_deadline&&compose_mark&&compose_mark->row){" blind_mark_without_row)
a0_count_text("if(survives_deadline&&compose_mark&&compose_mark->row){a@SC@}if(survives_deadline&&compose_mark&&compose_mark->row){b@SC@}"
    "if(survives_deadline&&compose_mark&&compose_mark->row){" blind_mark_twice)
if(NOT blind_mark_without_row EQUAL 0 OR NOT blind_mark_twice EQUAL 2)
    list(APPEND violations "blindness: the check of the mark of the decided pair does not tell the statements from changed ones (${blind_mark_without_row} ${blind_mark_twice})")
endif()
# The mark of an ordinary pair capture: an answer that takes the mark whatever the condition (the session's check left out), a start that keeps the
# mark of a session without a condition, and a call of the window's two functions that moved are each seen; the statements as they are pass, and
# a statement written twice is counted twice.
a0_count_text("if(!fixed_source.loaded_v3)returnstd::nullopt@SC@returnRecalibrationComposeMarkOf(recal_ui.mark_state)@SC@"
    "if(!fixed_source.loaded_v3)returnstd::nullopt@SC@returnRecalibrationComposeMarkOf(recal_ui.mark_sha==fixed_source.loaded_v3->file_sha256?recal_ui.mark_state:a0::phase0::experimental::RecalibrationMarkState::unknown)@SC@"
    blind_pair_mark_any_condition)
a0_count_text("if(!fixed_source.loaded_v3){r.mark_state=RecalibrationMarkState::not_calibrated@SC@return@SC@}"
    "if(!fixed_source.loaded_v3){r.mark_sha.clear()@SC@r.mark_state=RecalibrationMarkState::not_calibrated@SC@return@SC@}" blind_pair_mark_kept)
a0_count_text("x@SC@if(index==2&&!calibration_record)compose_mark=RecalibrationComposeMarkOfWindow()@SC@y@SC@if(index==2&&!calibration_record)compose_mark=RecalibrationComposeMarkOfWindow()@SC@"
    "if(index==2&&!calibration_record)compose_mark=RecalibrationComposeMarkOfWindow()@SC@" blind_pair_mark_twice)
a0_count_text("if(index==2)compose_mark=RecalibrationComposeMarkOfWindow()@SC@"
    "if(index==2&&!calibration_record)compose_mark=RecalibrationComposeMarkOfWindow()@SC@" blind_pair_mark_calibration_pair)
if(NOT blind_pair_mark_any_condition EQUAL 0 OR NOT blind_pair_mark_kept EQUAL 0 OR NOT blind_pair_mark_twice EQUAL 2 OR NOT blind_pair_mark_calibration_pair EQUAL 0)
    list(APPEND violations "blindness: the check of the mark of an ordinary pair capture does not tell the statements from changed ones (${blind_pair_mark_any_condition} ${blind_pair_mark_kept} ${blind_pair_mark_twice} ${blind_pair_mark_calibration_pair})")
endif()
set(blind_v3_branch "}elseif(condition_v3){request.x=policy_scale@SC@}else{outcome.skip=selection.reason@SC@")
string(FIND "${blind_v3_branch}" "}elseif(condition_v3){" blind_v3_start)
string(FIND "${blind_v3_branch}" "}else{outcome.skip=selection.reason@SC@" blind_v3_end)
math(EXPR blind_v3_length "${blind_v3_end}-${blind_v3_start}")
string(SUBSTRING "${blind_v3_branch}" ${blind_v3_start} ${blind_v3_length} blind_v3_text)
if(NOT blind_v3_text MATCHES "policy|merge")
    list(APPEND violations "blindness: the check of the branch of a condition v3 does not see the merge policy")
endif()

# ---------------------------------------------------------------------------------------------------------------------------
# 7. The places that the product's boundaries read (#439). Every place of the settings in the header is the root that SettingsRootOf makes
# (its one call of ForSameKnownFolder, counted in 4) or the folder beside it: the confirmation writes under that root, the mark, the condition
# and the job's folder are read under it, and the window's earlier records are wpd-pair-reviews in the folder above it. So the Agent's
# calibration reads the folder that it writes, by the same function, and its unit asks the system for no known folder.
a0_read_source("src/phase0/include/a0/phase0/experimental/wpd_agent_product_recalibration.hpp" product_boundaries_raw)
set(product_own_place_regex "WpdAppDataFolder|WpdPhase0Folder|AgentSettingsFolder|AgentIdentityMapPath|\"phase0\"")
a0_count("${product_boundaries_raw}" "${product_own_place_regex}" product_own_places)
if(NOT product_own_places EQUAL 0)
    list(APPEND violations "wpd_agent_product_recalibration.hpp: a place of the settings is worked out here (${product_own_places}), not taken from SettingsRootOf")
endif()
a0_count("${product_boundaries_raw}" "wpd-pair-reviews" product_review_names)
if(NOT product_review_names EQUAL 1)
    list(APPEND violations "wpd_agent_product_recalibration.hpp: wpd-pair-reviews is named ${product_review_names} times (expected 1, beside the settings root)")
endif()
a0_squeeze("${product_boundaries_raw}" product_boundaries_text)
set(product_place_statements
    "returnrecord_store::TrustedSettingsRoot::ForSameKnownFolder(records)@SC@"
    "constautoroot=SettingsRootOf(records)@SC@"
    "places.settings=root.Path()@SC@"
    "places.earlier_records=root.Path().parent_path()/L\"wpd-pair-reviews\"@SC@"
    "std::make_unique<WpdAgentRecalibrationConfirmSink>(product::SettingsRootOf(records),drawing_run,*profile,hash)@SC@"
    "returnproduct::KeepHandRevision(product::SettingsRootOf(records),hash,request,std::chrono::system_clock::now())@SC@"
    "returnReadRecalibrationMarkFromFolders(places->settings,places->earlier_records,hash)@SC@"
    "returnReadConditionV3InForce(places->settings,hash)@SC@"
    "boundaries.settings_read_folder=places->settings@SC@")
foreach(statement IN LISTS product_place_statements)
    a0_count_text("${product_boundaries_text}" "${statement}" times)
    if(NOT times EQUAL 1)
        list(APPEND violations "wpd_agent_product_recalibration.hpp: a statement of the places stands ${times} times (expected 1): ${statement}")
    endif()
endforeach()
a0_count_text("${product_boundaries_text}" "ReadPlacesOf(records)" product_read_places)
if(NOT product_read_places EQUAL 3)
    list(APPEND violations "wpd_agent_product_recalibration.hpp: the places to read are asked ${product_read_places} times (expected 3: the mark, the condition, the job's folder)")
endif()
# The wrapper of the settings root is named four times: its definition, its use in ReadPlacesOf, its use in the confirmation and its use in
# the keeping of a position set by hand (#471), which writes its revision under the same root. Another use in this header would write or read
# under a root that the statements above do not hold.
a0_count_text("${product_boundaries_text}" "SettingsRootOf(" product_root_of_names)
if(NOT product_root_of_names EQUAL 4)
    list(APPEND violations "wpd_agent_product_recalibration.hpp: SettingsRootOf( stands ${product_root_of_names} times (expected 4: the definition, ReadPlacesOf, the confirmation, the keeping of a hand position)")
endif()
# The keeping of a position set by hand (#471) takes the root, so a write added inside it would not move the count above. What the header
# writes is held here: the one write of a revision (PublishWpdAgentRevision, once, in the keeping) and the placement record (the one name
# that ends in Exclusive). The mark and the copy of a profile are written by the confirmation's sink alone, and the sinks call the write of
# a revision once (twice named there: its definition and the confirmation).
a0_count_text("${product_boundaries_text}" "conststd::stringtext=PublishWpdAgentRevision(settings,hash,*made.condition)@SC@" product_revision_statement)
a0_count_text("${product_boundaries_text}" "PublishWpdAgentRevision(" product_revision_writes)
a0_count_text("${product_boundaries_text}" "Exclusive(" product_exclusive_writes)
a0_count_text("${product_boundaries_text}" "PublishRigLayoutExclusive(" product_layout_writes)
if(NOT product_revision_statement EQUAL 1 OR NOT product_revision_writes EQUAL 1)
    list(APPEND violations "wpd_agent_product_recalibration.hpp: the write of a revision stands ${product_revision_writes} times, as the keeping's statement ${product_revision_statement} times (expected 1 and 1)")
endif()
if(NOT product_exclusive_writes EQUAL 1 OR NOT product_layout_writes EQUAL 1)
    list(APPEND violations "wpd_agent_product_recalibration.hpp: a write of the store is named ${product_exclusive_writes} times, the placement record ${product_layout_writes} times (expected 1 and 1: the keeping writes a revision only)")
endif()
a0_read_source("src/phase0/include/a0/phase0/experimental/wpd_agent_recalibration_sinks.hpp" sinks_raw)
a0_squeeze("${sinks_raw}" sinks_text)
a0_count_text("${sinks_text}" "PublishWpdAgentRevision(" sinks_revision_names)
if(NOT sinks_revision_names EQUAL 2)
    list(APPEND violations "wpd_agent_recalibration_sinks.hpp: PublishWpdAgentRevision( stands ${sinks_revision_names} times (expected 2: its definition and the confirmation)")
endif()
a0_count_text("x=PublishWpdAgentRevision(a,b,c)@SC@(void)record_store::PublishRecalibrationMarkExclusive(settings,p,bytes)@SC@" "Exclusive(" blind_keep_exclusive)
a0_count_text("x=PublishWpdAgentRevision(a,b,c)@SC@y=PublishWpdAgentRevision(a,b,d)@SC@" "PublishWpdAgentRevision(" blind_keep_twice)
if(NOT blind_keep_exclusive EQUAL 1 OR NOT blind_keep_twice EQUAL 2)
    list(APPEND violations "blindness: the check of what the keeping writes does not see a write of the mark or a second write of a revision (${blind_keep_exclusive} ${blind_keep_twice})")
endif()
# Blindness of this section: a known-folder function and a phase0 of the header's own are seen; the earlier records worked out from the
# records root, and a condition read from another folder, are not the statements; the statements as they are pass.
a0_count("x = AgentSettingsFolder()@SC@" "${product_own_place_regex}" blind_own_function)
a0_count("x = parent / L\"phase0\"@SC@" "${product_own_place_regex}" blind_own_phase0)
a0_count_text("places.earlier_records=records.Path().parent_path()/L\"wpd-pair-reviews\"@SC@"
    "places.earlier_records=root.Path().parent_path()/L\"wpd-pair-reviews\"@SC@" blind_reviews_from_records)
a0_count_text("returnReadConditionV3InForce(folder,hash)@SC@" "returnReadConditionV3InForce(places->settings,hash)@SC@" blind_other_folder)
a0_count_text("returnReadConditionV3InForce(places->settings,hash)@SC@" "returnReadConditionV3InForce(places->settings,hash)@SC@" blind_places_whole)
if(NOT blind_own_function EQUAL 1 OR NOT blind_own_phase0 EQUAL 1 OR NOT blind_reviews_from_records EQUAL 0 OR NOT blind_other_folder EQUAL 0 OR
        NOT blind_places_whole EQUAL 1)
    list(APPEND violations "blindness: the check of the places that the product's boundaries read does not tell the statements from changed ones (${blind_own_function} ${blind_own_phase0} ${blind_reviews_from_records} ${blind_other_folder} ${blind_places_whole})")
endif()
# The count of the wrapper: the four names as they are give 4, and a fifth use (here, in a call of the sink's writer) gives 5.
set(blind_root_of_four
    "inlinerecord_store::TrustedSettingsRootSettingsRootOf(constrecord_store::TrustedRecordRoot&records){returnX@SC@}"
    "constautoroot=SettingsRootOf(records)@SC@"
    "std::make_unique<Sink>(product::SettingsRootOf(records),run)@SC@"
    "returnproduct::KeepHandRevision(product::SettingsRootOf(records),hash,request,now)@SC@")
string(REPLACE ";" "" blind_root_of_four "${blind_root_of_four}")
set(blind_root_of_five "${blind_root_of_four}record_store::PublishRecalibrationMarkExclusive(product::SettingsRootOf(records),x)@SC@")
a0_count_text("${blind_root_of_four}" "SettingsRootOf(" blind_root_of_four_count)
a0_count_text("${blind_root_of_five}" "SettingsRootOf(" blind_root_of_five_count)
if(NOT blind_root_of_four_count EQUAL 4 OR NOT blind_root_of_five_count EQUAL 5)
    list(APPEND violations "blindness: the check of the count of SettingsRootOf does not tell a fifth use from the four names (${blind_root_of_four_count} ${blind_root_of_five_count})")
endif()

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
# A call of the wrapper in another file, with no TrustedSettingsRoot in that file, is seen; a file with no such name is not.
a0_count("auto root = product::SettingsRootOf(records)@SC@" "${settings_root_of_regex}" blind_root_of_named)
a0_count("auto root = other::MakeRoot(records)@SC@" "${settings_root_of_regex}" blind_root_of_absent)
if(NOT blind_root_of_named EQUAL 1 OR NOT blind_root_of_absent EQUAL 0)
    list(APPEND violations "blindness: the check of a use of SettingsRootOf in another file does not tell it from a file without it (${blind_root_of_named} ${blind_root_of_absent})")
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
