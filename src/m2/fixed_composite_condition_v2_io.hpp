#pragma once
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// The small pieces that the reader of the condition v2 (fixed_composite_condition_v2.cpp) and the writer of it (fixed_composite_condition_write_v2.cpp)
// both use, defined once. Internal to src/m2: not installed, not part of the include directory of the libraries.
namespace a0::m2::experimental::condition_v2_io {
[[noreturn]] inline void Reject(const std::string& what){throw std::invalid_argument("fixed composite condition v2: "+what);}
// Reads at most `limit` bytes of a regular file. not_found is reported through
// `found` so the caller decides whether absence is allowed.
inline std::string ReadRegularFile(const std::filesystem::path& file,std::size_t limit,const char* what,bool& found){
    std::error_code error;const auto status=std::filesystem::symlink_status(file,error);
    found=true;
    if(status.type()==std::filesystem::file_type::not_found){found=false;return {};}
    if(error || status.type()!=std::filesystem::file_type::regular)throw std::invalid_argument(std::string(what)+" is not a regular file");
    std::ifstream in(file,std::ios::binary);if(!in)throw std::runtime_error(std::string(what)+" unreadable");
    std::string text;text.resize(limit+1);in.read(text.data(),static_cast<std::streamsize>(text.size()));
    if(in.bad())throw std::runtime_error(std::string(what)+" unreadable");
    text.resize(static_cast<size_t>(in.gcount()));
    if(text.size()>limit)throw std::invalid_argument(std::string(what)+" too large");
    return text;
}
inline std::vector<unsigned char> Bytes(std::string_view text){return std::vector<unsigned char>(text.begin(),text.end());}
}  // namespace a0::m2::experimental::condition_v2_io
