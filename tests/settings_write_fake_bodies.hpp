#pragma once
// The synthetic bodies and the access, the record in memory and the failing record that the settings write tests share (#416, #351).
//
// Moved out of tests/d810_settings_write_tests.cpp without a change of what they do, so that the contract test of the controller and
// the screen and the agreement test of the development preview and the operator app (tests/settings_write_dev_operator_agreement_tests.cpp)
// give the same cameras to both. No device and no camera: in-process WPD value objects only.
#include "a0/phase0/experimental/wpd_settings_write.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace a0::phase0::experimental::test_fakes {

using Bytes = std::vector<unsigned char>;
inline void Put(Bytes& out, std::int64_t value, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) out.push_back(static_cast<unsigned char>((static_cast<std::uint64_t>(value) >> (8 * i)) & 0xff));
}
inline std::size_t SizeOfType(unsigned type) { return type == 1 || type == 2 ? 1 : type == 3 || type == 4 ? 2 : 4; }
inline Bytes Desc(unsigned code, unsigned type, unsigned get_set, std::int64_t current, unsigned form, const std::vector<std::int64_t>& values) {
    Bytes out;
    const auto size = SizeOfType(type);
    Put(out, code, 2);
    Put(out, type, 2);
    Put(out, get_set, 1);
    Put(out, current, size);
    Put(out, current, size);
    Put(out, form, 1);
    if (form == 2) Put(out, static_cast<std::int64_t>(values.size()), 2);
    for (const auto value : values) Put(out, value, size);
    return out;
}

// --- WPD helpers ------------------------------------------------------------------
inline WpdValues Reply(bool final_reply = false, DWORD mtp = 0x2001) {
    WpdValues result;
    CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&result));
    result->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT, S_OK);
    if (final_reply) result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_RESPONSE_CODE, mtp);
    return result;
}
inline WpdLiveViewExchange FinalReply(DWORD mtp = 0x2001) { return {S_OK, Reply(true, mtp)}; }
inline WpdLiveViewExchange ReadBeginReply(const std::wstring& context, std::size_t total) {
    auto result = Reply();
    result->SetStringValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, context.c_str());
    result->SetUnsignedLargeIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_TOTAL_DATA_SIZE, total);
    result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE, 64);
    return {S_OK, result};
}
inline WpdLiveViewExchange ChunkReply(const Bytes& bytes) {
    static unsigned char none = 0;
    auto result = Reply();
    result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_READ, static_cast<DWORD>(bytes.size()));
    result->SetBufferValue(WPD_PROPERTY_MTP_EXT_TRANSFER_DATA, bytes.empty() ? &none : const_cast<unsigned char*>(bytes.data()), static_cast<DWORD>(bytes.size()));
    return {S_OK, result};
}
inline WpdLiveViewExchange WriteBeginReply(const std::wstring& context) {
    auto result = Reply();
    result->SetStringValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, context.c_str());
    return {S_OK, result};
}
inline WpdLiveViewExchange WrittenReply(DWORD count) {
    auto result = Reply();
    result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_WRITTEN, count);
    return {S_OK, result};
}
inline WpdLiveViewExchange CommandFailedReply() {
    auto result = Reply();
    result->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT, E_FAIL);
    return {S_OK, result};
}

// --- A synthetic body that keeps its settings and applies writes -----------------------
struct Prop {
    unsigned type{};
    unsigned get_set{1};
    std::int64_t current{};
    unsigned form{2};
    std::vector<std::int64_t> values;
};
struct FakeWriteBody {
    std::map<std::uint16_t, Prop> props;
    unsigned live = 0;
    std::set<std::uint16_t> begin_throw, begin_reject, begin_command_failed, data_throw, data_fail, data_short, end_throw, ignore_write;
    std::map<std::uint16_t, DWORD> end_reject;
    std::map<std::uint16_t, std::int64_t> apply_as;
    std::set<std::uint16_t> unreadable_after_write;
    std::map<std::uint16_t, int> begins_by_code;
    // The n-th description read of a code (1-based, every read of the body
    // counted) answers as a real body did in stage A: the begin succeeds, the
    // data is 0 bytes, and the END is refused with 0x200A.
    std::map<std::uint16_t, int> zero_at;
    std::map<std::uint16_t, int> reads_of;
    int write_begins = 0, write_datas = 0, write_ends = 0, read_begins = 0, forbidden = 0;
    std::vector<std::string> trace;
    std::function<void(const std::string&)> after;

