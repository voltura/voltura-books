#include "reader_extract.h"
#include "package_xml.h"
#include <miniz.h>
#include <objbase.h>
#include <xmllite.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <io.h>
#include <fcntl.h>

namespace books {
namespace {
struct Archive {
    mz_zip_archive zip{};
    FILE* file=nullptr;
    ~Archive(){if(zip.m_pState)mz_zip_reader_end(&zip);if(file)fclose(file);}
};
std::shared_ptr<ReaderTextFile> temporaryText(){
    wchar_t folder[32768]{},name[32768]{};
    if(!GetTempPathW(32768,folder)||!GetTempFileNameW(folder,L"vbd",0,name))return {};
    auto result=std::make_shared<ReaderTextFile>();result->path=name;return result;
}
}
// Stream ZIP inflation to a temporary file, then XML text to UTF-16. Neither the
// uncompressed document nor a DOM is held in the application's address space.
std::shared_ptr<ReaderTextFile> extractDocxText(const std::filesystem::path& source,const std::function<bool()>& cancelled){
    try {
        const auto deadline=GetTickCount64()+30000;
        auto stopped=[&]{return cancelled()||GetTickCount64()>deadline;};
        if(stopped())return {};
        Archive archive;
        auto input=CreateFileW(source.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
        if(input==INVALID_HANDLE_VALUE)return {};
        int descriptor=_open_osfhandle(reinterpret_cast<intptr_t>(input),_O_RDONLY|_O_BINARY);
        if(descriptor<0){CloseHandle(input);return {};}
        archive.file=_fdopen(descriptor,"rb");if(!archive.file){_close(descriptor);return {};}
        if(!archive.file||!mz_zip_reader_init_cfile(&archive.zip,archive.file,0,0)||mz_zip_reader_get_num_files(&archive.zip)>10000)return {};
        auto mainPart=packageXml::part(archive.zip,L"officeDocument","word/document.xml");
        int index=mz_zip_reader_locate_file(&archive.zip,mainPart.c_str(),nullptr,MZ_ZIP_FLAG_CASE_SENSITIVE);
        mz_zip_archive_file_stat entry{};
        constexpr uint64_t limit=128ull*1024*1024;
        if(index<0||!mz_zip_reader_file_stat(&archive.zip,index,&entry)||entry.m_is_encrypted||entry.m_uncomp_size>limit)return {};
        auto xmlFile=temporaryText(),result=temporaryText();if(!xmlFile||!result)return {};
        std::ofstream xmlOutput(xmlFile->path,std::ios::binary|std::ios::trunc);
        struct Sink{std::ofstream& output;std::function<bool()> stopped;uint64_t bytes=0;} sink{xmlOutput,stopped};
        auto write=[](void* context,mz_uint64 offset,const void* data,size_t size)->size_t{
            auto& sink=*static_cast<Sink*>(context);
            if(sink.stopped()||offset!=sink.bytes||size>128ull*1024*1024-sink.bytes)return 0;
            sink.output.write(static_cast<const char*>(data),size);sink.bytes+=size;return sink.output?size:0;
        };
        if(!mz_zip_reader_extract_to_callback(&archive.zip,index,write,&sink,0))return {};
        xmlOutput.close();if(!xmlOutput||stopped())return {};
        Microsoft::WRL::ComPtr<IStream> stream;
        Microsoft::WRL::ComPtr<IXmlReader> reader;
        if(FAILED(SHCreateStreamOnFileEx(xmlFile->path.c_str(),STGM_READ|STGM_SHARE_DENY_WRITE,FILE_ATTRIBUTE_NORMAL,FALSE,nullptr,&stream))||
           FAILED(CreateXmlReader(__uuidof(IXmlReader),reinterpret_cast<void**>(reader.GetAddressOf()),nullptr)))return {};
        reader->SetProperty(XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit);
        reader->SetProperty(XmlReaderProperty_MaxElementDepth,128);
        if(FAILED(reader->SetInput(stream.Get())))return {};
        std::ofstream output(result->path,std::ios::binary|std::ios::trunc);
        uint64_t bytes=0;bool wrote=false,inText=false,sawDocument=false;
        auto emit=[&](const wchar_t* value,size_t length){bytes+=length*sizeof(wchar_t);if(bytes>limit)return false;output.write(reinterpret_cast<const char*>(value),length*sizeof(wchar_t));return static_cast<bool>(output);};
        if(!emit(L"\xfeff",1))return {};
        // A cell ends in a paragraph. Defer that separator until we know
        // whether another paragraph, the next cell or the end of row follows.
        wchar_t pending=0;
        auto drain=[&]{
            if(pending&&!emit(&pending,1))return false;
            pending=0;return true;
        };
        struct Frame{
            bool skip=false,body=false,run=false,joinNext=false;
            std::wstring name;
            unsigned columns=1;
        };
        bool sawBody=false;
        std::vector<bool> fieldInstructions;
        unsigned instructionDepth=0;
        auto tabs=[&](unsigned count){
            if(!drain())return false;
            while(count--)if(!emit(L"\t",1))return false;
            return true;
        };
        std::vector<Frame> stack;
        XmlNodeType type;HRESULT hr;
        while((hr=reader->Read(&type))==S_OK){
            if(stopped())return {};
            if(type==XmlNodeType_Element||type==XmlNodeType_EndElement){
                const wchar_t *name=nullptr,*ns=nullptr;reader->GetLocalName(&name,nullptr);reader->GetNamespaceUri(&ns,nullptr);
                std::wstring_view local(name),uri(ns?ns:L"");
                bool word=uri==L"http://schemas.openxmlformats.org/wordprocessingml/2006/main"||uri==L"http://purl.oclc.org/ooxml/wordprocessingml/main";
                bool math=uri==L"http://schemas.openxmlformats.org/officeDocument/2006/math"||uri==L"http://purl.oclc.org/ooxml/officeDocument/math";
                bool start=type==XmlNodeType_Element;
                bool end=!start||reader->IsEmptyElement();
                if(start){
                    if(stack.empty()){
                        if(!word||local!=L"document")return {};
                        sawDocument=true;
                    }
                    Frame frame;
                    if(!stack.empty()){
                        frame.skip=stack.back().skip;
                        frame.body=stack.back().body;
                    }
                    if(stack.size()==1&&word&&local==L"body"){
                        if(sawBody)return {};
                        sawBody=frame.body=true;
                    }
                    if(word)frame.name=local;
                    auto attr=[&](const wchar_t* key){
                        std::wstring result;
                        if(reader->MoveToAttributeByName(key,ns)==S_OK){
                            const wchar_t* raw=nullptr;reader->GetValue(&raw,nullptr);
                            if(raw)result=raw;
                            reader->MoveToElement();
                        }
                        return result;
                    };
                    auto parent=[&](size_t n,std::wstring_view key){
                        return stack.size()>=n&&stack[stack.size()-n].name==key;
                    };
                    // Tracked deletions can affect the containing row or
                    // paragraph mark rather than a range of text.
                    if(word&&local==L"del"){
                        if(parent(1,L"trPr")&&parent(2,L"tr"))stack[stack.size()-2].skip=true;
                        if(parent(1,L"rPr")&&parent(2,L"pPr")&&parent(3,L"p"))stack[stack.size()-3].joinNext=true;
                    }
                    if(frame.body&&!frame.skip&&word){
                        if(local==L"fldChar"){
                            auto kind=attr(L"fldCharType");
                            if(kind==L"begin"){
                                if(fieldInstructions.size()>=128)return {};
                                fieldInstructions.push_back(true);++instructionDepth;
                            }else if(!fieldInstructions.empty()&&(kind==L"separate"||kind==L"end")){
                                if(fieldInstructions.back())--instructionDepth;
                                fieldInstructions.back()=false;
                                if(kind==L"end")fieldInstructions.pop_back();
                            }
                        }
                        if((local==L"gridSpan"&&parent(1,L"tcPr")&&parent(2,L"tc"))||
                           (local==L"gridBefore"&&parent(1,L"trPr")&&parent(2,L"tr"))){
                            auto value=attr(L"val");
                            if(!value.empty()&&value.size()<=4&&value.find_first_not_of(L"0123456789")==value.npos){
                                auto cols=std::stoul(value);
                                if(cols&&cols<=1024)stack[stack.size()-2].columns=local==L"gridBefore"?cols+1:cols;
                            }
                        }
                    }
                    frame.run=word&&local==L"r";
                    if(word&&(local==L"rt"||local==L"moveFrom"||local==L"del"||local==L"pPr"||local==L"rPrChange"))frame.skip=true;
                    // Use the portable fallback branch once, never both renderings.
                    if(local==L"Choice"&&uri==L"http://schemas.openxmlformats.org/markup-compatibility/2006")frame.skip=true;
                    if(!frame.skip&&word&&(local==L"vanish"||local==L"webHidden")&&stack.size()>=2&&stack[stack.size()-2].run){
                        auto value=attr(L"val");
                        if(value!=L"0"&&value!=L"false"&&value!=L"off")stack[stack.size()-2].skip=true;
                    }
                    stack.push_back(frame);
                }
                if(stack.empty())return {};
                bool visible=stack.back().body&&!stack.back().skip&&!instructionDepth;
                inText=visible&&start&&!end&&(word||math)&&local==L"t";
                if(visible&&word){
                    if(start&&local==L"tc"&&stack.size()>1&&stack[stack.size()-2].name==L"tr"){
                        auto& row=stack[stack.size()-2];
                        if(row.columns>1&&!tabs(row.columns-1))return {};
                        row.columns=1;
                    }
                    if(end&&local==L"p"&&!stack.back().joinNext){
                        if(!drain())return {};
                        pending=L'\n';
                    }else if(end&&local==L"tc"){
                        pending=0;
                        if(stack.back().columns>1&&!tabs(stack.back().columns-1))return {};
                        pending=L'\t';
                    }
                    else if(end&&local==L"tr")pending=L'\n';
                    else if(start){
                        wchar_t ch=0;
                        if(local==L"cr"||local==L"br")ch=L'\n';
                        else if(local==L"tab"||local==L"ptab")ch=L'\t';
                        else if(local==L"noBreakHyphen")ch=0x2011;
                        else if(local==L"softHyphen")ch=0xad;
                        if(ch){
                            if(!drain()||!emit(&ch,1))return {};
                            wrote=true;
                        }
                    }
                }
                if(end)stack.pop_back();
            }else if(inText&&(type==XmlNodeType_Text||type==XmlNodeType_Whitespace||type==XmlNodeType_CDATA)){
                if(!drain())return {};
                wchar_t buffer[4096];UINT count=0;HRESULT valueHr;
                do{valueHr=reader->ReadValueChunk(buffer,4096,&count);if(FAILED(valueHr)||stopped()||!emit(buffer,count))return {};wrote|=count>0;}while(count);
            }
        }
        if(!drain())return {};
        output.flush();if(hr!=S_FALSE||!sawDocument||!wrote||!output||stopped())return {};
        output.close();return result;
    }catch(...){return {};}
}
}
