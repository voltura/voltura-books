#include "cover.h"
#include "package_xml.h"
#include "formats.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <shcore.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propvarutil.h>
#include <miniz.h>
#include <wincodec.h>
#include <xmllite.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <map>
#include <set>
#include <mutex>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace books {
using Microsoft::WRL::ComPtr;
namespace {
using Bytes = std::vector<BYTE>;
using namespace packageXml;
struct Zip {
    mz_zip_archive archive{};
    FILE* file = nullptr;
    ~Zip() { if (archive.m_pState) mz_zip_reader_end(&archive); if (file) fclose(file); }
    Bytes read(const std::string& path, size_t limit) {
        int index = mz_zip_reader_locate_file(&archive, path.c_str(), nullptr, MZ_ZIP_FLAG_CASE_SENSITIVE);
        mz_zip_archive_file_stat entry{};
        if (index < 0 || !mz_zip_reader_file_stat(&archive, index, &entry) || entry.m_uncomp_size > limit || !entry.m_uncomp_size) return {};
        Bytes bytes(static_cast<size_t>(entry.m_uncomp_size));
        if (!mz_zip_reader_extract_to_mem(&archive, index, bytes.data(), bytes.size(), 0)) return {};
        return bytes;
    }
};
std::wstring trim(std::wstring value){
    value.erase(0,value.find_first_not_of(L" \t\r\n"));
    value.erase(value.find_last_not_of(L" \t\r\n")+1);
    return value;
}
std::string packagePath(Zip& zip,const Bytes& container){
    std::string package;
    if(!xml(container,[&](const auto& name,const auto& a,const auto& parents){
        if(name!=L"rootfile"||!package.empty()||parents.size()!=2||
           parents[0]!=L"container"||parents[1]!=L"rootfiles")return;
        auto type=trim(attr(a,L"media-type"));
        if(!type.empty()&&_wcsicmp(type.c_str(),L"application/oebps-package+xml"))return;
        // The container names an archive entry. Some producers URL-encode it.
        auto target=trim(attr(a,L"full-path"));
        auto raw=utf8(target);
        auto path=resolve("",target);
        if(path.empty())return;
        if(raw.find('%')!=raw.npos&&raw.find_first_of("\\:")==raw.npos&&raw.front()!='/'&&
           !raw.starts_with("../")&&raw.find("/../")==raw.npos&&
           mz_zip_reader_locate_file(&zip.archive,raw.c_str(),nullptr,MZ_ZIP_FLAG_CASE_SENSITIVE)>=0)package=raw;
        else if(mz_zip_reader_locate_file(&zip.archive,path.c_str(),nullptr,MZ_ZIP_FLAG_CASE_SENSITIVE)>=0)package=path;
    }))return {};
    return package;
}
// Check the frame before committing to a candidate. A broken image must not
// mask the remaining alternatives in an EPUB guide or a Word package.
bool hasFrame(const Bytes& data){
    if(data.empty())return false;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IStream> stream;stream.Attach(SHCreateMemStream(data.data(),static_cast<UINT>(data.size())));
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    UINT w=0,h=0;
    return stream&&SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))&&
        SUCCEEDED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder))&&
        SUCCEEDED(decoder->GetFrame(0,&frame))&&SUCCEEDED(frame->GetSize(&w,&h))&&w&&h&&uint64_t(w)*h<=64000000;
}
Bytes coverBytes(Zip& zip,std::string* selectedPath=nullptr) {
    constexpr size_t XmlLimit=1024*1024, ImageLimit=8*1024*1024;
    auto package=packagePath(zip,zip.read("META-INF/container.xml",XmlLimit));
    if(package.empty())return {};
    struct Item { std::wstring id, href, type, properties; };
    std::vector<Item> items;
    std::wstring coverId;
    std::vector<std::wstring> guides;
    if(!xml(zip.read(package,XmlLimit),[&](const auto& name,const auto& a,const auto& parents) {
        if(parents.size()!=2||parents[0]!=L"package")return;
        if(parents[1]==L"metadata"&&name==L"meta"&&attr(a,L"name")==L"cover"&&coverId.empty())
            coverId=trim(attr(a,L"content"));
        if(parents[1]==L"manifest"&&name==L"item")
            items.push_back({attr(a,L"id"),attr(a,L"href"),trim(attr(a,L"media-type")),attr(a,L"properties")});
        if(parents[1]==L"guide"&&name==L"reference"&&attr(a,L"type")==L"cover")guides.push_back(attr(a,L"href"));
    }))return {};
    unsigned remaining=64;
    auto follow=[&](auto& self,const std::string& page,const std::wstring& type,int depth)->Bytes{
        if(page.empty()||!remaining||depth>3)return {};
        --remaining;
        auto dot=page.find_last_of('.');
        auto ext=dot==page.npos?std::string():page.substr(dot);
        std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(tolower(c));});
        if(_wcsicmp(type.c_str(),L"application/xhtml+xml")&&_wcsicmp(type.c_str(),L"image/svg+xml")&&
           ext!=".svg"&&ext!=".xhtml"&&ext!=".html"&&ext!=".htm"&&ext!=".xml"){
            auto bytes=zip.read(page,ImageLimit);
            if(!hasFrame(bytes))return {};
            if(selectedPath)*selectedPath=page;
            return bytes;
        }
        std::vector<std::string> candidates;
        auto base=page;
        bool based=false;
        if(!xml(zip.read(page,XmlLimit),[&](const auto& name,const auto& a,const auto& parents){
            if(candidates.size()>=remaining)return;
            for(auto& parent:parents)if(parent==L"defs"||parent==L"template"||parent==L"script")return;
            if(name==L"base"&&!based){
                auto href=trim(attr(a,L"href"));
                if(href.empty())return;
                based=true;
                if(href.ends_with(L"/"))href+=L"_";
                base=resolve(page,href);
                return;
            }
            if(base.empty()||(name!=L"img"&&name!=L"image"&&name!=L"object"))return;
            auto path=resolve(base,attr(a,name==L"img"?L"src":name==L"object"?L"data":L"href"));
            if(!path.empty())candidates.push_back(path);
        }))return {};
        for(const auto& path:candidates){
            auto bytes=self(self,path,L"",depth+1);
            if(!bytes.empty())return bytes;
        }
        return {};
    };
    auto getImage=[&](const std::wstring& href,const std::wstring& type){
        return follow(follow,resolve(package,href),type,0);
    };
    for(const auto& item:items) {
        std::wistringstream properties(item.properties); std::wstring token;
        while(properties>>token) if(token==L"cover-image") { auto bytes=getImage(item.href,item.type); if(!bytes.empty()) return bytes; }
    }
    for(const auto& item:items) if(!coverId.empty() && item.id==coverId) { auto bytes=getImage(item.href,item.type); if(!bytes.empty()) return bytes; }
    for(auto& guide:guides){auto bytes=getImage(guide,L"");if(!bytes.empty())return bytes;}
    return {};
}
}
BookDetails loadBookDetails(const std::filesystem::path& file,unsigned knownPages) noexcept {
    BookDetails details;
    details.pages=knownPages;
    try {
        auto format=fileFormat(file.extension().wstring()); if(!format) return details;
        // Cached/fast Windows properties only: never start an external editor.
        ComPtr<IPropertyStore> properties;
        if(SUCCEEDED(SHGetPropertyStoreFromParsingName(file.c_str(),nullptr,GPS_FASTPROPERTIESONLY,IID_PPV_ARGS(&properties)))) {
            auto read=[&](REFPROPERTYKEY key) {
                PROPVARIANT value{}; std::wstring result;
                if(SUCCEEDED(properties->GetValue(key,&value))) {
                    PWSTR text=nullptr;
                    if(SUCCEEDED(PropVariantToStringAlloc(value,&text))) { result=text; CoTaskMemFree(text); }
                }
                PropVariantClear(&value); return result;
            };
            details.title=read(PKEY_Title); details.author=read(PKEY_Author);
        }
        if(std::wstring(format->extension)==L".pdf") {
            if(knownPages)return details;
            auto storage=winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(file.wstring()).get();
            details.pages=winrt::Windows::Data::Pdf::PdfDocument::LoadFromFileAsync(storage).get().PageCount();
            return details;
        }
        if(std::wstring(format->extension)!=L".epub" && std::wstring(format->extension)!=L".docx") return details;
        Zip zip; zip.file=_wfopen(file.c_str(),L"rb");
        if(!zip.file || !mz_zip_reader_init_cfile(&zip.archive,zip.file,0,0) || mz_zip_reader_get_num_files(&zip.archive)>10000) return details;
        auto readText=[&](const Bytes& bytes,bool pageCount) {
            if(bytes.empty()) return;
            ComPtr<IStream> stream; stream.Attach(SHCreateMemStream(bytes.data(),static_cast<UINT>(bytes.size())));
            ComPtr<IXmlReader> reader;
            if(!stream || FAILED(CreateXmlReader(IID_PPV_ARGS(&reader),nullptr))) return;
            reader->SetProperty(XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit);
            reader->SetProperty(XmlReaderProperty_MaxElementDepth,64);
            if(FAILED(reader->SetInput(stream.Get()))) return;
            const bool epub=std::wstring(format->extension)==L".epub";
            // Refinements can follow the title or creator they describe.
            struct Field{std::wstring name,id,role,value;};
            std::vector<Field> fields;
            std::map<std::wstring,std::wstring> roles;
            std::wstring mainId;
            Field current;
            auto attribute=[&](const wchar_t* name,const wchar_t* uri=nullptr){
                std::wstring value;
                if(reader->MoveToAttributeByName(name,uri)==S_OK){
                    const wchar_t* text=nullptr;
                    if(SUCCEEDED(reader->GetValue(&text,nullptr))&&text)value=trim(text);
                    reader->MoveToElement();
                }
                return value;
            };
            bool metadata=false,legacy=false,space=false;
            UINT fieldDepth=0,level=0;
            HRESULT hr;
            XmlNodeType type;
            while((hr=reader->Read(&type))==S_OK) {
                if(type==XmlNodeType_EndElement)--level;
                const auto depth=level;
                if(type==XmlNodeType_Element&&!reader->IsEmptyElement())++level;
                const wchar_t* text=nullptr;
                if(type==XmlNodeType_Element) {
                    reader->GetLocalName(&text,nullptr);
                    std::wstring name(text);
                    if(!depth){
                        if(epub?name!=L"package":name!=L"properties"&&name!=L"Properties"&&name!=L"coreProperties")return;
                        continue;
                    }
                    if(epub&&depth==1)metadata=name==L"metadata";
                    if(epub&&depth==2)legacy=name==L"dc-metadata";
                    if(depth!=(epub?(legacy?3u:2u):1u)||(epub&&!metadata)||reader->IsEmptyElement())continue;
                    if(name==L"meta"&&epub){
                        auto property=attribute(L"property"),ref=attribute(L"refines");
                        if((property!=L"title-type"&&property!=L"role")||ref.size()<2||ref.front()!=L'#')continue;
                        current={property,ref.substr(1)};
                    }else{
                        if(pageCount?name!=L"Pages":name!=L"title"&&name!=L"creator"&&name!=L"publisher")continue;
                        const wchar_t* raw=nullptr;
                        reader->GetNamespaceUri(&raw,nullptr);
                        std::wstring_view ns(raw?raw:L"");
                        if(!pageCount&&!ns.empty()&&ns!=L"http://purl.org/dc/elements/1.1/"&&
                           ns!=L"http://purl.org/dc/elements/1.0/"&&ns!=L"http://purl.org/dc/terms/"&&
                           ns!=L"http://www.idpf.org/2007/opf")continue;
                        current={name,attribute(L"id"),attribute(L"role",L"http://www.idpf.org/2007/opf")};
                    }
                    space=false;
                    fieldDepth=depth;
                }else if(!current.name.empty()&&(type==XmlNodeType_Text||type==XmlNodeType_CDATA||type==XmlNodeType_Whitespace)){
                    UINT length=0;
                    if(FAILED(reader->GetValue(&text,&length)))return;
                    for(UINT i=0;i<length&&current.value.size()<512;++i){
                        if(wcschr(L" \t\r\n",text[i])){space=!current.value.empty();continue;}
                        if(space)current.value+=L' ';
                        space=false;
                        if(current.value.size()<512)current.value+=text[i];
                    }
                }else if(type==XmlNodeType_EndElement&&depth==fieldDepth&&!current.name.empty()){
                    auto& value=current.value;
                    if(!value.empty()&&value.back()>=0xd800&&value.back()<=0xdbff)value.pop_back();
                    if(!value.empty()&&value.back()==L' ')value.pop_back();
                    if(current.name==L"title-type"&&value==L"main")mainId=current.id;
                    else if(current.name==L"role")roles[current.id]=value;
                    else if(!value.empty())fields.push_back(std::move(current));
                    current={};
                }
            }
            if(hr!=S_FALSE)return;
            BookDetails parsed;
            std::set<std::wstring> authors;
            for(auto& field:fields){
                auto& value=field.value;
                if(field.name==L"title"&&(parsed.title.empty()||(!mainId.empty()&&mainId==field.id)))parsed.title=value;
                if(field.name==L"creator"){
                    if(roles.contains(field.id))field.role=roles.at(field.id);
                    if(field.role==L"ill"||field.role==L"edt"||field.role==L"trl"||
                       field.role==L"nrt"||field.role==L"pbl")continue;
                    if(!authors.insert(value).second)continue;
                    if(!parsed.author.empty())parsed.author+=L", ";
                    parsed.author+=value;
                }
                if(field.name==L"publisher"&&parsed.publisher.empty())parsed.publisher=value;
                if(field.name==L"Pages"){
                    value.erase(0,value.find_first_not_of(L'0'));
                    if(!value.empty()&&value.size()<=6&&value.find_first_not_of(L"0123456789")==value.npos)
                        parsed.pages=std::stoul(value);
                }
            }
            if(!parsed.title.empty())details.title=parsed.title;
            if(!parsed.author.empty())details.author=parsed.author;
            if(!parsed.publisher.empty())details.publisher=parsed.publisher;
            if(parsed.pages&&!knownPages){details.pages=parsed.pages;details.savedPageCount=true;}
        };
        if(std::wstring(format->extension)==L".epub") {
            auto package=packagePath(zip,zip.read("META-INF/container.xml",1024*1024));
            if(!package.empty())readText(zip.read(package,1024*1024),false);
        } else {
            readText(zip.read(part(zip.archive,L"metadata/core-properties","docProps/core.xml"),1024*1024),false);
            readText(zip.read(part(zip.archive,L"extended-properties","docProps/app.xml"),1024*1024),true);
        }
    } catch(...) {}
    return details;
}

