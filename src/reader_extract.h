#pragma once
#include "text_reader.h"
#include <vector>
#include <memory>
#include "html_text.h"
#include "rtf_text.h"

namespace books {
struct ReaderTextFile {
    std::filesystem::path path;
    ~ReaderTextFile(){if(!path.empty())DeleteFileW(path.c_str());}
};
std::shared_ptr<ReaderTextFile> extractDocxText(const std::filesystem::path& source,const std::function<bool()>& cancelled);
// Text-only fallback is deliberately separate from formatted rendering. It never
// creates a DOM/Rich Edit document, activates objects or decodes embedded images.
inline std::shared_ptr<ReaderTextFile> extractReaderText(const std::filesystem::path& source,bool rtf,const std::function<bool()>& cancelled) {
    auto extension=source.extension().wstring();std::transform(extension.begin(),extension.end(),extension.begin(),towlower);
    if(extension==L".docx")return extractDocxText(source,cancelled);
    try {
        wchar_t temp[32768]{};if(!GetTempPathW(32768,temp))return {};
        wchar_t name[32768]{};if(!GetTempFileNameW(temp,L"vbr",0,name))return {};
        auto result=std::make_shared<ReaderTextFile>();result->path=name;
        std::ofstream output(result->path,std::ios::binary|std::ios::trunc);if(!output)return {};
        const wchar_t bom=0xfeff;output.write(reinterpret_cast<const char*>(&bom),sizeof(bom));
        bool wrote=false;size_t steps=0;bool cancelledWork=false;
        auto write=[&](wchar_t c){if(c){output.write(reinterpret_cast<const char*>(&c),sizeof(c));wrote=true;}};
        wchar_t high=0;
        auto put=[&](wchar_t c){
            const bool low=c>=0xdc00&&c<=0xdfff;
            if(high){
                write(low?high:0xfffd);high=0;
                if(low){write(c);return;}
            }
            if(c>=0xd800&&c<=0xdbff)high=c;
            else write(low?0xfffd:c);
        };
        std::ifstream raw;
        std::optional<TextChunk> chunk;size_t position=0;uint64_t index=0;
        if(rtf){raw.open(source,std::ios::binary);char magic[5]{};raw.read(magic,5);if(raw.gcount()!=5||memcmp(magic,"{\\rtf",5))return {};raw.seekg(0);}
        int pending=-1;
        auto get=[&]() -> int {
            if((++steps%4096)==0&&(!output||cancelled())){cancelledWork=true;return -1;}
            if(pending>=0){auto c=pending;pending=-1;return c;}
            if(rtf)return raw.get();
            if(!chunk||position==chunk->text.size()){
                if(chunk&&chunk->last)return -1;
                chunk=loadReaderTextChunk(source,index++,cancelled);position=0;
                if(!chunk){cancelledWork=true;return -1;}
            }
            return chunk->text[position++];
        };
        if(rtf){
            if(!rtfText::extract(get,put,pending)||raw.bad())return {};
        }else if(!htmlText::extract(get,put))return {};
        if(high)write(0xfffd);
        output.flush();if(!output||!wrote||cancelledWork||cancelled())return {};output.close();return result;
    }catch(...){return {};}
}
}
