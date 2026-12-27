#include "../src/reader.cpp"
#include <iostream>
namespace books {struct ReaderTestAccess{static auto get(Reader& reader){return reader.impl;}};}
int wmain(int argc,wchar_t** argv){
    if(argc!=2&&argc!=3)return 2;CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES};InitCommonControlsEx(&controls);
    auto foreground=GetForegroundWindow();
    // Deliberately hidden parent: these tests never show or activate a window.
    HWND parent=CreateWindowW(L"Static",L"Non-UI reader test",WS_OVERLAPPED,0,0,600,800,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    HWND cover=CreateWindowW(L"Static",L"Cover",WS_CHILD,0,0,580,760,parent,nullptr,GetModuleHandleW(nullptr),nullptr);
    int failures=0;
    auto check=[&](bool value,const char* label){if(!value){++failures;std::cerr<<"FAIL: "<<label<<"\n";}};
    auto pump=[&](const std::function<bool()>& done){auto start=GetTickCount64();while(!done()&&GetTickCount64()-start<15000){MSG message{};while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}MsgWaitForMultipleObjects(0,nullptr,FALSE,10,QS_ALLINPUT);}return done();};
    if(argc==3){
        // Detect activation by this test, even when other apps change focus.
        bool presented=false;
        auto observe=+[](HWND target,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data)->LRESULT{
            if((msg==WM_ACTIVATE&&LOWORD(wp)!=WA_INACTIVE)||(msg==WM_SHOWWINDOW&&wp)||
               (msg==WM_WINDOWPOSCHANGING&&(reinterpret_cast<WINDOWPOS*>(lp)->flags&SWP_SHOWWINDOW)))
                *reinterpret_cast<bool*>(data)=true;
            return DefSubclassProc(target,msg,wp,lp);
        };
        check(SetWindowSubclass(parent,observe,1,reinterpret_cast<DWORD_PTR>(&presented))!=FALSE,"observe hidden owner");
        const bool restoring=std::wstring_view(argv[2])==L"--resume";
        const std::filesystem::path folder=argv[1];
        {
            books::Reader reader(parent,cover,[]{},folder);
            auto state=books::ReaderTestAccess::get(reader);
            state->fallbackChoice=[]{return 0;};
            check(SetWindowSubclass(state->status.handle(),observe,1,reinterpret_cast<DWORD_PTR>(&presented))!=FALSE,"observe hidden popup");
            auto ready=[&]{return pump([&]{return !state->loading;})&&state->active;};
            reader.select(folder/L"read.txt");
            if(restoring)reader.fullscreen(true);else reader.navigate(1);
            check(ready(),"open saved text");
            if(!restoring){
                state->textIndex=1;state->request(0);
                check(ready(),"second text chunk");
                SendMessageW(state->textView,EM_LINESCROLL,0,17);
                state->textState();
            }
            check(state->textIndex==1&&SendMessageW(state->textView,EM_GETFIRSTVISIBLELINE,0,0)==17,"text chunk and scroll position");
            if(restoring){
                reader.fullscreen(false);
                reader.select(folder/L"read.pdf");reader.select(folder/L"read.txt");
                state->key(VK_LEFT);
                check(ready()&&state->textIndex==1,"left arrow from preview resumes after switch");
                state->hover(1,150);
                RECT prev{},start{},intersection{};
                GetWindowRect(state->buttons[0],&prev);GetWindowRect(state->buttons[3],&start);
                check(state->can(3)&&!IsRectEmpty(&start)&&!IntersectRect(&intersection,&prev,&start),"start and previous hit areas separate");
                SendMessageW(state->host,WM_COMMAND,IDC_READER_START,0);
                check(ready()&&state->atStart&&!state->can(3)&&state->textIndex==0,"TXT return to first chunk");
                reader.select(folder/L"read.pdf");reader.select(folder/L"read.txt");state->key(VK_RIGHT);
                check(ready()&&state->atStart,"TXT start persisted");
                state->textIndex=1;state->request(0);
                check(ready()&&state->textIndex==1,"prepare a new location before previewing");
            }
            reader.select(folder/L"read.rtf");
            if(restoring)reader.fullscreen(true);else reader.navigate(1);
            check(ready(),"open saved RTF");
            if(!restoring){reader.navigate(1);check(ready(),"next RTF page");}
            check(state->rtfAnchor>0,"RTF restored past first page");
            if(restoring){
                SendMessageW(state->host,WM_COMMAND,IDC_READER_START,0);
                check(ready()&&state->atStart&&state->rtfAnchor==0,"RTF return to start");
                reader.fullscreen(false);
            }
            reader.select(folder/L"read.txt"); // Preview alone must not replace its position.
            reader.select(folder/L"read.pdf");reader.previewReady(3,true);
            if(restoring)reader.fullscreen(true);
            else {reader.navigate(1);check(ready(),"second PDF page");reader.navigate(1);}
            check(ready()&&state->page==2,"PDF restored on fullscreen open");
            if(restoring){
                reader.fullscreen(false);
                reader.select(folder/L"other"/L"read.pdf");reader.previewReady(3,true);
                reader.navigate(1);check(ready()&&state->page==1,"same name in different directory");
                reader.select(folder/L"read.pdf");reader.previewReady(3,true);
                reader.navigate(1);check(ready()&&state->page==2,"inline resume on switching back");
                SendMessageW(state->host,WM_COMMAND,IDC_READER_START,0);
                check(!state->active&&state->page==0&&!state->can(3),"PDF start returns to first page");
                reader.select(folder/L"read.txt");reader.navigate(1);
                check(ready()&&state->textIndex==1,"preview left saved text intact");
                reader.select(folder/L"read.pdf");reader.previewReady(3,true);reader.fullscreen(true);
                check(!state->loading&&!state->active,"return to page one clears previous PDF location");
                books::ReadingPosition mark;mark.configure(folder);
                auto previousDirectory=std::filesystem::current_path();
                std::filesystem::current_path(folder);
                mark.open(L"read.txt");
                check(!mark.location().empty(),"relative and absolute paths share a position");
                mark.reset();
                std::filesystem::current_path(previousDirectory);
                std::ofstream(folder/L"read.txt",std::ios::app)<<"changed";
                mark.open(folder/L"read.txt");
                check(mark.location().empty(),"changed file ignores stale location");
            }
            check(!IsWindowVisible(parent)&&!IsWindowVisible(state->status.handle())&&!presented,"resume stays hidden");
            RemoveWindowSubclass(state->status.handle(),observe,1);
        }
        RemoveWindowSubclass(parent,observe,1);
        DestroyWindow(parent);CoUninitialize();return failures?1:0;
    }
    {
        books::Reader reader(parent,cover,[]{});auto state=books::ReaderTestAccess::get(reader);state->fallbackChoice=[]{return 0;};
        auto status=state->status.handle();
        check((GetWindowLongPtrW(status,GWL_STYLE)&WS_POPUP)!=0,"status owns an independent popup surface");
        check((GetWindowLongPtrW(status,GWL_EXSTYLE)&WS_EX_NOACTIVATE)!=0,"status cannot steal focus");
        check(GetWindow(status,GW_OWNER)==parent,"status remains owned by reader dialog");
        bool statusShown=false;
        auto statusObserver=+[](HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data)->LRESULT{
            if(message==WM_SHOWWINDOW&&wp)*reinterpret_cast<bool*>(data)=true;
            if(message==WM_WINDOWPOSCHANGING&&(reinterpret_cast<WINDOWPOS*>(lp)->flags&SWP_SHOWWINDOW))*reinterpret_cast<bool*>(data)=true;
            return DefSubclassProc(window,message,wp,lp);
        };
        SetWindowSubclass(status,statusObserver,99,reinterpret_cast<DWORD_PTR>(&statusShown));
        state->status.show(L"Opening document…");
        check(!IsWindowVisible(status)&&!statusShown,"hidden owner never presents status popup");
        state->status.hide();
        std::filesystem::path folder=argv[1];
        for(auto file:{L"read.txt",L"read.rtf",L"read.pdf"}){
            reader.select(folder/file);if(state->pdf)reader.previewReady(3,true);
            reader.navigate(1);check(state->loading&&state->activity.visible(GetTickCount64()),"opening immediate across native readers");
            auto version=state->generation;reader.navigate(1);check(state->generation==version,"busy navigation rejected");
            check(pump([&]{return !state->loading;}),"native completion");check(state->active,"native content ready");
            check(!state->activity.visible(GetTickCount64()),"completion removes indicator");
            auto token=state->activity.identity;
            state->request(state->page,false,false,true);check(state->activity.kind==books::ReaderOperation::View,"view loading category");
            check(!state->activity.finish(token),"stale completion cannot finish view");
            reader.fullscreen(false);check(pump([&]{return !state->loading;}),"fullscreen exit remains available while loading");
            state->request(state->page);reader.select(folder/L"read.txt");check(!state->loading,"selection cancels native loading");
        }
        reader.select(folder/L"read.doc");reader.navigate(1);auto operation=state->activity.identity;
        reader.select(folder/L"read.txt");check(!state->activity.finish(operation)&&!state->loading,"selection cancels DOC conversion identity");
        state->beginLoading(books::ReaderOperation::Page);state->failure();check(!state->loading&&!state->activity.visible(GetTickCount64()),"failure clears status before recovery");
        reader.select(folder/L"image.png");reader.previewReady(0,true);reader.imageLoading(10);reader.imageLoading(11);reader.imageLoaded(10);check(state->loading,"stale image decode ignored");reader.imageLoaded(11);check(!state->loading,"current image decode completes");
        reader.select(folder/L"read.txt");reader.fullscreen(true);check(pump([&]{return !state->loading;})&&state->active,"fullscreen starts reading directly");
        check(!IsWindowVisible(parent)&&!IsWindowVisible(status)&&!statusShown&&GetForegroundWindow()==foreground,"desktop remains untouched throughout loading");
        RemoveWindowSubclass(status,statusObserver,99);
    }
    DestroyWindow(parent);CoUninitialize();std::cout<<"Native loading integration: "<<failures<<" failures\n";return failures?1:0;
}
