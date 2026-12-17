#import "Dashboard.h"
// The status bar and dashboard share the same physical disk sample.
static NSString *const barKey=@"liveBar";
static NSString *smallRate(double value){
    if(value<0)return @"—";
    int unit=0;
    while(value>=999.5&&unit<3){value/=1000;unit++;}
    return fmt(unit&&value<99.95?@"%.1f %@":@"%.0f %@",value,@[@"B/s",@"KB/s",@"MB/s",@"GB/s"][unit]);
}
static NSImage *badge(NSString *symbol,NSString *temperature,NSString *read,NSString *write){
    BOOL full=temperature!=nil;
    NSImage *img=[[NSImage alloc]initWithSize:NSMakeSize(full?128:18,22)];
    [img lockFocusFlipped:YES];
    NSImage *icon=[NSImage imageWithSystemSymbolName:symbol accessibilityDescription:nil];
    if(!icon)icon=[NSImage imageWithSystemSymbolName:@"externaldrive" accessibilityDescription:nil];
    [icon drawInRect:NSMakeRect(0,2.5,17,17) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
    if(full){
        NSMutableParagraphStyle *right=[NSMutableParagraphStyle new];right.alignment=NSTextAlignmentRight;
        [temperature drawInRect:NSMakeRect(19,2.5,41,19) withAttributes:@{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightSemibold],NSForegroundColorAttributeName:NSColor.blackColor}];
        box(NSMakeRect(58,3,1,16),.5,[NSColor.blackColor colorWithAlphaComponent:.35]);
        for(int k=0;k<2;k++){
            CGFloat y=k?10.1:-.4;
            text(k?@"写":@"读",63,y,9,.35,NSColor.blackColor,NO);
            [(k?write:read) drawInRect:NSMakeRect(73,y,55,13) withAttributes:@{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:9.5 weight:NSFontWeightMedium],NSForegroundColorAttributeName:NSColor.blackColor,NSParagraphStyleAttributeName:right}];
        }
    }
    [img unlockFocus];img.template=YES;return img;
}
@interface App:NSObject<NSApplicationDelegate,NSWindowDelegate,NSMenuDelegate>{
    NSMenuItem *picker,*header,*status,*speeds,*openMenu,*actionMenu,*detailMenu,*liveMenu,*quitMenu;
    NSMutableArray<NSMenuItem *> *rules;
    NSString *badgeKey;
    Dashboard *view;
    NSWindow *window;
    NSStatusItem *item;
    NSTimer *timer;
    dispatch_queue_t queue;
    Meter *meter;
    NSUInteger epoch;
    BOOL locked,dark,asleep,inFlight,active,automatic,working,initial;
    double last,started;
    NSDateFormatter *clock;
    NSString *feedback;
    uint64_t identity;
}
@end
@implementation App
-(void)pick:(id)sender{
    if(working)return;
    [self check];
    if(view->attached&&!view->online){NSBeep();return;}
    NSDictionary *all=choices();
    NSAlert *a=[NSAlert new];a.messageText=@"选择 P40 上的 APFS 数据卷";
    a.informativeText=all.count?@"切换目标后，自动暂停开关将关闭。":@"未找到已挂载的 P40 数据卷。请先在访达确认设备和格式。";
    if(!all.count){[a runModal];return;}
    NSPopUpButton *b=[[NSPopUpButton alloc]initWithFrame:NSMakeRect(0,0,290,30) pullsDown:NO];
    for(NSString *uid in all){[b addItemWithTitle:all[uid]];b.lastItem.representedObject=uid;}
    a.accessoryView=b;[a addButtonWithTitle:@"选定"];[a addButtonWithTitle:@"取消"];
    if([a runModal]!=NSAlertFirstButtonReturn||working)return;
    NSString *uid=b.selectedItem.representedObject;
    if(![choices()[uid] isEqual:all[uid]]){NSBeep();return;}
    [self halt];automatic=NO;
    [prefs setBool:NO forKey:autoKey];
    [prefs setObject:uid forKey:@"SelectedVolume"];
    [prefs setObject:all[uid] forKey:@"SelectedLabel"];
    view->toggles[0].state=view->toggles[1].state=NSControlStateValueOff;
    [prefs setBool:NO forKey:lockKey];[prefs setBool:NO forKey:displayKey];
    [self check];[self render];[self show:nil];
}
-(void)setupBar{
    NSMenu *m=[[NSMenu alloc]initWithTitle:@"盘休"];m.autoenablesItems=NO;
    NSMenuItem *(^row)(NSString *,SEL)=^NSMenuItem *(NSString *name,SEL action){
        NSMenuItem *s=[m addItemWithTitle:name action:action keyEquivalent:@""];
        s.target=action?self:nil;s.enabled=action!=NULL;return s;
    };
    header=row(@"所选卷  ·  WD_BLACK P40",NULL);
    status=row(@"正在连接…",NULL);
    speeds=row(@"正在采样…",NULL);
    [m addItem:NSMenuItem.separatorItem];
    picker=row(@"选择 P40 数据卷…",@selector(pick:));
    openMenu=row(@"打开监控面板",@selector(show:));
    openMenu.image=[NSImage imageWithSystemSymbolName:@"chart.xyaxis.line" accessibilityDescription:nil];
    actionMenu=row(@"暂停读写",@selector(toggle:));
    detailMenu=row(@"健康详情",@selector(details:));
    detailMenu.image=[NSImage imageWithSystemSymbolName:@"heart.text.square" accessibilityDescription:nil];
    [m addItem:NSMenuItem.separatorItem];
    rules=[NSMutableArray array];
    for(NSString *name in @[@"锁屏时自动暂停",@"息屏时自动暂停",@"返回后恢复自动暂停的卷"]){
        NSMenuItem *s=row(name,@selector(rule:));s.tag=rules.count;[rules addObject:s];
    }
    [m addItem:NSMenuItem.separatorItem];
    liveMenu=row(@"菜单栏实时监控",@selector(live:));
    liveMenu.toolTip=@"关闭后只保留图标，收起面板后停止轮询。";
    quitMenu=row(@"退出盘休",@selector(stop:));
    m.delegate=self;item.menu=m;
}
-(void)menuWillOpen:(NSMenu *)menu{[self check];[self bar];}
-(void)rule:(NSMenuItem *)sender{
    NSSwitch *s=view->toggles[sender.tag];
    s.state=!s.state;[self settings:s];
}
-(void)details:(id)sender{
    [self show:nil];if(!window.attachedSheet)[self remind:nil];
}
-(void)live:(id)sender{
    [prefs setBool:![prefs boolForKey:barKey] forKey:barKey];
    [self sync];[self bar];
}
-(void)bar{
    Dashboard *d=view;if(!d||!item.menu)return;
    BOOL full=[prefs boolForKey:barKey],ok=d->attached,up=d->online;
    BOOL has=d->live&&!d->expired&&d->sample.smart;
    BOOL alert=has&&(d->sample.alert||d->sample.err||d->sample.wear>=100);
    NSString *health=!has?@"健康未知":alert?@"需关注":@"健康正常";
    NSString *state=working?@"处理中":!ok?@"未连接":up?@"已挂载":@"已暂停";
    NSString *symbol=working?@"hourglass":!ok?@"externaldrive.badge.questionmark":!up?@"pause.circle.fill":alert?@"exclamationmark.triangle.fill":!full||!has?@"externaldrive":@"checkmark.circle.fill";
    NSString *t=has?fmt(@"%.0f°",d->sample.temp):@"—";
    NSString *r=smallRate(d->expired?-1:d->rd),*w=smallRate(d->expired?-1:d->wr);
    NSString *key=fmt(@"%@/%d/%@/%@/%@",symbol,full,t,r,w);
    if(![key isEqual:badgeKey]){
        badgeKey=key;
        item.button.image=badge(symbol,full&&ok?t:nil,r,w);
    }
    picker.enabled=!working&&(!ok||up);header.title=fmt(@"%@ · %@",[prefs stringForKey:@"SelectedLabel"]?:@"WD_BLACK P40",state);
    status.title=feedback?:(!ok?@"请连接硬盘":d->expired?@"采样超时":!active?@"实时监控已停止":has?fmt(@"%@C    %@    寿命消耗 %.0f%%",t,health,d->sample.wear):d->live?@"SMART 暂不可用":@"正在采样…");
    speeds.title=fmt(@"读取 %@     写入 %@",r,w);
    NSString *summary=fmt(@"%@\n%@\n%@",header.title,status.title,speeds.title);
    if(![summary isEqual:item.button.toolTip]){
        item.button.toolTip=summary;[item.button setAccessibilityLabel:summary];
    }
    actionMenu.title=up?@"暂停读写":@"恢复读写";
    if(!actionMenu.image || actionMenu.tag!=(NSInteger)up){actionMenu.tag=up;actionMenu.image=[NSImage imageWithSystemSymbolName:up?@"pause.circle":@"play.circle" accessibilityDescription:nil];}
    actionMenu.enabled=ok&&!working;
    detailMenu.title=up?@"健康详情":@"访问 所选卷…";detailMenu.enabled=ok&&!working;
    quitMenu.enabled=!working;
    for(int i=0;i<3;i++)rules[i].state=d->toggles[i].state;
    liveMenu.state=full;
}
-(void)applicationDidFinishLaunching:(NSNotification *)notification{
    queue=dispatch_queue_create("local.panxiu.sensor",DISPATCH_QUEUE_SERIAL);
    clock=[NSDateFormatter new];clock.dateFormat=@"HH:mm:ss";
    automatic=[prefs boolForKey:autoKey];
    item=[NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
    item.button.image=[NSImage imageWithSystemSymbolName:@"externaldrive" accessibilityDescription:@"盘休"];
    [prefs registerDefaults:@{barKey:@YES}];[self setupBar];
    window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,444,632) styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskFullSizeContentView backing:NSBackingStoreBuffered defer:NO];
    window.releasedWhenClosed=NO;window.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    window.titlebarAppearsTransparent=YES;window.titleVisibility=NSWindowTitleHidden;window.title=@"盘休 · 所选卷";
    window.backgroundColor=C(121A25);window.movableByWindowBackground=YES;
    view=[[Dashboard alloc] initWithOwner:self];window.contentView=view;window.delegate=self;[window center];
    NSNotificationCenter *space=NSWorkspace.sharedWorkspace.notificationCenter;
    for(NSString *n in @[NSWorkspaceScreensDidSleepNotification,NSWorkspaceScreensDidWakeNotification,NSWorkspaceWillSleepNotification,NSWorkspaceDidWakeNotification,NSWorkspaceSessionDidResignActiveNotification,NSWorkspaceSessionDidBecomeActiveNotification])
        [space addObserver:self selector:@selector(event:) name:n object:nil];
    for(NSString *n in @[@"com.apple.screenIsLocked",@"com.apple.screenIsUnlocked"])
        [NSDistributedNotificationCenter.defaultCenter addObserver:self selector:@selector(event:) name:n object:nil suspensionBehavior:NSNotificationSuspensionBehaviorDeliverImmediately];
    for(NSString *n in @[NSApplicationProtectedDataWillBecomeUnavailableNotification,NSApplicationProtectedDataDidBecomeAvailableNotification])
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(event:) name:n object:nil];
    locked=!NSApp.protectedDataAvailable;
    if(!locked&&![prefs stringForKey:@"SelectedVolume"])[self pick:nil];
    [self sync];[self bar];

}

