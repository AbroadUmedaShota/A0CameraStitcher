// The sentence of the level row without a window (d810_level_text.hpp). The development preview used to make the words of its level area
// inside its window code; the same functions are now called by the window and by any other host that shows the body's level. This test fixes:
//  - that the move changed no word: every reading of a grid (poses, ready or not, collecting, visible or not, means with rounding edges and
//    folds across 0 and 360) gives, through the new function, the label, the note, the dial's line, `reading_shown` and the hold kind that the
//    window code as it was before the move gave (written out again below, the reference);
//  - the table of the design: for each state of the body the mark and the sentence, with the sentences written out here as literals, and the
//    one sentence of `none` that is the same in every state that gives it;
//  - that no text holds a word of where a camera is, an alias, a number, an arrow or a word about parallel in `none`, or a word that says the
//    camera is level, straight down, matching or passed;
//  - that a host that holds a history of samples gets the same row from D810LevelTextAt as from the reading, at a given time;
//  - the header as a file: none of the words that a product Agent must not carry, no #if, no window words, and only the one repository header
//    that it is meant to read; the scan is shown to see what it is meant to see.
// Camera free and window free. Argument 1 is the repository root.
#include "a0/phase0/experimental/d810_level_text.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol.hpp"
#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace px=a0::phase0::experimental;
namespace fs=std::filesystem;
using namespace std::chrono_literals;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what){++checks;if(!value){++failures;std::cerr<<"FAILED: "<<what<<'\n';}}
void Check(bool value,const std::string& what){Check(value,what.c_str());}
#define CHECK(expr) Check((expr),#expr)

const px::LevelClock::time_point t0=px::LevelClock::time_point{}+100s;
std::string ReadAll(const fs::path& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
std::wstring Widen(const std::string& text){
    if(text.empty())return {};
    const int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0);
    if(size<=0)return L"<not UTF-8>";
    std::wstring wide(static_cast<size_t>(size),L'\0');
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),wide.data(),size);
    return wide;
}
bool Contains(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}

// ---- The reference: the window's code as it was before the move (the same text, the same order) ----
namespace reference {
inline constexpr const wchar_t* kLevelCheckHint=L"図面に対する傾きは映像で確認を。";
inline constexpr const wchar_t* kLevelAverageNote=L"本体の値の1秒の平均です。精度は未検証。";
std::wstring LevelTenths(double degrees){
    const long long tenths=std::llround(degrees*10.);
    std::wstring text=tenths<0?L"-":L"";const auto magnitude=tenths<0?-tenths:tenths;
    return text+std::to_wstring(magnitude/10)+L"."+std::to_wstring(magnitude%10);
}
std::wstring LevelNoteText(){return std::wstring(kLevelAverageNote)+kLevelCheckHint;}
px::D810LevelPresentation LevelPresentationOf(bool visible,const px::D810LevelReading& reading){
    px::D810LevelPresentation p;p.label=L"水準器: ";p.note=kLevelCheckHint;
    if(!visible || reading.pose==px::D810LevelPose::none || reading.pose==px::D810LevelPose::downward){
        p.lens_down=true;p.label.clear();p.note.clear();
        if(visible && reading.pose==px::D810LevelPose::downward && reading.ready && reading.roll){p.reading_shown=true;p.kind=px::LevelHoldKind::downward;}
        return p;
    }
    p.note=LevelNoteText();
    if(!reading.ready || !reading.pitch || !reading.pitch->mean_degrees || reading.roll_collecting){p.label+=L"値を集めています（1秒の平均）";return p;}
    const bool roll=reading.roll && reading.roll->mean_degrees;
    p.label+=std::wstring(L"左右 ")+(roll?LevelTenths(px::D810SignedDegrees(*reading.roll->mean_degrees))+L"°":std::wstring(L"測れません"))+
        L" / 前後 "+LevelTenths(px::D810SignedDegrees(*reading.pitch->mean_degrees))+L"°";
    if(roll)p.line_degrees=px::D810SignedDegrees(*reading.roll->mean_degrees);
    p.reading_shown=true;p.kind=px::LevelHoldKind::horizontal;return p;
}
}

