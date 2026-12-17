#pragma once
#include <cstdint>
#include <cmath>
#include <string>
#include <algorithm>
#include <vector>
using std::wstring;
using u64=uint64_t;
struct Reading {
    int temp=-999, warning=-1,wear=-1,spare=-1, predict=-1;
    u64 errors=0,units=0;
    double rd=-1,wr=-1,ms=0;
    bool alarm() const {return warning>0||predict>0||errors||wear>=100;}
    wstring health() const {
        if(alarm())return L"需关注";
        if(warning==0)return L"正常";
        if(predict==0)return L"未报警";
        return L"未提供";
    }
};
static u64 le64(const unsigned char* p){
    u64 x=0;for(int i=7;i>=0;--i)x=x*256+p[i];return x;
}
static bool parseSmart(const unsigned char* b,size_t len,Reading &s){
    if(len<512)return false;
    int k=b[1]+256*b[2];
    if(k<223||k>473||b[3]>100||b[4]>100)return false;
    s.temp=k-273;s.warning=b[0];s.wear=b[5];s.spare=b[3];
    s.units=le64(b+48);s.errors=le64(b+160);return true;
}
struct Rates{
    u64 tick=0,reads=0,writes=0;
    void push(u64 t,u64 a,u64 b,Reading &s){
        if(t>tick&&tick&&t-tick<1800&&a>=reads&&b>=writes){
            s.rd=(a-reads)*1000./(t-tick);s.wr=(b-writes)*1000./(t-tick);
        }
        tick=t;reads=a;writes=b;
    }
};
struct Policy {
    bool lockRule=false,screenRule=false,resume=true;
    bool locked=false,dark=false,sleeping=false;
    bool visible()const{return !locked&&!dark&&!sleeping;}
    bool recover(bool autoHeld)const{return autoHeld&&resume&&visible();}
    bool change(bool session,bool off){
        bool &target=session?locked:dark;
        bool trigger=off&&!target&&(session?lockRule:screenRule);
        target=off;return trigger;
    }
};
struct Layout{int x,y;};
static Layout place(bool win11,int l,int t,int r,int b,int w,int h,int gap,int reserved){
    return {std::max(l,std::min(r-w-gap,r-w-(win11?reserved:gap))),std::max(t,b-h-gap)};
}
static bool eleven(unsigned build){return build>=22000;}
