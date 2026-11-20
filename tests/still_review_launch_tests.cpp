// The arguments of the saved-JPEG inspector, read and written (still_review_launch.hpp). Pure: no window, no file, no process.
// The window's own reading of its arguments is the function checked here, and the command line that starts it is made by the
// function checked here: each command line made is read back the way the system reads a command line (CommandLineToArgvW) and
// through the window's reader.
#include "a0/phase0/experimental/still_review_launch.hpp"
#include <Windows.h>
#include <shellapi.h>
#include <filesystem>
#include <iostream>
#include <source_location>
#include <string>
#include <vector>

using namespace a0::phase0::experimental;
namespace fs=std::filesystem;

namespace {
int checks=0,failures=0;
void Check(bool value,std::source_location where=std::source_location::current()){
    ++checks;if(!value){++failures;std::cerr<<"check failed at line "<<where.line()<<'\n';}
}
template<class F> bool Throws(F call){try{call();}catch(const std::invalid_argument&){return true;}catch(const std::exception&){return false;}return false;}
using Args=std::vector<std::wstring>;

// The accepted shapes: what each is read as.
void Shapes(){
    struct Case {Args args;StillReviewSource source;bool open;StillReviewSmoke smoke;};
    const std::vector<Case> cases{
        {{L"--report",L"R"},StillReviewSource::report,false,StillReviewSmoke::none},
        {{L"--report",L"R",L"--smoke"},StillReviewSource::report,false,StillReviewSmoke::plain},
        {{L"--report",L"R",L"--seam-crops-smoke"},StillReviewSource::report,false,StillReviewSmoke::crops},
        {{L"--report",L"R",L"--open-seam-crops"},StillReviewSource::report,true,StillReviewSmoke::none},
        {{L"--report",L"R",L"--open-seam-crops",L"--seam-crops-smoke"},StillReviewSource::report,true,StillReviewSmoke::crops},
        {{L"--session",L"W"},StillReviewSource::session,false,StillReviewSmoke::none},
        {{L"--session",L"W",L"--resume-smoke"},StillReviewSource::session,false,StillReviewSmoke::resume}};
    Check(cases.size()==7);
    for(const auto& c:cases){
        const auto read=StillReviewArgsOf(c.args);
        Check(read.source==c.source && read.open_seam_crops==c.open && read.smoke==c.smoke);
        Check(read.path==fs::path(c.source==StillReviewSource::report?L"R":L"W"));
        // The kind of run asked for is the same through the function that does not throw.
        Check(SmokeKindOf(c.args)==c.smoke);
    }
    // The shape of a person's window has the arguments of a test run and is not one: the count of the arguments says nothing.
    const Args person{L"--report",L"R",L"--open-seam-crops"},test_run{L"--report",L"R",L"--seam-crops-smoke"};
    Check(person.size()==test_run.size() && StillReviewArgsOf(person).smoke==StillReviewSmoke::none && StillReviewArgsOf(test_run).smoke==StillReviewSmoke::crops);
    Check(SmokeKindOf(person)==StillReviewSmoke::none);
}

// Every other shape is a usage error.
void Usage(){
    const std::vector<Args> bad{
        {},                                                                         // nothing
        {L"--report"},                                                              // no path
        {L"--session"},
        {L"--report",L""},                                                          // an empty path
        {L"--report",L"R",L"--unknown"},                                            // a flag that is not known
        {L"--report",L"R",L"--open-seam-crops",L"--smoke"},                         // the person's window as the plain smoke
        {L"--report",L"R",L"--smoke",L"--open-seam-crops"},
        {L"--report",L"R",L"--seam-crops-smoke",L"--open-seam-crops"},              // the flags in the other order
        {L"--session",L"W",L"--open-seam-crops"},                                   // a work file has no crops to open on
        {L"--session",L"W",L"--smoke"},
        {L"--report",L"R",L"--resume-smoke"},
        {L"--smoke",L"--report",L"R"},                                              // a flag before the report
        {L"--open-seam-crops",L"--report",L"R"},
        {L"R"},
        {L"R",L"--report"},
        {L"--report",L"R",L"--smoke",L"--smoke"},                                   // one argument too many
        {L"--report",L"R",L"--open-seam-crops",L"--seam-crops-smoke",L"--smoke"},
        {L"--session",L"W",L"--resume-smoke",L"--resume-smoke"},
        {L"--evaluation-inputs"}};
    for(const auto& args:bad)Check(Throws([&]{(void)StillReviewArgsOf(args);}));
    // A refused shape that names a test run is reported as that run (never shown to a person); one that does not is none.
    Check(SmokeKindOf({L"--report",L"R",L"--smoke",L"--smoke"})==StillReviewSmoke::plain);
    Check(SmokeKindOf({L"--report",L"R",L"--open-seam-crops",L"--smoke"})==StillReviewSmoke::plain);
    Check(SmokeKindOf({L"--session",L"W",L"--smoke",L"--resume-smoke"})==StillReviewSmoke::resume);
    Check(SmokeKindOf({L"--report",L"R",L"--unknown"})==StillReviewSmoke::none);
    Check(SmokeKindOf({})==StillReviewSmoke::none);
    Check(SmokeKindOf({L"--report"})==StillReviewSmoke::none);
}

// A command line read the way the system reads one.
std::vector<std::wstring> ArgvOf(const std::wstring& command){
    int count=0;
    LPWSTR* argv=CommandLineToArgvW(command.c_str(),&count);
    std::vector<std::wstring> out;
    if(argv){for(int i=0;i<count;++i)out.emplace_back(argv[i]);LocalFree(argv);}
    return out;
}
fs::path ReportIn(const fs::path& folder){return folder/L"uncalibrated-review.json";}

// The command line made for a report is read back as the same two paths (and the flag), whatever the paths hold, and the window's reader
// reads it as a window for a person: not a test run.
void RoundTrips(){
    const fs::path exe=L"C:\\Program Files\\A0\\A0CameraStitcher.StillReview.exe";
    std::wstring long_folder=L"C:\\";
    for(int i=0;i<20;++i)long_folder+=L"segment-of-twenty-ch\\";
    Check(long_folder.size()>260);
    const std::vector<std::pair<std::string,fs::path>> reports{
        {"no space",ReportIn(L"C:\\reviews\\run1\\review")},
        {"space",ReportIn(L"C:\\my reviews\\run 1\\review")},
        {"non-ASCII",ReportIn(L"C:\\\u539f\u5bf8\u78ba\u8a8d\\\u30ec\u30d3\u30e5\u30fc")},
        {"space and non-ASCII",ReportIn(L"C:\\\u539f\u5bf8 \u78ba\u8a8d\\\u30ec\u30d3\u30e5\u30fc \u4e00")},
        {"& ^ % ( )",ReportIn(L"C:\\a&b\\c^d\\100%\\(x)\\review")},
        {"past 260 characters",ReportIn(long_folder+L"review")},
        {"inspector with a space",ReportIn(L"C:\\reviews\\run1\\review")}};
    Check(reports.size()==7);
    for(const bool open:{false,true}){
        for(size_t i=0;i<reports.size();++i){
            const auto& [name,report]=reports[i];
            // The seventh is made with an inspector whose path has a space (the others have one too; this one also has non-ASCII letters).
            const fs::path inspector=i==6?fs::path(L"C:\\Program Files\\\u30c4\u30fc\u30eb A0\\A0CameraStitcher.StillReview.exe"):exe;
            const auto command=InspectorCommandLineOf(inspector,report,open);
            const auto argv=ArgvOf(command);
            const size_t count=open?4:3;
            Check(argv.size()==count);
            if(argv.size()!=count){std::cerr<<"round trip failed for: "<<name<<'\n';continue;}
            Check(argv[0]==inspector.wstring() && argv[1]==L"--report" && argv[2]==report.wstring());
            if(open)Check(argv[3]==L"--open-seam-crops");
            // Through the window's reader (the arguments after the program name).
            const auto read=StillReviewArgsOf(Args(argv.begin()+1,argv.end()));
            Check(read.source==StillReviewSource::report && read.smoke==StillReviewSmoke::none && read.path==report && read.open_seam_crops==open);
            Check(SmokeKindOf(Args(argv.begin()+1,argv.end()))==StillReviewSmoke::none);
            // The test-run form is the same line with the flag added.
            const auto as_test=ArgvOf(command+L" --seam-crops-smoke");
            Check(as_test.size()==count+1 && as_test.back()==L"--seam-crops-smoke");
        }
    }
}

// What is not made: an empty path, a relative path, a quote in the path, and a file that is not a saved review's report.
void Refusals(){
    const fs::path exe=L"C:\\A0\\StillReview.exe",report=ReportIn(L"C:\\reviews\\run1\\review");
    Check(InspectorCommandLineOf(exe,report,false).find(L"uncalibrated-review.json")!=std::wstring::npos);
    for(const bool open:{false,true}){
        Check(Throws([&]{(void)InspectorCommandLineOf(exe,fs::path(),open);}));                                              // empty
        Check(Throws([&]{(void)InspectorCommandLineOf(exe,fs::path(L"review\\uncalibrated-review.json"),open);}));          // relative
        Check(Throws([&]{(void)InspectorCommandLineOf(exe,fs::path(L"C:uncalibrated-review.json"),open);}));                // drive-relative
        Check(Throws([&]{(void)InspectorCommandLineOf(exe,ReportIn(L"C:\\reviews\\a\"b\\review"),open);}));                   // a quote
        Check(Throws([&]{(void)InspectorCommandLineOf(exe,fs::path(L"C:\\reviews\\run1\\review\\other.json"),open);}));      // not the report file
        Check(Throws([&]{(void)InspectorCommandLineOf(exe,fs::path(L"C:\\reviews\\run1\\review\\uncalibrated-review.json.partial"),open);}));
        // The inspector's own path obeys the same rule.
        Check(Throws([&]{(void)InspectorCommandLineOf(fs::path(),report,open);}));
        Check(Throws([&]{(void)InspectorCommandLineOf(fs::path(L"StillReview.exe"),report,open);}));
        Check(Throws([&]{(void)InspectorCommandLineOf(fs::path(L"C:\\a\"b\\StillReview.exe"),report,open);}));
    }
}
}

int main(){
    try{
        Shapes();Usage();RoundTrips();Refusals();
    }catch(const std::exception& error){std::cerr<<"exception: "<<error.what()<<'\n';++failures;}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
