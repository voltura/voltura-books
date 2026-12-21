#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <filesystem>
#include <string>
#include <string_view>

namespace books {
// Open lazily: scrolling through a folder must not read or change bookmarks.
// Each section names a path digest, so file paths stay out of the INI file.
class ReadingPosition {
    std::filesystem::path file;
    std::wstring section,revision,value;
    bool dirty=false;
public:
    void configure(const std::filesystem::path& directory) {
        if(!directory.empty())file=directory/L"positions.ini";
    }
    void flush() {
        if(!dirty||section.empty())return;
        std::error_code error;
        std::filesystem::create_directories(file.parent_path(),error);
        if(error)return;
        auto record=revision+value;
        if(WritePrivateProfileStringW(section.c_str(),L"Location",record.c_str(),file.c_str()))dirty=false;
    }
    void reset() {
        flush();
        section.clear();revision.clear();value.clear();dirty=false;
    }
    void open(const std::filesystem::path& path,bool fallback=false) {
        if(file.empty()||!section.empty()||path.empty())return;
        WIN32_FILE_ATTRIBUTE_DATA attrs{};
        if(!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&attrs))return;
        std::error_code error;
        auto absolute=std::filesystem::absolute(path,error);
        if(error)return;
        auto key=absolute.lexically_normal().wstring();
        BYTE hash[32]{};
        if(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,reinterpret_cast<PUCHAR>(key.data()),
                      static_cast<ULONG>(key.size()*sizeof(wchar_t)),hash,sizeof(hash))<0)return;
        constexpr wchar_t hex[]=L"0123456789abcdef";
        section=fallback?L"text-":L"book-";
        for(auto byte:hash){section+=hex[byte>>4];section+=hex[byte&15];}
        auto size=(ULONGLONG(attrs.nFileSizeHigh)<<32)|attrs.nFileSizeLow;
        auto stamp=(ULONGLONG(attrs.ftLastWriteTime.dwHighDateTime)<<32)|attrs.ftLastWriteTime.dwLowDateTime;
        revision=L"1:"+std::to_wstring(size)+L":"+std::to_wstring(stamp)+L":";
        wchar_t record[4224]{};
        auto n=GetPrivateProfileStringW(section.c_str(),L"Location",L"",record,4224,file.c_str());
        std::wstring_view saved(record,n);
        if(n<4223&&saved.starts_with(revision))value=saved.substr(revision.size());
    }
    const std::wstring& location() const {return value;}
    bool update(const std::wstring& next) {
        if(section.empty()||next==value||next.size()>4096||next.find_first_of(L"\r\n")!=std::wstring::npos)return false;
        value=next;dirty=true;return true;
    }
    // Numeric native anchors are unsigned decimal; invalid records start at the beginning.
    uint64_t number(uint64_t limit)const {
        uint64_t result=0;
        for(auto c:value){
            if(c<L'0'||c>L'9'||result>limit/10)return 0;
            result=result*10+(c-L'0');
            if(result>limit)return 0;
        }
        return result;
    }
};
}
