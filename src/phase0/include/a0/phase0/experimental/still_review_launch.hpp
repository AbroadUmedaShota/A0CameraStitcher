#pragma once
// The command line of the saved-JPEG inspector (StillReview), in both directions: how the window reads the arguments it was started with,
// and how a caller that starts it writes them. Pure: no window, no file, no clock, no process.
//
// What a window is, of the arguments, is decided here in one place and nowhere else. In particular whether the window is a test run (a
// smoke) comes from the flag that says so and never from how many arguments there are: a window started by a person with the flag that
// opens it on the seam crops has as many arguments as a smoke run has.
#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::experimental {

// The report file a saved review is always written under; a caller starting the inspector on a report names this file.
inline constexpr std::wstring_view kStillReviewReportFileName=L"uncalibrated-review.json";

enum class StillReviewSource {report,session};
// none: a window for a person. The others are test runs that act on the window and close it themselves.
enum class StillReviewSmoke {none,plain,crops,resume};

struct StillReviewArgs {
    StillReviewSource source{StillReviewSource::report};
    std::filesystem::path path;      // the report (source report) or the work file (source session)
    bool open_seam_crops{};          // the first view is the seam's top, middle and bottom
    StillReviewSmoke smoke{StillReviewSmoke::none};
};

namespace still_review_launch_detail {
inline constexpr std::wstring_view kReport=L"--report",kSession=L"--session",kOpenSeamCrops=L"--open-seam-crops",kSmoke=L"--smoke",
    kCropsSmoke=L"--seam-crops-smoke",kResumeSmoke=L"--resume-smoke";
inline std::wstring Quoted(std::wstring_view argument) {
    // The rule of CommandLineToArgvW: the argument in quotes, a quote inside it with a backslash before it, and the backslashes that
    // come right before a quote (or before the closing quote) doubled.
    std::wstring out=L"\"";
    size_t backslashes=0;
    for(const wchar_t c:argument){
        if(c==L'\\'){++backslashes;continue;}
        if(c==L'"'){out.append(backslashes*2+1,L'\\');out+=L'"';backslashes=0;continue;}
        out.append(backslashes,L'\\');backslashes=0;out+=c;
    }
    out.append(backslashes*2,L'\\');
    out+=L'"';
    return out;
}
}

// The arguments of a window (what follows the program name), or std::invalid_argument for any other shape. The accepted shapes:
//   --report <report>
//   --report <report> --smoke
//   --report <report> --seam-crops-smoke
//   --report <report> --open-seam-crops                         (the shape a person's window is started with)
//   --report <report> --open-seam-crops --seam-crops-smoke      (the same window, run as a test)
//   --session <work file>
//   --session <work file> --resume-smoke
// The other commands of the executable (the evaluation inputs, the exports, the conditions) are not windows and are told apart before.
[[nodiscard]] inline StillReviewArgs StillReviewArgsOf(const std::vector<std::wstring>& args) {
    namespace d=still_review_launch_detail;
    const auto usage=[]{return std::invalid_argument("usage: StillReview --report <report> [--open-seam-crops] [--smoke | --seam-crops-smoke] | --session <work file> [--resume-smoke]");};
    if(args.size()<2 || args.size()>4 || args[1].empty())throw usage();
    StillReviewArgs result;
    result.path=std::filesystem::path(args[1]);
    if(args[0]==d::kSession){
        result.source=StillReviewSource::session;
        if(args.size()==2)return result;
        if(args.size()==3 && args[2]==d::kResumeSmoke){result.smoke=StillReviewSmoke::resume;return result;}
        throw usage();
    }
    if(args[0]!=d::kReport)throw usage();
    const std::vector<std::wstring> rest(args.begin()+2,args.end());
    if(rest.empty())return result;
    if(rest.size()==1){
        if(rest[0]==d::kSmoke){result.smoke=StillReviewSmoke::plain;return result;}
        if(rest[0]==d::kCropsSmoke){result.smoke=StillReviewSmoke::crops;return result;}
        if(rest[0]==d::kOpenSeamCrops){result.open_seam_crops=true;return result;}
        throw usage();
    }
    if(rest.size()==2 && rest[0]==d::kOpenSeamCrops && rest[1]==d::kCropsSmoke){result.open_seam_crops=true;result.smoke=StillReviewSmoke::crops;return result;}
    throw usage();
}

// Which kind of run the arguments ask for, without throwing: what decides whether a failure to open is shown to a person (a message box) or
// only reported. A shape that is not accepted but names a test run is that test run (it is reported, never shown); every other shape, the
// ones a person starts with included, is none.
[[nodiscard]] inline StillReviewSmoke SmokeKindOf(const std::vector<std::wstring>& args) noexcept {
    namespace d=still_review_launch_detail;
    try{
        return StillReviewArgsOf(args).smoke;
    }catch(const std::exception&){
        const auto has=[&](std::wstring_view flag){return std::any_of(args.begin(),args.end(),[&](const std::wstring& a){return a==flag;});};
        if(has(d::kResumeSmoke))return StillReviewSmoke::resume;
        if(has(d::kCropsSmoke))return StillReviewSmoke::crops;
        if(has(d::kSmoke))return StillReviewSmoke::plain;
        return StillReviewSmoke::none;
    }
}

// The command line that starts the inspector on one saved report: `"<exe>" --report "<report>"`, with ` --open-seam-crops` when the window is
// to open on the seam crops. Each path is quoted by the rule of CommandLineToArgvW, so that reading it back gives the same two paths whatever
// they hold (spaces, non-ASCII letters, & ^ % ( ), a length past 260). Both paths are absolute; the report is the file a review is
// written under (kStillReviewReportFileName); a path with a quote in it is refused. std::invalid_argument for anything else.
[[nodiscard]] inline std::wstring InspectorCommandLineOf(const std::filesystem::path& executable,const std::filesystem::path& report,bool open_seam_crops) {
    namespace d=still_review_launch_detail;
    const auto valid=[](const std::filesystem::path& path){
        const auto text=path.wstring();
        return !text.empty() && path.is_absolute() && text.find(L'"')==std::wstring::npos && text.find(L'\0')==std::wstring::npos;
    };
    if(!valid(executable))throw std::invalid_argument("the inspector must be named by an absolute path without a quote");
    if(!valid(report))throw std::invalid_argument("the report must be named by an absolute path without a quote");
    if(report.filename().wstring()!=kStillReviewReportFileName)throw std::invalid_argument("the report must be a saved review's report file");
    std::wstring line=d::Quoted(executable.wstring())+L" "+std::wstring(d::kReport)+L" "+d::Quoted(report.wstring());
    if(open_seam_crops)line+=L" "+std::wstring(d::kOpenSeamCrops);
    return line;
}
}
