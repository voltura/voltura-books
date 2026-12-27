// Batch runner for generated local fixtures. Never opens a window or connects to SMTP.
#include "cover.h"
#include "reader_extract.h"
#include "mail_setup.h"
#include "history.h"
#include <iostream>

using namespace books;
static std::wstring probe(const fs::path& path) {
    auto kind=path.stem().wstring().substr(4);
    if(kind==L"text"){
        auto result=extractReaderText(path,path.extension()==L".rtf",[]{return false;});
        if(!result)return {};
        std::wstring text;
        for(uint64_t i=0;;++i){
            auto chunk=loadReaderTextChunk(result->path,i);
            if(!chunk)return L"[decode error]";
            text+=chunk->text;
            if(chunk->last)return text;
        }
    }
    if(kind==L"details"){
        auto d=loadBookDetails(path);
        return d.title+L"|"+d.author+L"|"+d.publisher+L"|"+std::to_wstring(d.pages);
    }
    if(kind==L"cover"){
        auto b=loadCover(path,160,220);
        if(!b)return {};
        BITMAP info{};GetObjectW(b,sizeof(info),&info);DeleteObject(b);
        return std::to_wstring(info.bmWidth)+L"x"+std::to_wstring(info.bmHeight);
    }
    if(kind==L"epub"){
        auto r=loadEpubResources(path);
        return r?wide(r->package):L"";
    }
    if(kind==L"history")return sentBefore(path,"abc",L"reader@example.org")?L"yes":L"no";
    std::ifstream input(path,std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(input)),{});
    if(kind==L"mail"||kind==L"help"){
        auto s=parseMailSetup(data);
        if(kind==L"help")return s.guidance;
        return s.host.empty()?L"":s.host+L":"+std::to_wstring(s.port);
    }
    throw std::runtime_error("Unknown fixture");
}
int wmain(int argc,wchar_t** argv){
    if(argc!=2||FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 2;
    for(auto& file:fs::directory_iterator(argv[1])){
        auto path=file.path();
        if(path.extension()==L".out"||path.filename().wstring().size()<5||path.filename().wstring()[3]!=L'-')continue;
        std::ofstream output(path.wstring()+L".out",std::ios::binary);
        output<<utf8(probe(path));
        output.close();if(!output)return 3;
    }
    CoUninitialize();return 0;
}
