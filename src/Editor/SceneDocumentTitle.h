#pragma once
#include <string>
#include <string_view>

namespace engine {
// Remove only the suffix this instance added; external title changes become the new base.
class SceneDocumentTitle final {
    std::wstring base_,marked_;
    bool ownsSuffix_=false;
public:
    std::wstring update(std::wstring_view current,bool dirty){
        if(!ownsSuffix_||current!=marked_)base_=current;
        ownsSuffix_=dirty;
        if(dirty){marked_=base_+L"*";return marked_;}
        return base_;
    }
};
}