// The window's form of a row (what the window does with it: widen, and put its own hint under the note; a row of mark `none` has no words of
// the body). The window's smoke checks the real one; this is here so that the reference can be compared with the new function.
px::D810LevelPresentation AsWindowForm(const px::D810LevelText& row){
    px::D810LevelPresentation p;
    p.lens_down=row.mark==px::LevelTextMark::none;
    p.line_degrees=row.line_degrees;p.reading_shown=row.reading_shown;p.kind=row.kind;
    if(!p.lens_down){p.label=Widen(row.label);p.note=Widen(row.note)+reference::kLevelCheckHint;}
    return p;
}

px::CircularSummary Summary(double mean){
    px::CircularSummary s;s.count=20;s.mean_degrees=mean;s.spread_degrees=1.;s.resultant=1.;s.newest=t0;return s;
}
px::CircularSummary NoMean(){
    px::CircularSummary s;s.count=20;s.mean_degrees=std::nullopt;s.spread_degrees=std::numeric_limits<double>::infinity();s.resultant=0.;s.newest=t0;return s;
}
px::D810LevelReading Reading(px::D810LevelPose pose,bool ready,std::optional<px::CircularSummary> roll,std::optional<px::CircularSummary> pitch,bool collecting=false){
    px::D810LevelReading r;r.pose=pose;r.ready=ready;r.roll=roll;r.pitch=pitch;r.roll_collecting=collecting;return r;
}
using Pose=px::D810LevelPose;

// Every reading of the grid, with its visibility.
struct Scene {bool visible;px::D810LevelReading reading;};
std::vector<Scene> Grid(){
    const std::vector<double> means{0.,0.04,0.05,0.049999,0.95,1.25,45.,90.,179.94,179.95,180.,180.1,270.,358.,358.6,359.5,359.96,359.99};
    std::vector<std::optional<px::CircularSummary>> options{std::nullopt,NoMean()};
    for(const double mean:means)options.push_back(Summary(mean));
    std::vector<Scene> scenes;
    for(const bool visible:{true,false})
        for(const auto pose:{Pose::none,Pose::near_horizontal,Pose::downward})
            for(const bool ready:{true,false})
                for(const bool collecting:{false,true})
                    for(const auto& roll:options)
                        for(const auto& pitch:options)scenes.push_back({visible,Reading(pose,ready,roll,pitch,collecting)});
    return scenes;
}

void SameAsTheWindowBefore(const std::vector<Scene>& grid){
    CHECK(grid.size()>5000);
    size_t none=0,collecting=0,body=0;
    for(const auto& scene:grid){
        const auto row=px::D810LevelTextOf(scene.visible,scene.reading);
        const auto before=reference::LevelPresentationOf(scene.visible,scene.reading);
        const auto now=AsWindowForm(row);
        const bool same=now.label==before.label && now.note==before.note && now.line_degrees==before.line_degrees && now.reading_shown==before.reading_shown &&
            now.kind==before.kind && now.lens_down==before.lens_down;
        if(!same){Check(false,"a reading gives the words that the window gave before the move");return;}
        if(row.mark==px::LevelTextMark::none)++none;else if(row.mark==px::LevelTextMark::collecting)++collecting;else ++body;
        // The mark is the lens-down flag of the window and the kind of the row.
        if(before.lens_down!=(row.mark==px::LevelTextMark::none)){Check(false,"none is the lens-down state of the window");return;}
    }
    Check(true,"every reading of the grid gives the words that the window gave before the move");
    CHECK(none>0 && collecting>0 && body>0);
    // The rounding of one decimal is the window's.
    for(const double value:{0.,0.04,0.05,-0.04,-0.05,1.25,-1.25,0.95,-179.94,179.95,359.96,1e-9,-1e-9,12345.678,-12345.678})
        Check(Widen(px::LevelTenthsText(value))==reference::LevelTenths(value),"LevelTenthsText of "+std::to_string(value));
    CHECK(px::LevelTenthsText(1.25)=="1.3" && px::LevelTenthsText(-1.25)=="-1.3" && px::LevelTenthsText(-0.04)=="0.0" && px::LevelTenthsText(0.)=="0.0" &&
        px::LevelTenthsText(-179.94)=="-179.9");
}

