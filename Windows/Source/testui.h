static int uiTest(){
    printf("build=%lu, ui=%d, DPI=%d\n",build,win11?11:10,dpi);
    if(!panel||!strip||!IsWindow(panel)||!IsWindow(strip))return 3;
    priv=true;
    Device fake;fake.disk=42;fake.name=L"WD_BLACK P40";fake.guid=L"mock";fake.letter=L"E:";
    chosen=fake;meter.temp=46;meter.warning=0;meter.wear=1;meter.rd=12340000;meter.wr=246000;meter.ms=12;meter.units=18000000;
    validReading=true;policy.resume=true;
    for(int i=0;i<76;i++)points.emplace_back(i%17*100+i%3*20,i%9*110);
    updateBar(true);printf("tray=%d\n",haveTray);
    int width=W,height=H+SH+10;HDC screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);
    BITMAPINFO bi{};bi.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};
    void *bits=nullptr;auto bitmap=CreateDIBSection(screen,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
    auto old=SelectObject(dc,bitmap);
    Art a{dc,96};a.draw(false);SetViewportOrgEx(dc,0,H+10,nullptr);a.draw(true);
    GdiFlush();
    auto f=fopen("render.bmp","wb");if(!f)return 5;
    DWORD sz=width*height*4;BITMAPFILEHEADER bfh{0x4d42,54+sz,0,0,54};
    fwrite(&bfh,sizeof bfh,1,f);fwrite(&bi.bmiHeader,40,1,f);fwrite(bits,1,sz,f);fclose(f);
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);ReleaseDC(nullptr,screen);
    Shell_NotifyIconW(NIM_DELETE,&tray);puts("PASS: native windows, tray path, dashboard and strip");return 0;
}