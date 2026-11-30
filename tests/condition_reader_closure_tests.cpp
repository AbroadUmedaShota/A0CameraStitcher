// The link closure of a program that reads a fixed composite condition and writes none (#351). One small program uses the readers of the condition
// v2 and v3 (the loader of either version, the reader of a folder of revisions, the parser and the formatter of v3, the hash of bytes) and is linked
// without a0_m2_fixed_composite_condition_writer (CMakeLists.txt). tests/condition_reader_closure_tests.cmake runs it and reads the map of its
// link: no object and no name of the writers is in it. Taking the address of a function uses it for the link.
#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"

#include <cstring>

namespace {
template<class F> void Use(F f,volatile unsigned char* sink){
    unsigned char bytes[sizeof(F)];
    std::memcpy(bytes,&f,sizeof(F));
    for(const auto b:bytes)*sink=static_cast<unsigned char>(*sink^b);
}
} // namespace

int main(){
    namespace m2x=a0::m2::experimental;
    volatile unsigned char sink=0;
    Use(&m2x::LoadFixedCompositeConditionAny,&sink);
    Use(&m2x::LoadFixedCompositeConditionV3,&sink);
    Use(&m2x::LoadActiveFixedCompositeRevisionV3,&sink);
    Use(&m2x::ParseFixedCompositeConditionV3,&sink);
    Use(&m2x::FormatFixedCompositeConditionV3,&sink);
    Use(&m2x::FixedCompositeBytesSha256,&sink);
    Use(&m2x::FixedCompositeRevisionFileName,&sink);
    Use(&m2x::FixedCompositeProfileFileName,&sink);
    return 0;
}