    Bytes DescBytes(std::uint16_t code) const {
        const auto& p = props.at(code);
        return Desc(code, p.type, p.get_set, p.current, p.form, p.values);
    }
    WpdLiveViewExchange operator()(IPortableDeviceValues* request) {
        const auto shape = InspectSettingsRequest(request);
        char text[48];
        const auto note = [&](const std::string& entry) { trace.push_back(entry); if (after) after(entry); };
        if (!shape) { ++forbidden; throw std::runtime_error("unreadable request reached the body"); }
        switch (shape->kind) {
        case SettingsCommandKind::ExecuteWithoutData:
            if (shape->opcode != 0x90c8) { ++forbidden; throw std::runtime_error("forbidden operation"); }
            note("90c8");
            return FinalReply();
        case SettingsCommandKind::ExecuteWithDataToRead: {
            if ((shape->opcode != 0x1014 && shape->opcode != 0x1015) || shape->arguments.size() != 1) { ++forbidden; throw std::runtime_error("forbidden read"); }
            ++read_begins;
            const auto code = static_cast<std::uint16_t>(shape->arguments[0]);
            std::snprintf(text, sizeof text, "%04x(%04x)", static_cast<unsigned>(shape->opcode), static_cast<unsigned>(code));
            note(text);
            if (shape->opcode == 0x1015) data_ = Bytes{static_cast<unsigned char>(live)};
            else {
                if (!props.count(code) || (unreadable_after_write.count(code) && begins_by_code[code] > 0)) return FinalReply(0x200a);
                data_ = DescBytes(code);
                if (zero_at.count(code) && ++reads_of[code] == zero_at[code]) {
                    data_.clear();
                    zero_ = true;
                }
            }
            offset_ = 0;
            writing_ = false;
            return ReadBeginReply(L"ctx-r" + std::to_wstring(read_begins), data_.size());
        }
        case SettingsCommandKind::ExecuteWithDataToWrite: {
            if (shape->opcode != 0x1016 || shape->arguments.size() != 1) { ++forbidden; throw std::runtime_error("forbidden write operation"); }
            const auto code = static_cast<std::uint16_t>(shape->arguments[0]);
            ++write_begins;
            ++begins_by_code[code];
            std::snprintf(text, sizeof text, "1016(%04x)", static_cast<unsigned>(code));
            note(text);
            current_ = code;
            pending_.clear();
            writing_ = true;
            if (begin_throw.count(code)) throw std::runtime_error("transport failure at write begin");
            if (begin_reject.count(code)) return FinalReply(0x2002);
            if (begin_command_failed.count(code)) return CommandFailedReply();
            return WriteBeginReply(L"ctx-w" + std::to_wstring(write_begins));
        }
        case SettingsCommandKind::ReadData: {
            note("read");
            DWORD requested{};
            request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_READ, &requested);
            const auto count = std::min<std::size_t>(requested, data_.size() - offset_);
            Bytes chunk(data_.begin() + static_cast<std::ptrdiff_t>(offset_), data_.begin() + static_cast<std::ptrdiff_t>(offset_ + count));
            offset_ += count;
            return ChunkReply(chunk);
        }
        case SettingsCommandKind::WriteData: {
            ++write_datas;
            note("write_data");
            const auto data = InspectSettingsWriteData(request);
            if (data_throw.count(current_)) throw std::runtime_error("transport failure at write data");
            if (data_fail.count(current_)) return CommandFailedReply();
            pending_ = data ? data->bytes : Bytes{};
            return WrittenReply(data_short.count(current_) ? 0 : static_cast<DWORD>(pending_.size()));
        }
        case SettingsCommandKind::EndDataTransfer: {
            note(writing_ ? "write_end" : "end");
            if (!writing_ && zero_) { zero_ = false; return FinalReply(0x200a); }
            if (!writing_) return FinalReply();
            ++write_ends;
            writing_ = false;
            if (end_throw.count(current_)) throw std::runtime_error("transport failure at write end");
            if (end_reject.count(current_)) return FinalReply(end_reject[current_]);
            auto& prop = props.at(current_);
            if (!ignore_write.count(current_) && pending_.size() == D810ValueBytes(static_cast<D810ValueType>(prop.type))) {
                const auto type = static_cast<D810ValueType>(prop.type);
                prop.current = apply_as.count(current_) ? apply_as[current_] : D810DecodeValue(type, pending_, 0);
            }
            return FinalReply();
        }
        default: ++forbidden; throw std::runtime_error("other command reached the body");
        }
    }
    std::size_t Count(const std::string& entry) const { return static_cast<std::size_t>(std::count(trace.begin(), trace.end(), entry)); }
