#include "logic.h"
#include <cassert>
#include <iostream>
int main(){
    assert(eleven(22000)&&eleven(26100)&&!eleven(19045));
    for(int dpi:{96,120,144,192}){
        for(bool win11:{false,true}){
            auto p=place(win11,0,40,1920,1080,318*dpi/96,38*dpi/96,5,175);
            assert(p.x>=0&&p.y>=40&&p.x+318*dpi/96<=1920&&p.y+38*dpi/96<=1080);
        }
    }
    Reading t;unsigned char b[512]{};
    assert(!parseSmart(b,512,t)&&!parseSmart(b,0,t));
    b[1]=63;b[2]=1;b[3]=100;b[5]=3;b[48]=1;b[49]=1;
    assert(parseSmart(b,512,t)&&t.temp==46&&!t.alarm()&&t.units==257&&t.wear==3);
    b[160]=1;assert(parseSmart(b,512,t)&&t.alarm());
    b[160]=0;b[0]=4;assert(parseSmart(b,512,t)&&t.alarm());
    b[0]=0;b[5]=100;assert(parseSmart(b,512,t)&&t.alarm());
    Rates r;Reading v;r.push(10,0,0,v);assert(v.rd==-1);
    r.push(410,400,800,v);assert(v.rd==1000&&v.wr==2000);
    v={};r.push(810,0,0,v);assert(v.rd==-1);
    v={};r.push(3010,5000,5000,v);assert(v.rd==-1);
    v={};r.push(3410,5000,5000,v);assert(v.rd==0&&v.wr==0);
    for(int mask=0;mask<8;mask++){
        Policy p;p.lockRule=mask&1;p.screenRule=mask&2;p.resume=mask&4;
        assert(p.change(true,true)==p.lockRule);assert(!p.change(true,true));
        assert(p.change(false,true)==p.screenRule);assert(!p.recover(true));
        p.change(true,false);assert(!p.recover(true));p.change(false,false);
        assert(!p.recover(false)&&p.recover(true)==p.resume);
        p.sleeping=true;assert(!p.recover(true));
    }
    std::cout<<"PASS: Windows versions, 8 layouts, sensor validity, PDH deltas, counter reset, 8 rule combinations\n";
}