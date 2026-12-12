#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <objidl.h>
#include <thread>
#include <memory>
#include <vector>
#include <algorithm>
#include "paint.hpp"
#include "clean.hpp"

using namespace ui;
using namespace std;
using clean::State;
using clean::Result;
namespace fs=std::filesystem;
namespace {
constexpr int W=744,H=536,visible=5;
constexpr UINT ITEM_DONE=WM_APP+1, BATCH_DONE=WM_APP+2;
enum { ADD=1, CLEAR, CHANGE, RESET, RUN, PREV, NEXT, ROW=100 };
struct Item { fs::path src; Result result; };
struct Target { int id; Box rect; };
struct Update { int index; Result result; };
HWND win;
HICON logo;
float scale=1;
vector<Item> items;
vector<Target> targets;
int topRow=0, hover=0, down=0, focusId=0;
bool busy=false,saving=false;
int finished=0,total=0;
fs::path folder;

void redraw() { InvalidateRect(win,nullptr,FALSE); }
int countOf(State s) {
    return int(count_if(items.begin(),items.end(),[s](auto& x){return x.result.state==s;}));
}
void resetUI() { down=hover=focusId=0; targets.clear(); redraw(); }

void start(bool save) {
    vector<pair<int,fs::path>> batch;
    for (int i=0;i<int(items.size());++i) {
        auto& r=items[i].result;
        if (r.state==(save?State::ready:State::waiting)) batch.emplace_back(i,items[i].src);
    }
    if (batch.empty() || busy) return;
    saving=save;
    busy=true;
    finished=0;
    total=int(batch.size());
    resetUI();
    try {
        thread([batch=std::move(batch),dest=folder,save,hwnd=win]{
            for (auto& [i,src]:batch) {
                auto msg=new Update{i,clean::process(src,save,dest)};
                if (!PostMessageW(hwnd,ITEM_DONE,0,LPARAM(msg))) delete msg;
            }
            PostMessageW(hwnd,BATCH_DONE,0,0);
        }).detach();
    } catch (...) {
        busy=false;
        MessageBoxW(win,L"无法启动处理任务，请稍后重试。",L"提示",MB_ICONWARNING);
    }
}

void addFiles(const vector<fs::path>& files) {
    if (busy) return;
    int old=int(items.size());
    for (auto& p:files) {
        auto same=[&](auto& it){return !_wcsicmp(it.src.c_str(),p.c_str());};
        auto found=find_if(items.begin(),items.end(),same);
        if (found==items.end()) items.push_back({p,{}});
        else if (found->result.state!=State::saved) found->result={};
    }
    if (old<int(items.size())) topRow=min(old,max(0,int(items.size())-visible));
    start(false);
}

template<class T> struct Com {
    T* ptr=nullptr;
    ~Com() { if (ptr) ptr->Release(); }
    T* operator->() const { return ptr; }
};
void choose(bool dir) {
    Com<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg.ptr)))) {
        MessageBoxW(win,L"无法打开文件对话框。可将文件直接拖入窗口。",L"提示",MB_ICONWARNING);
        return;
    }
    DWORD opts=0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|FOS_NOCHANGEDIR|
                    (dir?FOS_PICKFOLDERS:(FOS_ALLOWMULTISELECT|FOS_FILEMUSTEXIST)));
    dlg->SetTitle(dir?L"选择副本保存位置":L"添加 Office 文档");
    COMDLG_FILTERSPEC filters[]={
        {L"Office 文档",L"*.docx;*.docm;*.pptx;*.pptm;*.xlsx;*.xlsm"},
        {L"Word",L"*.docx;*.docm"},{L"PowerPoint",L"*.pptx;*.pptm"},{L"Excel",L"*.xlsx;*.xlsm"}};
    if (!dir) dlg->SetFileTypes(4,filters);
    if (FAILED(dlg->Show(win))) return;
    Com<IShellItemArray> list;
    if (FAILED(dlg->GetResults(&list.ptr))) return;
    DWORD n=0;
    list->GetCount(&n);
    vector<fs::path> paths;
    for (DWORD i=0;i<n;++i) {
        Com<IShellItem> item;
        PWSTR path=nullptr;
        if (SUCCEEDED(list->GetItemAt(i,&item.ptr)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))) {
            paths.emplace_back(path);
            CoTaskMemFree(path);
        }
    }
    if (paths.empty()) return;
    if (dir) {folder=paths.front(); resetUI();}
    else addFiles(paths);
}