private:
    Bytes data_, pending_;
    std::size_t offset_ = 0;
    std::uint16_t current_ = 0;
    bool writing_ = false, zero_ = false;
};
inline const std::vector<std::int64_t> kShutters{125, 166, 250, 333, 500, 1000, 1667, 2500, 3333, 5000, 10000, 20000, 0xfffffffdLL, 0xffffffffLL};
inline FakeWriteBody Body(std::int64_t shutter, std::int64_t aperture, std::int64_t iso) {
    FakeWriteBody body;
    body.props[0x500e] = {4, 1, 1, 2, {1, 2, 3, 4}};
    body.props[0x500d] = {6, 1, shutter, 2, kShutters};
    body.props[0x5007] = {4, 1, aperture, 2, {400, 560, 800, 1100, 1600}};
    body.props[0x500f] = {4, 1, iso, 2, {64, 100, 200, 400}};
    body.props[0xd054] = {2, 1, 0, 2, {0, 1}};
    body.props[0x5005] = {4, 1, 2, 2, {2, 4, 5, 6, 7, 0x8010}};
    body.props[0x500b] = {4, 1, 3, 2, {1, 2, 3, 4}};
    body.props[0x5010] = {3, 1, 0, 1, {-3000, 3000, 500}};
    body.props[0xd200] = {2, 1, 1, 2, {1, 2}};
    body.props[0xd14e] = {2, 1, 0, 2, {0, 1}};
    return body;
}
inline D810SettingsSnapshot Snapshot(FakeWriteBody& body, const char* alias) {
    WpdSettingsReadSession session([&](IPortableDeviceValues* request) { return body(request); }, [] { return true; }, [] { return true; });
    return session.ReadAll(alias, nullptr).readings;
}

// The record in memory, for the runs whose subject is not the file (each file
// append is flushed to the disk, which is slow on a busy machine). The tests
// about the file use D810SettingsFileJournal.
class MemoryJournal final: public D810SettingsJournal {
public:
    bool Append(const std::string& line) override { text_ += line + "\n"; return true; }
    D810TextFile Read() const override {
        D810TextFile file;
        file.kind = text_.empty() ? D810TextFile::Kind::Absent : D810TextFile::Kind::Read;
        file.text = text_;
        return file;
    }
private:
    std::string text_;
};
// A journal whose appends start failing after `ok` successful ones.
class FailingJournal final: public D810SettingsJournal {
public:
    FailingJournal(D810SettingsJournal& inner, int ok): inner_(inner), ok_(ok) {}
    bool Append(const std::string& line) override { return ok_-- > 0 && inner_.Append(line); }
    D810TextFile Read() const override { return inner_.Read(); }
private:
    D810SettingsJournal& inner_;
    int ok_;
};

struct FakeAccess final: D810SettingsCameraAccess {
    FakeWriteBody* bodies[2]{};
    int open = -1;
    bool overlap = false;
    int opens[2]{}, closes[2]{};
    bool close_ok[2]{true, true};
    bool open_fail[2]{};
    std::string model[2]{"D810", "D810"}, firmware[2]{"1.00", "1.00"};
    // The flag a watchdog of camera i would raise (shared by all its opens here).
    std::shared_ptr<std::atomic<bool>> cancel[2];
    // Requests that reached a body after its flag was raised.
    int after_cancel[2]{};
    D810OpenedCamera Open(D810Camera camera) override {
        const auto i = static_cast<int>(camera);
        if (open != -1) overlap = true;
        if (open_fail[i]) return {};
        open = i;
        ++opens[i];
        return {[this, i](IPortableDeviceValues* request) {
                    if (cancel[i] && cancel[i]->load()) ++after_cancel[i];
                    return (*bodies[i])(request);
                },
            model[i], firmware[i], cancel[i]};
    }
    bool Close(D810Camera camera) override {
        const auto i = static_cast<int>(camera);
        ++closes[i];
        open = -1;
        return close_ok[i];
    }
};
} // namespace a0::phase0::experimental::test_fakes
