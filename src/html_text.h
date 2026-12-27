#pragma once
#include <algorithm>
#include <deque>
#include <string_view>
#include <string>
#include <vector>

namespace books::htmlText {
inline bool space(int c){return c==' '||c=='\n'||c=='\r'||c=='\t'||c=='\f';}
inline bool letter(int c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z');}
inline bool digit(int c){return c>='0'&&c<='9';}
inline bool oneOf(const std::wstring& word,std::initializer_list<const wchar_t*> choices){
    return std::find(choices.begin(),choices.end(),word)!=choices.end();
}

struct Entity {const wchar_t *name,*text;bool legacy;};
inline constexpr Entity names[]={
#include "html_entities.inc"
};

// Called just after '&'. Leave the first unrelated character in the stream.
template<class Peek,class Take,class Emit>
void reference(Peek peek,Take take,Emit emit,bool attribute=false){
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
        // Choose the longest match. Legacy forms are more restricted in attributes.
        std::wstring_view prefix(token);
        while(!prefix.empty()){
            auto it=std::lower_bound(std::begin(names),std::end(names),prefix,
                [](const Entity& e,std::wstring_view key){return std::wstring_view(e.name)<key;});
            if(it!=std::end(names)&&it->name==prefix){
                bool full=prefix.size()==token.size(),semi=full&&peek()==';';
                if(semi||it->legacy){
                    if(!semi&&attribute&&(!full||peek()=='='))break;
                    if(semi)take();
                    for(auto ch:std::wstring_view(it->text))emit(ch);
                    for(size_t i=prefix.size();i<token.size();++i)emit(token[i]);
                    return;
                }
            }
            prefix.remove_suffix(1);
        }
    }
    emit(L'&');for(auto c:token)emit(c);
}

struct Tag {
    std::wstring name,alt,type;
    bool hidden=false,open=false,closing=false,complete=false;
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
    bool hadAlt=false,hadType=false;
    auto trim=[&]{while(space(peek(0)))take();};
    for(;;){
        trim();int c=peek(0);
        if(c<0)break;
        if(c=='>'){take();tag.complete=true;break;}
        if(c=='/'||c=='='){take();continue;}
        auto key=name();trim();
        bool alt=key==L"alt"&&!hadAlt,type=key==L"type"&&!hadType;
        hadAlt|=alt;hadType|=type;
        tag.hidden|=key==L"hidden";
        tag.open|=key==L"open";
        if(peek(0)!='=')continue;
        take();trim();
        int quote=(peek(0)=='"'||peek(0)=='\'')?take():0;
        while(peek(0)>=0){
            c=peek(0);
            if(quote?c==quote:(space(c)||c=='>'))break;
            take();
            if(type&&tag.type.size()<32)tag.type+=wchar_t(towlower(static_cast<wint_t>(c)));
            if(alt&&tag.alt.size()<4096){
                if(c=='&')reference([&]{return peek(0);},take,[&](wchar_t ch){tag.alt+=ch;},true);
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
    struct Frame{std::wstring name;bool hidden,pre,collapsed,summary=false;};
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
        if(stack.back().name==L"head"&&c!='<'&&!space(c))stack.pop_back();
        const auto& current=stack.back().name;
        if(current==L"plaintext"){emit(wchar_t(c));continue;}
        bool raw=oneOf(current,{L"script",L"style",L"title",L"textarea",L"iframe",L"xmp"});
        if(c=='&'&&(!raw||current==L"textarea")){
            reference([&]{return peek(0);},take,emit);continue;
        }
        if(c!='<'||(raw&&!closes(current))){emit(wchar_t(c));continue;}
        if(peek(0)=='!'||peek(0)=='?'){
            bool comment=take()=='!'&&peek(0)=='-'&&peek(1)=='-';
            int a=0,b=0,d=0;
            while(peek(0)>=0){
                int v=take();if(v=='>'&&(!comment||(a=='-'&&b=='-')||(d=='-'&&a=='-'&&b=='!')))break;
                d=a;a=b;b=v;
            }
            continue;
        }
        if(!letter(peek(peek(0)=='/'?1:0))){emit('<');continue;}
        auto tag=readTag(peek,take);
        if(!tag.complete)break;
        auto& word=tag.name;
        if(word==L"image")word=L"img";
        if(word==L"br")tag.closing=false;
        if(stack.back().name==L"head"&&!tag.closing&&
           !oneOf(word,{L"base",L"link",L"meta",L"title",L"script",L"style",L"template",L"noscript"}))stack.pop_back();
        bool boundary=oneOf(word,{L"p",L"div",L"li",L"tr",L"h1",L"h2",L"h3",L"h4",L"h5",L"h6",
            L"section",L"article",L"aside",L"header",L"footer",L"main",L"nav",L"dt",L"dd",L"blockquote",
            L"hr",L"pre",L"figure",L"figcaption",L"address",L"summary",L"details",L"table",L"ul",L"ol",
            L"fieldset",L"legend",L"caption",L"option",L"optgroup",L"dl",L"dialog",L"listing",L"xmp",L"plaintext"});
        bool cell=word==L"td"||word==L"th";
        if(tag.closing){
            size_t i=stack.size()-1;
            while(i&&stack[i].name!=word)--i;
            if(!i){if(word==L"p"&&!stack.back().hidden)block();continue;}
            if(!stack[i].hidden){
                if(boundary)block();
                if(cell&&separator!='\n')separator='\t';
            }
            stack.resize(i);continue;
        }
        // A new block can implicitly end a paragraph even through inline
        // formatting. Never close an item belonging to an outer list/table.
        auto closeInScope=[&](std::initializer_list<const wchar_t*> tags,
                              std::initializer_list<const wchar_t*> stops){
            for(size_t i=stack.size()-1;i;i--){
                if(oneOf(stack[i].name,stops))break;
                if(!oneOf(stack[i].name,tags))continue;
                if(!stack[i].hidden&&cell&&separator!='\n')separator='\t';
                stack.resize(i);break;
            }
        };
        if(boundary&&word!=L"option"&&word!=L"optgroup"&&word!=L"summary")
            closeInScope({L"p"},{L"table",L"td",L"th",L"button",L"template"});
        if(word==L"li")closeInScope({L"li"},{L"ul",L"ol",L"menu"});
        if(word==L"dt"||word==L"dd")closeInScope({L"dt",L"dd"},{L"dl"});
        if(word==L"option"||word==L"optgroup")closeInScope({L"option"},{L"select",L"datalist"});
        if(word==L"optgroup")closeInScope({L"optgroup"},{L"select"});
        if(word!=L"col"&&stack.back().name==L"colgroup")stack.pop_back();
        if(oneOf(word,{L"thead",L"tbody",L"tfoot"}))
            closeInScope({L"thead",L"tbody",L"tfoot"},{L"table"});
        if(word==L"tr")closeInScope({L"tr"},{L"table"});
        if(cell)closeInScope({L"td",L"th"},{L"tr",L"table"});
        bool firstSummary=word==L"summary"&&!stack.back().summary;
        if(firstSummary)stack.back().summary=true;
        bool hidden=stack.back().hidden||tag.hidden||(stack.back().collapsed&&!firstSummary)||(word==L"dialog"&&!tag.open)||
            oneOf(word,{L"script",L"style",L"title",L"template",L"head",L"rp",L"iframe",L"audio",L"video"});
        if(!hidden){
            if(boundary)block();
            if(word==L"br"){if(separator=='\n')put('\n');separator=0;put('\n');lineStart=true;}
            if(word==L"img"||(word==L"input"&&tag.type==L"image"))for(auto ch:tag.alt)emit(ch);
        }
        if(oneOf(word,{L"area",L"base",L"br",L"col",L"embed",L"hr",L"img",L"input",L"link",L"meta",L"param",L"source",L"track",L"wbr"}))continue;
        if(stack.size()>=512)return false;
        bool pre=stack.back().pre||oneOf(word,{L"pre",L"textarea",L"listing",L"xmp",L"plaintext"});
        stack.push_back({word,hidden,pre,word==L"details"&&!tag.open});
        if((word==L"textarea"||word==L"pre")&&peek(0)=='\r'&&peek(1)=='\n'){take();take();}
    }
    return wrote;
}
}
