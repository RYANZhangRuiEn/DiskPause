#import <Cocoa/Cocoa.h>
#import <DiskArbitration/DiskArbitration.h>
#import <IOKit/IOKitLib.h>
#import <IOKit/storage/nvme/NVMeSMARTLibExternal.h>
#import <QuartzCore/QuartzCore.h>
#include <sys/mount.h>
#include <stdatomic.h>
#include <unistd.h>
#include <math.h>
#define fmt(...) [NSString stringWithFormat:__VA_ARGS__]

static double now(void){return CACurrentMediaTime();}
static id prop(io_object_t o,NSString *key){
    return CFBridgingRelease(IORegistryEntryCreateCFProperty(o,(__bridge CFStringRef)key,NULL,0));
}
static io_object_t ancestor(io_object_t o,const char *className){
    IOObjectRetain(o);
    while(o && !IOObjectConformsTo(o,className)){
        io_object_t p=0;
        IORegistryEntryGetParentEntry(o,kIOServicePlane,&p);
        IOObjectRelease(o); o=p;
    }
    return o;
}
static BOOL supported(io_object_t v){
    io_object_t dev=ancestor(v,"IOBlockStorageDevice");
    if(!dev)return NO;
    NSDictionary *d=prop(dev,@"Device Characteristics");
    IOObjectRelease(dev);
    return [d[@"Vendor Name"] isEqual:@"WD"] && [d[@"Product Name"] isEqual:@"P40 Game Drive"];

}
static BOOL eligible(io_object_t v){
    NSString *uuid=[NSUserDefaults.standardUserDefaults stringForKey:@"SelectedVolume"];
    return v && uuid.length && [prop(v,@"UUID") isEqual:uuid] && supported(v);
}
static NSDictionary *choices(void){
    NSMutableDictionary *items=[NSMutableDictionary dictionary];
    int count=getfsstat(NULL,0,MNT_NOWAIT);
    if(count<1)return items;
    struct statfs *fs=calloc(count+8,sizeof *fs);
    if(!fs)return items;
    int n=getfsstat(fs,(count+8)*sizeof *fs,MNT_NOWAIT);
    io_iterator_t it=0;
    if(!IOServiceGetMatchingServices(0,IOServiceMatching("AppleAPFSVolume"),&it)){
        io_object_t v;
        while((v=IOIteratorNext(it))){
            if(supported(v)){
                NSString *bsd=prop(v,@"BSD Name"),*uid=prop(v,@"UUID");
                if(bsd.length&&uid.length)for(int i=0;i<n;i++){
                    NSString *path=[NSString stringWithUTF8String:fs[i].f_mntonname];
                    if(!(fs[i].f_flags & MNT_DONTBROWSE)&&[path.stringByDeletingLastPathComponent isEqual:@"/Volumes"]&&!strcmp(fs[i].f_mntfromname,fmt(@"/dev/%@",bsd).UTF8String))
                        items[uid]=fmt(@"%@  ·  %@",path.lastPathComponent,bsd);
                }
            }
            IOObjectRelease(v);
        }
        IOObjectRelease(it);
    }
    free(fs);return items;
}
static io_object_t volume(void){
    io_iterator_t it=0;
    if(IOServiceGetMatchingServices(0,IOServiceMatching("AppleAPFSVolume"),&it))return 0;
    io_object_t v;
    while((v=IOIteratorNext(it)) && !eligible(v)) IOObjectRelease(v);
    IOObjectRelease(it); return v;
}
static BOOL mounted(io_object_t v){
    if(!v)return NO;
    NSString *name=prop(v,@"BSD Name"); if(!name)return NO;
    NSString *path=fmt(@"/dev/%@",name);
    int total=getfsstat(NULL,0,MNT_NOWAIT);
    if(total<=0)return NO;
    struct statfs *fs=calloc(total+8,sizeof *fs);
    if(!fs)return NO;
    int n=getfsstat(fs,(total+8)*sizeof *fs,MNT_NOWAIT);
    BOOL found=NO;
    for(int i=0;i<n;i++) if(!strcmp(path.UTF8String,fs[i].f_mntfromname)){found=YES;break;}
    free(fs);return found;
}
typedef struct {
    double t,delay;
    uint64_t read,write,err;
    double temp,wear,spare,tb;
    int alert;
    BOOL counters,smart;
    unsigned code;
} Sample;
@interface Meter:NSObject {
    io_object_t device,driver,vol;
    IONVMeSMARTInterface **smart;
    IOCFPlugInInterface **plugin;
    NVMeSMARTData *buffer;
}
-(BOOL)connect;
-(Sample)sample;
@end
@implementation Meter
-(BOOL)connect{
    vol=volume(); if(!vol)return NO;
    driver=ancestor(vol,"IOBlockStorageDriver");
    device=ancestor(vol,"IOBlockStorageDevice");
    if(device && !IOCreatePlugInInterfaceForService(device,kIONVMeSMARTUserClientTypeID,kIOCFPlugInInterfaceID,&plugin,&(SInt32){0}) && plugin){
        (*plugin)->QueryInterface(plugin,CFUUIDGetUUIDBytes(kIONVMeSMARTInterfaceID),(LPVOID *)&smart);
    }
    size_t size=getpagesize();
    if(posix_memalign((void **)&buffer,size,size))buffer=NULL;
    return driver!=0;
}
-(Sample)sample{
    Sample s={.t=now()};
    NSDictionary *stats=driver?prop(driver,@"Statistics"):nil;
    s.counters=stats[@"Bytes (Read)"] && stats[@"Bytes (Write)"];
    s.read=[stats[@"Bytes (Read)"] unsignedLongLongValue];
    s.write=[stats[@"Bytes (Write)"] unsignedLongLongValue];
    s.err=[stats[@"Errors (Read)"] unsignedLongLongValue]+[stats[@"Errors (Write)"] unsignedLongLongValue];
    s.code=kIOReturnUnsupported;
    if(smart && buffer){
        memset(buffer,0,sizeof *buffer);
        s.code=(*smart)->SMARTReadData(smart,buffer);
        if(!s.code && buffer->TEMPERATURE>=223 && buffer->TEMPERATURE<500){
            s.smart=YES;
            s.temp=buffer->TEMPERATURE-273.15;
            s.wear=buffer->PERCENTAGE_USED;
            s.spare=buffer->AVAILABLE_SPARE;
            s.alert=buffer->CRITICAL_WARNING;
            s.err+=buffer->MEDIA_ERRORS[0];
            s.tb=buffer->DATA_UNITS_WRITTEN[0]*0.000000512;
        }
    }
    s.delay=now()-s.t;
    return s;
}
-(void)dealloc{
    if(smart)(*smart)->Release(smart);
    if(plugin)IODestroyPlugInInterface(plugin);
    if(driver)IOObjectRelease(driver);
    if(device)IOObjectRelease(device);
    if(vol)IOObjectRelease(vol);
    free(buffer);
}
@end
