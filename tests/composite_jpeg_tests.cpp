// The JPEG of the live C of the camera program (src/phase0/include/a0/phase0/experimental/agent_stage2_jpeg.hpp). Camera free, window free, no file.
//
//  - the size of the JPEG is the size of C, and the picture decodes back to nearly the pixels that were given;
//  - the only segment of the application kind in it is the JFIF one (APP0): no Exif, no other APPn, no comment;
//  - the JFIF segment is the one of a plain JFIF 1.x file (length 16, no thumbnail), and the stream has no Exif, ICC profile or XMP text anywhere;
//  - the same pixels give the same bytes, in one thread after another and in threads that have COM of either threading model (on this machine, in this
//    run: the bytes are not a value to keep, and nothing here says they are the same on another version of Windows);
//  - a call leaves COM of its thread as it found it: after it, the count of COM of the thread is the count before (a thread without COM, a thread of
//    the multithreaded model and a thread of the single-threaded model);
//  - a picture that comes out larger than the limit is not returned, and it is told in the status, with the size it came out to be;
//  - a size of 0, a side over the limit, and too few bytes are told in their own status, with no bytes;
//  - the function that has the form of the lane's boundary gives the bytes for a picture and nothing for a refusal;
//  - the encoder of the lane's thread starts COM of its thread once and keeps it: after two pictures, one more start of the same model is S_FALSE;
//  - many pictures in a row on one thread leave the count of handles and the committed memory of the process where they were (with room).
#include "a0/phase0/experimental/agent_stage2_jpeg.hpp"

#include <psapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace a0::phase0::experimental;

namespace {
int checks = 0, failures = 0;
void Check(bool ok, const char* what, int line) { ++checks; if (!ok) { ++failures; std::cerr << "FAIL line " << line << ": " << what << '\n'; } }
#define CHECK(x) Check((x), #x, __LINE__)

struct Frame { std::uint32_t width{}, height{}; std::vector<std::uint8_t> bytes; };

// A picture like a drawn C: smooth bands, a few lines and a block of fine stripes. Opaque (alpha 255).
Frame DrawnLike(std::uint32_t width, std::uint32_t height) {
    Frame f; f.width = width; f.height = height; f.bytes.resize(static_cast<std::size_t>(width) * height * 4);
    for (std::uint32_t y = 0; y < height; ++y) for (std::uint32_t x = 0; x < width; ++x) {
        std::uint8_t* p = f.bytes.data() + (static_cast<std::size_t>(y) * width + x) * 4;
        int b = static_cast<int>(40 + 150 * x / width), g = static_cast<int>(60 + 120 * y / height), r = static_cast<int>(200 - 100 * x / width);
        if (x % 64 == 0 || y % 64 == 0) { b = 20; g = 20; r = 20; }
        if (x > width / 2 && x < width / 2 + 80 && y > height / 3 && y < height / 3 + 60 && (x / 2) % 2 == 0) { b = 235; g = 235; r = 235; }
        p[0] = static_cast<std::uint8_t>(b); p[1] = static_cast<std::uint8_t>(g); p[2] = static_cast<std::uint8_t>(r); p[3] = 255;
    }
    return f;
}
// Noise that a JPEG cannot make small (a fixed generator, so that the test is the same every time).
Frame Noise(std::uint32_t width, std::uint32_t height) {
    Frame f; f.width = width; f.height = height; f.bytes.resize(static_cast<std::size_t>(width) * height * 4);
    std::uint32_t s = 12345u;
    for (auto& v : f.bytes) { s = s * 1664525u + 1013904223u; v = static_cast<std::uint8_t>(s >> 24); }
    for (std::size_t i = 3; i < f.bytes.size(); i += 4) f.bytes[i] = 255;
    return f;
}

struct Segments { bool soi{}, eoi{}; std::vector<int> markers; std::uint32_t width{}, height{}; bool well_formed{true}; };
// The marker segments up to the start of the scan (every segment has a two-byte length after its marker).
Segments ReadSegments(const std::vector<std::uint8_t>& j) {
    Segments s;
    if (j.size() < 4 || j[0] != 0xFF || j[1] != 0xD8) { s.well_formed = false; return s; }
    s.soi = true;
    std::size_t i = 2;
    while (i + 4 <= j.size()) {
        if (j[i] != 0xFF) { s.well_formed = false; return s; }
        const int marker = j[i + 1];
        s.markers.push_back(marker);
        const std::size_t length = (static_cast<std::size_t>(j[i + 2]) << 8) | j[i + 3];
        if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC && i + 9 <= j.size()) {
            s.height = (static_cast<std::uint32_t>(j[i + 5]) << 8) | j[i + 6];
            s.width = (static_cast<std::uint32_t>(j[i + 7]) << 8) | j[i + 8];
        }
        if (marker == 0xDA) break;   // the scan follows: entropy coded data to the end
        i += 2 + length;
    }
    s.eoi = j.size() >= 2 && j[j.size() - 2] == 0xFF && j[j.size() - 1] == 0xD9;
    return s;
}

