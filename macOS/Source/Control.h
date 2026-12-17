#import "Core.h"
typedef void (^Done)(NSString *);
@interface Request:NSObject
@property(copy) Done done;
@property BOOL up;
@property(assign) DASessionRef session;
@property(assign) DADiskRef disk;
@end
@implementation Request
-(void)dealloc{
    if(_disk)CFRelease(_disk);
    if(_session){DASessionSetDispatchQueue(_session,NULL);CFRelease(_session);}
}
@end
static void finished(DADiskRef disk,DADissenterRef error,void *context){
    Request *r=(__bridge_transfer Request *)context;
    NSString *message=nil;
    if(error){
        DAReturn status=DADissenterGetStatus(error);
        
        if(status==kDAReturnBusy || status==0xc010)message=@"卷正在使用，未暂停。请先关闭占用它的文件或终端。";
        else message=fmt(@"%@未完成 · 系统返回 0x%08x",r.up?@"恢复":@"暂停",status);
    }
    io_object_t v=volume();
    if(!message && (!v || mounted(v)!=r.up))message=@"系统状态尚未确认，请检查连接和挂载状态。";
    if(v)IOObjectRelease(v);
    r.done(message);
}
static void change(BOOL up,Done done){
    io_object_t v=volume();
    if(!v){done(@"目标设备已断开，未执行操作。");return;}
    Request *r=[Request new];r.up=up;r.done=done;
    r.session=DASessionCreate(NULL);
    if(r.session)r.disk=DADiskCreateFromIOMedia(NULL,r.session,v);
    if(r.disk){
        io_object_t matched=DADiskCopyIOMedia(r.disk);
        BOOL same=matched && IOObjectIsEqualTo(v,matched) && eligible(matched);
        if(matched)IOObjectRelease(matched);
        if(same && mounted(v)!=up){
            IOObjectRelease(v);
            DASessionSetDispatchQueue(r.session,dispatch_get_main_queue());
            void *context=(__bridge_retained void *)r;
            if(up)DADiskMount(r.disk,NULL,kDADiskMountOptionDefault,finished,context);
            else DADiskUnmount(r.disk,kDADiskUnmountOptionDefault,finished,context);
            return;
        }
    }
    IOObjectRelease(v);
    done(@"设备或挂载状态已变化，操作已取消。");
}
