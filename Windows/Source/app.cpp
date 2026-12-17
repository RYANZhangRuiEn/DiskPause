#define NOMINMAX
#include "storage.h"
#include <windowsx.h>
#include <wtsapi32.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <thread>
#include <mutex>
#include <deque>
#include <memory>
#include <utility>
#include <cstdarg>

static wstring fmt(const wchar_t *f,...){
    wchar_t x[640]{};va_list args;va_start(args,f);vswprintf(x,640,f,args);va_end(args);return x;
}
static wstring speed(double v){
    if(v<0)return L"—";
    int k=0;while(v>=999.95&&k<3){v/=1000;k++;}
    return fmt(k?L"%.1f %ls":L"%.0f %ls",v,(const wchar_t*[]){L"B/s",L"KB/s",L"MB/s",L"GB/s"}[k]);
}
static const wchar_t *key=L"Software\\DiskPause\\Windows";
static DWORD setting(const wchar_t *name,DWORD fallback){
    DWORD x=0,size=sizeof x;
    return RegGetValueW(HKEY_CURRENT_USER,key,name,RRF_RT_REG_DWORD,nullptr,&x,&size)==ERROR_SUCCESS?x:fallback;
}
static void save(const wchar_t *name,DWORD x){
    RegSetKeyValueW(HKEY_CURRENT_USER,key,name,REG_DWORD,&x,sizeof x);
}
static DWORD buildNo(){
    OSVERSIONINFOW info{};info.dwOSVersionInfoSize=sizeof info;
    auto rtl=(LONG(WINAPI*)(OSVERSIONINFOW*))GetProcAddress(GetModuleHandleW(L"ntdll"),"RtlGetVersion");
    if(rtl&&rtl(&info)==0)return info.dwBuildNumber;return 0;
}
static bool admin(){
    BOOL elevated=FALSE;SID_IDENTIFIER_AUTHORITY n=SECURITY_NT_AUTHORITY;PSID sid=nullptr;
    if(AllocateAndInitializeSid(&n,2,SECURITY_BUILTIN_DOMAIN_RID,DOMAIN_ALIAS_RID_ADMINS,0,0,0,0,0,0,&sid)){
        CheckTokenMembership(nullptr,sid,&elevated);FreeSid(sid);
    }
    return elevated;
}
static HWND panel,strip;