// Decodes the JPEG with the imaging component and gives BGRA (the test's own decoder; the header under test only encodes).
bool Decode(const std::vector<std::uint8_t>& jpeg, Frame& out) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return false;
    bool ok = false;
    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    do {
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) break;
        if (FAILED(factory->CreateStream(&stream))) break;
        if (FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(jpeg.data()), static_cast<DWORD>(jpeg.size())))) break;
        if (FAILED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder))) break;
        if (FAILED(decoder->GetFrame(0, &frame))) break;
        UINT w = 0, h = 0;
        if (FAILED(frame->GetSize(&w, &h))) break;
        if (FAILED(factory->CreateFormatConverter(&converter))) break;
        if (FAILED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) break;
        out.width = w; out.height = h; out.bytes.assign(static_cast<std::size_t>(w) * h * 4, 0);
        if (FAILED(converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(out.bytes.size()), out.bytes.data()))) break;
        ok = true;
    } while (false);
    if (converter) converter->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (stream) stream->Release();
    if (factory) factory->Release();
    CoUninitialize();
    return ok;
}

void ASizedPictureComesBack() {
    std::cout << "the size is the size of C and the picture decodes back to nearly the pixels\n";
    const Frame c = DrawnLike(640, 424);
    const auto r = EncodeAgentCompositeJpeg(c);
    CHECK(r.status == AgentCompositeJpegStatus::ok && !r.jpeg.empty());
    CHECK(r.width == 640 && r.height == 424);
    CHECK(r.jpeg.size() <= kAgentCompositeJpegMaxBytes && r.encoded_bytes == r.jpeg.size());
    const auto seg = ReadSegments(r.jpeg);
    CHECK(seg.well_formed && seg.soi && seg.eoi && seg.width == 640 && seg.height == 424);
    Frame back;
    CHECK(Decode(r.jpeg, back) && back.width == 640 && back.height == 424);
    if (back.bytes.size() == c.bytes.size()) {
        double sum = 0; std::size_t n = 0;
        for (std::size_t i = 0; i < c.bytes.size(); ++i) if (i % 4 != 3) { sum += std::abs(static_cast<int>(c.bytes[i]) - static_cast<int>(back.bytes[i])); ++n; }
        const double mean = sum / static_cast<double>(n);
        std::cout << "  mean absolute difference per channel: " << mean << '\n';
        CHECK(mean < 6.0);
    }
    // Other sizes of C come back at their own size, odd ones included (the size is never padded).
    for (const auto& size : {std::pair<std::uint32_t, std::uint32_t>{1, 1}, {17, 9}, {400, 267}, {1024, 1024}}) {
        const Frame f = DrawnLike(size.first, size.second);
        const auto q = EncodeAgentCompositeJpeg(f);
        const auto s = ReadSegments(q.jpeg);
        CHECK(q.status == AgentCompositeJpegStatus::ok && s.width == size.first && s.height == size.second);
    }
}

void OnlyTheJfifSegmentIsThere() {
    std::cout << "no application segment but the first one, and no comment\n";
    for (const Frame& f : {DrawnLike(640, 424), DrawnLike(17, 9), Noise(64, 64)}) {
        const auto r = EncodeAgentCompositeJpeg(f);
        CHECK(r.status == AgentCompositeJpegStatus::ok);
        const auto seg = ReadSegments(r.jpeg);
        CHECK(seg.well_formed && seg.soi && seg.eoi);
        int app0 = 0, other_app = 0, comments = 0, tables = 0, frames = 0, scans = 0;
        for (const int m : seg.markers) {
            if (m == 0xE0) ++app0;
            else if (m > 0xE0 && m <= 0xEF) ++other_app;
            else if (m == 0xFE) ++comments;
            else if (m == 0xDB || m == 0xC4) ++tables;
            else if (m >= 0xC0 && m <= 0xC2) ++frames;
            else if (m == 0xDA) ++scans;
        }
        CHECK(app0 == 1 && other_app == 0 && comments == 0);
        CHECK(tables >= 2 && frames == 1 && scans == 1);
        // The first segment after the start of the image is the JFIF one.
        CHECK(!seg.markers.empty() && seg.markers.front() == 0xE0 && r.jpeg.size() > 10 && std::string(reinterpret_cast<const char*>(&r.jpeg[6]), 4) == "JFIF");
    }
}

