#pragma once
// The one reader of the mark of the calibration in force (#434; ADR-0048). Header only. The development window and the camera program ask
// this reader and no other, so that both give the same answer from the same files. It reads and makes nothing: no file is created,
// written, copied, moved or removed here, and the only reader of a file is ReadSmallFile.
//
//  ReadRecalibrationMark            the answer, from a RecalibrationMarkSource: one of the five RecalibrationMarkState of
//                                   recalibration_text.hpp. A record that is not found, cannot be read or is not the format is `unknown`,
//                                   and `unknown` is treated as unchecked (RecalibrationMarkIsUnchecked): the answer never falls on the
//                                   side of "checked" by being unable to read
//  RecalibrationFolderMarkSource    the source over a settings folder (and, for a calibration confirmed before the mark existed, over the
//                                   folder of the earlier records of the window)
//
// The answer, in the order that is asked:
//  1. no valid revision (no revisions folder, no revision), or a chain that cannot be read: `notCalibrated` for the first, `unknown` for
//     the second
//  2. the profile P of the revision in force; when no revision of the chain that has P is of the kind `recalibrated` (a profile that a
//     technician made: `created`, `migrated-from-v2`), the calibration is not one of ours: `notCalibrated`
//  3. the mark <settings>/wpd-recalibration-marks/<first 16 digits of P>.json, when it is a plain file in a plain folder, exactly the
//     format of recalibration_mark.hpp, and names P: `checked`, `unchecked` or `lineNotMet` by its kind
//  4. otherwise the record that the window kept before the mark existed (recalibration/confirmation.json in a run folder of the window's
//     capture records, the newest 200 runs, 4 KiB each), when it names the revision that first had P: `unchecked` (it said unverified) or
//     `checked`. Read only; it is never written here
//  5. otherwise `unknown`
// The key is the profile, so a revision that leaves the profile as it is (a hand adjustment, a change of values, a rollback within the profile,
// a saved estimate) keeps the answer of the calibration it was made on.
//
// This header names no place of the machine. The caller gives the settings folder and the folder of the earlier records, worked out from the
// application's own known folder like every other place of the window and the camera program.
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/phase0/experimental/recalibration_mark.hpp"
#include "a0/phase0/experimental/recalibration_text.hpp"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// One revision of the chain in force.
struct RecalibrationRevisionLink {
    std::uint32_t sequence{};
    std::string file_sha256;       // of the revision file
    std::string profile_sha256;    // of the profile that the revision names
    a0::m2::experimental::FixedCompositeRevisionKind kind{a0::m2::experimental::FixedCompositeRevisionKind::created};
    // The revision is a record of the new format (a v4 record: the reader sets `placement` exactly for it). Not used by the mark.
    bool new_format{false};
};

// What the reader needs to look at. Every function only reads. A source throws std::exception when it cannot answer; the reader treats that
// as "not found".
class RecalibrationMarkSource {
public:
    RecalibrationMarkSource()=default;
    RecalibrationMarkSource(const RecalibrationMarkSource&)=delete;
    RecalibrationMarkSource& operator=(const RecalibrationMarkSource&)=delete;
    virtual ~RecalibrationMarkSource()=default;
    // The chain in force, oldest first, as far as the reader of the revisions accepts it (unbroken from the first, each parent the SHA-256 of
    // the one before). Empty when there is no revision. Throws when the chain is broken or cannot be read.
    virtual std::vector<RecalibrationRevisionLink> ReadRevisionChain()=0;
    // The text of the mark `name`: nullopt unless it is a plain file, in a plain folder, of at most kMaximumRecalibrationMarkBytes, that was read whole.
    virtual std::optional<std::string> ReadMarkText(std::string_view name)=0;
    // What the window's earlier record says about the revision with this SHA-256: true when it said unverified, false when it said checked.
    // nullopt when there is none.
    virtual std::optional<bool> FindEarlierConfirmation(std::string_view revision_sha256)=0;
};