// ---- The table of the design ----
const std::string kNone="本体の水準器: 値は出ていません（本体の値は、カメラが水平に近い時だけ出します）";
const std::string kNote="本体の値の1秒の平均です。精度は未検証。";
const std::string kSpace="\xE3\x80\x80";

void TheTable(){
    // Near horizontal, a mean of the roll and of the pitch: the numbers, the note, the dial's line.
    {const auto row=px::D810LevelTextOf(true,Reading(Pose::near_horizontal,true,Summary(1.),Summary(358.)));
     CHECK(row.mark==px::LevelTextMark::body_unverified);
     CHECK(row.label=="水準器: 左右 1.0° / 前後 -2.0°" && row.note==kNote);
     CHECK(row.text=="水準器: 左右 1.0° / 前後 -2.0°"+kSpace+kNote);
     CHECK(row.line_degrees && std::fabs(*row.line_degrees-1.)<1e-12 && row.reading_shown && row.kind==px::LevelHoldKind::horizontal);
     CHECK(std::string(px::LevelTextMarkName(row.mark))=="bodyUnverified");}
    // The roll has no mean: the pitch is shown, the roll is said not to be measured, and there is no dial.
    {const auto row=px::D810LevelTextOf(true,Reading(Pose::near_horizontal,true,std::nullopt,Summary(358.)));
     CHECK(row.mark==px::LevelTextMark::body_unverified && row.label=="水準器: 左右 測れません / 前後 -2.0°" && !row.line_degrees && row.reading_shown);
     CHECK(row.text==row.label+kSpace+kNote);}
    {const auto row=px::D810LevelTextOf(true,Reading(Pose::near_horizontal,true,NoMean(),Summary(358.)));
     CHECK(row.mark==px::LevelTextMark::body_unverified && row.label=="水準器: 左右 測れません / 前後 -2.0°" && !row.line_degrees);}
    // The angles are folded into -180..180 and rounded to one decimal, half away from zero.
    {const auto row=px::D810LevelTextOf(true,Reading(Pose::near_horizontal,true,Summary(358.6),Summary(180.1)));
     CHECK(row.label=="水準器: 左右 -1.4° / 前後 -179.9°");}
    {const auto row=px::D810LevelTextOf(true,Reading(Pose::near_horizontal,true,Summary(359.96),Summary(0.04)));
     CHECK(row.label=="水準器: 左右 0.0° / 前後 0.0°");}
    // Gathering: the roll has some values but no mean yet, or the pitch has no mean, or the reading is not ready.
    const std::string collecting="水準器: 値を集めています（1秒の平均）";
    for(const auto& reading:{Reading(Pose::near_horizontal,true,std::nullopt,Summary(358.),true),Reading(Pose::near_horizontal,false,std::nullopt,std::nullopt),
            Reading(Pose::near_horizontal,true,Summary(1.),std::nullopt),Reading(Pose::near_horizontal,true,Summary(1.),NoMean()),
            Reading(Pose::near_horizontal,false,Summary(1.),Summary(358.))}){
        const auto row=px::D810LevelTextOf(true,reading);
        CHECK(row.mark==px::LevelTextMark::collecting && row.text==collecting && row.label==collecting && row.note==kNote);
        CHECK(!row.line_degrees && !row.reading_shown && row.kind==px::LevelHoldKind::none);
        CHECK(std::string(px::LevelTextMarkName(row.mark))=="collecting");
    }
    // Every other state is the one fixed sentence: the lens down (ready or not), no pose, and a body that is not visible whatever it said.
    const std::vector<Scene> nones{
        {true,Reading(Pose::downward,true,Summary(358.6),std::nullopt)},{true,Reading(Pose::downward,false,std::nullopt,std::nullopt)},
        {true,Reading(Pose::downward,true,Summary(1.),Summary(2.))},{true,Reading(Pose::none,false,std::nullopt,std::nullopt)},
        {true,Reading(Pose::none,true,Summary(1.),Summary(2.))},{false,px::D810LevelReading{}},
        {false,Reading(Pose::near_horizontal,true,Summary(1.),Summary(358.))},{false,Reading(Pose::downward,true,Summary(1.),std::nullopt)}};
    for(const auto& scene:nones){
        const auto row=px::D810LevelTextOf(scene.visible,scene.reading);
        CHECK(row.mark==px::LevelTextMark::none && row.text==kNone && row.label.empty() && row.note.empty() && !row.line_degrees);
        CHECK(std::string(px::LevelTextMarkName(row.mark))=="none");
    }
    // The hold kind and `reading_shown` of the lens down are what the window held before.
    {const auto row=px::D810LevelTextOf(true,Reading(Pose::downward,true,Summary(358.6),std::nullopt));
     CHECK(row.reading_shown && row.kind==px::LevelHoldKind::downward && row.text==kNone);}
    {const auto row=px::D810LevelTextOf(true,Reading(Pose::downward,false,std::nullopt,std::nullopt));CHECK(!row.reading_shown && row.kind==px::LevelHoldKind::none);}
    {const auto row=px::D810LevelTextOf(false,Reading(Pose::downward,true,Summary(358.6),std::nullopt));CHECK(!row.reading_shown && row.kind==px::LevelHoldKind::none);}
    // The constants are the literals of the design.
    CHECK(std::string(px::kLevelNoneText)==kNone && std::string(px::kLevelAverageNoteText)==kNote && std::string(px::kLevelCollectingText)==collecting &&
        std::string(px::kLevelTextSeparator)==kSpace);
    CHECK(kSpace.size()==3 && static_cast<unsigned char>(kSpace[0])==0xE3 && static_cast<unsigned char>(kSpace[1])==0x80 && static_cast<unsigned char>(kSpace[2])==0x80);
}

