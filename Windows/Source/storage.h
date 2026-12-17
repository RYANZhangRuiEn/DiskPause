#pragma once
#include "logic.h"
#include <windows.h>
#include <winioctl.h>
#include <setupapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <cwctype>
#include <cstdio>
using namespace std;
struct Handle {
    HANDLE v=INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE x=INVALID_HANDLE_VALUE):v(x){}
    Handle(const Handle&)=delete;
    ~Handle(){if(ok())CloseHandle(v);}
    bool ok()const{return v!=nullptr&&v!=INVALID_HANDLE_VALUE;}
    HANDLE take(){HANDLE x=v;v=INVALID_HANDLE_VALUE;return x;}
};
static HANDLE openDev(const wstring &p,DWORD access=0){
    return CreateFileW(p.c_str(),access,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
}
static bool control(HANDLE h,DWORD code,void *buf=nullptr,DWORD n=0){
    DWORD out=0;return DeviceIoControl(h,code,nullptr,0,buf,n,&out,nullptr);
}
static int numberOf(HANDLE h){
    STORAGE_DEVICE_NUMBER n{};
    return control(h,IOCTL_STORAGE_GET_DEVICE_NUMBER,&n,sizeof n)&&n.DeviceType==FILE_DEVICE_DISK?(int)n.DeviceNumber:-1;
}
static bool query(HANDLE h,int id,void* data,DWORD size,DWORD &out){
    STORAGE_PROPERTY_QUERY q{};q.PropertyId=(STORAGE_PROPERTY_ID)id;q.QueryType=PropertyStandardQuery;
    return DeviceIoControl(h,IOCTL_STORAGE_QUERY_PROPERTY,&q,sizeof q,data,size,&out,nullptr);
}
struct Device {
    int disk=-1;
    wstring path,name,guid,letter,tag;
    bool p40=false;
    bool same(const Device &b)const{return disk==b.disk && path==b.path && guid==b.guid && tag==b.tag && letter==b.letter;}
    wstring title()const{return (letter.empty()?L"磁盘 "+to_wstring(disk):letter)+L"   "+name;}
};
static bool identify(HANDLE h,Device &d){
    alignas(8) BYTE bytes[4096]{};DWORD n=0;
    if(!query(h,StorageDeviceProperty,bytes,sizeof bytes,n)||n<sizeof(STORAGE_DEVICE_DESCRIPTOR))return false;
    auto *info=(STORAGE_DEVICE_DESCRIPTOR*)bytes;
    if(info->BusType!=BusTypeUsb)return false;
    auto field=[&](DWORD start){
        wstring w;if(start&&start<n)for(DWORD i=start;i<n&&bytes[i]&&w.size()<100;i++)if(bytes[i]>=32&&bytes[i]<127)w+=bytes[i];
        while(!w.empty()&&w.back()==' ')w.pop_back();return w;
    };
    d.disk=numberOf(h);d.name=field(info->VendorIdOffset)+L" "+field(info->ProductIdOffset);
    while(!d.name.empty()&&d.name.front()==' ')d.name.erase(0,1);
    if(d.name.empty())d.name=L"USB 存储设备";
    d.tag=d.name+L"|"+field(info->SerialNumberOffset);
    wstring u=d.name;for(auto &ch:u)ch=towupper(ch);
    d.p40=u.find(L"P40")!=wstring::npos&&u.find(L"GAME DRIVE")!=wstring::npos;
    return d.disk>=0;
}
static int volumeDisk(HANDLE h){
    VOLUME_DISK_EXTENTS e{};
    if(!control(h,IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS,&e,sizeof e)||e.NumberOfDiskExtents!=1)return -1;
    return int(e.Extents[0].DiskNumber);
}
static vector<Device> scan(){
    vector<Device> list;
    static const GUID diskClass={0x53f56307,0xb6bf,0x11d0,{0x94,0xf2,0x00,0xa0,0xc9,0x1e,0xfb,0x8b}};
    auto set=SetupDiGetClassDevsW(&diskClass,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if(set==INVALID_HANDLE_VALUE)return list;
    SP_DEVICE_INTERFACE_DATA a{};a.cbSize=sizeof a;
    for(DWORD i=0;SetupDiEnumDeviceInterfaces(set,nullptr,&diskClass,i,&a);++i){
        alignas(8) BYTE raw[8192]{};
        auto detail=(SP_DEVICE_INTERFACE_DETAIL_DATA_W*)raw;detail->cbSize=sizeof *detail;
        if(!SetupDiGetDeviceInterfaceDetailW(set,&a,detail,sizeof raw,nullptr,nullptr))continue;
        Device d;d.path=detail->DevicePath;Handle h(openDev(d.path));
        if(!h.ok()||!identify(h.v,d))continue;
        DWORD mask=GetLogicalDrives();bool found=false;
        for(int j=0;j<26;j++)if(mask&(1u<<j)){
            wchar_t root[]=L"A:\\";root[0]+=j;
            wchar_t link[512]{};
            auto type=GetDriveTypeW(root);
            if(type!=DRIVE_FIXED&&type!=DRIVE_REMOVABLE)continue;
            if(!GetVolumeNameForVolumeMountPointW(root,link,512))continue;
            wstring g=link;if(g.size()<10||g.back()!=L'\\')continue;g.pop_back();
            Handle vol(openDev(g));
            if(!vol.ok()||volumeDisk(vol.v)!=d.disk)continue;
            Device x=d;x.guid=g;x.letter=wstring(root,2);list.push_back(x);found=true;
        }
        if(!found)list.push_back(d);
    }
    SetupDiDestroyDeviceInfoList(set);return list;
}
// Read-only NVMe log page query. The offset is relative to ProtocolSpecificData.
static bool nvlog(HANDLE h,Reading &s){
    struct Protocol {DWORD type,kind,page,sub,offset,length,fixed,sub2,sub3,sub4;};
    struct Packet {DWORD property,query;Protocol protocol;BYTE bytes[512];};
    static_assert(sizeof(Packet)==560);
    for(DWORD id:{StorageDeviceProtocolSpecificProperty,StorageAdapterProtocolSpecificProperty}){ // StorageDeviceProtocolSpecificProperty, StorageAdapterProtocolSpecificProperty
        Packet p{};p.property=id;p.protocol={ProtocolTypeNvme,NVMeDataTypeLogPage,2,0,sizeof(Protocol),512,0,0,0,0};
        DWORD n=0;
        if(!DeviceIoControl(h,IOCTL_STORAGE_QUERY_PROPERTY,&p,sizeof p,&p,sizeof p,&n,nullptr))continue;
        if(n<sizeof p||p.property!=48||p.query!=48||p.protocol.offset!=40||p.protocol.length<512)continue;
        if(parseSmart(p.bytes,512,s))return true;
    }
    return false;
}
static void sensors(HANDLE h,Reading &s){
    if(nvlog(h,s))return;
    DWORD n=0;
    for(int id:{StorageDeviceTemperatureProperty,StorageAdapterTemperatureProperty}){ // device / adapter temperature
        alignas(8) BYTE temp[1024]{};
        if(query(h,id,temp,sizeof temp,n)&&n>=40){
            auto info=(STORAGE_TEMPERATURE_DATA_DESCRIPTOR*)temp;WORD count=info->InfoCount;short c=info->TemperatureInfo[0].Temperature;
            if(count&&c>=-50&&c<=200){s.temp=c;break;}
        }
    }
    STORAGE_PREDICT_FAILURE f{};
    if(DeviceIoControl(h,IOCTL_STORAGE_PREDICT_FAILURE,nullptr,0,&f,sizeof f,&n,nullptr)&&n>=sizeof f)s.predict=f.PredictFailure!=0;
}
struct Perf {
    PDH_HQUERY q=nullptr;PDH_HCOUNTER in=nullptr,out=nullptr;
    Perf(){
        if(PdhOpenQueryW(nullptr,0,&q)==ERROR_SUCCESS){
            PdhAddEnglishCounterW(q,L"\\PhysicalDisk(*)\\Disk Read Bytes/sec",0,&in);
            PdhAddEnglishCounterW(q,L"\\PhysicalDisk(*)\\Disk Write Bytes/sec",0,&out);
        }
    }
    ~Perf(){if(q)PdhCloseQuery(q);}
    bool get(PDH_HCOUNTER counter,int disk,u64 &result){
        DWORD n=0,count=0;
        if(PdhGetRawCounterArrayW(counter,&n,&count,nullptr)!=PDH_MORE_DATA||n>4194304)return false;
        vector<BYTE> buf(n);auto p=(PDH_RAW_COUNTER_ITEM_W*)buf.data();
        if(PdhGetRawCounterArrayW(counter,&n,&count,p)!=ERROR_SUCCESS)return false;
        for(DWORD i=0;i<count;i++){
            wchar_t *end=nullptr;auto name=p[i].szName;
            if(!name||!iswdigit(*name))continue;
            long index=wcstol(name,&end,10);
            if(index!=disk||(*end&&*end!=' ')||p[i].RawValue.CStatus>1)continue;
            result=(u64)p[i].RawValue.FirstValue;return true;
        }
        return false;
    }
    bool collect(int disk,u64 &a,u64 &b){return q&&in&&out&&!PdhCollectQueryData(q)&&get(in,disk,a)&&get(out,disk,b);}
};
static HANDLE pauseVolume(const Device &d,wstring &why){
    why=L"设备已变化或无法安全锁定，请刷新。";
    if(d.guid.empty()||d.letter.empty())return INVALID_HANDLE_VALUE;
    Handle hd(openDev(d.path));Device cur;
    if(!hd.ok()||!identify(hd.v,cur)||cur.disk!=d.disk||cur.tag!=d.tag)return INVALID_HANDLE_VALUE;
    wchar_t system[1024]{},app[32768]{},link[512]{};
    if(!GetWindowsDirectoryW(system,1024)||!GetModuleFileNameW(nullptr,app,32768))return INVALID_HANDLE_VALUE;
    auto root=d.letter+L"\\";
    if(!GetVolumeNameForVolumeMountPointW(root.c_str(),link,512)||d.guid+L"\\"!=link)return INVALID_HANDLE_VALUE;
    for(auto path:{system,app}){
        if(path[1]!=':')return INVALID_HANDLE_VALUE;
        Handle h(openDev(wstring(L"\\\\.\\")+wstring(path,2)));
        if(!h.ok()||volumeDisk(h.v)<0||volumeDisk(h.v)==d.disk){
            why=L"已保护系统盘和程序所在盘，无法暂停。";return INVALID_HANDLE_VALUE;
        }
    }
    Handle vol(openDev(d.guid,GENERIC_READ|GENERIC_WRITE));
    if(!vol.ok()){why=L"无法取得卷权限，请用管理员身份运行。";return INVALID_HANDLE_VALUE;}
    if(volumeDisk(vol.v)!=d.disk)return INVALID_HANDLE_VALUE;
    if(!control(vol.v,FSCTL_LOCK_VOLUME)){
        DWORD code=GetLastError();
        why=L"未暂停。请关闭占用文件的程序后重试（"+to_wstring(code)+L"）。";
        return INVALID_HANDLE_VALUE;
    }
    why.clear();return vol.take();
}