// The answer for the calibration in force (the list above).
[[nodiscard]] inline RecalibrationMarkState ReadRecalibrationMark(RecalibrationMarkSource& source){
    namespace m2e=a0::m2::experimental;
    std::vector<RecalibrationRevisionLink> chain;
    try{chain=source.ReadRevisionChain();}
    catch(const std::exception&){return RecalibrationMarkState::unknown;}
    if(chain.empty())return RecalibrationMarkState::not_calibrated;
    const auto& profile=chain.back().profile_sha256;
    const auto first=std::find_if(chain.begin(),chain.end(),[&](const RecalibrationRevisionLink& link){
        return link.profile_sha256==profile && link.kind==m2e::FixedCompositeRevisionKind::recalibrated;});
    if(first==chain.end())return RecalibrationMarkState::not_calibrated;
    try{
        if(const auto name=RecalibrationMarkFileName(profile))
            if(const auto text=source.ReadMarkText(*name))
                if(const auto kind=ReadRecalibrationMarkRecord(*text,profile))return RecalibrationMarkStateOfKind(*kind);
    }catch(const std::exception&){}
    try{
        if(const auto unverified=source.FindEarlierConfirmation(first->file_sha256))
            return *unverified?RecalibrationMarkState::unchecked:RecalibrationMarkState::checked;
    }catch(const std::exception&){}
    return RecalibrationMarkState::unknown;
}

namespace recalibration_mark_reader_detail {
// The whole of a plain file of at most `limit` bytes; nullopt for anything else (a link, a folder, a junction, a file that is too large or
// that cannot be read whole).
inline std::optional<std::string> ReadSmallFile(const std::filesystem::path& file,std::uintmax_t limit){
    namespace fs=std::filesystem;
    std::error_code ec;
    const auto status=fs::symlink_status(file,ec);
    if(ec || status.type()!=fs::file_type::regular)return std::nullopt;
    const auto size=fs::file_size(file,ec);
    if(ec || size>limit)return std::nullopt;
    std::ifstream in(file,std::ios::binary);
    if(!in)return std::nullopt;
    std::string text(static_cast<std::size_t>(size),'\0');
    in.read(text.data(),static_cast<std::streamsize>(text.size()));
    if(static_cast<std::size_t>(in.gcount())!=text.size())return std::nullopt;
    return text;
}
// A folder that is a folder and not a link, a junction or a file.
inline bool IsPlainFolder(const std::filesystem::path& folder){
    std::error_code ec;
    const auto status=std::filesystem::symlink_status(folder,ec);
    return !ec && status.type()==std::filesystem::file_type::directory;
}
// How many runs of the earlier records are looked at, and how large a record may be.
inline constexpr std::size_t kMaximumEarlierRuns=200;
inline constexpr std::uintmax_t kMaximumEarlierRecordBytes=4096;
}