bool Contains(const std::vector<std::uint8_t>& bytes, const std::string& needle) {
    return std::search(bytes.begin(), bytes.end(), needle.begin(), needle.end()) != bytes.end();
}

void TheJfifSegmentIsPlain() {
    std::cout << "the JFIF segment is a plain one, and no Exif, profile or XMP text is in the stream\n";
    for (const Frame& f : {DrawnLike(640, 424), DrawnLike(17, 9), Noise(64, 64), Noise(1024, 1024), DrawnLike(1024, 1024)}) {
        const auto r = EncodeAgentCompositeJpeg(f);
        // The largest noise is over the limit and has no JPEG to read; its size is told, which is the other test's.
        if (r.status == AgentCompositeJpegStatus::bytes_over_limit) continue;
        CHECK(r.status == AgentCompositeJpegStatus::ok && r.jpeg.size() > 20);
        if (r.jpeg.size() <= 20) continue;
        const auto& j = r.jpeg;
        // SOI, APP0 marker, length 16, "JFIF" and its terminating NUL, version, density unit, density, thumbnail width and height.
        CHECK(j[2] == 0xFF && j[3] == 0xE0);
        CHECK(((j[4] << 8) | j[5]) == 16);
        CHECK(std::string(reinterpret_cast<const char*>(&j[6]), 5) == std::string("JFIF\0", 5));
        CHECK(j[11] == 1);          // the major version of JFIF
        CHECK(j[13] <= 2);          // no unit, dots per inch or per centimetre
        CHECK(j[18] == 0 && j[19] == 0);   // no thumbnail
        // The next marker is not an application segment or a comment.
        CHECK(j[20] == 0xFF && (j[21] < 0xE0 || j[21] > 0xEF) && j[21] != 0xFE);
        for (const char* text : {"Exif", "ICC_PROFILE", "http://ns.adobe.com", "XMP", "Photoshop", "Adobe"})
            CHECK(!Contains(j, text));
    }
}

// How many times a thread has to be uninitialised to have no COM (the result of the first CoInitializeEx says whether it had one).
void CallLeavesComAsItFoundIt() {
    std::cout << "a call leaves COM of its thread as it found it\n";
    const Frame c = DrawnLike(64, 64);
    bool no_com_ok = false, mta_ok = false, sta_ok = false;
    // A thread without COM: after the call it has none (a first start of either model is S_OK, which an unbalanced count would not give back).
    std::thread([&] {
        const auto r = EncodeAgentCompositeJpeg(c);
        const HRESULT again = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        no_com_ok = r.status == AgentCompositeJpegStatus::ok && again == S_OK;
        if (SUCCEEDED(again)) CoUninitialize();
    }).join();
    // A thread of the multithreaded model: after the call its count is the count it had (one), so one more start gives S_FALSE and two ends leave it
    // with none, which a start of the other model then shows (S_OK).
    std::thread([&] {
        const HRESULT first = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const auto r = EncodeAgentCompositeJpeg(c);
        const HRESULT second = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        CoUninitialize();
        CoUninitialize();
        const HRESULT other = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        mta_ok = first == S_OK && r.status == AgentCompositeJpegStatus::ok && second == S_FALSE && other == S_OK;
        if (SUCCEEDED(other)) CoUninitialize();
    }).join();
    // A thread of the single-threaded model: the call uses it and starts nothing (the multithreaded start is refused), so the count is still one.
    std::thread([&] {
        const HRESULT first = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        const auto r = EncodeAgentCompositeJpeg(c);
        const HRESULT second = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        CoUninitialize();
        CoUninitialize();
        const HRESULT other = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        sta_ok = first == S_OK && r.status == AgentCompositeJpegStatus::ok && second == S_FALSE && other == S_OK;
        if (SUCCEEDED(other)) CoUninitialize();
    }).join();
    CHECK(no_com_ok);
    CHECK(mta_ok);
    CHECK(sta_ok);
}

