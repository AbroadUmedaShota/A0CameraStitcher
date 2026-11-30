#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <system_error>

// The writer of a revision of the condition v3: an exclusive partial, flushed, read back, moved without replacing. Apart from the reader
// (fixed_composite_condition_v3.cpp) so that a program that only reads a condition does not hold it.
namespace a0::m2::experimental {
namespace {
std::runtime_error IoError(const char* what){
    return std::runtime_error(std::string("fixed composite condition v3 ")+what+" (error "+std::to_string(GetLastError())+")");
}
void RemoveOwnPartial(const std::filesystem::path& partial){
    std::error_code ignored;std::filesystem::remove(partial,ignored);
}

// Writes `text` as a NEW file: an exclusive partial beside it, flushed, read back and compared (and checked by `verify`), then moved
// without replacing. An existing file or partial is never overwritten. (The same steps as the v2 writer's.)
void WriteNewFile(const std::filesystem::path& file,const std::string& text,const char* what,const std::function<bool(const std::string&)>& verify){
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
}

void WriteFixedCompositeConditionV3(const std::filesystem::path& folder,const FixedCompositeConditionV3& condition){
    // Format validates; the file ends with a newline.
    const auto text=FormatFixedCompositeConditionV3(condition)+"\n";
    const auto name=FixedCompositeRevisionFileName(condition.revision.sequence);
    if(condition.revision.sequence>1){
        // A revision is written after the one before it, so a number is never skipped.
        std::error_code error;
        const auto before=std::filesystem::symlink_status(folder/FixedCompositeRevisionFileName(condition.revision.sequence-1),error);
        if(before.type()!=std::filesystem::file_type::regular)throw std::invalid_argument("the previous revision is not there; a revision number is never skipped");
    }
    WriteNewFile(folder/name,text,"fixed composite revision",[&](const std::string& reread){
        return FormatFixedCompositeConditionV3(ParseFixedCompositeConditionV3(reread))+"\n"==text;
    });
}
}
