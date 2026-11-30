#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "fixed_composite_condition_v2_io.hpp"
#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

// The writers of the condition v2 and of the profile file beside it: an exclusive partial, flushed, read back, moved without replacing. Apart
// from the reader (fixed_composite_condition_v2.cpp) so that a program that only reads a condition does not hold them.
namespace a0::m2::experimental {
namespace {
using condition_v2_io::Reject;
using condition_v2_io::ReadRegularFile;
using condition_v2_io::Bytes;

std::runtime_error IoError(const char* what){
    return std::runtime_error(std::string("fixed composite condition v2 ")+what+" (error "+std::to_string(GetLastError())+")");
}
void RemoveOwnPartial(const std::filesystem::path& partial){
    std::error_code ignored;std::filesystem::remove(partial,ignored);
}

// Writes `text` as a NEW file: an exclusive partial beside it, flushed, read back
// and compared (and checked by `verify`), then moved without replacing. An existing
// file or partial is never overwritten.
void WriteNewFile(const std::filesystem::path& file,const std::string& text,const char* what,
    const std::function<bool(const std::string&)>& verify){
    std::error_code error;
    const auto parent=file.parent_path();
    if(file.filename().empty() || (!parent.empty() && !std::filesystem::is_directory(parent,error)))
        throw std::invalid_argument(std::string(what)+" folder does not exist");
    const auto existing=std::filesystem::symlink_status(file,error);
    if(existing.type()!=std::filesystem::file_type::not_found) // MSVC also sets `error` for a missing file
        throw std::invalid_argument(std::string(what)+" already exists; never overwrite");
    auto partial=file;partial+=L".partial";
    // Exclusive: a partial that is already there is somebody else's, not ours to reuse.
    const HANDLE handle=CreateFileW(partial.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(handle==INVALID_HANDLE_VALUE){
        if(GetLastError()==ERROR_FILE_EXISTS || GetLastError()==ERROR_ALREADY_EXISTS)
            throw std::invalid_argument(std::string(what)+" partial already exists");
        throw IoError("partial cannot be created");
    }
    bool open=true;
    try{
        DWORD written{};
        if(!WriteFile(handle,text.data(),static_cast<DWORD>(text.size()),&written,nullptr) || written!=text.size())throw IoError("write failed");
        if(!FlushFileBuffers(handle))throw IoError("flush failed");
        open=false;if(!CloseHandle(handle))throw IoError("close failed");
    }catch(...){
        if(open)CloseHandle(handle);RemoveOwnPartial(partial);throw;
    }
    try{
        std::string reread;
        { // closed before the move
            std::ifstream in(partial,std::ios::binary);
            reread.assign(std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>());
        }
        if(reread!=text || !verify(reread))
            throw std::runtime_error(std::string(what)+" partial changed");
        // No MOVEFILE_REPLACE_EXISTING: an existing target makes the move fail.
        if(!MoveFileExW(partial.c_str(),file.c_str(),MOVEFILE_WRITE_THROUGH))
            throw IoError("cannot be moved into place without replacing");
    }catch(...){
        RemoveOwnPartial(partial);throw;
    }
}
} // namespace

void WriteFixedCompositeConditionV2(const std::filesystem::path& file,const FixedCompositeConditionV2& condition){
    // Format validates; the file ends with a newline.
    const auto text=FormatFixedCompositeConditionV2(condition)+"\n";
    WriteNewFile(file,text,"fixed composite condition",[&](const std::string& reread){
        return FormatFixedCompositeConditionV2(ParseFixedCompositeConditionV2(reread))+"\n"==text;
    });
}

std::string CopyFixedCompositeProfile(const std::filesystem::path& folder,std::string_view profile_bytes,const FixedCompositeSha256& hash){
    if(!hash)Reject("no SHA-256 provider");
    if(profile_bytes.size()>kMaximumFixedCompositeProfileBytes)Reject("the profile is too large");
    const auto name=FixedCompositeProfileFileName(hash(Bytes(profile_bytes)));
    const auto target=folder/name;
    bool found{};
    const auto existing=ReadRegularFile(target,kMaximumFixedCompositeProfileBytes,"fixed composite profile",found);
    if(found){
        // The name carries the first 16 hex digits of the SHA-256: the same name with other bytes is not ours to replace.
        if(existing!=profile_bytes)Reject("a different profile already has this name; never overwrite");
        return name;
    }
    const std::string text(profile_bytes);
    WriteNewFile(target,text,"fixed composite profile",[&](const std::string& reread){return reread==text;});
    return name;
}
}