-(void)show:(id)sender{
    [NSApp activateIgnoringOtherApps:YES];[window makeKeyAndOrderFront:nil];view.needsDisplay=YES;
    [self sync];
    if(sender && view->attached && !view->online && !working && !window.attachedSheet)[self remind:nil];
}
-(BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)flag{
    [self show:nil];if(view->attached&&!view->online&&!working&&!window.attachedSheet)[self remind:nil];return NO;
}
-(void)windowWillClose:(NSNotification *)n{if(![prefs boolForKey:barKey])[self halt];}
-(void)windowDidMiniaturize:(NSNotification *)n{[self sync];}
-(void)windowDidDeminiaturize:(NSNotification *)n{[self sync];}
-(void)stop:(id)sender{if(!working)[NSApp terminate:nil];}
-(NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)app{return working?NSTerminateCancel:NSTerminateNow;}
-(void)clear{
    epoch++;
    view->live=NO;view->expired=NO;view->stamp=nil;view->rd=view->wr=-1;
    [view->history removeAllObjects];last=0;
    dispatch_async(queue,^{self->meter=nil;});
}
-(void)halt{
    [timer invalidate];timer=nil;active=NO;[self clear];[self bar];
}
-(void)render{
    BOOL on=view->online,ok=view->attached;
    view->busy=working;
    view->primary.enabled=ok&&!working;
    view->primary.title=working?@"等待系统确认…":!ok?@"等待连接":on?@"暂停读写":@"恢复读写";
    view->access.title=on?@"健康详情":@"访问 所选卷";
    view->access.enabled=ok&&!working;view->quit.enabled=!working;
    view->note=feedback?:(!ok?@"请从菜单栏选择已挂载的 P40 数据卷。":!on?@"已卸载，设备保持连接。点「恢复读写」重新挂载。":@"暂停时仅卸载数据卷，文件被占用时将取消操作。");
    [self bar];
    view.needsDisplay=YES;
}
-(void)check{
    io_object_t v=volume();uint64_t uid=0;
    if(v)IORegistryEntryGetRegistryEntryID(v,&uid);
    BOOL up=mounted(v);
    if(v)IOObjectRelease(v);
    if(uid!=identity || up!=view->online){
        identity=uid;view->attached=uid!=0;view->online=up;
        if(!working){feedback=nil;if(up||!uid){automatic=NO;[prefs setBool:NO forKey:autoKey];}}
        [self clear];[self render];
    }else if(!initial)[self render];
    initial=YES;
}
-(void)sync{
    if(working||locked||dark||asleep||(![prefs boolForKey:barKey]&&(!window.visible||window.miniaturized))){[self halt];return;}
    if(active)return;
    active=YES;
    timer=[NSTimer timerWithTimeInterval:.4 target:self selector:@selector(tick) userInfo:nil repeats:YES];
    timer.tolerance=.005;
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
    [self tick];
}
-(void)tick{
    [self check];
    if(!view->attached||working)return;
    if(inFlight){
        if(now()-started>.5){view->expired=YES;view.needsDisplay=YES;[self bar];}return;
    }
    started=now(); inFlight=YES;
    NSUInteger token=epoch;
    dispatch_async(queue,^{
        if(!self->meter){
            self->meter=[Meter new];
            if(![self->meter connect])self->meter=nil;
        }
        Sample s=self->meter?[self->meter sample]:(Sample){0};
        if(!s.smart||!s.counters)self->meter=nil;
        dispatch_async(dispatch_get_main_queue(),^{
            self->inFlight=NO;
            if(token==self->epoch&&self->active)[self accept:s];
        });
    });
}
-(void)accept:(Sample)s{
    Dashboard *d=view;
    double elapsed=now()-started;
    d->expired=elapsed>.5||!s.t;
    double dt=s.t-last;
    Sample prev=d->sample;
    if(!d->expired && last && dt>0 && dt<1.2 && prev.counters && s.counters && s.read>=prev.read&&s.write>=prev.write){
        d->rd=(s.read-prev.read)/dt;d->wr=(s.write-prev.write)/dt;
        [d->history addObject:@[@(d->rd),@(d->wr)]];
        if(d->history.count>76)[d->history removeObjectAtIndex:0];
    }else{d->rd=d->wr=-1;[d->history removeAllObjects];}
    d->live=YES;d->sample=s;last=d->expired?0:s.t;
    d->stamp=fmt(@"%@  ·  %@  ·  %.0f ms",s.counters?@"实时采样":@"计数不可用",[clock stringFromDate:NSDate.date],elapsed*1000);
    [self bar];
    if(window.visible&&!window.miniaturized)d.needsDisplay=YES;


}
-(void)settings:(NSSwitch *)s{
    for(int i=0;i<3;i++)if(s==view->toggles[i])[prefs setBool:s.state==NSControlStateValueOn forKey:@[lockKey,displayKey,restoreKey][i]];
    feedback=nil;[self render];
}
-(void)performMount:(BOOL)up byRule:(BOOL)rule{
    if(working)return;
    [self check];
    if(!view->attached||up==view->online)return;
    working=YES;feedback=nil;[self halt];[self render];
    change(up,^(NSString *err){
        [self check];
        self->working=NO;
        self->feedback=err;
        if(!err){
            self->automatic=!up&&rule;
            [prefs setBool:self->automatic forKey:autoKey];
        }
        [self render];[self sync];
        if(err && !rule)[self show:nil];
        if(!err && !up && rule)[self restoreIfNeeded];
    });
}
-(void)toggle:(id)sender{
    BOOL wasUp=view->online;
    [self performMount:!wasUp byRule:NO];
}
-(void)remind:(id)sender{
    [self check];if(!view->attached||working)return;
    NSAlert *a=[NSAlert new];
    BOOL wasUp=view->online;
    a.messageText=wasUp?@"P40  健康详情":@"所选卷 已暂停读写";
    Sample s=view->sample;
    a.informativeText=wasUp?(view->live&&!view->expired&&s.smart?
        fmt(@"本次采样   %@\n\n综合温度   %.0f °C\n寿命消耗估计   %.0f%%\n可用备用空间   %.0f%%\n累计主机写入   %.3f TB\n介质及系统读写错误   %llu\n关键警告   0x%02x\n\n温度按整度上报，寿命以整数百分比显示。",view->stamp,s.temp,s.wear,s.spare,s.tb,s.err,s.alert):
        @"暂时没有可用的 SMART 数据，请稍后再试。"):@"此卷当前不可访问。恢复后会重新出现在访达中。";
    [a addButtonWithTitle:wasUp?@"知道了":@"保持暂停"];
    if(!wasUp)[a addButtonWithTitle:@"恢复读写"];
    [a beginSheetModalForWindow:window completionHandler:^(NSModalResponse r){
        if(r==NSAlertSecondButtonReturn && !self->locked&&!self->dark)[self performMount:YES byRule:NO];
    }];
}
-(void)restoreIfNeeded{
    if(!working && automatic && !locked&&!dark&&!asleep && NSApp.protectedDataAvailable && [prefs boolForKey:restoreKey])
        [self performMount:YES byRule:YES];
}
-(void)event:(NSNotification *)n{
    if(!NSThread.isMainThread){dispatch_async(dispatch_get_main_queue(),^{[self event:n];});return;}
    NSString *name=n.name;BOOL trigger=NO;
    if([name isEqual:NSWorkspaceScreensDidSleepNotification]){
        trigger=!dark&&[prefs boolForKey:displayKey];dark=YES;
    }else if([name isEqual:NSWorkspaceScreensDidWakeNotification])dark=NO;
    else if([name isEqual:NSWorkspaceWillSleepNotification])asleep=YES;
    else if([name isEqual:NSWorkspaceDidWakeNotification])asleep=NO;
    else if([name isEqual:@"com.apple.screenIsLocked"] || [name isEqual:NSWorkspaceSessionDidResignActiveNotification] || [name isEqual:NSApplicationProtectedDataWillBecomeUnavailableNotification]){
        trigger=!locked&&[prefs boolForKey:lockKey];locked=YES;
    }else if([name isEqual:@"com.apple.screenIsUnlocked"]||[name isEqual:NSWorkspaceSessionDidBecomeActiveNotification]||[name isEqual:NSApplicationProtectedDataDidBecomeAvailableNotification])locked=NO;
    [self sync];
    if(trigger)[self performMount:NO byRule:YES];
    else [self restoreIfNeeded];
}
@end
int main(int argc,const char *argv[]){@autoreleasepool{
    [NSApplication sharedApplication];
    [prefs registerDefaults:@{restoreKey:@YES,lockKey:@NO,displayKey:@NO}];
    App *app=[App new];NSApp.delegate=app;[NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    [NSApp run];(void)app;
}return 0;}