static NOTIFYICONDATAW tray{};
static HPOWERNOTIFY power;
static UINT created;
static int dpi=96,sdpi=96;
static DWORD build;
static bool win11,priv,showStrip,haveTray,closing=false,registered=false;
static constexpr UINT TRAY=WM_APP+2,RESULT=WM_APP+3;
static const int W=424,H=582,SW=318,SH=38;
static vector<Device> devices;
static Device chosen,inProgress;
static Policy policy;
static Reading meter;
static deque<pair<double,double>> points;
static wstring msg;
static HANDLE held=INVALID_HANDLE_VALUE;
static bool autoHeld=false,stale=false,scanDue=true,queued=false,queueAuto=false;
static bool paused(){return held!=INVALID_HANDLE_VALUE;}
static bool online(){return chosen.disk>=0;}
static bool canLock(){return online()&&!chosen.guid.empty()&&priv;}
static bool validReading=false;
static u64 lastGood=0,lastScan=0,startJob=0;
static int scale(int v,int d){return MulDiv(v,d,96);}
static wstring temp(){return meter.temp==-999?L"—":to_wstring(meter.temp)+L"°C";}
static wstring health(){return stale?L"超时":!validReading?L"—":meter.health();}
static wstring summary(){
    if(!online())return devices.empty()?L"未连接 USB 硬盘":L"请选择 USB 硬盘";
    if(paused())return chosen.letter+L"  已暂停读写  "+temp();
    return chosen.title()+L"\n"+temp()+L"   "+health()+L"\n读 "+speed(meter.rd)+L"   写 "+speed(meter.wr);
}
static wstring ruleKey(int i){
    unsigned long long hash=14695981039346656037ULL;
    for(wchar_t ch:chosen.guid+chosen.tag){hash^=ch;hash*=1099511628211ULL;}
    return fmt(L"Rule%u_%016llx",i,hash);
}
static void selectDisk(const Device &d){
    chosen=d;points.clear();meter={};validReading=false;stale=false;lastGood=0;msg.clear();
    policy.lockRule=registered&&canLock()&&setting(ruleKey(0).c_str(),0);
    policy.screenRule=power&&canLock()&&setting(ruleKey(1).c_str(),0);
    policy.resume=setting(ruleKey(2).c_str(),1);
}
static void releaseVolume(){
    if(!paused())return;
    control(held,FSCTL_UNLOCK_VOLUME);CloseHandle(held);held=INVALID_HANDLE_VALUE;
    autoHeld=false;msg=L"卷锁已释放。";points.clear();scanDue=true;meter={};validReading=false;
}
enum Job{Idle,Scan,Read,Lock,Check};
static Job job=Idle;
struct Reply{
    vector<Device> disks;
    Reading read;
    HANDLE lock=INVALID_HANDLE_VALUE;
    wstring error;
    bool lost=false,rule=false;
};
static unique_ptr<Reply> answer;
static mutex gate;
static void launch(Job kind,bool rule=false){
    if(job!=Idle||closing)return;
    inProgress=chosen;job=kind;startJob=GetTickCount64();Device d=chosen;
    thread([kind,d,rule](){
        auto result=make_unique<Reply>();result->rule=rule;
        if(kind==Scan)result->disks=scan();
        else if(kind==Lock)result->lock=pauseVolume(d,result->error);
        else {
            static Perf perf;static Rates rates;static Device prev;
            u64 at=GetTickCount64();Handle device(openDev(d.path));
            if(!device.ok()||numberOf(device.v)!=d.disk){result->lost=true;rates={};}
            else if(kind==Read){
                if(!d.same(prev)){rates={};prev=d;}
                u64 a=0,b=0;
                if(perf.collect(d.disk,a,b))rates.push(GetTickCount64(),a,b,result->read);
                else rates={};
                sensors(device.v,result->read);
                result->read.ms=double(GetTickCount64()-at);
            }
        }
        {lock_guard<mutex> guard(gate);answer=move(result);}
        PostMessageW(panel,RESULT,0,0);
    }).detach();
}
static void updateBar(bool force=false);
static void redraw(){
    if(IsWindowVisible(panel))InvalidateRect(panel,nullptr,FALSE);
    if(IsWindowVisible(strip))InvalidateRect(strip,nullptr,FALSE);
    updateBar();
}
static void requestPause(bool rule){
    if(!canLock()||paused()||job==Lock||queued)return;
    if(job==Idle)launch(Lock,rule);else {queued=true;queueAuto=rule;}
    msg=L"正在请求独占卷锁…";redraw();
}
static void done(){
    unique_ptr<Reply> r;
    {lock_guard<mutex> guard(gate);r=move(answer);}
    if(!r)return;
    Job k=job;job=Idle;
    if(k!=Scan && !inProgress.same(chosen)){if(r->lock!=INVALID_HANDLE_VALUE)CloseHandle(r->lock);queued=false;scanDue=true;return;}
    if(k==Scan){
        lastScan=GetTickCount64();devices=move(r->disks);
        bool found=false;for(auto &d:devices)if(d.same(chosen))found=true;
        if(!found){
            queued=false;selectDisk(Device{});
            vector<Device> p;for(auto&d:devices)if(d.p40)p.push_back(d);
            if(p.size()==1)selectDisk(p.front());
        }
    }else if(k==Lock){
        if(r->lock!=INVALID_HANDLE_VALUE){
            held=r->lock;autoHeld=r->rule;msg=L"卷已锁定，未弹出设备。";meter={};validReading=false;stale=false;
            if(policy.recover(autoHeld))releaseVolume();
        }else msg=r->error;
    }else if(r->lost){
        queued=false;releaseVolume();selectDisk(Device{});scanDue=true;msg=L"设备连接已变化。";
    }else if(k==Read&&policy.visible()){
        meter=r->read;lastGood=GetTickCount64();stale=lastGood-startJob>500;
        if(stale)meter={};
        validReading=!stale;
        if(meter.rd>=0&&meter.wr>=0)points.emplace_back(meter.rd,meter.wr);
        else points.clear();
        if(points.size()>76)points.pop_front();
    }
    if(queued){queued=false;if(canLock()&&(!queueAuto||!policy.visible()))launch(Lock,queueAuto);else msg.clear();}
    if(k==Scan&&online()&&job==Idle&&policy.visible())launch(Read);
    redraw();
}
static void tick(){
    u64 now=GetTickCount64();
    if(!policy.visible()||closing)return;
    if(job!=Idle){
        if(job==Read&&now-startJob>500&&!stale){stale=true;validReading=false;meter={};redraw();}
        return;
    }
    if(paused()&&(!IsWindowVisible(panel)||IsIconic(panel))){
        if(validReading){meter={};points.clear();validReading=false;redraw();}
        if(scanDue||now-lastScan>2400){scanDue=false;lastScan=now;launch(Check);}return;}
    if(!paused()&&(scanDue||(!online()&&now-lastScan>4900))){scanDue=false;launch(Scan);}
    else if(online())launch(Read);
}
static void changed(){
    if(policy.visible()){
        if(policy.recover(autoHeld))releaseVolume();
        if(!paused())scanDue=true;
        tick();
    }else{
        validReading=false;meter={};points.clear();stale=false;
    }
    redraw();
}
static void ruleEvent(bool session,bool off){
    if(policy.change(session,off))requestPause(true);
    changed();
}
static void enableRule(int i){
    if(!canLock()||job==Lock)return;
    if((i==0&&!registered)||(i==1&&!power)){msg=L"未能订阅系统通知，该自动规则不可用。";redraw();return;}
    bool &v=i==0?policy.lockRule:i==1?policy.screenRule:policy.resume;
    v=!v;save(ruleKey(i).c_str(),v);redraw();
}
static void visiblePanel(){
    ShowWindow(panel,SW_RESTORE);ShowWindow(panel,SW_SHOW);SetForegroundWindow(panel);
}
static void dialog(wstring body,wstring title=L"盘休"){
    MessageBoxW(panel,body.c_str(),title.c_str(),MB_OK|MB_ICONINFORMATION|MB_SETFOREGROUND);
}
static void details(){
    if(paused()){
        if(MessageBoxW(panel,L"此卷已暂停文件读写。现在恢复访问吗？",L"盘休 · 访问提醒",MB_YESNO|MB_ICONINFORMATION|MB_DEFBUTTON2)==IDYES)releaseVolume();
        redraw();return;
    }
    if(!online()){dialog(L"请连接 USB 硬盘，再从设备菜单中选择。");return;}
    wstring info=summary();
    if(meter.warning>=0)info+=fmt(L"\n\n寿命消耗估计   %d%%\n可用备用空间   %d%%\n累计主机写入   %.3f TB\n介质错误   %llu\n关键警告   0x%02X",meter.wear,meter.spare,meter.units*.000000512,meter.errors,meter.warning);
    else info+=L"\n\n当前驱动未提供完整的 NVMe 健康日志。“未报警”仅表示系统未预测到故障。";
    info+=L"\n\n读写速度统计整块物理盘。暂停只作用于所选盘符。\n未提供的数据不按零计算。";
    dialog(info,L"盘休 · 硬盘详情");
}
static void toggle(){
    if(paused()){releaseVolume();redraw();return;}
    if(!priv){dialog(L"请先退出盘休，再右键程序，选择「以管理员身份运行」。\n管理员权限用于申请独占卷锁。");return;}
    if(!canLock()){dialog(L"未找到可锁定的 USB 盘符。仅识别到物理盘时只提供监控。");return;}
    requestPause(false);
}