// ---- What no text says ----
bool HasArrowOrDigit(const std::string& text){
    // The code points: a digit (ASCII or full width), the arrows (U+2190..U+21FF, U+2B00..U+2BFF) and the triangles of a pointer (U+25B2..U+25C1).
    const auto wide=Widen(text);
    for(const wchar_t c:wide){
        if(c>=L'0' && c<=L'9')return true;
        if(c>=0xFF10 && c<=0xFF19)return true;
        if((c>=0x2190 && c<=0x21FF) || (c>=0x2B00 && c<=0x2BFF) || (c>=0x25B2 && c<=0x25C1))return true;
    }
    return false;
}
const std::vector<std::string> kPositionWords{"左側","右側","上側","下側","台目","のカメラ","の映像","CAM-","cam-","Cam-"};
const std::vector<std::string> kClaimWords{"真下","水平です","合っています","合格","OK","ばらつき","未確認","定まっ","揺れ","通っ","平行"};

void NoWordOfPositionOrClaim(const std::vector<Scene>& grid){
    std::set<std::string> none_texts;
    size_t checked=0;
    for(const auto& scene:grid){
        const auto row=px::D810LevelTextOf(scene.visible,scene.reading);
        ++checked;
        for(const auto& word:kPositionWords)if(Contains(row.text,word)||Contains(row.label,word)||Contains(row.note,word)){Check(false,"no word of where a camera is: "+word);return;}
        if(row.mark==px::LevelTextMark::none){
            none_texts.insert(row.text);
            if(HasArrowOrDigit(row.text)){Check(false,"the sentence of none holds no number and no arrow");return;}
            for(const auto& word:kClaimWords)if(Contains(row.text,word)){Check(false,"the sentence of none holds no word about parallel or about the state: "+word);return;}
            continue;
        }
        for(const auto& word:kClaimWords)if(Contains(row.text,word)){Check(false,"a text says level, straight down, matching or passed: "+word);return;}
        // The wire's rule of a sentence: valid UTF-8, not longer than the limit, no control character, no path or identifier.
        if(!px::IsValidWpdAgentText(row.text) || row.text.empty()){Check(false,"the text is a sentence that the pipe accepts");return;}
        if(px::WpdAgentTextDisclosesPathOrIdentifier(row.text)){Check(false,"the text names no path or identifier");return;}
    }
    Check(checked==grid.size(),"every reading of the grid was read");
    // One sentence for all of none, and it is the sentence of the design.
    CHECK(none_texts.size()==1 && *none_texts.begin()==kNone);
    CHECK(px::IsValidWpdAgentText(kNone) && !HasArrowOrDigit(kNone) && kNone.size()<=px::kWpdAgentMaxTextBytes);
    // The scan is shown to see: a digit, an arrow and a word of parallel are found.
    CHECK(HasArrowOrDigit("値 1.0°") && HasArrowOrDigit("→") && HasArrowOrDigit("↙") && HasArrowOrDigit("１") && !HasArrowOrDigit(kNone));
}

