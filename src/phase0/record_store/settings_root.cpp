// The types of agent_settings.hpp: the root of the settings folder and the two checked names. The root has one maker,
// ForSameKnownFolder, which works the place out from the capture records root and asks nothing of the system itself.

#include "detail/path_ops.hpp"

#include "a0/phase0/record_store/agent_settings.hpp"

#include <algorithm>
#include <cwctype>
#include <string>
#include <string_view>
#include <utility>

namespace fs = std::filesystem;

namespace a0::phase0::record_store {
namespace {

constexpr wchar_t kSettingsFolderName[] = L"phase0";
constexpr std::uint32_t kLastRevisionNumber = 999999;

// The settings root is a sibling of the capture records root (operator-wpd), so it is never longer than the limit of its own places when
// the records root is within its limit.
static_assert(detail::kMaxRootChars - (sizeof("operator-wpd") - 1) + (sizeof(kSettingsFolderName) / sizeof(wchar_t) - 1) <=
    detail::kMaxSettingsRootChars);

// The start of the text of a refusal of the settings root; the checks of the root that it shares with the capture records root are given it.
constexpr char kRefusedHead[] = "settings root cannot be used: ";

[[noreturn]] void Refuse(const char* reason) {
    throw RecordStoreError(std::string(kRefusedHead) + reason);
}

std::wstring Lowered(const fs::path& path) {
    std::wstring text = path.lexically_normal().native();
    std::transform(text.begin(), text.end(), text.begin(), [](wchar_t value) {
        return static_cast<wchar_t>(std::towlower(value));
    });
    while (text.size() > 3 && (text.back() == L'\\' || text.back() == L'/')) text.pop_back();
    return text;
}

// True when `inner` is `outer` or below it (compared without case, on normalized text).
bool IsSameOrInside(const fs::path& inner, const fs::path& outer) {
    const std::wstring a = Lowered(inner);
    const std::wstring b = Lowered(outer);
    if (a == b) return true;
    return a.size() > b.size() && a.compare(0, b.size(), b) == 0 && a[b.size()] == L'\\';
}

bool IsHexDigit(char value) noexcept {
    return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f');
}

} // namespace

TrustedSettingsRoot::TrustedSettingsRoot(fs::path path) : path_(std::move(path)) {}

const fs::path& TrustedSettingsRoot::Path() const noexcept { return path_; }

TrustedSettingsRoot TrustedSettingsRoot::ForSameKnownFolder(const TrustedRecordRoot& records) {
    return detail::Guarded([&] {
        const fs::path records_path = records.Path();
        const fs::path parent = records_path.parent_path();
        if (parent.empty() || parent == records_path) Refuse("the capture records root has no folder above it");
        const fs::path root = parent / kSettingsFolderName;
        // The same text and place checks as the capture records root, with the limit of the places written here. A root that cannot be
        // normalized is refused by these checks, not taken as "not inside".
        detail::CheckRootText(records_path, detail::kMaxRootChars);
        detail::CheckRootText(root, detail::kMaxSettingsRootChars, kRefusedHead);
        if (IsSameOrInside(root, records_path) || IsSameOrInside(records_path, root)) Refuse("it overlaps the capture records root");
        detail::CheckRootPlace(root, kRefusedHead);
        // Nothing is made: the folder must be there already, as a plain folder.
        std::error_code type_error;
        if (!fs::is_directory(root, type_error) || type_error) Refuse("the settings folder is not there");
        return TrustedSettingsRoot(root);
    });
}

RevisionNumber::RevisionNumber(std::uint32_t value) : value_(value) {}

std::optional<RevisionNumber> RevisionNumber::Check(std::uint32_t value) {
    if (value < 1 || value > kLastRevisionNumber) return std::nullopt;
    return RevisionNumber(value);
}

std::uint32_t RevisionNumber::Value() const noexcept { return value_; }

ProfileSha256::ProfileSha256(std::string value) : value_(std::move(value)) {}

std::optional<ProfileSha256> ProfileSha256::Check(std::string_view value) {
    if (value.size() != 64 || !std::all_of(value.begin(), value.end(), IsHexDigit)) return std::nullopt;
    return ProfileSha256(std::string(value));
}

const std::string& ProfileSha256::Str() const noexcept { return value_; }

} // namespace a0::phase0::record_store