constexpr COLORREF bg=RGB(17,25,36),card=RGB(31,43,57),white=RGB(239,245,250),sub=RGB(168,186,205),mint=RGB(114,231,198),purple=RGB(190,165,255),gold=RGB(255,198,121),edge=RGB(49,65,83);
struct Art{
    HDC dc;int d;
    int s(int x){return scale(x,d);}
    void rect(int x,int y,int w,int h,COLORREF c,int r=0){
        HBRUSH br=CreateSolidBrush(c);auto old=SelectObject(dc,br);auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
        RoundRect(dc,s(x),s(y),s(x+w)+1,s(y+h)+1,s(2*r),s(2*r));SelectObject(dc,pen);SelectObject(dc,old);DeleteObject(br);
    }
    void label(const wstring &str,int x,int y,int w,int h,int size,COLORREF c,int weight=400,int align=DT_LEFT,bool number=false){
        auto font=CreateFontW(-s(size),0,0,0,weight,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,number?L"Segoe UI":L"Microsoft YaHei UI");
        auto prev=SelectObject(dc,font);SetTextColor(dc,c);SetBkMode(dc,TRANSPARENT);
        RECT box{s(x),s(y),s(x+w),s(y+h)};
        DrawTextW(dc,str.c_str(),-1,&box,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX|align);
        SelectObject(dc,prev);DeleteObject(font);
    }
    void draw(bool small){
        int corner=win11?12:4;
        bool active=online()&&!paused();
        auto clr=paused()?gold:!online()?sub:meter.alarm()?gold:mint;
        if(small){
            rect(0,0,SW,SH,bg);
            rect(9,15,8,8,clr,4);
            if(!active){label(paused()?chosen.letter+L"  已暂停 · 点此查看":L"盘休   /   选择 USB 硬盘",27,0,268,SH,14,white,600);return;}
            label(temp(),23,0,65,SH,18,white,650,DT_LEFT,true);
            rect(82,9,1,20,edge);
            label(L"读",94,0,20,SH,12,mint,600);label(speed(meter.rd),114,0,85,SH,14,white,600,0,true);
            label(L"写",202,0,20,SH,12,purple,600);label(speed(meter.wr),222,0,91,SH,14,white,600,0,true);return;
        }
        rect(0,0,W,H,bg);
        label(L"盘休",21,10,60,34,20,white,700);
        label(win11?L"WINDOWS  11":L"WINDOWS  10",80,13,160,30,11,sub,600,0,true);
        label(L"···",300,6,39,38,19,white,600,DT_CENTER);
        label(L"−",342,6,36,38,19,white,500,DT_CENTER);
        label(L"×",381,6,36,38,21,white,500,DT_CENTER);
        rect(20,55,384,48,card,corner);
        rect(34,74,9,9,clr,5);
        label(online()?chosen.title():devices.empty()?L"等待 USB 硬盘":L"选择 USB 硬盘",54,55,302,48,15,white,600);
        auto arrow=CreatePen(PS_SOLID,s(2),sub);auto previousPen=SelectObject(dc,arrow);
        MoveToEx(dc,s(374),s(76),nullptr);LineTo(dc,s(380),s(82));LineTo(dc,s(386),s(76));
        SelectObject(dc,previousPen);DeleteObject(arrow);
        for(int i=0;i<2;i++){
            int x=20+i*198;
            rect(x,116,186,100,card,corner);
            label(i?L"健康状态":L"内部温度",x+14,124,156,22,12,sub);
            label(i?health():temp(),x+14,146,158,39,i?23:28,i&&meter.alarm()?gold:i&&meter.warning==0?mint:white,650,0,!i);
            wstring info=i?(meter.wear>=0?fmt(L"寿命消耗 %d%%",meter.wear):L"查看详情  ›"):(meter.warning>=0?fmt(L"已写入 %.2f TB",meter.units*.000000512):meter.temp==-999?L"暂无传感器数据":L"系统温度传感器");
            label(info,x+14,184,155,23,12,sub);
        }
        rect(20,229,384,135,card,corner);
        for(int i=0;i<2;i++){
            int x=35+i*183;
            label(i?L"写入":L"读取",x,237,120,22,12,i?purple:mint,600);
            label(speed(i?meter.wr:meter.rd),x,257,172,28,20,white,600,0,true);
        }
        double peak=1;
        for(auto p:points)peak=max(peak,max(p.first,p.second));
        for(int j=0;j<3;j++)rect(35,295+j*18,354,1,edge);
        for(int j=1;j>=0;--j){
            auto pen=CreatePen(PS_SOLID,s(2),j?purple:mint);auto old=SelectObject(dc,pen);
            int n=0;
            for(auto p:points){
                int x=s(389-int((points.size()-1-n)*354/75)),y=s(331-int((j?p.second:p.first)*36/peak));
                if(n++)LineTo(dc,x,y);else MoveToEx(dc,x,y,nullptr);
            }
            SelectObject(dc,old);DeleteObject(pen);
        }
        label(L"近 30 秒",35,336,95,23,11,sub);
        label(stale?L"采样超时":validReading?fmt(L"实时采样   /   %.0f ms",meter.ms):paused()?L"采样已暂停":L"等待采样",141,336,248,23,11,sub,400,DT_RIGHT);
        rect(20,378,260,42,job==Lock?sub:mint,corner);
        label(paused()?L"恢复读写":job==Lock||queued?L"正在暂停…":!online()?L"选择设备":chosen.guid.empty()?L"仅监控 · 无盘符":L"暂停读写",20,378,260,42,15,bg,700,DT_CENTER);
        rect(290,378,114,42,edge,corner);label(L"健康详情",290,378,114,42,14,white,500,DT_CENTER);
        wstring hint=msg.empty()?(!online()?L"只识别 USB 物理盘。点设备栏选择或刷新。":chosen.guid.empty()?L"未找到可用盘符。请勿初始化或格式化原盘。":!priv?L"仅监控。使用卷锁请以管理员身份运行。":L"仅锁定所选盘符。若文件被占用，将取消操作。"):msg;
        label(hint,20,425,386,26,12,msg.empty()?sub:gold);
        for(int i=0;i<3;i++){
            bool on=i==0?policy.lockRule:i==1?policy.screenRule:policy.resume;
            int y=456+34*i;
            label(i==0?L"锁屏时自动暂停读写":i==1?L"息屏时自动暂停读写":L"返回后恢复自动暂停的卷",21,y,311,32,13,canLock()?white:sub);
            rect(363,y+6,39,20,on&&canLock()?mint:edge,11);
            rect(366+(on&&canLock()?19:0),y+9,14,14,on&&canLock()?bg:sub,7);
        }
        rect(20,561,384,1,edge);
        label(L"DISKPAUSE   1.0    /    USB",20,562,205,19,10,sub,500,0,true);
        label(showStrip?L"隐藏监控条":L"显示监控条",258,561,145,20,11,mint,500,DT_RIGHT);
    }
};
static void paint(HWND w){
    PAINTSTRUCT ps;auto dc=BeginPaint(w,&ps);RECT rc;GetClientRect(w,&rc);
    auto canvas=CreateCompatibleDC(dc);auto bmp=CreateCompatibleBitmap(dc,rc.right,rc.bottom);auto old=SelectObject(canvas,bmp);
    Art{canvas,w==strip?sdpi:dpi}.draw(w==strip);
    BitBlt(dc,0,0,rc.right,rc.bottom,canvas,0,0,SRCCOPY);
    SelectObject(canvas,old);DeleteObject(bmp);DeleteDC(canvas);EndPaint(w,&ps);
}
static void updateBar(bool force){
    static wstring previous;
    wstring tip=summary(),num=paused()?L"Ⅱ":meter.alarm()?L"!":meter.temp==-999?L"—":to_wstring(meter.temp);
    if(!force&&haveTray&&previous==tip+num)return;
    previous=tip+num;
    HDC screen=GetDC(nullptr);auto mem=CreateCompatibleDC(screen);
    auto bmp=CreateCompatibleBitmap(screen,64,64);auto old=SelectObject(mem,bmp);
    Art a{mem,96};a.rect(0,0,64,64,paused()||meter.alarm()?gold:mint);a.label(num,0,0,64,64,num.size()>2?32:46,bg,800,DT_CENTER,true);
    SelectObject(mem,old);BYTE blank[512]{};auto mask=CreateBitmap(64,64,1,1,blank);
    ICONINFO ii{TRUE,0,0,mask,bmp};
    tray.hIcon=CreateIconIndirect(&ii);
    tray.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
    wcsncpy_s(tray.szTip,tip.c_str(),_TRUNCATE);
    haveTray=Shell_NotifyIconW(haveTray?NIM_MODIFY:NIM_ADD,&tray)!=FALSE;
    DestroyIcon(tray.hIcon);DeleteObject(mask);DeleteObject(bmp);DeleteDC(mem);ReleaseDC(nullptr,screen);
}