void reveal(const fs::path& file) {
    auto id=ILCreateFromPathW(file.c_str());
    if (id) {
        auto hr=SHOpenFolderAndSelectItems(id,0,nullptr,0);
        ILFree(id);
        if (SUCCEEDED(hr)) return;
    }
    MessageBoxW(win,file.c_str(),L"副本保存位置",MB_OK);
}
void scroll(int by) {
    topRow=clamp(topRow+by,0,max(0,int(items.size())-visible));
    resetUI();
}
void action(int id) {
    if (id==PREV || id==NEXT) {scroll(id==PREV?-visible:visible);return;}
    if (busy || !id) return;
    switch (id) {
    case ADD: choose(false); break;
    case CLEAR: items.clear(); topRow=0; break;
    case CHANGE: choose(true); break;
    case RESET: folder.clear(); break;
    case RUN: start(true); break;
    default:
        if (id>=ROW) {
            int idx=(id-ROW)/2;
            if (idx>=int(items.size())) break;
            if ((id-ROW)%2) {
                items.erase(items.begin()+idx);
                scroll(0);
            } else {
                auto& item=items[idx];
                auto& r=item.result;
                if (r.state==State::saved) reveal(r.output);
                else MessageBoxW(win,(item.src.wstring()+L"\n\n"+r.message).c_str(),L"文档详情",MB_OK);
            }
        }
    }
    resetUI();
}

void paint(HDC dc) {
    Canvas c(dc,scale);
    targets.clear();
    auto target=[&](int id,Box b) {
        if (busy && id!=PREV && id!=NEXT) return;
        targets.push_back({id,b});
        if (focusId==id) c.box(b.expand(2),6,0,purple,1,true);
    };
    auto link=[&](int id,Box b,const S& s,unsigned color=purple) {
        if (hover==id) c.box(b,6,0xeceefe);
        c.center(s,b,13,busy?0x98a2b5:color,true);
        target(id,b);
    };
    auto button=[&](int id,Box r,const S& label,bool active=true) {
        unsigned bg=!active?0xe4e7f0:down==id?0x363bb6:hover==id?0x5b61e8:purple;
        if (active) c.box({r.x,r.y+3,r.w,r.h},10,0xdde1fc);
        c.box(r,10,bg);
        c.center(label,r,15,active?white:0x8893aa,true);
        if (active) target(id,r);
    };
    c.text(L"AIGC 标识清理",{81,16,420,34},23,ink,true);
    c.text(L"仅移除 Office 文档中名为 AIGC 的自定义属性",{82,49,500,23},13,muted);
    c.box({604,28,110,31},15,0xe4f5ee);
    c.box({623,36,8,11},4,0,0x138062,1.6);
    c.box({620,42,14,10},2,0x138062);
    c.dot(627,46,1.3,white);
    c.text(L"本机处理",{641,28,70,30},13,0x137559,true);
    if (items.empty()) {
        Box drop{30,91,684,326};
        c.box(drop,17,hover==ADD?0xf1f4ff:white,hover==ADD?purple:0xb8c4eb,1.5,true);
        c.art(372,163);
        c.center(L"将文档拖到这里",{42,223,660,37},21,ink,true);
        c.center(L"支持 Word、PowerPoint 和 Excel，可一次添加多个文件",{42,264,660,24},14,muted);
        button(ADD,{287,307,170,45},L"＋  选择文件");
        targets.back().rect=drop;
        c.center(L"DOCX  /  PPTX  /  XLSX      ·      DOCM  /  PPTM  /  XLSM",{40,365,664,24},12,0x72809a);
    } else {
        int n=int(items.size());
        c.box({30,91,684,326},15,white,edge);
        c.text(L"文件列表  "+to_wstring(n),{46,98,145,34},15,ink,true);
        if (n>visible) {
            c.center(to_wstring(topRow+1)+L" – "+to_wstring(min(n,topRow+visible)),{210,99,95,32},13,muted);
            if (topRow) link(PREV,{180,99,31,32},L"▲");
            if (topRow+visible<n) link(NEXT,{303,99,31,32},L"▼");
        }
        link(CLEAR,{515,99,76,32},L"清空列表",muted);
        c.line(599,108,599,123,edge);
        link(ADD,{608,99,93,32},L"＋ 添加文件");
        c.line(31,139,713,139,edge);
        for (int i=topRow;i<min(n,topRow+visible);++i) {
            float y=140+55*(i-topRow);
            int id=ROW+2*i;
            auto& it=items[i];
            auto& r=it.result;
            bool ok=r.state==State::saved, fail=r.state==State::failed, found=r.state==State::ready;
            Box row{37,y+2,621,51},cross{667,y+12,30,30};
            if (hover==id) c.box(row,7,0xf5f7fe);
            auto ext=it.src.extension().wstring();
            wchar_t ch=ext.size()>1?wchar_t(towupper(ext[1])):L'?';
            unsigned color=ch=='W'||ch=='D'?0x2f66d8:ch=='P'?0xd7582e:ch=='X'?0x138460:muted;
            c.box({48,y+11,32,33},7,color);
            c.center(S(1,ch=='D'?L'W':ch),{48,y+10,32,33},17,white,true);
            float width=fail?302:410;
            c.text(it.src.filename().wstring(),{91,y+5,width,24},14,ink,true);
            c.text(ok?r.output.filename().wstring():it.src.parent_path().wstring(),{91,y+27,width,21},12,muted,false,StringAlignmentNear,true);
            if (fail) {
                c.text(r.message,{398,y+5,259,45},13,0xbd493b,false,StringAlignmentFar);
            } else if (ok) {
                c.center(L"✓ 已清理",{502,y+10,77,35},13,0x118260,true);
                c.center(L"查看副本",{581,y+10,78,35},13,purple,true);
            } else {
                c.box({539,y+13,115,29},14,found?0xeeeefe:0xf0f3f8);
                c.center(r.state==State::waiting?L"检测中…":r.message,{539,y+13,115,29},13,found?purple:muted,found);
            }
            if (hover==id+1) c.box(cross,6,0xffeded);
            auto xc=hover==id+1?0xc3483c:0x8894a9;
            c.line(678,y+23,686,y+31,xc,1.6); c.line(686,y+23,678,y+31,xc,1.6);
            if (i-topRow!=visible-1 && i+1<n) c.line(48,y+54,695,y+54,edge);
            target(id,row); target(id+1,cross);
        }
        if (n>visible) {
            float h=263.f*visible/n;
            c.box({705,145+topRow*263.f/n,4,max(4.f,h)},2,0xc8cfdf);
        }
    }
    c.folder(32,445,muted);
    c.text(L"保存到",{58,439,56,30},14,ink,true);
    bool custom=!folder.empty();
    c.text(custom?folder.wstring():L"原文件所在目录",{116,439,custom?235.f:120.f,30},14,muted,false,StringAlignmentNear,true);
    link(CHANGE,{custom?355.f:241.f,439,52,30},L"更改");
    if (custom) link(RESET,{409,439,72,30},L"恢复默认",muted);
    int ready=countOf(State::ready),done=countOf(State::saved);
    S hint=L"另存为“原文件名_已清理”，保留原件";
    if (busy) hint=(saving?L"正在清理并校验  ":L"正在检测  ")+to_wstring(finished)+L" / "+to_wstring(total);
    else if (done) {
        hint=L"已保存 "+to_wstring(done)+L" 份副本";
        if (ready) hint+=L"  ·  待清理 "+to_wstring(ready)+L" 份";
        if (countOf(State::failed)) hint+=L"  ·  请查看列表中的提示";
    } else if (!items.empty() && !ready) hint=L"没有可清理的文件，未生成副本";
    c.text(hint,{30,475,490,26},13,muted);
    S label=busy?(saving?L"清理中…":L"检测中…"):ready?L"开始清理 ("+to_wstring(ready)+L")":done?L"清理完成":L"开始清理";
    button(RUN,{533,446,181,49},label,ready&&!busy);
    if (busy) {
        c.box({31,508,681,4},2,0xe1e5f2);
        if (finished) c.box({31,508,max(4.f,681.f*finished/total),4},2,purple);
    }
    auto h=c.g.GetHDC();
    DrawIconEx(h,int(30*scale),int(22*scale),logo,int(43*scale),int(43*scale),0,nullptr,DI_NORMAL);
    c.g.ReleaseHDC(h);
}

