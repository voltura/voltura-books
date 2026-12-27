#pragma once
#include <algorithm>
#include <string_view>
#include <map>
#include <vector>

namespace books::rtfText {
template<class Get,class Put>
bool extract(Get get,Put put,int& pending){
    struct Group{
        bool skip=false,hidden=false,deleted=false;
        int uc=1,font=-1,alternative=0;
        bool fontTable=false,unicodeBranch=false,webHidden=false;
        UINT codePage=1252;
        bool visible()const{return !skip&&!hidden&&!deleted&&!webHidden;}
    };
    Group group;
    std::vector<Group> stack;
    std::map<int,UINT> fonts;
    UINT ansi=1252;
    int defaultFont=0;
    auto selectFont=[&](int id){
        group.font=id;
        auto found=fonts.find(id);
        group.codePage=found==fonts.end()?ansi:found->second;
    };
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
        {"zwbo",L'\u200b'},{"zwnbo",L'\ufeff'},{"zwj",L'\u200d'},{"zwnj",L'\u200c'}
    };
    bool rawLead=false;
    for(int c=get();c>=0;c=get()){
        // A raw double-byte character may contain a brace or backslash
        // as its second byte. Escaped pairs are still handled by the tokenizer.
        if(used&&group.codePage!=CP_UTF8&&rawLead){literal(c);rawLead=false;continue;}
        if(c=='{'||c=='}'){
            flush();fallback=0;
            if(c=='{'){
                if(stack.size()>=512)return false;
                auto branch=group.alternative;
                if(branch)group.alternative=branch==1?2:0;
                stack.push_back(group);
                group.alternative=0;
                group.unicodeBranch=branch==2;
                if(branch==1)group.skip=true;
            }else{
                if(stack.empty())return false;
                bool fontsDone=group.fontTable&&!stack.back().fontTable;
                group=stack.back();stack.pop_back();
                if(fontsDone)selectFont(defaultFont);
                if(stack.empty())return true;
            }
            continue;
        }
        if(c!='\\'){if(c!='\r'&&c!='\n'){literal(c);rawLead=used!=0;}continue;}
        int next=get();if(next<0)return false;
        if(next=='\''){
            int a=hex(get()),b=hex(get());if(a<0||b<0)return false;
            literal(a*16+b);continue;
        }
        flush();
        if(!isalpha(static_cast<unsigned char>(next))){
            if(fallback){--fallback;continue;}
            if(next=='*'){if(!group.unicodeBranch)group.skip=true;}
            else if(next=='\t'&&group.visible())put('\t');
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
        if(negative&&!parameter)literal('-');
        if(negative)value=-value;
        if(next!=' ')pending=next;
        if(word=="bin"){
            if(value<0)return false;
            for(int64_t i=0;i<value;++i)if(get()<0)return false;
        }
        if(fallback){--fallback;continue;}
        // Non-body destinations can occur without the optional \* marker.
        static constexpr std::string_view destinations[]={
            "colortbl","stylesheet","info","pict","object","fldinst","header","headerl","headerr","headerf",
            "footer","footerl","footerr","footerf","listtable","listoverridetable","datastore","themedata",
            "annotation","filetbl","xe","tc","revtbl","bkmkstart","bkmkend","docvar","ftnsep","ftnsepc",
            "ftncn","aftnsep","aftnsepc","aftncn","atnid","atnauthor","atndate","userprops","template",
            "latentstyles","fontemb","sp","pn","rxe","formfield","objdata"
        };
        if(word=="fonttbl"){group.fontTable=true;group.skip=true;}
        else if(word=="f"&&parameter)selectFont(int(value));
        else if(word=="deff"&&parameter)defaultFont=int(value);
        else if(group.fontTable&&group.font>=0&&(word=="fcharset"||word=="cpg")){
            UINT page=0;
            if(word=="cpg"&&value>0&&IsValidCodePage(UINT(value)))page=UINT(value);
            if(word=="fcharset"){
                static const std::map<int,UINT> charsets={
                    {77,10000},{128,932},{129,949},{130,1361},{134,936},{136,950},{161,1253},
                    {162,1254},{163,1258},{177,1255},{178,1256},{186,1257},{204,1251},{222,874},{238,1250}
                };
                auto it=charsets.find(int(value));
                if(it!=charsets.end())page=it->second;
            }
            if(page&&fonts.size()<4096)fonts[group.font]=page;
        }
        else if(word=="upr")group.alternative=1;
        else if(word=="ud")group.unicodeBranch=false;
        else if(std::find(std::begin(destinations),std::end(destinations),word)!=std::end(destinations))group.skip=true;
        else if(word=="webhidden")group.webHidden=!parameter||value!=0;
        else if(word=="v")group.hidden=!parameter||value!=0;
        else if(word=="deleted")group.deleted=!parameter||value!=0;
        else if(word=="plain"){group.hidden=group.webHidden=false;selectFont(defaultFont);}
        else if(word=="uc"){if(value<0||value>32)return false;group.uc=int(value);}
        else if(word=="ansicpg"){if(value>0&&IsValidCodePage(UINT(value))){group.codePage=UINT(value);if(stack.size()==1)ansi=group.codePage;}}
        else if(word=="mac"){group.codePage=10000;if(stack.size()==1)ansi=group.codePage;}
        else if(word=="pc"){group.codePage=437;if(stack.size()==1)ansi=group.codePage;}
        else if(word=="pca"){group.codePage=850;if(stack.size()==1)ansi=group.codePage;}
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