void TheSamePixelsGiveTheSameBytes() {
    std::cout << "the same pixels give the same bytes (on this machine, in this run)\n";
    const Frame c = DrawnLike(640, 424);
    const auto first = EncodeAgentCompositeJpeg(c), second = EncodeAgentCompositeJpeg(c);
    CHECK(first.status == AgentCompositeJpegStatus::ok && first.jpeg == second.jpeg);
    AgentCompositeJpegResult in_thread_mta, in_thread_sta;
    std::thread([&] { in_thread_mta = EncodeAgentCompositeJpeg(c); }).join();
    std::thread([&] {
        const bool sta = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        in_thread_sta = EncodeAgentCompositeJpeg(c);
        if (sta) CoUninitialize();
    }).join();
    CHECK(in_thread_mta.status == AgentCompositeJpegStatus::ok && in_thread_mta.jpeg == first.jpeg);
    CHECK(in_thread_sta.status == AgentCompositeJpegStatus::ok && in_thread_sta.jpeg == first.jpeg);
    // A different picture is a different JPEG.
    Frame other = c; other.bytes[100] ^= 0x80; other.bytes[101] ^= 0x80; other.bytes[102] ^= 0x80;
    CHECK(EncodeAgentCompositeJpeg(other).jpeg != first.jpeg);
    // The thread is left as it was found: a call after the calls above still works (COM started for a call is finished with it).
    CHECK(EncodeAgentCompositeJpeg(c).jpeg == first.jpeg);
}

void ALargePictureIsNotReturned() {
    std::cout << "a JPEG over the limit is told, not returned\n";
    const Frame noise = Noise(1024, 1024);
    const auto r = EncodeAgentCompositeJpeg(noise);
    CHECK(r.status == AgentCompositeJpegStatus::bytes_over_limit);
    CHECK(r.jpeg.empty() && r.encoded_bytes > kAgentCompositeJpegMaxBytes);
    CHECK(r.width == 1024 && r.height == 1024);
    CHECK(AgentCompositeJpeg(noise).empty());
    CHECK(AgentCompositeJpegStatusCode(r.status) == "bytes-over-limit");
    // A drawn C of the size of the window's C stays inside the limit.
    const auto c = EncodeAgentCompositeJpeg(DrawnLike(640, 424));
    std::cout << "  a drawn-like 640x424: " << c.jpeg.size() << " bytes of " << kAgentCompositeJpegMaxBytes << '\n';
    CHECK(c.status == AgentCompositeJpegStatus::ok && c.jpeg.size() <= kAgentCompositeJpegMaxBytes);
}

void RefusalsHaveTheirOwnStatus() {
    std::cout << "a refusal has a status of its own and no bytes\n";
    const Frame c = DrawnLike(64, 64);
    {Frame f; const auto r = EncodeAgentCompositeJpeg(f); CHECK(r.status == AgentCompositeJpegStatus::no_pixels && r.jpeg.empty());}
    {Frame f = c; f.width = 0; const auto r = EncodeAgentCompositeJpeg(f); CHECK(r.status == AgentCompositeJpegStatus::no_pixels);}
    {Frame f = c; f.height = 0; const auto r = EncodeAgentCompositeJpeg(f); CHECK(r.status == AgentCompositeJpegStatus::no_pixels);}
    {const auto r = EncodeAgentCompositeJpeg(64, 64, nullptr, 64 * 64 * 4); CHECK(r.status == AgentCompositeJpegStatus::no_pixels);}
    {Frame f = c; f.bytes.pop_back(); const auto r = EncodeAgentCompositeJpeg(f); CHECK(r.status == AgentCompositeJpegStatus::pixels_short && r.jpeg.empty());}
    {Frame f = c; f.bytes.assign(1, 0); const auto r = EncodeAgentCompositeJpeg(f); CHECK(r.status == AgentCompositeJpegStatus::pixels_short);}
    {
        Frame f; f.width = kAgentCompositeJpegMaxDimension + 1; f.height = 2; f.bytes.assign(static_cast<std::size_t>(f.width) * f.height * 4, 7);
        const auto r = EncodeAgentCompositeJpeg(f); CHECK(r.status == AgentCompositeJpegStatus::dimension_over_limit && r.jpeg.empty());
    }
    {
        Frame f; f.width = 2; f.height = kAgentCompositeJpegMaxDimension + 1; f.bytes.assign(static_cast<std::size_t>(f.width) * f.height * 4, 7);
        const auto r = EncodeAgentCompositeJpeg(f); CHECK(r.status == AgentCompositeJpegStatus::dimension_over_limit);
    }
    // The boundary form gives nothing for each of them and the bytes of the picture otherwise.
    Frame none; CHECK(AgentCompositeJpeg(none).empty());
    CHECK(AgentCompositeJpeg(c) == EncodeAgentCompositeJpeg(c).jpeg && !AgentCompositeJpeg(c).empty());
    // The fixed codes are all different and none of them is empty.
    std::vector<std::string> codes;
    for (const auto s : {AgentCompositeJpegStatus::ok, AgentCompositeJpegStatus::no_pixels, AgentCompositeJpegStatus::pixels_short,
             AgentCompositeJpegStatus::dimension_over_limit, AgentCompositeJpegStatus::encoder_unavailable, AgentCompositeJpegStatus::encode_failed,
             AgentCompositeJpegStatus::bytes_over_limit})
        codes.emplace_back(AgentCompositeJpegStatusCode(s));
    std::sort(codes.begin(), codes.end());
    CHECK(std::adjacent_find(codes.begin(), codes.end()) == codes.end() && !codes.front().empty());
    CHECK(std::find(codes.begin(), codes.end(), "unknown") == codes.end());
}