int hit(LPARAM p) {
    float x=GET_X_LPARAM(p)/scale,y=GET_Y_LPARAM(p)/scale;
    for (auto& t:targets) if (t.rect.has(x,y)) return t.id;
    return 0;
}
void tabFocus() {
    if (targets.empty()) return;
    bool reverse=GetKeyState(VK_SHIFT)<0;
    int n=int(targets.size()), i=reverse?0:-1;
    for (int j=0;j<n;j++) if (focusId==targets[j].id) {i=j; break;}
    focusId=targets[(i+(reverse?-1:1)+n)%n].id;
    redraw();
}
constexpr DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
RECT bounds(UINT dpi) {
    scale=dpi/96.f;
    RECT r{0,0,LONG(W*scale+.5f),LONG(H*scale+.5f)};
    AdjustWindowRectExForDpi(&r,style,FALSE,0,dpi);
    return {0,0,r.right-r.left,r.bottom-r.top};
}
LRESULT CALLBACK windowProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        auto dc=BeginPaint(hwnd,&ps);
        RECT r; GetClientRect(hwnd,&r);
        HDC buf=CreateCompatibleDC(dc);
        HBITMAP bitmap=CreateCompatibleBitmap(dc,r.right,r.bottom);
        auto old=SelectObject(buf,bitmap);
        paint(buf);
        BitBlt(dc,0,0,r.right,r.bottom,buf,0,0,SRCCOPY);
        SelectObject(buf,old); DeleteObject(bitmap); DeleteDC(buf);
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_DPICHANGED: {
        auto r=bounds(HIWORD(wp));
        auto pos=(RECT*)lp;
        SetWindowPos(hwnd,nullptr,pos->left,pos->top,r.right,r.bottom,SWP_NOZORDER|SWP_NOACTIVATE);
        InvalidateRect(hwnd,nullptr,FALSE); return 0;
    }
    case WM_MOUSEMOVE: {
        int id=hit(lp);
        SetCursor(LoadCursorW(nullptr,id?IDC_HAND:IDC_ARROW));
        if (id!=hover) {hover=id;redraw();}
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&track); return 0;
    }
    case WM_MOUSELEAVE: hover=0;redraw();return 0;
    case WM_LBUTTONDOWN:
        SetFocus(hwnd); SetCapture(hwnd); down=hit(lp);focusId=0;redraw();return 0;
    case WM_LBUTTONUP: {
        int id=down; down=0;
        ReleaseCapture();
        if (id && id==hit(lp)) action(id);
        redraw(); return 0;
    }
    case WM_CAPTURECHANGED:down=0;redraw();return 0;
    case WM_MOUSEWHEEL: scroll(GET_WHEEL_DELTA_WPARAM(wp)>0?-1:1);return 0;
    case WM_KEYDOWN:
        if (wp==VK_TAB) tabFocus();
        else if (wp==VK_RETURN || wp==VK_SPACE) action(focusId?focusId:items.empty()?ADD:RUN);
        else if (wp=='O' && GetKeyState(VK_CONTROL)<0) action(ADD);
        else if (wp==VK_NEXT) scroll(visible);
        else if (wp==VK_PRIOR) scroll(-visible);
        else if (wp==VK_UP) scroll(-1);
        else if (wp==VK_DOWN) scroll(1);
        else if (wp==VK_ESCAPE) resetUI();
        return 0;
    case WM_DROPFILES: {
        HDROP drop=(HDROP)wp;
        vector<fs::path> paths;
        UINT n=DragQueryFileW(drop,0xffffffff,nullptr,0);
        for (UINT i=0;i<n;++i) {
            UINT len=DragQueryFileW(drop,i,nullptr,0);
            vector<wchar_t> buf(len+1);
            if (DragQueryFileW(drop,i,buf.data(),len+1)) paths.emplace_back(buf.data());
        }
        DragFinish(drop);
        if (busy) MessageBeep(MB_ICONINFORMATION); else addFiles(paths);
        return 0;
    }
    case ITEM_DONE: {
        unique_ptr<Update> u((Update*)lp);
        items[u->index].result=std::move(u->result);
        ++finished;
        redraw();return 0;
    }
    case BATCH_DONE: busy=false;resetUI();return 0;
    case WM_CLOSE:
        if (busy) {MessageBeep(MB_ICONINFORMATION);return 0;}
        DestroyWindow(hwnd);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
}
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,PWSTR,int show) {
    if (FAILED(OleInitialize(nullptr))) return 1;
    GdiplusStartupInput input;
    ULONG_PTR token{};
    if (GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok) return 2;
    logo=(HICON)LoadImageW(inst,MAKEINTRESOURCEW(101),IMAGE_ICON,128,128,LR_DEFAULTCOLOR);
    WNDCLASSEXW wc{};
    wc.cbSize=sizeof(wc);wc.hInstance=inst;wc.lpfnWndProc=windowProc;
    wc.lpszClassName=L"LocalOfficeCleanerWindow";
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=LoadIconW(inst,MAKEINTRESOURCEW(101));
    wc.hIconSm=(HICON)LoadImageW(inst,MAKEINTRESOURCEW(101),IMAGE_ICON,GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),0);
    if (!RegisterClassExW(&wc)) return 3;
    auto size=bounds(GetDpiForSystem());
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    win=CreateWindowExW(0,wc.lpszClassName,L"文档标识清理",style,
        max(area.left,(area.left+area.right-size.right)/2),max(area.top,(area.top+area.bottom-size.bottom)/2),
        size.right,size.bottom,nullptr,nullptr,inst,nullptr);
    if (!win) return 4;
    DragAcceptFiles(win,TRUE);
    ShowWindow(win,show);UpdateWindow(win);
    int argc=0;
    auto args=CommandLineToArgvW(GetCommandLineW(),&argc);
    if (args) {
        vector<fs::path> files;
        for (int i=1;i<argc;++i) files.emplace_back(args[i]);
        LocalFree(args);
        if (!files.empty()) addFiles(files);
    }
    MSG msg{};
    while (GetMessageW(&msg,nullptr,0,0)>0) {
        TranslateMessage(&msg);DispatchMessageW(&msg);
    }
    DestroyIcon(logo);DestroyIcon(wc.hIconSm);
    GdiplusShutdown(token);
    OleUninitialize();
    return 0;
}
