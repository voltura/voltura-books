#include "mail_setup.h"
#include <winhttp.h>
#include <windns.h>
#include <xmllite.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <cwctype>
#include <map>
#include <vector>

namespace books {
PasswordHelp passwordHelp(std::wstring host) {
    for(auto& c:host) c=static_cast<wchar_t>(towlower(c));
    if(host==L"smtp.gmail.com" || host==L"smtp.googlemail.com")
        return {L"Google app password", L"Google needs a special password for this app. Turn on 2-Step Verification in your Google Account, then use the link below to create a password and paste it here.", L"Create a Google app password", L"https://myaccount.google.com/apppasswords"};
    if(host==L"smtp.mail.yahoo.com")
        return {L"Yahoo app password", L"Yahoo needs a special password for this app. Follow the instructions below to create one, then paste it here.", L"How to create a Yahoo app password", L"https://help.yahoo.com/kb/SLN15241.html"};
    if(host==L"smtp.mail.me.com")
        return {L"Apple app-specific password", L"Apple needs a special password for this app. Follow the instructions below to create one, then paste it here.", L"How to create an Apple app-specific password", L"https://support.apple.com/102654"};
    return {L"Email password", L"Use the password you normally use to sign in to your sender email account.", L"", L""};
}
namespace {
using Microsoft::WRL::ComPtr;
struct Internet {
    HINTERNET value;
    ~Internet() { if(value) WinHttpCloseHandle(value); }
};
bool domainName(const std::wstring& value) {
    return !value.empty() && value.size()<=253 && value.front()!=L'.' &&
        std::all_of(value.begin(),value.end(),[](wchar_t c) { return (c>=L'a' && c<=L'z') || (c>=L'A' && c<=L'Z') || (c>=L'0' && c<=L'9') || c==L'.' || c==L'-'; });
}
std::string fetch(const std::wstring& domain) {
    if(!domainName(domain)) return {};
    Internet session{WinHttpOpen(L"VolturaBooks/0.1",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0)};
    if(!session.value) return {};
    WinHttpSetTimeouts(session.value,3000,3000,3000,3000);
    Internet connection{WinHttpConnect(session.value,L"autoconfig.thunderbird.net",INTERNET_DEFAULT_HTTPS_PORT,0)};
    if(!connection.value) return {};
    auto path=L"/v1.1/"+domain;
    Internet request{WinHttpOpenRequest(connection.value,L"GET",path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE)};
    if(!request.value) return {};
    DWORD redirects=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(request.value,WINHTTP_OPTION_REDIRECT_POLICY,&redirects,sizeof(redirects));
    if(!WinHttpSendRequest(request.value,WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,0) || !WinHttpReceiveResponse(request.value,nullptr)) return {};
    DWORD status=0,length=sizeof(status);
    if(!WinHttpQueryHeaders(request.value,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&status,&length,WINHTTP_NO_HEADER_INDEX) || status!=200) return {};
    std::string xml;
    char buffer[4096]; DWORD count=0;
    do {
        if(!WinHttpReadData(request.value,buffer,sizeof(buffer),&count) || xml.size()+count>128*1024) return {};
        xml.append(buffer,count);
    } while(count);
    return xml;
}
std::wstring mxProvider(const std::wstring& domain) {
    PDNS_RECORD records=nullptr;
    if(DnsQuery_W(domain.c_str(),DNS_TYPE_MX,DNS_QUERY_STANDARD,nullptr,&records,nullptr)!=ERROR_SUCCESS) return {};
    std::wstring provider;
    for(auto record=records;record;record=record->pNext) {
        if(record->wType!=DNS_TYPE_MX || !record->Data.MX.pNameExchange) continue;
        std::wstring mx=record->Data.MX.pNameExchange;
        for(auto& c:mx) c=static_cast<wchar_t>(towlower(c));
        if(!mx.empty() && mx.back()==L'.') mx.pop_back();
        // Only recognize known provider domains; MX records alone are not SMTP settings.
        if(mx.ends_with(L".one.com")) provider=L"one.com";
        else if(mx.ends_with(L".google.com") || mx.ends_with(L".googlemail.com")) provider=L"gmail.com";
        else if(mx.ends_with(L".outlook.com")) provider=L"outlook.com";
        if(!provider.empty()) break;
    }
    DnsRecordListFree(records,DnsFreeRecordList); return provider;
}
}
MailSetup parseMailSetup(const std::string& xml) {
    MailSetup result;
    if(xml.empty() || xml.size()>128*1024) return result;
    ComPtr<IStream> stream; stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(xml.data()),static_cast<UINT>(xml.size())));
    ComPtr<IXmlReader> reader;
    if(!stream || FAILED(CreateXmlReader(__uuidof(IXmlReader),reinterpret_cast<void**>(reader.GetAddressOf()),nullptr))) return result;
    reader->SetProperty(XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit);
    reader->SetProperty(XmlReaderProperty_MaxElementDepth,32);
    if(FAILED(reader->SetInput(stream.Get()))) return result;
    bool outgoing=false,password=false,oauth=false,invalid=false;
    UINT serverDepth=0,level=0;
    std::wstring field,value,root;
    bool provider=false;
    auto scalar=[](const std::wstring& key){
        return key==L"hostname"||key==L"socketType"||key==L"port"||key==L"username";
    };
    auto trim=[](std::wstring text){
        text.erase(0,text.find_first_not_of(L" \t\r\n"));
        text.erase(text.find_last_not_of(L" \t\r\n")+1);
        return text;
    };
    std::map<std::wstring,std::wstring> fields;
    XmlNodeType type; HRESULT hr;
    while((hr=reader->Read(&type))==S_OK) {
        const wchar_t* raw=nullptr;
        if(type==XmlNodeType_EndElement)--level;
        const auto depth=level;
        if(type==XmlNodeType_Element&&!reader->IsEmptyElement())++level;
        if(type==XmlNodeType_Element) {
            reader->GetLocalName(&raw,nullptr);
            std::wstring name(raw);
            if(depth==0)root=name;
            if(depth==1)provider=root==L"clientConfig"&&name==L"emailProvider";
            bool serverSlot=(depth==2&&provider)||(depth==1&&(root==L"provider"||root==L"emailProvider"));
            if(serverSlot&&!outgoing&&name==L"outgoingServer"&&!reader->IsEmptyElement()){
                if(reader->MoveToAttributeByName(L"type",nullptr)==S_OK){
                    reader->GetValue(&raw,nullptr);
                    outgoing=trim(raw)==L"smtp";
                    reader->MoveToElement();
                }
                serverDepth=depth;
                password=oauth=invalid=false;
                fields.clear();field.clear();
            }else if(outgoing&&depth==serverDepth+1){
                field=name;value.clear();
                if(reader->IsEmptyElement()){if(scalar(field))invalid=true;field.clear();}
            }else if(outgoing&&depth>serverDepth+1){
                // Extensions may contain their own settings. Never merge them.
                if(scalar(field))invalid=true;
                field.clear();
            }
        }else if(outgoing&&!field.empty()&&(type==XmlNodeType_Text||type==XmlNodeType_CDATA||type==XmlNodeType_Whitespace)){
            reader->GetValue(&raw,nullptr);value+=raw;
        }else if(outgoing&&type==XmlNodeType_EndElement){
            if(depth==serverDepth+1&&!field.empty()){
                value=trim(std::move(value));
                if(field==L"authentication"){
                    password|=value==L"password-cleartext"||value==L"password-encrypted";
                    oauth|=value==L"OAuth2";
                }else if(scalar(field)){
                    if(!fields.emplace(field,value).second)invalid=true;
                }
                field.clear();
            }
            if(depth!=serverDepth)continue;
            outgoing=false;
            if(invalid||!result.host.empty())continue;
            auto& host=fields[L"hostname"];
            auto& port=fields[L"port"];
            auto& security=fields[L"socketType"];
            port.erase(0,port.find_first_not_of(L'0'));
            if(fields[L"username"]!=L"%EMAILADDRESS%"||
               (security!=L"SSL"&&security!=L"STARTTLS")||port.empty()||port.size()>5||
               port.find_first_not_of(L"0123456789")!=port.npos)continue;
            Settings check;
            check.sender=L"sender@example.com";check.kindle=L"reader@example.com";
            check.host=host;check.port=std::stoi(port);
            if(!validate(check).empty())continue;
            if(!password&&oauth){
                result.guidance=L"This provider requires browser sign-in, which this version does not support. Use another sender email address.";
                continue;
            }
            if(!password)continue;
            result.host=host;result.port=check.port;result.startTls=security==L"STARTTLS";
            result.guidance=L"Email server found: "+host+L". Use the password for your sender email account.";
            if(_wcsicmp(host.c_str(),L"smtp.gmail.com")==0||_wcsicmp(host.c_str(),L"smtp.googlemail.com")==0)
                result.guidance=L"Gmail server found. Use a Google app password, not your normal account password.";
        }
    }
    if(hr!=S_FALSE) return {};
    return result;
}
MailSetup discoverMailSetup(const std::wstring& domain) noexcept {
    try {
        if(!domainName(domain)) return {};
        auto result=parseMailSetup(fetch(domain));
        if(!result.host.empty() || !result.guidance.empty()) return result;
        auto provider=mxProvider(domain);
        if(!provider.empty() && provider!=domain) return parseMailSetup(fetch(provider));
    } catch(...) {}
    return {};
}
}