// ---- A host that holds a history ----
px::D810LevelSample Sample(double roll_degrees,double pitch_degrees){
    const auto word=[](double degrees){return static_cast<std::uint32_t>(std::llround(degrees*65536.));};
    return {px::D810LevelAngleOf(word(roll_degrees)),px::D810LevelAngleOf(word(pitch_degrees)),px::D810LevelAngleOf(0xffffffffu)};
}
px::D810LevelSample Unmeasured(){return {px::D810LevelAngleOf(0xffffffffu),px::D810LevelAngleOf(0xffffffffu),px::D810LevelAngleOf(0xffffffffu)};}
px::D810LevelSample RollOnly(double roll_degrees){
    auto sample=Sample(roll_degrees,0.);sample.pitch=px::D810LevelAngleOf(0xffffffffu);return sample;
}
px::D810LevelSample PitchOnly(double pitch_degrees){
    auto sample=Sample(0.,pitch_degrees);sample.roll=px::D810LevelAngleOf(0xffffffffu);return sample;
}
px::D810LevelHistory HistoryOf(const std::vector<px::D810LevelSample>& samples,px::LevelClock::time_point newest,px::LevelClock::duration step=50ms){
    px::D810LevelHistory history;
    for(std::size_t i=0;i<samples.size();++i)history.Add(newest-step*static_cast<int>(samples.size()-1-i),samples[i]);
    return history;
}

