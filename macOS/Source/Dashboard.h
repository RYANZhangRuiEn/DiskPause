#import "Control.h"
#define C(x) color(0x##x)
static NSColor *color(int rgb){return [NSColor colorWithSRGBRed:(rgb>>16)/255. green:((rgb>>8)&255)/255. blue:(rgb&255)/255. alpha:1];}
static void box(NSRect r,double radius,NSColor *c){
    [c setFill];[[NSBezierPath bezierPathWithRoundedRect:r xRadius:radius yRadius:radius] fill];
}
static void text(NSString *str,double x,double y,double size,CGFloat weight,NSColor *ink,BOOL digit){
    NSFont *font=digit?[NSFont monospacedDigitSystemFontOfSize:size weight:weight]:[NSFont systemFontOfSize:size weight:weight];
    [str drawAtPoint:NSMakePoint(x,y) withAttributes:@{NSFontAttributeName:font,NSForegroundColorAttributeName:ink}];
}
static void mark(double x,double y,double size){
    [NSGraphicsContext saveGraphicsState];
    NSAffineTransform *tr=[NSAffineTransform transform];[tr translateXBy:x yBy:y];[tr scaleBy:size/48];[tr concat];
    box(NSMakeRect(0,0,48,48),13,C(77E4C3));
    box(NSMakeRect(9,10,30,28),7,C(133238));
    box(NSMakeRect(16,16,5,12),1.7,C(83F4CC));box(NSMakeRect(26,16,5,12),1.7,C(83F4CC));
    box(NSMakeRect(15,32,18,1.8),1,C(77E4C3));
    [NSGraphicsContext restoreGraphicsState];
}
static NSString *rate(double n){
    if(n<0)return @"—";
    NSArray *u=@[@"B/s",@"KB/s",@"MB/s",@"GB/s"];
    int i=0;while(n>=1000 && i<3){n/=1000;i++;}
    return fmt(i?@"%.1f %@":@"%.0f %@",n,u[i]);
}
static NSString *const lockKey=@"pauseOnLock",*const displayKey=@"pauseOnDisplayOff",*const restoreKey=@"restoreOnReturn",*const autoKey=@"pausedByRule";
#define prefs NSUserDefaults.standardUserDefaults
@interface Dashboard:NSView {
@public
    NSSwitch *toggles[3];
    NSButton *primary,*access,*quit;
    Sample sample;
    BOOL attached,online,busy,live,expired;
    double rd,wr;
    NSString *note,*stamp;
    NSMutableArray<NSArray<NSNumber *> *> *history;
}
@end
@implementation Dashboard
-(BOOL)isFlipped{return YES;}
-(BOOL)isOpaque{return YES;}
-(NSButton *)addButton:(NSString *)name rect:(NSRect)frame action:(SEL)sel owner:(id)owner{
    NSButton *b=[NSButton buttonWithTitle:name target:owner action:sel];
    b.bordered=NO;b.frame=frame;b.font=[NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
    b.contentTintColor=C(D2DBE6);[self addSubview:b];return b;
}
-(instancetype)initWithOwner:(id)owner{
    if((self=[super initWithFrame:NSMakeRect(0,0,444,632)])){
        history=[NSMutableArray array];rd=wr=-1;
        for(int i=0;i<3;i++){
            NSSwitch *s=[NSSwitch new];s.controlSize=NSControlSizeSmall;
            s.frame=NSMakeRect(382,493+i*34,36,22);s.target=owner;s.action=@selector(settings:);
            s.state=[prefs boolForKey:@[lockKey,displayKey,restoreKey][i]];
            [s setAccessibilityLabel:@[@"锁屏时自动暂停",@"息屏时自动暂停",@"解锁或亮屏后自动恢复"][i]];
            [self addSubview:s];toggles[i]=s;
        }
        primary=[self addButton:@"暂停读写" rect:NSMakeRect(22,390,282,42) action:@selector(toggle:) owner:owner];
        primary.font=[NSFont systemFontOfSize:15 weight:NSFontWeightSemibold];primary.contentTintColor=C(092823);
        access=[self addButton:@"健康详情" rect:NSMakeRect(314,390,108,42) action:@selector(remind:) owner:owner];
        quit=[self addButton:@"退出盘休" rect:NSMakeRect(358,597,70,24) action:@selector(stop:) owner:owner];
        primary.toolTip=@"仅卸载 所选卷，设备保持连接。若文件被占用则取消。";
        access.toolTip=@"查看硬盘健康详情。卸载后从此入口恢复访问。";
    }return self;
}
-(void)drawRect:(NSRect)dirty{
    NSColor *white=C(F3F7FB),*muted=C(A5B4C7),*mint=C(77E4C3),*violet=C(B7A2FF),*gold=C(F6C784);
    NSColor *card=C(202B39),*line=C(354354);
    box(self.bounds,0,C(121A25));
    mark(22,42,42);
    text(@"P40",76,38,23,0.55,white,NO);
    text(@"WD_BLACK   /   APFS",77,68,11,0.24,muted,NO);
    NSColor *stateColor=attached?(online?mint:gold):muted;
    box(NSMakeRect(329,46,93,30),15,[stateColor colorWithAlphaComponent:.12]);
    box(NSMakeRect(343,58,7,7),3.5,stateColor);
    text(busy?@"处理中":!attached?@"未连接":online?@"已挂载":@"已卸载",359,52,13,0.3,stateColor,NO);
    box(NSMakeRect(22,103,194,117),15,card);box(NSMakeRect(228,103,194,117),15,card);
    text(@"内部温度",38,116,12,.25,muted,NO);text(@"健康状态",244,116,12,.25,muted,NO);
    BOOL good=live&&!expired&&sample.smart;
    BOOL warn=sample.alert||sample.err||sample.wear>=100;
    text(good?fmt(@"%.0f °C",sample.temp):@"—",37,135,32,.46,good?white:muted,YES);
    text(good?(warn?@"需关注":@"正常"):@"—",243,136,27,.44,good?(warn?gold:mint):muted,NO);
    NSString *sub=!attached?@"等待设备":expired?@"数据超时":live?@"传感器不可用":@"等待采样";
    text(good?fmt(@"已写入 %.2f TB",sample.tb):sub,38,188,12,.1,muted,YES);
    text(good?fmt(@"消耗 %.0f%%   ·   错误 %llu",sample.wear,sample.err):sub,244,188,12,.1,muted,YES);
    box(NSMakeRect(22,232,400,144),15,card);
    for(int i=0;i<2;i++){
        double x=38+i*206;
        box(NSMakeRect(x,252,8,8),4,i?violet:mint);
        text(i?@"写入":@"读取",x+14,246,12,.2,muted,NO);
        text(rate(expired?-1:(i?wr:rd)),x,265,21,.45,white,YES);
    }
    double peak=1;
    for(NSArray *pair in history)peak=fmax(peak,fmax([pair[0] doubleValue],[pair[1] doubleValue]));
    for(int j=0;j<3;j++)box(NSMakeRect(38,304+j*20,368,1),0,line);
    for(int k=1;k>=0;k--){
        NSBezierPath *path=[NSBezierPath bezierPath];path.lineWidth=1.8;path.lineJoinStyle=NSLineJoinStyleRound;
        int i=0;
        for(NSArray *pair in history){
            NSPoint p=NSMakePoint(406-(history.count-1-i)*368./75,344-[pair[k] doubleValue]/peak*40);
            if(i++)[path lineToPoint:p];else [path moveToPoint:p];
        }
        [(k?violet:mint) setStroke];[path stroke];
    }
    text(@"近 30 秒",38,351,10,.1,muted,NO);
    NSString *status=expired?@"采样已超时":stamp?:@"等待采样";
    text(status,205,350,11,.15,muted,YES);
    box(primary.frame,11,primary.enabled?mint:C(70877F));
    box(access.frame,11,C(2D3A4A));
    text(note?:@"",24,445,12,.12,busy?gold:muted,NO);
    box(NSMakeRect(22,477,400,1),0,line);
    for(int i=0;i<3;i++){
        text(@[@"锁屏时自动暂停读写",@"息屏时自动暂停读写",@"返回后恢复自动暂停的卷"][i],24,493+i*34,13,.18,white,NO);
    }
    box(NSMakeRect(22,590,400,1),0,line);
    text(@"盘休   1.2     /     仅控制所选卷 · 不强制卸载",24,603,11,.1,muted,NO);
}
@end


