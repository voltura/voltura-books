#pragma once
#include <algorithm>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace books::htmlText {
inline bool space(int c){return c==' '||c=='\n'||c=='\r'||c=='\t'||c=='\f';}
inline bool letter(int c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z');}
inline bool digit(int c){return c>='0'&&c<='9';}
inline bool oneOf(const std::wstring& word,std::initializer_list<const wchar_t*> choices){
    return std::find(choices.begin(),choices.end(),word)!=choices.end();
}

// Called just after '&'. Leave the first unrelated character in the stream.
template<class Peek,class Take,class Emit>
void reference(Peek peek,Take take,Emit emit){
    std::wstring token;
    if(peek()=='#'){
        token+=wchar_t(take());
        bool hex=peek()=='x'||peek()=='X';
        if(hex)token+=wchar_t(take());
        unsigned value=0;
        bool any=false;
        for(int c=peek();c>=0;c=peek()){
            int d=digit(c)?c-'0':hex&&c>='a'&&c<='f'?c-'a'+10:hex&&c>='A'&&c<='F'?c-'A'+10:-1;
            if(d<0)break;
            take();any=true;
            if(value<=0x10ffff)value=value*(hex?16:10)+d;
        }
        if(any){
            if(peek()==';')take();
            if(!value||value>0x10ffff||(value>=0xd800&&value<=0xdfff))value=0xfffd;
            if(value>=128&&value<=159){
                char byte=char(value);wchar_t ch;
                if(MultiByteToWideChar(1252,0,&byte,1,&ch,1))value=ch;
            }
            if(value>65535){
                value-=65536;emit(wchar_t(0xd800+(value>>10)));emit(wchar_t(0xdc00+(value&1023)));
            }else emit(wchar_t(value));
            return;
        }
    }else{
        while(token.size()<32&&(letter(peek())||digit(peek())))token+=wchar_t(take());
        static const std::map<std::wstring,wchar_t> names={
#include "html_entities.inc"
        };
        auto it=names.find(token);
        if(it!=names.end()&&(peek()==';'||oneOf(token,{L"amp",L"lt",L"gt",L"quot",L"nbsp",L"copy",L"reg"}))){
            if(peek()==';')take();
            emit(it->second);return;
        }
    }
    emit(L'&');for(auto c:token)emit(c);
}

struct Tag {
    std::wstring name,alt;
    bool hidden=false,open=false,closing=false;
};
template<class Peek,class Take>
Tag readTag(Peek peek,Take take){
    Tag tag;
    tag.closing=peek(0)=='/';
    if(tag.closing)take();
    auto name=[&]{
        std::wstring result;
        while(peek(0)>=0&&!space(peek(0))&&peek(0)!='>'&&peek(0)!='/'&&peek(0)!='='){
            auto c=take();if(result.size()<64)result+=wchar_t(towlower(static_cast<wint_t>(c)));
        }
        return result;
    };
    tag.name=name();
    auto trim=[&]{while(space(peek(0)))take();};
    for(;;){
        trim();int c=peek(0);
        if(c<0)break;
        if(c=='>'){take();break;}
        if(c=='/'||c=='='){take();continue;}
        auto key=name();trim();
        tag.hidden|=key==L"hidden";
        tag.open|=key==L"open";
        if(peek(0)!='=')continue;
        take();trim();
        int quote=(peek(0)=='"'||peek(0)=='\'')?take():0;
        while(peek(0)>=0){
            c=peek(0);
            if(quote?c==quote:(space(c)||c=='>'))break;
            take();
            if(key==L"alt"&&tag.alt.size()<4096){
                if(c=='&')reference([&]{return peek(0);},take,[&](wchar_t ch){tag.alt+=ch;});
                else tag.alt+=wchar_t(c);
            }
        }
        if(quote&&peek(0)==quote)take();
    }
    return tag;
}

// Stream only. Bound nesting, tag storage and lookahead independently of file size.
template<class Get,class Put>
bool extract(Get get,Put put){
    std::deque<int> queue;
    auto peek=[&](size_t n){
        while(queue.size()<=n){
            if(!queue.empty()&&queue.back()<0)return -1;
            queue.push_back(get());
        }
        return queue[n];
    };
    auto take=[&]{int c=peek(0);if(c>=0)queue.pop_front();return c;};
    struct Frame{std::wstring name;bool hidden,pre,collapsed;};
    std::vector<Frame> stack{{L"",false,false,false}};
    wchar_t separator=0;
    bool wrote=false,lineStart=true;
    auto emit=[&](wchar_t c){
        if(stack.back().hidden||stack.back().collapsed)return;
        if(!stack.back().pre&&space(c)){
            if(!lineStart&&!separator)separator=' ';
            return;
        }
        if(separator){put(separator);separator=0;}
        put(c);wrote=true;lineStart=c=='\n';
    };
    auto block=[&]{if(!lineStart)separator='\n';};
    auto closes=[&](const std::wstring& word){
        if(peek(0)!='/')return false;
        for(size_t i=0;i<word.size();++i){
            int c=peek(i+1);
            if(c<0||towlower(static_cast<wint_t>(c))!=word[i])return false;
        }
        int end=peek(1+word.size());return space(end)||end=='>'||end=='/';
    };
    for(int c=take();c>=0;c=take()){
        const auto& current=stack.back().name;
        bool raw=oneOf(current,{L"script",L"style",L"title",L"textarea",L"iframe"});
        if(c=='&'&&(!raw||current==L"textarea")){
            reference([&]{return peek(0);},take,emit);continue;
        }
        if(c!='<'||(raw&&!closes(current))){emit(wchar_t(c));continue;}
        if(peek(0)=='!'||peek(0)=='?'){
            bool comment=take()=='!'&&peek(0)=='-'&&peek(1)=='-';
            int a=0,b=0;
            while(peek(0)>=0){
                int v=take();if(v=='>'&&(!comment||(a=='-'&&b=='-')))break;
                a=b;b=v;
            }
            continue;
        }
        if(!letter(peek(peek(0)=='/'?1:0))){emit('<');continue;}
        auto tag=readTag(peek,take);
        auto& word=tag.name;
        if(stack.back().name==L"head"&&!tag.closing&&
           !oneOf(word,{L"base",L"link",L"meta",L"title",L"script",L"style",L"template",L"noscript"}))stack.pop_back();
        bool boundary=oneOf(word,{L"p",L"div",L"li",L"tr",L"h1",L"h2",L"h3",L"h4",L"h5",L"h6",
            L"section",L"article",L"aside",L"header",L"footer",L"main",L"nav",L"dt",L"dd",L"blockquote",
            L"hr",L"pre",L"figure",L"figcaption",L"address",L"summary",L"details",L"table",L"ul",L"ol"});
        bool cell=word==L"td"||word==L"th";
        if(tag.closing){
            size_t i=stack.size()-1;
            while(i&&stack[i].name!=word)--i;
            if(!i)continue;
            if(!stack[i].hidden){
                if(boundary)block();
                if(cell&&separator!='\n')separator='\t';
            }
            stack.resize(i);continue;
        }
        // HTML permits omitted end tags on adjacent paragraphs, cells and rows.
        if((word==L"p"||word==L"li"||word==L"tr")&&stack.back().name==word)stack.pop_back();
        if(cell&&oneOf(stack.back().name,{L"td",L"th"})){
            if(!stack.back().hidden)separator='\t';
            stack.pop_back();
        }
        bool hidden=stack.back().hidden||tag.hidden||(stack.back().collapsed&&word!=L"summary")||
            oneOf(word,{L"script",L"style",L"title",L"template",L"head",L"rp",L"iframe"});
        if(!hidden){
            if(boundary)block();
            if(word==L"br"){separator=0;put('\n');lineStart=true;}
            if(word==L"img")for(auto ch:tag.alt)emit(ch);
        }
        if(oneOf(word,{L"area",L"base",L"br",L"col",L"embed",L"hr",L"img",L"input",L"link",L"meta",L"param",L"source",L"track",L"wbr"}))continue;
        if(stack.size()>=512)return false;
        bool pre=stack.back().pre||word==L"pre"||word==L"textarea";
        stack.push_back({word,hidden,pre,word==L"details"&&!tag.open});
        if((word==L"textarea"||word==L"pre")&&peek(0)=='\r'&&peek(1)=='\n'){take();take();}
    }
    return wrote;
}
}