void FromAHistory(){
    const auto now=t0;
    const auto steady=HistoryOf(std::vector<px::D810LevelSample>(20,Sample(1.,358.)),now);
    // The same bytes at the same time give the same row in two ways.
    {const auto sample=Sample(1.,358.);
     const auto row=px::D810LevelTextAt(sample,true,now,now,steady);
     CHECK(row.mark==px::LevelTextMark::body_unverified && row.label=="水準器: 左右 1.0° / 前後 -2.0°" && row.text==row.label+kSpace+kNote);
     const auto reading=px::D810LevelReadingOf(steady.Records(),now);
     const auto direct=px::D810LevelTextOf(px::D810LevelVisible(sample,true,now,now),reading);
     CHECK(row.text==direct.text && row.label==direct.label && row.note==direct.note && row.mark==direct.mark && row.kind==direct.kind &&
         row.line_degrees==direct.line_degrees && row.reading_shown==direct.reading_shown);}
    // The live view is not running: the fixed sentence, whatever is in the history.
    {const auto row=px::D810LevelTextAt(Sample(1.,358.),false,now,now,steady);CHECK(row.mark==px::LevelTextMark::none && row.text==kNone);}
    // The newest frame is older than two seconds (the video stopped or is late), or has not arrived yet, or there is none.
    {const auto row=px::D810LevelTextAt(Sample(1.,358.),true,now-2s,now,steady);CHECK(row.mark==px::LevelTextMark::none && row.text==kNone);}
    {const auto row=px::D810LevelTextAt(Sample(1.,358.),true,now-1999ms,now,steady);CHECK(row.mark==px::LevelTextMark::body_unverified);}
    {const auto row=px::D810LevelTextAt(Sample(1.,358.),true,now+1ms,now,steady);CHECK(row.mark==px::LevelTextMark::none && row.text==kNone);}
    {const auto row=px::D810LevelTextAt(std::nullopt,true,now,now,steady);CHECK(row.mark==px::LevelTextMark::none && row.text==kNone);}
    {const auto row=px::D810LevelTextAt(Sample(1.,358.),true,now,now,px::D810LevelHistory{});CHECK(row.mark==px::LevelTextMark::none && row.text==kNone);}
    // The frame is within two seconds but the values of the history are older than the newest age of a mean: no mean, so the row is the
    // gathering sentence and no number of the old values is in it (the same as the window before the move).
    {const auto old_history=HistoryOf(std::vector<px::D810LevelSample>(20,Sample(1.,358.)),now-1s);
     const auto late=px::D810LevelTextAt(Sample(1.,358.),true,now-1s,now,old_history);
     CHECK(late.mark==px::LevelTextMark::collecting && late.text=="水準器: 値を集めています（1秒の平均）" && !late.line_degrees && !late.reading_shown);}
    // The lens points down (a roll and no pitch): the fixed sentence, and nothing of the roll.
    {const auto down=HistoryOf(std::vector<px::D810LevelSample>(20,RollOnly(44.)),now);
     const auto row=px::D810LevelTextAt(RollOnly(44.),true,now,now,down);
     CHECK(row.mark==px::LevelTextMark::none && row.text==kNone && row.reading_shown && row.kind==px::LevelHoldKind::downward && !Contains(row.text,"44"));}
    // Nothing measured.
    {const auto none=HistoryOf(std::vector<px::D810LevelSample>(20,Unmeasured()),now);
     const auto row=px::D810LevelTextAt(Unmeasured(),true,now,now,none);CHECK(row.mark==px::LevelTextMark::none && row.text==kNone && !row.reading_shown);}
    // Too few values for a mean: gathering.
    {const auto few=HistoryOf(std::vector<px::D810LevelSample>(3,Sample(1.,358.)),now);
     const auto row=px::D810LevelTextAt(Sample(1.,358.),true,now,now,few);
     CHECK(row.mark==px::LevelTextMark::collecting && row.text=="水準器: 値を集めています（1秒の平均）");}
    // A pitch without a roll: the roll is said not to be measured.
    {const auto pitch=HistoryOf(std::vector<px::D810LevelSample>(20,PitchOnly(358.)),now);
     const auto row=px::D810LevelTextAt(PitchOnly(358.),true,now,now,pitch);
     CHECK(row.mark==px::LevelTextMark::body_unverified && row.label=="水準器: 左右 測れません / 前後 -2.0°" && !row.line_degrees);}
    // The pose changes from near horizontal to the lens down inside the window: the newest sample decides, at once.
    {std::vector<px::D810LevelSample> mixed(10,Sample(1.,358.));mixed.insert(mixed.end(),10,RollOnly(44.));
     const auto history=HistoryOf(mixed,now);
     const auto row=px::D810LevelTextAt(RollOnly(44.),true,now,now,history);CHECK(row.mark==px::LevelTextMark::none && row.text==kNone);
     CHECK(!Contains(row.text,"1.0") && !Contains(row.text,"-2.0"));}
    // A new frame moves the mean: a new row, from the new values.
    {const auto moved=HistoryOf(std::vector<px::D810LevelSample>(20,Sample(10.,354.)),now);
     const auto row=px::D810LevelTextAt(Sample(10.,354.),true,now,now,moved);CHECK(row.label=="水準器: 左右 10.0° / 前後 -6.0°");}
}

// ---- The header as a file ----
std::string StripComments(const std::string& text){
    std::string out;
    for(size_t i=0;i<text.size();){
        if(text.compare(i,2,"//")==0){while(i<text.size() && text[i]!='\n')++i;}
        else if(text.compare(i,2,"/*")==0){const auto end=text.find("*/",i+2);i=end==std::string::npos?text.size():end+2;}
        else if(text[i]=='"'){out+=text[i++];while(i<text.size() && text[i]!='"'){if(text[i]=='\\' && i+1<text.size())out+=text[i++];out+=text[i++];}if(i<text.size())out+=text[i++];}
        else out+=text[i++];
    }
    return out;
}
std::string Lower(std::string text){std::transform(text.begin(),text.end(),text.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});return text;}
// The words that the Agent's source check forbids (tests/wpd_camera_agent_source_tests.cmake: the foreach of words, the identifiers ending in _override,
// the calls ->Delete( SetValues( Resources(, and the opcodes, matched on the lower case text), then the words of a window, then any #if.
const std::vector<std::string> kAgentWords{"AllowedD810PreviewRequest","AdmitD810PreviewDispatch","DispatchAfPoint","ApplyAfPoint","PreviewFocusMailbox",
    "BuildPreviewFocusRequest","AllowedWpdStillRequest","PreviewSessionOwner","LiveCaptureProbe","WpdSettings","DeleteRecoveredObject","DefaultIdentityMapPath",
    "GetEnvironmentVariable","getenv","_wgetenv","dupenv","EnvironmentValue","RealEnvironmentVariable","ApplyTimeoutEnvironmentOverrides","ExpandEnvironmentStrings",
    "EnumObjects","CreateObjectWithPropertiesAndData","GetEnvironmentStrings","_wenviron","_environ","RegOpenKey","RegGetValue","RegQueryValue","GetProcAddress","LoadLibrary"};