struct PdfSession {
    std::mutex mutex;
    winrt::Windows::Data::Pdf::PdfDocument document{nullptr};
    std::filesystem::path path;
};
std::shared_ptr<PdfSession> newPdfSession(){return std::make_shared<PdfSession>();}
static HBITMAP loadImage(const std::filesystem::path& epub, int width, int height, unsigned pageIndex,
                         PdfSession* session=nullptr,unsigned* pages=nullptr) noexcept {
    try {
        if(width<=0 || height<=0 || width>16384 || height>16384 || static_cast<uint64_t>(width)*height>64000000) return nullptr;
        auto format=fileFormat(epub.extension().wstring()); if(!format) return nullptr;
        ComPtr<IWICImagingFactory> factory;
        if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))) return nullptr;
        ComPtr<IStream> stream; ComPtr<IWICBitmapDecoder> decoder;
        Bytes bytes;
        if(std::string(format->mime).starts_with("image/")) {
            if(FAILED(factory->CreateDecoderFromFilename(epub.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder))) return nullptr;
        } else if(std::wstring(format->extension)==L".pdf") {
            using namespace winrt::Windows;
            PdfSession oneShot;
            auto& current=session?*session:oneShot;
            std::lock_guard lock(current.mutex);
            if(!current.document || current.path!=epub) {
                auto file=Storage::StorageFile::GetFileFromPathAsync(epub.wstring()).get();
                auto opened=Data::Pdf::PdfDocument::LoadFromFileAsync(file).get();
                if(opened.IsPasswordProtected())return nullptr;
                current.path=epub;
                current.document=std::move(opened);
            }
            auto& document=current.document;
            const auto count=document.PageCount();
            if(pages)*pages=count;
            if(pageIndex>=count)return nullptr;
            auto page=document.GetPage(pageIndex); auto size=page.Size();
            if(size.Width<=0 || size.Height<=0) return nullptr;
            const double scale=(std::min)(width/size.Width,height/size.Height);
            Data::Pdf::PdfPageRenderOptions options;
            options.DestinationWidth((std::max)(1u,static_cast<unsigned>(size.Width*scale)));
            options.DestinationHeight((std::max)(1u,static_cast<unsigned>(size.Height*scale)));
            Storage::Streams::InMemoryRandomAccessStream rendered;
            page.RenderToStreamAsync(rendered,options).get(); rendered.Seek(0); page.Close();
            if(FAILED(CreateStreamOverRandomAccessStream(winrt::get_unknown(rendered),IID_PPV_ARGS(&stream)))) return nullptr;
        } else if(std::wstring(format->extension)==L".epub" || std::wstring(format->extension)==L".docx") {
            Zip zip; zip.file=_wfopen(epub.c_str(),L"rb");
            if(!zip.file || !mz_zip_reader_init_cfile(&zip.archive,zip.file,0,0) || mz_zip_reader_get_num_files(&zip.archive)>10000) return nullptr;
            if(std::wstring(format->extension)==L".epub") bytes=coverBytes(zip);
            else {
                bool declared=false;
                auto thumb=part(zip.archive,L"metadata/thumbnail","",&declared);
                if(!thumb.empty())bytes=zip.read(thumb,8*1024*1024);
                if(!declared)for(auto name:{"docProps/thumbnail.jpeg","docProps/thumbnail.png","docProps/thumbnail.jpg"}) {
                    bytes=zip.read(name,8*1024*1024); if(hasFrame(bytes))break;
                }
            }
            if(bytes.empty()) return nullptr;
            stream.Attach(SHCreateMemStream(bytes.data(),static_cast<UINT>(bytes.size())));
        } else return nullptr;
        if(!decoder && (!stream || FAILED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder)))) return nullptr;
        ComPtr<IWICBitmapFrameDecode> frame; UINT w=0,h=0;
        if(FAILED(decoder->GetFrame(0,&frame)) || FAILED(frame->GetSize(&w,&h)) || !w || !h || static_cast<uint64_t>(w)*h>64000000) return nullptr;
        bool widthLimited=static_cast<uint64_t>(width)*h<=static_cast<uint64_t>(height)*w;
        UINT tw=widthLimited ? width : (std::max)(1u,static_cast<UINT>(static_cast<uint64_t>(w)*height/h));
        UINT th=widthLimited ? (std::max)(1u,static_cast<UINT>(static_cast<uint64_t>(h)*width/w)) : height;
        ComPtr<IWICBitmapScaler> scaler; ComPtr<IWICFormatConverter> converter;
        if(FAILED(factory->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(frame.Get(),tw,th,WICBitmapInterpolationModeFant)) || FAILED(factory->CreateFormatConverter(&converter)) || FAILED(converter->Initialize(scaler.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))) return nullptr;
        BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth=tw; info.bmiHeader.biHeight=-static_cast<LONG>(th); info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
        void* pixels=nullptr;
        HBITMAP bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
        if(!bitmap) return nullptr;
        if(FAILED(converter->CopyPixels(nullptr,tw*4,tw*th*4,static_cast<BYTE*>(pixels)))) { DeleteObject(bitmap); return nullptr; }
        if(std::wstring(format->extension)==L".docx") {
            // Some document generators package an empty white-page thumbnail.
            // Keep the file-type fallback instead of presenting that as content.
            const auto data=static_cast<const BYTE*>(pixels);
            bool blank=true;
            for(size_t i=0;i<static_cast<size_t>(tw)*th;++i) {
                const auto pixel=data+i*4;
                const int background=255-pixel[3]; // Premultiplied alpha over white.
                if(pixel[0]+background<250 || pixel[1]+background<250 || pixel[2]+background<250) { blank=false; break; }
            }
            if(blank) { DeleteObject(bitmap); return nullptr; }
        }
        return bitmap;
    } catch(...) { return nullptr; }
}
HBITMAP loadCover(const std::filesystem::path& file,int width,int height) noexcept {
    auto format=fileFormat(file.extension().wstring());
    const bool image=format&&std::string(format->mime).starts_with("image/");
    // Image previews also serve fullscreen monitors. loadImage enforces the
    // bounded dimensions and decoded-pixel budget for those larger requests.
    if(!image&&(width>2048 || height>2048)) return nullptr;
    return loadImage(file,width,height,0);
}
HBITMAP loadPdfPage(const std::filesystem::path& file,unsigned page,int width,int height,PdfSession* session,unsigned* pages) noexcept {
    return loadImage(file,width,height,page,session,pages);
}
std::shared_ptr<EpubResources> loadEpubResources(const std::filesystem::path& file,const std::function<bool()>& cancelled) noexcept {
    try {
        if(std::filesystem::file_size(file)>50000000) return {};
        Zip zip; zip.file=_wfopen(file.c_str(),L"rb");
        if(!zip.file || !mz_zip_reader_init_cfile(&zip.archive,zip.file,0,0)) return {};
        auto count=mz_zip_reader_get_num_files(&zip.archive);
        if(!count || count>10000) return {};
        auto result=std::make_shared<EpubResources>(); size_t total=0;
        for(unsigned i=0;i<count;++i) {
            if(cancelled&&cancelled())return {};
            mz_zip_archive_file_stat entry{};
            if(!mz_zip_reader_file_stat(&zip.archive,i,&entry) || entry.m_is_encrypted || mz_zip_reader_get_filename(&zip.archive,i,nullptr,0)>sizeof(entry.m_filename)) return {};
            if(entry.m_is_directory) continue;
            std::string name=entry.m_filename;
            if(name=="."||name.starts_with("./")||name.ends_with("/.")||name.find("/./")!=name.npos||name.find("//")!=name.npos)return {};
            if(name.empty() || name.front()=='/' || name.find_first_of("\\:")!=std::string::npos || name.starts_with("../") || name.find("/../")!=std::string::npos || name.ends_with("/..") || name==".." || result->files.contains(name)) return {};
            if(name=="META-INF/encryption.xml") return {}; // No DRM or obfuscated fonts in this reader.
            if(entry.m_uncomp_size>16*1024*1024 || total+entry.m_uncomp_size>128*1024*1024) return {};
            total+=static_cast<size_t>(entry.m_uncomp_size);
            auto& bytes=result->files[name]; bytes.resize(static_cast<size_t>(entry.m_uncomp_size));
            if(!bytes.empty() && !mz_zip_reader_extract_to_mem(&zip.archive,i,bytes.data(),bytes.size(),0)) return {};
        }
        auto container=result->files.find("META-INF/container.xml");
        if(container==result->files.end())return {};
        result->package=packagePath(zip,container->second);
        auto package=result->files.find(result->package);
        if(package==result->files.end())return {};
        std::map<std::wstring,std::string> manifest;
        bool spine=false,invalid=false;
        if(!xml(package->second,[&](const auto& name,const auto& attrs,const auto& parents){
            if(parents.size()!=2||parents[0]!=L"package")return;
            if(name==L"item"&&parents[1]==L"manifest"){
                auto id=attr(attrs,L"id");
                if(!id.empty()&&!manifest.emplace(id,resolve(result->package,attr(attrs,L"href"))).second)invalid=true;
            }
            if(name==L"itemref"&&parents[1]==L"spine"){
                auto item=manifest.find(attr(attrs,L"idref"));
                if(item!=manifest.end()&&result->files.contains(item->second)&&!result->files.at(item->second).empty())spine=true;
                else if(attr(attrs,L"linear")!=L"no")invalid=true;
            }
        })||invalid||!spine)return {};
        coverBytes(zip,&result->coverImage);
        return result;
    } catch(...) { return {}; }
}
}
