#pragma once
#include <windows.h>
#include <objbase.h>
#include <miniz.h>
#include <xmllite.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <map>
#include <sstream>
#include <string_view>
#include <type_traits>
#include <vector>

namespace books::packageXml {
using Attributes = std::map<std::wstring, std::wstring>;
template<class Visitor>
bool xml(const std::vector<BYTE>& data, Visitor visit) {
    if (data.empty()) return false;
    Microsoft::WRL::ComPtr<IStream> stream; stream.Attach(SHCreateMemStream(data.data(), static_cast<UINT>(data.size())));
    Microsoft::WRL::ComPtr<IXmlReader> reader;
    if (!stream || FAILED(CreateXmlReader(__uuidof(IXmlReader), reinterpret_cast<void**>(reader.GetAddressOf()), nullptr))) return false;
    reader->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit);
    reader->SetProperty(XmlReaderProperty_MaxElementDepth, 64);
    if (FAILED(reader->SetInput(stream.Get()))) return false;
    XmlNodeType type; HRESULT hr;
    std::vector<std::wstring> parents;
    while ((hr = reader->Read(&type)) == S_OK) {
        if (type != XmlNodeType_Element) continue;
        const wchar_t* raw = nullptr;
        if (FAILED(reader->GetLocalName(&raw, nullptr))) return false;
        std::wstring name(raw); Attributes attrs;
        if (reader->MoveToFirstAttribute() == S_OK) {
            do {
                const wchar_t *key = nullptr, *value = nullptr;
                if (FAILED(reader->GetLocalName(&key, nullptr)) || FAILED(reader->GetValue(&value, nullptr))) return false;
                const wchar_t* uri=nullptr;
                if(FAILED(reader->GetNamespaceUri(&uri,nullptr)))return false;
                if(!uri||!*uri)attrs[key]=value;
                else if(std::wstring_view(uri)==L"http://www.w3.org/1999/xlink"&&std::wstring_view(key)==L"href")
                    attrs.try_emplace(key,value);
            } while (reader->MoveToNextAttribute() == S_OK);
            reader->MoveToElement();
        }
        UINT depth=0;
        if(FAILED(reader->GetDepth(&depth))||depth>parents.size())return false;
        parents.resize(depth);
        if constexpr(std::is_invocable_v<Visitor,const std::wstring&,const Attributes&,const std::vector<std::wstring>&>)
            visit(name,attrs,parents);
        else visit(name,attrs);
        parents.push_back(name);
    }
    return hr == S_FALSE;
}
inline std::wstring attr(const Attributes& a, const wchar_t* key) {
    auto it = a.find(key); return it == a.end() ? L"" : it->second;
}
inline std::string utf8(const std::wstring& s) {
    int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string result(count, 0);
    if (count) WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), result.data(), count, nullptr, nullptr);
    return result;
}
// Resolve archive-relative URI paths only. Nothing is extracted to disk or fetched.
inline std::string resolve(const std::string& base, const std::wstring& href) {
    auto start=href.find_first_not_of(L" \t\r\n");
    if(start==href.npos)return {};
    auto ref = utf8(href.substr(start,href.find_last_not_of(L" \t\r\n")-start+1));
    ref = ref.substr(0, ref.find_first_of("?#"));
    bool rooted=ref.starts_with('/');
    if(rooted)ref.erase(0,1);
    std::string decoded;
    auto hex = [](char c) -> int { if(c >= '0' && c <= '9') return c-'0'; if(c >= 'a' && c <= 'f') return c-'a'+10; if(c >= 'A' && c <= 'F') return c-'A'+10; return -1; };
    for (size_t i=0; i<ref.size(); ++i) {
        if (ref[i]=='%' && i+2<ref.size() && hex(ref[i+1])>=0 && hex(ref[i+2])>=0) { decoded += static_cast<char>(hex(ref[i+1])*16+hex(ref[i+2])); i+=2; }
        else decoded += ref[i];
    }
    if (decoded.empty() || decoded.front()=='/' || decoded.find_first_of(":\\")!=std::string::npos || decoded.find('\0')!=std::string::npos) return {};
    auto slash=base.find_last_of('/');
    std::istringstream input((rooted||slash==std::string::npos ? "" : base.substr(0,slash+1))+decoded);
    std::vector<std::string> parts; std::string part;
    while(std::getline(input,part,'/')) {
        if(part.empty() || part==".") continue;
        if(part=="..") { if(parts.empty()) return {}; parts.pop_back(); }
        else parts.push_back(part);
    }
    std::string path;
    for(const auto& p:parts) { if(!path.empty()) path+='/'; path+=p; }
    return path;
}
// Resolve internal package-level relationships only. A missing relationship
// permits the conventional filename used by older document generators.
inline std::string part(mz_zip_archive& zip,const std::wstring& relationship,const std::string& fallback,bool* declared=nullptr){
    if(declared)*declared=false;
    int index=mz_zip_reader_locate_file(&zip,"_rels/.rels",nullptr,MZ_ZIP_FLAG_CASE_SENSITIVE);
    mz_zip_archive_file_stat stat{};
    if(index<0)return fallback;
    if(declared)*declared=true;
    if(!mz_zip_reader_file_stat(&zip,index,&stat)||!stat.m_uncomp_size||stat.m_uncomp_size>1024*1024)return {};
    std::vector<BYTE> bytes(static_cast<size_t>(stat.m_uncomp_size));
    if(!mz_zip_reader_extract_to_mem(&zip,index,bytes.data(),bytes.size(),0))return {};
    std::string path=fallback;
    bool found=false;
    bool valid=xml(bytes,[&](const auto& name,const auto& a,const auto& parents){
        if(found||name!=L"Relationship"||parents.size()!=1||parents.front()!=L"Relationships")return;
        auto type=attr(a,L"Type");
        if(type!=L"http://schemas.openxmlformats.org/officeDocument/2006/relationships/"+relationship&&
           type!=L"http://purl.oclc.org/ooxml/officeDocument/relationships/"+relationship&&
           type!=L"http://schemas.openxmlformats.org/package/2006/relationships/"+relationship)return;
        found=true;
        auto target=attr(a,L"Target");

        path=attr(a,L"TargetMode")==L"External"?"":resolve("",target);
    });
    if(declared)*declared=found||!valid;
    return valid?path:std::string{};
}
}