void TheLaneEncoderStartsComOnce() {
    std::cout << "the encoder of the lane's thread starts COM once and keeps it\n";
    const Frame c = DrawnLike(640, 424);
    bool kept = false, pictures = false;
    std::thread([&] {
        const auto first = AgentCompositeJpegOnLaneThread(c);
        const auto second = AgentCompositeJpegOnLaneThread(c);
        pictures = !first.empty() && first == second;
        // COM of this thread is still started (by the lane's scope, once): one more start of the same model is S_FALSE, and it is ended again.
        const HRESULT again = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        kept = again == S_FALSE;
        if (SUCCEEDED(again)) CoUninitialize();
    }).join();
    CHECK(pictures);
    CHECK(kept);
}

struct ProcessUse {
    DWORD handles{};
    SIZE_T committed{};
};
ProcessUse UseNow() {
    ProcessUse use;
    GetProcessHandleCount(GetCurrentProcess(), &use.handles);
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters))) use.committed = counters.PrivateUsage;
    return use;
}

void ALongRunLeaksNothing() {
    std::cout << "many pictures in a row leave handles and memory where they were\n";
    const Frame c = DrawnLike(640, 424);
    ProcessUse before{}, after{};
    bool all = true;
    std::thread([&] {
        // The first pictures load the imaging component and its codec; the count starts after them.
        for (int i = 0; i < 20; ++i) all = all && !AgentCompositeJpegOnLaneThread(c).empty();
        before = UseNow();
        for (int i = 0; i < 400; ++i) all = all && !AgentCompositeJpegOnLaneThread(c).empty();
        after = UseNow();
    }).join();
    std::cout << "  handles " << before.handles << " -> " << after.handles << ", committed " << before.committed << " -> " << after.committed << '\n';
    CHECK(all);
    CHECK(before.handles > 0 && before.committed > 0);
    CHECK(after.handles <= before.handles + 16);
    CHECK(after.committed <= before.committed + 8u * 1024u * 1024u);
}

void TheLimitsAreTheAgreement() {
    std::cout << "the limits of the agreement\n";
    CHECK(kAgentCompositeJpegMaxBytes == 256u * 1024u && kAgentCompositeJpegMaxDimension == 1024u);
    CHECK(kAgentCompositeJpegQuality > 0.0f && kAgentCompositeJpegQuality <= 1.0f);
}
}  // namespace

int main() {
    ASizedPictureComesBack();
    OnlyTheJfifSegmentIsThere();
    TheJfifSegmentIsPlain();
    CallLeavesComAsItFoundIt();
    TheSamePixelsGiveTheSameBytes();
    ALargePictureIsNotReturned();
    RefusalsHaveTheirOwnStatus();
    TheLimitsAreTheAgreement();
    TheLaneEncoderStartsComOnce();
    ALongRunLeaksNothing();
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
