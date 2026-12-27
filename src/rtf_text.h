#pragma once
#include <map>
#include <vector>

namespace books::rtfText {
template<class Get,class Put>
bool extract(Get get,Put put,int& pending){
    struct Group{
        bool skip=false,hidden=false,deleted=false;
        int uc=1;
        UINT codePage=1252;
        bool visible()const{return !skip&&!hidden&&!deleted;}
    };
    Group group;
    std::vector<Group> stack;
    int fallback=0;
    // Keep an incomplete multibyte character across consecutive \'hh escapes.
    char bytes[4]{};
    int used=0,needed=0;
    auto flush=[&]{
        if(!used)return;
        wchar_t wide[4]{};
        int count=MultiByteToWideChar(group.codePage,0,bytes,used,wide,4);
        if(!count)put(0xfffd);
        for(int i=0;i<count;++i)put(wide[i]);
        used=0;
    };
    auto literal=[&](int c){
        if(fallback){--fallback;return;}
        if(!group.visible())return;
        if(group.codePage==CP_UTF8&&used&&(c&0xc0)!=0x80)flush();
        if(!used){
            if(group.codePage==CP_UTF8)needed=c>=240?4:c>=224?3:c>=192?2:1;
            else needed=IsDBCSLeadByteEx(group.codePage,BYTE(c))?2:1;
        }
        bytes[used++]=char(c);
        if(used>=needed)flush();
    };
    auto hex=[](int v){if(v>='0'&&v<='9')return v-'0';if(v>='a'&&v<='f')return v-'a'+10;if(v>='A'&&v<='F')return v-'A'+10;return -1;};
    static const std::map<std::string,wchar_t> characters={
        {"par",'\n'},{"line",'\n'},{"row",'\n'},{"nestrow",'\n'},{"page",'\n'},{"sect",'\n'},{"column",'\n'},
        {"tab",'\t'},{"cell",'\t'},{"nestcell",'\t'},{"emdash",L'\u2014'},{"endash",L'\u2013'},{"bullet",L'\u2022'},
        {"lquote",L'\u2018'},{"rquote",L'\u2019'},{"ldblquote",L'\u201c'},{"rdblquote",L'\u201d'},
        {"emspace",L'\u2003'},{"enspace",L'\u2002'},{"qmspace",L'\u2005'},{"ltrmark",L'\u200e'},{"rtlmark",L'\u200f'},
        {"zwj",L'\u200d'},{"zwnj",L'\u200c'}
    };
    for(int c=get();c>=0;c=get()){
        if(c=='{'||c=='}'){
            flush();fallback=0;
            if(c=='{'){
                if(stack.size()>=512)return false;
                stack.push_back(group);
            }else{
                if(stack.empty())return false;
                group=stack.back();stack.pop_back();
                if(stack.empty())return true;
            }
            continue;
        }
        if(c!='\\'){if(c!='\r'&&c!='\n')literal(c);continue;}
        int next=get();if(next<0)return false;
        if(next=='\''){
            int a=hex(get()),b=hex(get());if(a<0||b<0)return false;
            literal(a*16+b);continue;
        }
        flush();
        if(!isalpha(static_cast<unsigned char>(next))){
            if(fallback){--fallback;continue;}
            if(next=='*')group.skip=true;
            else if(group.visible()){
                if(next=='\\'||next=='{'||next=='}')put(wchar_t(next));
                else if(next=='~')put(0xa0);
                else if(next=='_')put(0x2011);
                else if(next=='-')put(0xad);
                else if(next=='\r'||next=='\n')put('\n');
            }
            continue;
        }
        std::string word;
        do{if(word.size()<64)word+=char(next);next=get();}while(next>=0&&isalpha(static_cast<unsigned char>(next)));
        bool negative=next=='-';if(negative)next=get();
        bool parameter=next>='0'&&next<='9';
        int64_t value=0;
        while(next>='0'&&next<='9'){value=value*10+next-'0';if(value>INT_MAX)return false;next=get();}
        if(negative)value=-value;
        if(next!=' ')pending=next;
        if(word=="bin"){
            if(value<0)return false;
            for(int64_t i=0;i<value;++i)if(get()<0)return false;
        }
        if(fallback){--fallback;continue;}
        if(word=="fonttbl"||word=="colortbl"||word=="stylesheet"||word=="info"||word=="pict"||
           word=="object"||word=="fldinst"||word=="header"||word=="headerl"||word=="headerr"||word=="headerf"||
           word=="footer"||word=="footerl"||word=="footerr"||word=="footerf"||
           word=="listtable"||word=="listoverridetable"||word=="datastore"||word=="themedata"||
           word=="annotation"||word=="filetbl"||word=="xe"||word=="tc")group.skip=true;
        else if(word=="v")group.hidden=!parameter||value!=0;
        else if(word=="deleted")group.deleted=!parameter||value!=0;
        else if(word=="plain")group.hidden=false;
        else if(word=="uc"){if(value<0||value>32)return false;group.uc=int(value);}
        else if(word=="ansicpg"){if(value>0&&IsValidCodePage(UINT(value)))group.codePage=UINT(value);}
        else if(word=="mac")group.codePage=10000;
        else if(word=="pc")group.codePage=437;
        else if(word=="pca")group.codePage=850;
        else if(word=="u"){
            if(group.visible())put(wchar_t(value < -32768||value>65535?0xfffd:value));
            fallback=group.uc;
        }else if(group.visible()){
            auto found=characters.find(word);
            if(found!=characters.end())put(found->second);
        }
    }
    return false;
}
}