static void positionStrip(bool reset){
    RECT area{};SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    int width=scale(SW,sdpi),height=scale(SH,sdpi);
    auto p=place(win11,area.left,area.top,area.right,area.bottom,width,height,scale(win11?12:5,sdpi),scale(175,sdpi));
    if(!win11){
        APPBARDATA task{};task.cbSize=sizeof task;
        if(SHAppBarMessage(ABM_GETTASKBARPOS,&task)){
            if(task.uEdge==ABE_TOP)p.y=area.top+scale(5,sdpi);
            if(task.uEdge==ABE_LEFT)p.x=area.left+scale(5,sdpi);
        }
    }
    if(!reset){
        RECT old{(LONG)setting(L"X",p.x),(LONG)setting(L"Y",p.y),0,0};
        old.right=old.left+width;old.bottom=old.top+height;
        MONITORINFO mi{sizeof mi};
        if(GetMonitorInfoW(MonitorFromRect(&old,MONITOR_DEFAULTTONULL),&mi)){
            p.x=clamp<int>(old.left,mi.rcWork.left,max(mi.rcWork.left,mi.rcWork.right-width));
            p.y=clamp<int>(old.top,mi.rcWork.top,max(mi.rcWork.top,mi.rcWork.bottom-height));
        }
    }
    SetWindowPos(strip,HWND_TOPMOST,p.x,p.y,width,height,SWP_NOACTIVATE);
}
static void setStrip(bool on){
    showStrip=on;save(L"Strip",on);ShowWindow(strip,on&&policy.visible()?SW_SHOWNOACTIVATE:SW_HIDE);redraw();
}
static void menu(bool onlyDevice=false){
    HMENU m=CreatePopupMenu();
    auto row=[&](int id,wstring name,bool en=true,bool checked=false){
        AppendMenuW(m,MF_STRING|(en?0:MF_GRAYED)|(checked?MF_CHECKED:0),id,name.c_str());
    };
    auto sep=[&]{AppendMenuW(m,MF_SEPARATOR,0,nullptr);};
    if(!onlyDevice){
        row(1,L"打开监控面板");row(2,paused()?L"恢复读写":L"暂停读写",online()&&job!=Lock&&!queued);
        row(3,paused()?L"访问提醒":L"健康详情",online());
        row(4,L"显示实时监控条",true,showStrip);row(5,L"重置监控条位置");sep();
        row(10,L"锁屏时自动暂停",canLock(),policy.lockRule);
        row(11,L"息屏时自动暂停",canLock(),policy.screenRule);
        row(12,L"返回后恢复自动暂停的卷",canLock(),policy.resume);sep();
    }
    vector<Device> options=devices;
    for(int i=0;i<(int)options.size();i++)row(100+i,options[i].title(),!paused()&&job!=Lock,options[i].same(chosen));
    row(6,L"刷新 USB 设备",!paused()&&job!=Lock);
    if(!onlyDevice){sep();row(7,paused()?L"恢复读写并退出":L"退出盘休",job!=Lock);}
    POINT p;GetCursorPos(&p);SetForegroundWindow(panel);
    int id=TrackPopupMenu(m,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,p.x,p.y,0,panel,nullptr);
    DestroyMenu(m);PostMessageW(panel,WM_NULL,0,0);
    if(id>=100&&id-100<(int)options.size()&&!paused()&&job!=Lock){
        Device pick=options[id-100];queued=false;
        selectDisk(pick);scanDue=true;redraw();return;
    }
    switch(id){
        case 1:visiblePanel();break;case 2:toggle();break;case 3:details();break;
        case 4:setStrip(!showStrip);break;
        case 5:positionStrip(true);{RECT r;GetWindowRect(strip,&r);save(L"X",r.left);save(L"Y",r.top);}setStrip(true);break;
        case 6:scanDue=true;tick();break;
        case 7:if(job!=Lock){closing=true;queued=false;releaseVolume();DestroyWindow(panel);}break;
        case 10:case 11:case 12:enableRule(id-10);break;
    }
}
static LRESULT CALLBACK route(HWND w,UINT m,WPARAM a,LPARAM b){
    bool mini=w==strip;
    if(created&&m==created&&w==panel){haveTray=false;updateBar(true);return 0;}
    if(m==WM_DPICHANGED){
        auto r=(RECT*)b;int &d=mini?sdpi:dpi;d=HIWORD(a);
        SetWindowPos(w,nullptr,r->left,r->top,scale(mini?SW:W,d),scale(mini?SH:H,d),SWP_NOZORDER|SWP_NOACTIVATE);return 0;
    }
    if(!w||(!panel&&m!=WM_NCCREATE))return DefWindowProcW(w,m,a,b);
    if(m==WM_DEVICECHANGE&&w==panel){scanDue=true;return TRUE;}
    if(m==WM_WTSSESSION_CHANGE&&w==panel){
        if(a==WTS_SESSION_LOCK||a==WTS_SESSION_UNLOCK)ruleEvent(true,a==WTS_SESSION_LOCK);
        ShowWindow(strip,showStrip&&policy.visible()?SW_SHOWNOACTIVATE:SW_HIDE);return 0;
    }
    if(m==WM_POWERBROADCAST&&w==panel){
        if(a==PBT_POWERSETTINGCHANGE){
            auto ev=(POWERBROADCAST_SETTING*)b;
            if(ev&&ev->DataLength==4&&ev->PowerSetting==GUID_CONSOLE_DISPLAY_STATE){
                DWORD state;memcpy(&state,ev->Data,4);ruleEvent(false,state==0);
            }
        }else if(a==PBT_APMSUSPEND||a==PBT_APMRESUMEAUTOMATIC||a==PBT_APMRESUMESUSPEND){
            policy.sleeping=a==PBT_APMSUSPEND;changed();
        }
        ShowWindow(strip,showStrip&&policy.visible()?SW_SHOWNOACTIVATE:SW_HIDE);return TRUE;
    }
    switch(m){
        case WM_PAINT:paint(w);return 0;
        case WM_ERASEBKGND:return TRUE;
        case WM_TIMER:tick();return 0;
        case RESULT:done();return 0;
        case WM_DISPLAYCHANGE:case WM_SETTINGCHANGE:if(strip&&!mini)positionStrip(false);break;
        case WM_QUERYENDSESSION:return TRUE;
        case WM_ENDSESSION:if(a)releaseVolume();break;
        case WM_CLOSE:if(mini)setStrip(false);else if(haveTray||showStrip)ShowWindow(panel,SW_HIDE);else ShowWindow(panel,SW_MINIMIZE);return 0;
        case WM_DESTROY:if(!mini){KillTimer(panel,1);releaseVolume();if(power)UnregisterPowerSettingNotification(power);
            if(registered)WTSUnRegisterSessionNotification(panel);Shell_NotifyIconW(NIM_DELETE,&tray);PostQuitMessage(0);}return 0;
        case WM_KEYDOWN:
            if(a==VK_ESCAPE)SendMessageW(w,WM_CLOSE,0,0);
            if(a==VK_F5){scanDue=true;tick();}
            if(a==VK_APPS||a==VK_F10)menu();
            return 0;
        case TRAY:
            if(b==WM_RBUTTONUP)menu();if(b==WM_LBUTTONUP){if(paused())details();else visiblePanel();}return 0;
        case WM_RBUTTONUP:menu();return 0;
        case WM_LBUTTONDOWN:{
            if(mini){
                POINT p;GetCursorPos(&p);
                if(DragDetect(w,p)){GetCursorPos(&p);ReleaseCapture();SendMessageW(w,WM_NCLBUTTONDOWN,HTCAPTION,MAKELPARAM(p.x,p.y));
                    RECT r;GetWindowRect(w,&r);save(L"X",r.left);save(L"Y",r.top);}
                else if(paused())details();else visiblePanel();return 0;
            }
            int x=MulDiv(GET_X_LPARAM(b),96,dpi),y=MulDiv(GET_Y_LPARAM(b),96,dpi);
            if(y<49){
                if(x>=381)SendMessageW(w,WM_CLOSE,0,0);
                else if(x>=342)ShowWindow(w,SW_MINIMIZE);
                else if(x>=295)menu();
                else{ReleaseCapture();SendMessageW(w,WM_NCLBUTTONDOWN,HTCAPTION,0);}
            }else if(y>=55&&y<=104)menu(true);
            else if(y>=116&&y<=216&&x>212)details();
            else if(y>=378&&y<421){if(x>=290)details();else if(x<=280){if(online())toggle();else menu(true);}}
            else if(y>=456&&y<558)enableRule((y-456)/34);
            else if(y>=562&&x>242)setStrip(!showStrip);
            return 0;
        }
    }
    return DefWindowProcW(w,m,a,b);
}
static void corners(HWND w){
    if(!win11)return;
    int how=w==strip?3:2;DwmSetWindowAttribute(w,33,&how,sizeof how);
    BOOL dark=TRUE;DwmSetWindowAttribute(w,20,&dark,sizeof dark);
}
#ifdef UI_TEST
#include "testui.h"
#endif
int WINAPI wWinMain(HINSTANCE app,HINSTANCE,LPWSTR,int){
    build=buildNo();win11=eleven(build);
    if(build<10240){dialog(L"此版本需要 Windows 10 或 Windows 11。");return 1;}
    Handle guard(CreateMutexW(nullptr,FALSE,L"Local\\DiskPauseUSB_v1"));
    if(GetLastError()==ERROR_ALREADY_EXISTS){
        HWND old=FindWindowW(L"DiskPause_USB_v1",L"盘休");if(old){ShowWindow(old,SW_RESTORE);SetForegroundWindow(old);}return 0;
    }
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOOPENFILEERRORBOX);
    auto dpiSys=(UINT(WINAPI*)())GetProcAddress(GetModuleHandleW(L"user32"),"GetDpiForSystem");
    if(dpiSys)dpi=sdpi=dpiSys();
    priv=admin();showStrip=setting(L"Strip",TRUE);
    WNDCLASSW cls{};cls.lpfnWndProc=route;cls.hInstance=app;cls.lpszClassName=L"DiskPause_USB_v1";
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);cls.hIcon=LoadIconW(app,MAKEINTRESOURCEW(1));RegisterClassW(&cls);
    RECT area{};SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    int ww=scale(W,dpi),hh=scale(H,dpi);
    panel=CreateWindowExW(WS_EX_APPWINDOW,cls.lpszClassName,L"盘休",WS_POPUP|WS_SYSMENU|WS_MINIMIZEBOX,
        area.left+max(0L,(area.right-area.left-ww)/2),area.top+max(0L,(area.bottom-area.top-hh)/2),ww,hh,nullptr,nullptr,app,nullptr);
    strip=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_NOACTIVATE,cls.lpszClassName,L"盘休 · 实时监控",WS_POPUP,
        0,0,scale(SW,sdpi),scale(SH,sdpi),nullptr,nullptr,app,nullptr);
    if(!panel||!strip)return 2;
    corners(panel);corners(strip);positionStrip(false);
    tray.cbSize=sizeof tray;tray.hWnd=panel;tray.uID=1;tray.uCallbackMessage=TRAY;
    created=RegisterWindowMessageW(L"TaskbarCreated");
#ifdef UI_TEST
    return uiTest();
#endif
    registered=WTSRegisterSessionNotification(panel,NOTIFY_FOR_THIS_SESSION)!=FALSE;
    power=RegisterPowerSettingNotification(panel,&GUID_CONSOLE_DISPLAY_STATE,DEVICE_NOTIFY_WINDOW_HANDLE);
    ShowWindow(panel,SW_SHOW);if(showStrip)ShowWindow(strip,SW_SHOWNOACTIVATE);
    updateBar(true);SetTimer(panel,1,400,nullptr);tick();
    MSG m;while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}
    // No detached query may race static destructors on exit. Windows releases all remaining handles.
    ExitProcess(0);
}