// The source over folders: the settings folder (the revisions folder and the marks folder in it) and the folder of the earlier records.
class RecalibrationFolderMarkSource final : public RecalibrationMarkSource {
public:
    // `earlier_records_root` may be empty: then no earlier record is looked at.
    RecalibrationFolderMarkSource(std::filesystem::path settings_folder,std::filesystem::path earlier_records_root,
        a0::m2::experimental::FixedCompositeSha256 hash):
        settings_(std::move(settings_folder)),earlier_(std::move(earlier_records_root)),hash_(std::move(hash)){}
    std::vector<RecalibrationRevisionLink> ReadRevisionChain() override{
        namespace m2e=a0::m2::experimental;
        using recalibration_mark_reader_detail::ReadSmallFile;
        if(!hash_)throw std::invalid_argument("no SHA-256 provider");
        const auto revisions=settings_/std::string(m2e::kFixedCompositeRevisionFolderName);
        // The reader of the revisions says whether the chain holds (gaps, parents, the profile beside the file) and which file is in force.
        const auto active=m2e::LoadActiveFixedCompositeRevisionV3(revisions,hash_);
        if(!active)return {};
        std::vector<RecalibrationRevisionLink> chain;
        for(std::uint32_t sequence=1;sequence<=active->condition.revision.sequence;++sequence){
            const auto text=ReadSmallFile(revisions/m2e::FixedCompositeRevisionFileName(sequence),m2e::kMaximumFixedCompositeConditionV3Bytes);
            if(!text)throw std::runtime_error("a revision of the chain could not be read");
            const auto condition=m2e::ParseFixedCompositeConditionV3(*text);
            RecalibrationRevisionLink link;
            link.sequence=sequence;
            link.file_sha256=hash_(std::vector<unsigned char>(text->begin(),text->end()));
            link.profile_sha256=condition.source.profile_file_sha256;
            link.kind=condition.revision.change.kind;
            link.new_format=condition.placement.has_value();
            chain.push_back(std::move(link));
        }
        if(chain.empty() || chain.back().file_sha256!=active->file_sha256)throw std::runtime_error("the chain does not end in the revision in force");
        return chain;
    }
    std::optional<std::string> ReadMarkText(std::string_view name) override{
        using recalibration_mark_reader_detail::IsPlainFolder;
        using recalibration_mark_reader_detail::ReadSmallFile;
        if(name.empty() || name.find_first_of("/\\:")!=std::string_view::npos)return std::nullopt;
        const auto folder=settings_/std::string(kRecalibrationMarkFolderName);
        if(!IsPlainFolder(folder))return std::nullopt;
        return ReadSmallFile(folder/std::string(name),kMaximumRecalibrationMarkBytes);
    }
    std::optional<bool> FindEarlierConfirmation(std::string_view revision_sha256) override{
        namespace fs=std::filesystem;
        using recalibration_mark_reader_detail::IsPlainFolder;
        using recalibration_mark_reader_detail::ReadSmallFile;
        if(earlier_.empty() || !IsRecalibrationSha256(revision_sha256) || !IsPlainFolder(earlier_))return std::nullopt;
        std::vector<fs::path> runs;
        std::error_code ec;
        for(fs::directory_iterator it(earlier_,ec),end;!ec && it!=end;it.increment(ec)){
            std::error_code entry_ec;
            const auto status=it->symlink_status(entry_ec);
            if(!entry_ec && status.type()==fs::file_type::directory)runs.push_back(it->path());
        }
        std::sort(runs.begin(),runs.end(),[](const fs::path& a,const fs::path& b){return a.filename().native()>b.filename().native();});
        if(runs.size()>recalibration_mark_reader_detail::kMaximumEarlierRuns)runs.resize(recalibration_mark_reader_detail::kMaximumEarlierRuns);
        for(const auto& run:runs){
            const auto folder=run/"recalibration";
            if(!IsPlainFolder(folder))continue;
            const auto text=ReadSmallFile(folder/"confirmation.json",recalibration_mark_reader_detail::kMaximumEarlierRecordBytes);
            if(!text)continue;
            const auto record=ParseRecalibrationConfirmation(*text);
            if(record && record->revision_sha256==revision_sha256)return record->unverified;
        }
        return std::nullopt;
    }
private:
    std::filesystem::path settings_,earlier_;
    a0::m2::experimental::FixedCompositeSha256 hash_;
};

// The answer for the settings folder `settings_folder`, with the earlier records of the window in `earlier_records_root` (empty: none).
[[nodiscard]] inline RecalibrationMarkState ReadRecalibrationMarkFromFolders(const std::filesystem::path& settings_folder,
    const std::filesystem::path& earlier_records_root,const a0::m2::experimental::FixedCompositeSha256& hash){
    RecalibrationFolderMarkSource source(settings_folder,earlier_records_root,hash);
    return ReadRecalibrationMark(source);
}
}