const std::vector<std::string> kAgentOpcodes{"9205","9204","90c1","90c0","1016","9207","90c2","90cb"};
const std::vector<std::string> kWindowWords{"HWND","HDC","SendMessage","InvalidateRect","CreateWindow"};
std::vector<std::string> Hits(const std::string& raw){
    const auto text=StripComments(raw);
    const auto lower=Lower(text);
    std::vector<std::string> hits;
    for(const auto& word:kAgentWords)if(text.find(word)!=std::string::npos)hits.push_back(word);
    for(const auto& opcode:kAgentOpcodes)if(lower.find("0x"+opcode)!=std::string::npos)hits.push_back("0x"+opcode);
    for(size_t at=text.find("_override");at!=std::string::npos;at=text.find("_override",at+1))
        if(at>0 && std::isalnum(static_cast<unsigned char>(text[at-1])))hits.push_back("_override");
    for(const auto* call:{"->Delete(","SetValues(","Resources("})
        if(text.find(call)!=std::string::npos)hits.push_back(call);
    for(const auto& word:kWindowWords)if(text.find(word)!=std::string::npos)hits.push_back(word);
    // Any #if, #ifdef, #ifndef, #elif.
    for(size_t at=0;(at=text.find('#',at))!=std::string::npos;++at){
        size_t i=at+1;while(i<text.size() && (text[i]==' ' || text[i]=='\t'))++i;
        const auto word=text.substr(i,5);
        if(word.compare(0,2,"if")==0 || word.compare(0,4,"elif")==0)hits.push_back("#if");
    }
    // An include of the Windows header: the functions here need none.
    if(lower.find("<windows.h>")!=std::string::npos || lower.find("\"windows.h\"")!=std::string::npos)hits.push_back("windows.h");
    return hits;
}
// The includes of a text, in order: the name inside the quotes or the angle brackets.
std::vector<std::string> Includes(const std::string& raw){
    std::vector<std::string> names;
    const auto text=StripComments(raw);
    for(size_t at=text.find("#include");at!=std::string::npos;at=text.find("#include",at+1)){
        const auto open=text.find_first_of("\"<",at);if(open==std::string::npos)break;
        const auto close=text.find(text[open]=='"'?'"':'>',open+1);if(close==std::string::npos)break;
        names.push_back(text.substr(open,close-open+1));
    }
    return names;
}

