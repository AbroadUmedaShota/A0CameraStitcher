// Contracts of the placement records in the settings store (src/phase0/record_store, agent_settings.hpp: RigLayoutNumber,
// PublishRigLayoutExclusive, ReadRigLayout). The text of a record is tested in rig_layout_record_tests.cpp; this program only sees bytes.
//
// Like record_store_contract_tests.cpp, this program links the store, the path-taking functions and the test answers for the root check. A
// settings folder is made inside a temporary folder, so no file outside that folder is touched and the real settings folder is never opened.

#include "a0/phase0/record_store/agent_records.hpp"
#include "a0/phase0/record_store/agent_settings.hpp"
#include "a0/phase0/record_store/caller_paths.hpp"
#include "record_root_test_seam.hpp"

#include "detail/path_ops.hpp"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

using namespace a0::phase0::record_store;
namespace seam = a0::phase0::record_store::test_seam;
namespace fs = std::filesystem;

int checks = 0;
int failures = 0;

void Check(bool condition, std::string_view message) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

bool Throws(const std::function<void()>& action) {
    try {
        action();
    } catch (...) {
        return true;
    }
    return false;
}

bool ThrowsRecordStoreError(const std::function<void()>& action) {
    try {
        action();
    } catch (const RecordStoreError&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

// A temporary folder that is removed at the end. Only a folder that this program made is removed.
class TempSandbox final {
public:
    TempSandbox() {
        static std::atomic<unsigned long long> sequence{};
        parent_ = fs::absolute(fs::temp_directory_path()).lexically_normal();
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root_ = parent_ / ("a0-rig-layout-store-" + std::to_string(stamp) + "-" + std::to_string(++sequence));
        if (root_.parent_path() != parent_ || root_.filename().empty()) throw std::runtime_error("test sandbox path escaped temporary parent");
        fs::create_directory(root_);
    }
    ~TempSandbox() {
        const fs::path normalized = fs::absolute(root_).lexically_normal();
        if (normalized.parent_path() != parent_ || normalized.filename().empty()) return;
        std::error_code ignored;
        fs::remove_all(normalized, ignored);
    }
    TempSandbox(const TempSandbox&) = delete;
    TempSandbox& operator=(const TempSandbox&) = delete;
    [[nodiscard]] fs::path Child(std::string_view name) const { return root_ / std::string(name); }

private:
    fs::path parent_;
    fs::path root_;
};

std::vector<unsigned char> Bytes(std::string_view text) { return std::vector<unsigned char>(text.begin(), text.end()); }

std::vector<unsigned char> ReadAll(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::vector<unsigned char>(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

void PlaceFile(const fs::path& path, std::string_view text) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
}

bool Exists(const fs::path& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// Every path under a folder with the size of every file: what changed is what differs.
std::map<std::string, std::uintmax_t> Snapshot(const fs::path& directory) {
    std::map<std::string, std::uintmax_t> result;
    std::error_code error;
    for (fs::recursive_directory_iterator iterator(directory, error), end; !error && iterator != end; iterator.increment(error)) {
        std::error_code type_error;
        result[iterator->path().lexically_relative(directory).generic_string()] =
            iterator->is_directory(type_error) ? 0U : iterator->file_size(type_error) + 1U;
    }
    return result;
}

// <known folder>\A0CameraStitcher with its phase0 folder and the first revision, as a technician's first set-up leaves them.
class SettingsFixture final {
public:
    SettingsFixture() : base_(box_.Child("A0CameraStitcher")) {
        seam::SetKnownFolderBase(base_);
        seam::SetDriveType(3);
        phase0_ = base_ / "phase0";
        fs::create_directories(phase0_ / "wpd-fixed-composite-revisions");
        PlaceFile(phase0_ / "wpd-fixed-composite-revisions" / "r000001.json", "first");
    }
    [[nodiscard]] TrustedSettingsRoot Root() const {
        const TrustedRecordRoot records = TrustedRecordRoot::ForKnownFolder();
        return TrustedSettingsRoot::ForSameKnownFolder(records);
    }
    [[nodiscard]] const fs::path& Phase0() const noexcept { return phase0_; }
    [[nodiscard]] fs::path Folder() const { return phase0_ / "wpd-rig-layouts"; }
    [[nodiscard]] const TempSandbox& Box() const noexcept { return box_; }

private:
    TempSandbox box_;
    fs::path base_;
    fs::path phase0_;
};

std::string RecordName(std::uint32_t number) {
    const std::string digits = std::to_string(number);
    return "l" + std::string(6 - digits.size(), '0') + digits + ".json";
}

// The bytes that stand for a record (the store keeps bytes; it does not read them).
std::vector<unsigned char> RecordBytes(std::uint32_t number) {
    return Bytes("{\"record\":" + std::to_string(number) + "}\n");
}

SettingsPublished Publish(const TrustedSettingsRoot& root, std::uint32_t number, const std::vector<unsigned char>& bytes) {
    const auto checked = RigLayoutNumber::Check(number);
    if (!checked) throw std::runtime_error("test number is not a record number");
    return PublishRigLayoutExclusive(root, *checked, bytes);
}

void TestNumber() {
    Check(!RigLayoutNumber::Check(0).has_value(), "number 0 is not a record number");
    Check(RigLayoutNumber::Check(1).has_value() && RigLayoutNumber::Check(1)->Value() == 1U, "number 1 is a record number");
    Check(RigLayoutNumber::Check(999999).has_value() && RigLayoutNumber::Check(999999)->Value() == 999999U, "number 999999 is a record number");
    Check(!RigLayoutNumber::Check(1000000).has_value(), "number 1000000 is not a record number");
    Check(!RigLayoutNumber::Check(0xFFFFFFFFU).has_value(), "the largest number is not a record number");
    Check(kMaximumRigLayoutBytes == 1024U, "a record is at most 1 KiB");
    static_assert(!std::is_default_constructible_v<RigLayoutNumber>);
    static_assert(!std::is_constructible_v<RigLayoutNumber, std::uint32_t>);
}

void TestNoFolder() {
    SettingsFixture fixture;
    const TrustedSettingsRoot root = fixture.Root();
    const RigLayoutFolder found = ReadRigLayout(root);
    Check(found.state == RigLayoutFolderState::none && found.bytes.empty() && found.newest_number == 0U, "without the folder nothing is read");
    Check(!Exists(fixture.Folder()), "and reading does not make the folder");
}

void TestFirstAndNext() {
    SettingsFixture fixture;
    const TrustedSettingsRoot root = fixture.Root();
    Check(Publish(root, 1, RecordBytes(1)) == SettingsPublished::placed, "the first record is placed");
    Check(fs::is_directory(fixture.Folder()), "the folder is made by the first record");
    Check(ReadAll(fixture.Folder() / RecordName(1)) == RecordBytes(1), "and the file holds the bytes");
    {
        const RigLayoutFolder found = ReadRigLayout(root);
        Check(found.state == RigLayoutFolderState::read && found.newest_number == 1U && found.bytes == RecordBytes(1), "the first record is read");
    }
    Check(Publish(root, 2, RecordBytes(2)) == SettingsPublished::placed, "the second record is placed");
    Check(Publish(root, 3, RecordBytes(3)) == SettingsPublished::placed, "the third record is placed");
    {
        const RigLayoutFolder found = ReadRigLayout(root);
        Check(found.state == RigLayoutFolderState::read && found.newest_number == 3U && found.bytes == RecordBytes(3),
            "only the highest record is read");
    }
    Check(ReadAll(fixture.Folder() / RecordName(1)) == RecordBytes(1) && ReadAll(fixture.Folder() / RecordName(2)) == RecordBytes(2),
        "the earlier records stay as they were");
}

void TestNoOverwriteNoSkip() {
    SettingsFixture fixture;
    const TrustedSettingsRoot root = fixture.Root();
    Publish(root, 1, RecordBytes(1));
    Publish(root, 2, RecordBytes(2));
    const auto before = Snapshot(fixture.Phase0());

    // The same bytes again are done and nothing is written; other bytes under the same number are refused and the file stays.
    Check(Publish(root, 2, RecordBytes(2)) == SettingsPublished::same_bytes, "the same bytes again are done");
    Check(Snapshot(fixture.Phase0()) == before, "and nothing is written");
    Check(ThrowsRecordStoreError([&] { (void)Publish(root, 2, Bytes("{\"other\":2}\n")); }), "other bytes under a number that is there are refused");
    Check(ReadAll(fixture.Folder() / RecordName(2)) == RecordBytes(2), "and the record stays");
    Check(Snapshot(fixture.Phase0()) == before, "and nothing else is written");

    // A number is never skipped.
    Check(ThrowsRecordStoreError([&] { (void)Publish(root, 4, RecordBytes(4)); }), "number 4 after number 2 is refused");
    Check(ThrowsRecordStoreError([&] { (void)Publish(root, 999999, RecordBytes(9)); }), "a number far ahead is refused");
    Check(Snapshot(fixture.Phase0()) == before, "and nothing is written for them");
}

void TestSecondWithoutFirst() {
    SettingsFixture fixture;
    const TrustedSettingsRoot root = fixture.Root();
    const auto before = Snapshot(fixture.Phase0());
    Check(ThrowsRecordStoreError([&] { (void)Publish(root, 2, RecordBytes(2)); }), "number 2 without number 1 is refused");
    Check(Snapshot(fixture.Phase0()) == before && !Exists(fixture.Folder()), "and the folder is not made for it");

    // A folder in the place of the record before it is not a record.
    fs::create_directories(fixture.Folder() / RecordName(1));
    Check(ThrowsRecordStoreError([&] { (void)Publish(root, 2, RecordBytes(2)); }), "a folder named like the record before it is refused");
}

void TestLengths() {
    SettingsFixture fixture;
    const TrustedSettingsRoot root = fixture.Root();
    Check(Throws([&] { (void)Publish(root, 1, {}); }), "an empty record is refused");
    Check(Throws([&] { (void)Publish(root, 1, std::vector<unsigned char>(1025, 'r')); }), "a record over 1 KiB is refused");
    Check(!Exists(fixture.Folder() / RecordName(1)), "and nothing is placed");
    Check(!Throws([&] { (void)Publish(root, 1, std::vector<unsigned char>(1024, 'r')); }), "a record of exactly 1 KiB is placed");
    Check(ReadRigLayout(root).state == RigLayoutFolderState::read && ReadRigLayout(root).bytes.size() == 1024U, "and read");
}

void TestUnreadableKinds() {
    // Each of the states below is a folder the reader cannot trust; it says so and puts no bytes out.
    const auto make = [](SettingsFixture& fixture, std::uint32_t records) {
        const TrustedSettingsRoot root = fixture.Root();
        for (std::uint32_t number = 1; number <= records; ++number) Publish(root, number, RecordBytes(number));
    };
    {
        SettingsFixture fixture;
        make(fixture, 3);
        fs::remove(fixture.Folder() / RecordName(2));
        const RigLayoutFolder found = ReadRigLayout(fixture.Root());
        Check(found.state == RigLayoutFolderState::unreadable && found.bytes.empty(), "a number missing below the highest is unreadable");
        Check(found.newest_number == 3U, "and the highest number seen is reported");
    }
    {
        // #464 M-2: a record appears only when its partial is moved to its name, so a partial above the highest is the remainder of
        // a write that did not finish. It is skipped like any other partial, and the highest record is read.
        SettingsFixture fixture;
        make(fixture, 2);
        PlaceFile(fixture.Folder() / "l000003.json.0123456789abcdef.partial", "{");
        const RigLayoutFolder found = ReadRigLayout(fixture.Root());
        Check(found.state == RigLayoutFolderState::read && found.newest_number == 2U && found.bytes == RecordBytes(2),
            "a partial file above the highest is a leftover that is skipped");
    }
    {
        SettingsFixture fixture;
        make(fixture, 2);
        PlaceFile(fixture.Folder() / "l000002.json.0123456789abcdef.partial", "{");
        PlaceFile(fixture.Folder() / "l000001.json.fedcba9876543210.partial", "{");
        const RigLayoutFolder found = ReadRigLayout(fixture.Root());
        Check(found.state == RigLayoutFolderState::read && found.newest_number == 2U && found.bytes == RecordBytes(2),
            "a partial file of a number up to the highest is a leftover that is skipped");
    }
    {
        SettingsFixture fixture;
        make(fixture, 2);
        PlaceFile(fixture.Folder() / "notes.txt", "x");
        Check(ReadRigLayout(fixture.Root()).state == RigLayoutFolderState::unreadable, "a file with another name is unreadable");
    }
    {
        SettingsFixture fixture;
        make(fixture, 2);
        PlaceFile(fixture.Folder() / "L000003.json", "x");
        Check(ReadRigLayout(fixture.Root()).state == RigLayoutFolderState::unreadable, "a name that only looks like a record is unreadable");
    }
    {
        SettingsFixture fixture;
        make(fixture, 2);
        PlaceFile(fixture.Folder() / "l000002.json.0123456789ABCDEF.partial", "x");
        Check(ReadRigLayout(fixture.Root()).state == RigLayoutFolderState::unreadable, "a partial with an upper-case tag is unreadable");
    }
    {
        SettingsFixture fixture;
        make(fixture, 2);
        fs::create_directories(fixture.Folder() / "sub");
        Check(ReadRigLayout(fixture.Root()).state == RigLayoutFolderState::unreadable, "a folder inside is unreadable");
    }
    {
        SettingsFixture fixture;
        make(fixture, 1);
        PlaceFile(fixture.Folder() / RecordName(1), std::string(1025, 'x'));
        const RigLayoutFolder found = ReadRigLayout(fixture.Root());
        Check(found.state == RigLayoutFolderState::unreadable && found.bytes.empty(), "a record over 1 KiB is unreadable");
    }
    {
        SettingsFixture fixture;
        make(fixture, 1);
        PlaceFile(fixture.Folder() / RecordName(1), "");
        Check(ReadRigLayout(fixture.Root()).state == RigLayoutFolderState::unreadable, "an empty record is unreadable");
    }
    {
        // The folder is a file.
        SettingsFixture fixture;
        PlaceFile(fixture.Folder(), "a file");
        Check(ReadRigLayout(fixture.Root()).state == RigLayoutFolderState::unreadable, "a file in the place of the folder is unreadable");
        Check(ThrowsRecordStoreError([&] { (void)Publish(fixture.Root(), 1, RecordBytes(1)); }), "and the first record is not placed there");
    }
    {
        // The folder is empty: there is no record, which is not a failure.
        SettingsFixture fixture;
        fs::create_directories(fixture.Folder());
        const RigLayoutFolder found = ReadRigLayout(fixture.Root());
        Check(found.state == RigLayoutFolderState::none && found.newest_number == 0U, "an empty folder holds no record");
        Check(Publish(fixture.Root(), 1, RecordBytes(1)) == SettingsPublished::placed, "and the first record can be placed in it");
    }
    {
        // #464 M-2: a partial file of number 1 and no record is a first write that did not finish. No record was placed, so the
        // folder holds no record, and the first record can still be placed beside the leftover.
        SettingsFixture fixture;
        fs::create_directories(fixture.Folder());
        PlaceFile(fixture.Folder() / "l000001.json.0123456789abcdef.partial", "{");
        const RigLayoutFolder found = ReadRigLayout(fixture.Root());
        Check(found.state == RigLayoutFolderState::none && found.newest_number == 0U && found.bytes.empty(),
            "a partial file of an otherwise empty folder is a leftover: the folder holds no record");
        Check(Publish(fixture.Root(), 1, RecordBytes(1)) == SettingsPublished::placed, "and the first record is placed beside it");
        const RigLayoutFolder after = ReadRigLayout(fixture.Root());
        Check(after.state == RigLayoutFolderState::read && after.newest_number == 1U && after.bytes == RecordBytes(1), "and then read");
    }
    {
        // #464 M-2: the partial of a malformed name is still a file with another name, whatever the leftover rule.
        SettingsFixture fixture;
        make(fixture, 1);
        PlaceFile(fixture.Folder() / "l000002.json.0123456789abcde.partial", "{");
        Check(ReadRigLayout(fixture.Root()).state == RigLayoutFolderState::unreadable, "a partial with a short tag is unreadable");
    }
}

void TestLeftoverPartialDoesNotStopTheNextWrite() {
    // #464 M-2: a write of record 2 that stopped after its partial was written left l000002.json.<tag>.partial. The highest record
    // (1) is still read, and the next write of number 2 is placed with a tag of its own; the leftover is neither read nor removed.
    SettingsFixture fixture;
    const TrustedSettingsRoot root = fixture.Root();
    Publish(root, 1, RecordBytes(1));
    const fs::path leftover = fixture.Folder() / "l000002.json.0123456789abcdef.partial";
    PlaceFile(leftover, "{\"half");
    {
        const RigLayoutFolder found = ReadRigLayout(root);
        Check(found.state == RigLayoutFolderState::read && found.newest_number == 1U && found.bytes == RecordBytes(1),
            "with a leftover partial of number 2 the record 1 is read");
    }
    Check(Publish(root, 2, RecordBytes(2)) == SettingsPublished::placed, "and the next record, number 2, is placed");
    Check(ReadAll(fixture.Folder() / RecordName(2)) == RecordBytes(2), "with its own bytes");
    Check(Exists(leftover) && ReadAll(leftover) == Bytes("{\"half"), "and the leftover stays as it was");
    {
        const RigLayoutFolder found = ReadRigLayout(root);
        Check(found.state == RigLayoutFolderState::read && found.newest_number == 2U && found.bytes == RecordBytes(2), "then record 2 is read");
    }
}

void TestReadWritesNothing() {
    SettingsFixture fixture;
    const TrustedSettingsRoot root = fixture.Root();
    Publish(root, 1, RecordBytes(1));
    Publish(root, 2, RecordBytes(2));
    const auto before = Snapshot(fixture.Phase0());
    for (int times = 0; times < 3; ++times) (void)ReadRigLayout(root);
    Check(Snapshot(fixture.Phase0()) == before, "reading does not change the settings folder");
}

void TestWriteTouchesOnlyItsFolder() {
    SettingsFixture fixture;
    const TrustedSettingsRoot root = fixture.Root();
    const auto before = Snapshot(fixture.Phase0());
    Publish(root, 1, RecordBytes(1));
    Publish(root, 2, RecordBytes(2));
    auto after = Snapshot(fixture.Phase0());
    for (const auto& [path, size] : before) {
        Check(after.count(path) == 1 && after[path] == size, "a file that was there is unchanged: " + path);
    }
    std::vector<std::string> added;
    for (const auto& entry : after) {
        if (before.count(entry.first) == 0) added.push_back(entry.first);
    }
    const std::vector<std::string> expected{"wpd-rig-layouts", "wpd-rig-layouts/l000001.json", "wpd-rig-layouts/l000002.json"};
    Check(added == expected, "only the folder and the two records are new (no partial file is left)");
}

void TestJunctionAndFolderChain() {
    // The record folder is a junction to a folder outside the settings folder: nothing is written through it and nothing is read.
    SettingsFixture fixture;
    const fs::path outside = fixture.Box().Child("outside");
    fs::create_directories(outside);
    PlaceFile(outside / RecordName(1), "outside");
    const fs::path link = fixture.Folder();
    // A directory junction needs no special right; the command is the system's own.
    const std::string command = "mklink /J \"" + link.string() + "\" \"" + outside.string() + "\" > NUL 2>&1";
    if (std::system(command.c_str()) != 0 || !Exists(link)) {
        Check(false, "the junction of the test could not be made");
        return;
    }
    Check(ReadRigLayout(fixture.Root()).state == RigLayoutFolderState::unreadable, "a junction in the place of the folder is unreadable");
    Check(Throws([&] { (void)Publish(fixture.Root(), 2, RecordBytes(2)); }), "and nothing is placed through it");
    Check(!Exists(outside / RecordName(2)), "so the folder outside has no new file");
    RemoveDirectoryW(link.c_str());
}

void TestPathLength() {
    // The longest name of the folder (the partial of the record) is within the longest relative path that the entrance allows.
    static_assert(detail::kLongestSettingsRigLayoutRelativeChars == 54);
    static_assert(detail::kLongestSettingsRigLayoutRelativeChars <= detail::kLongestSettingsRelativeChars);
    Check(detail::kLongestSettingsRelativeChars >= detail::kLongestSettingsRigLayoutRelativeChars, "the longest settings path covers the record folder");
}

} // namespace

int main() {
    try {
        TestNumber();
        TestNoFolder();
        TestFirstAndNext();
        TestNoOverwriteNoSkip();
        TestSecondWithoutFirst();
        TestLengths();
        TestUnreadableKinds();
        TestLeftoverPartialDoesNotStopTheNextWrite();
        TestReadWritesNothing();
        TestWriteTouchesOnlyItsFolder();
        TestJunctionAndFolderChain();
        TestPathLength();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: unexpected exception: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
