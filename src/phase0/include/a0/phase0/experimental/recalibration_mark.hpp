#pragma once
// The mark of a recalibrated calibration (#434; ADR-0048): the small record that says how the calibration in force was checked. Header only,
// no file access: this file is the record's name, its bytes and the decision from what was found. The one writer of the record is the
// confirmation core (recalibration_confirm_core.hpp) and the one reader is recalibration_mark_reader.hpp; both come here for the format.
//
// The record is one file per profile, named by the first 16 hex digits of the profile's SHA-256, in a folder beside the revisions:
//   <settings folder>/wpd-recalibration-marks/<16 digits>.json
//   {"schemaVersion":"a0.pair-recalibration-mark.v1","profileSha256":"<64 digits>","unverifiedKind":"none|unchecked|line-not-met"}
// It is keyed by the profile, not by a revision: a revision that does not change the profile (a hand adjustment, a change of values, a
// rollback within the profile, a saved estimate) leaves the mark where it is. It has no time, no run, no machine and no path. A calibration
// that was checked has a record too (`none`), so that a calibration with no record is told apart from one that was checked.
//
// The five states that a reader answers are RecalibrationMarkState of recalibration_text.hpp. When the record is not found or cannot be read
// the answer is `unknown`, which is treated as unchecked.
#include "a0/phase0/experimental/recalibration_text.hpp"
#include <cstddef>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace a0::phase0::experimental {

inline constexpr std::string_view kRecalibrationMarkFolderName="wpd-recalibration-marks";
inline constexpr std::string_view kRecalibrationMarkSchema="a0.pair-recalibration-mark.v1";
// What a reader takes: a larger file is not a record of this format.
inline constexpr std::size_t kMaximumRecalibrationMarkBytes=1024;
// The digits of the profile's SHA-256 that make the file name.
inline constexpr std::size_t kRecalibrationMarkNameDigits=16;

// A SHA-256 as the provider writes it: 64 lower-case hex digits.
[[nodiscard]] inline bool IsRecalibrationSha256(std::string_view text){
    if(text.size()!=64)return false;
    for(const char c:text)if(!((c>='0' && c<='9') || (c>='a' && c<='f')))return false;
    return true;
}

// "<first 16 digits>.json" for the profile's SHA-256; nullopt when it is not a SHA-256.
[[nodiscard]] inline std::optional<std::string> RecalibrationMarkFileName(std::string_view profile_sha256){
    if(!IsRecalibrationSha256(profile_sha256))return std::nullopt;
    return std::string(profile_sha256.substr(0,kRecalibrationMarkNameDigits))+".json";
}

// The bytes of the record. Throws std::invalid_argument when the profile's SHA-256 is not one.
[[nodiscard]] inline std::string FormatRecalibrationMark(std::string_view profile_sha256,RecalibrationUnverifiedKind kind){
    if(!IsRecalibrationSha256(profile_sha256))throw std::invalid_argument("the mark needs the profile's SHA-256");
    return "{\"schemaVersion\":\""+std::string(kRecalibrationMarkSchema)+"\",\"profileSha256\":\""+std::string(profile_sha256)+
        "\",\"unverifiedKind\":\""+std::string(RecalibrationUnverifiedKindCode(kind))+"\"}\n";
}

// What a record says, read for the profile `profile_sha256`. The text must be exactly what FormatRecalibrationMark makes for one of the three
// kinds: an empty text, a text that stops half way, another schema, another profile, an unknown kind, another layout and a text over
// kMaximumRecalibrationMarkBytes are all nullopt. A reader never guesses.
[[nodiscard]] inline std::optional<RecalibrationUnverifiedKind> ReadRecalibrationMarkRecord(std::string_view text,std::string_view profile_sha256){
    if(text.empty() || text.size()>kMaximumRecalibrationMarkBytes || !IsRecalibrationSha256(profile_sha256))return std::nullopt;
    for(const auto kind:{RecalibrationUnverifiedKind::none,RecalibrationUnverifiedKind::unchecked,RecalibrationUnverifiedKind::line_not_met})
        if(text==FormatRecalibrationMark(profile_sha256,kind))return kind;
    return std::nullopt;
}

// The state that a record of this kind means.
[[nodiscard]] inline RecalibrationMarkState RecalibrationMarkStateOfKind(RecalibrationUnverifiedKind kind){
    return kind==RecalibrationUnverifiedKind::line_not_met?RecalibrationMarkState::line_not_met:
        kind==RecalibrationUnverifiedKind::unchecked?RecalibrationMarkState::unchecked:RecalibrationMarkState::checked;
}

// The spelling of a state in the camera agent's answers (the optional part `calibration` of docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md,
// `inForce.mark`).
[[nodiscard]] inline std::string_view RecalibrationMarkStateCode(RecalibrationMarkState state){
    switch(state){
    case RecalibrationMarkState::not_calibrated:return "notCalibrated";
    case RecalibrationMarkState::checked:return "checked";
    case RecalibrationMarkState::unchecked:return "unchecked";
    case RecalibrationMarkState::line_not_met:return "lineNotMet";
    case RecalibrationMarkState::unknown:return "unknown";
    }
    return "unknown";
}
}