void SourceOfTheHeader(const fs::path& root){
    const auto path=root/"src"/"phase0"/"include"/"a0"/"phase0"/"experimental"/"d810_level_text.hpp";
    const auto text=ReadAll(path);
    Check(!text.empty(),"the header is read");
    // The scan sees what it is meant to see: the header's own functions are in what it reads.
    CHECK(StripComments(text).find("D810LevelTextOf")!=std::string::npos && StripComments(text).find("D810LevelTextAt")!=std::string::npos &&
        StripComments(text).find("kLevelNoneText")!=std::string::npos);
    const auto hits=Hits(text);
    for(const auto& hit:hits)std::cerr<<"the header holds: "<<hit<<'\n';
    Check(hits.empty(),"the header holds none of the words of a product Agent's check, no #if and no window");
    // The one header of this repository that it reads, and the standard headers it needs.
    const std::vector<std::string> wanted{"\"a0/phase0/experimental/d810_level_average.hpp\"","<cmath>","<optional>","<string>"};
    const auto includes=Includes(text);
    for(const auto& name:includes)Check(std::find(wanted.begin(),wanted.end(),name)!=wanted.end(),"the header includes only what it is meant to: "+name);
    Check(includes.size()==wanted.size(),"the header includes the four headers that it is meant to");
    // Blindness: the scan finds each word when it is put in (and ignores it in a comment).
    for(const auto& word:kAgentWords)Check(!Hits(text+"\nvoid injected(){"+word+"(0);}\n").empty(),"the scan finds "+word);
    for(const auto& opcode:kAgentOpcodes)Check(!Hits(text+"\nconst unsigned injected=0X"+opcode+";\n").empty(),"the scan finds opcode "+opcode);
    for(const auto& word:kWindowWords)Check(!Hits(text+"\nvoid injected(){"+word+"(0);}\n").empty(),"the scan finds "+word);
    CHECK(!Hits(text+"\nint injected_override;\n").empty());
    CHECK(!Hits(text+"\nvoid injected(Object* object){object->Delete(0);}\n").empty());
    CHECK(!Hits(text+"\nvoid injected(Object* object){object->SetValues(0);}\n").empty());
    CHECK(!Hits(text+"\nvoid injected(Object* object){object->Resources(0);}\n").empty());
    CHECK(!Hits(text+"\n#if defined(X)\n#endif\n").empty());
    CHECK(!Hits(text+"\n#ifdef X\n#endif\n").empty());
    CHECK(!Hits(text+"\n#include <Windows.h>\n").empty());
    CHECK(Hits(text+"\n// getenv HWND #if\n/* SendMessage */\n").empty());
    CHECK(Includes(text+"\n#include <Windows.h>\n").size()==includes.size()+1);
    // The sentences are in the file as UTF-8 and as nothing else: the fixed sentence of none appears once as a literal.
    {size_t count=0;for(size_t at=text.find(kNone);at!=std::string::npos;at=text.find(kNone,at+1))++count;CHECK(count==1);}
}

// The files that the header reads from this repository, and what each of them holds of the same words. Printed, not judged: what the Agent's own
// source check reads is the preprocessed text, and it is the one that decides when a later change includes this header.
std::set<std::string> IncludeClosure(const fs::path& root,const fs::path& start){
    const std::vector<fs::path> roots{root/"src"/"phase0"/"include",root/"src"/"m2"/"include",root/"src"/"common"/"include"};
    std::set<std::string> seen;
    std::vector<fs::path> todo{start};
    while(!todo.empty()){
        const auto file=todo.back();todo.pop_back();
        if(!seen.insert(file.generic_string()).second)continue;
        const auto text=ReadAll(file);
        for(size_t at=text.find("#include \"");at!=std::string::npos;){
            at+=10;const auto end=text.find('"',at);if(end==std::string::npos)break;
            const auto name=text.substr(at,end-at);
            for(const auto& base:roots){
                const auto candidate=base/name;
                if(fs::exists(candidate)){todo.push_back(candidate);break;}
            }
            at=text.find("#include \"",end);
        }
    }
    return seen;
}
void IncludesOfTheHeader(const fs::path& root){
    const auto path=root/"src"/"phase0"/"include"/"a0"/"phase0"/"experimental"/"d810_level_text.hpp";
    const auto closure=IncludeClosure(root,path);
    Check(closure.size()>=3,"the include closure of the header is found");
    size_t dirty=0;
    for(const auto& file:closure){
        const auto hits=Hits(ReadAll(file));
        if(hits.empty())continue;
        ++dirty;
        std::cout<<"include closure: "<<fs::path(file).filename().string()<<" holds";
        for(const auto& hit:hits)std::cout<<' '<<hit;
        std::cout<<'\n';
    }
    std::cout<<"include closure: "<<closure.size()<<" repository files, "<<dirty<<" with a word of the Agent's check, a #if or a window word\n";
}
}

int main(int argc,char* argv[]){
    try{
        if(argc!=2)throw std::invalid_argument("expected the repository root");
        const fs::path root=argv[1];
        const auto step=[](const char* name){std::cerr<<"["<<name<<"]"<<std::endl;};
        const auto grid=Grid();
        step("same as the window before");SameAsTheWindowBefore(grid);
        step("table");TheTable();
        step("no word of position or claim");NoWordOfPositionOrClaim(grid);
        step("from a history");FromAHistory();
        step("header source");SourceOfTheHeader(root);IncludesOfTheHeader(root);
    }catch(const std::exception& e){++failures;std::cerr<<"unexpected exception: "<<e.what()<<'\n';}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
