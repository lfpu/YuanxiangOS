#include "../sdk/include/yuanxiangos/system_brand.h"
#include "graphics/yuanxiang_theme.h"
#include "graphics/yuanxiang_wallpapers.h"
#include "graphics/wallpaper_sampling.h"
#include "graphics/wallpaper_frame_cache.h"
#if defined(__x86_64__)
#include "runtime/system_runtime.h"
#include "platform/clock_source.h"
#endif
#if defined(__x86_64__)
#include "net/ipv4.h"
#if defined(YUANXIANGOS_USE_LWIP)
#include "net/lwip_port/adapter.h"
#if defined(YUANXIANGOS_LWIP_USER_PROBE)
#include "net/lwip_port/probe_runner.h"
#endif
#endif
#endif
#include "arch/x86/interrupt_state.h"
// YuanxiangOS Pacific: indexed-colour desktop and window manager.
#include "gui.h"
#include "port.h"
#include "graphics/graphics_backend.h"
#include "graphics/pci.h"
#include "graphics/virtio_gpu.h"
#include "graphics/vbe_flip.h"
#include "graphics/window_cache.h"
#include "process/process.h"
#include "platform/clock.h"
#include "process/user_application.h"
#include "vga.h"
#include "mouse.h"
#include "keyboard.h"
#include "fs.h"
#include "apps/pacific_builtin.h"
#include "apps/file_open_policy.h"
#include "apps/file_display_policy.h"
#include "window/window_manager.h"
#include "services/system_services.h"

namespace {
static constexpr uint8_t NAVY=56, BLUE_DARK=57, TEAL=58, SURFACE=59, MUTED=60, TEXT=61, SUBTEXT=62, BORDER=63, STRONG=64, ACCENT=65, HOVER=66, PRESSED=67, SOFT=68, SUCCESS=69, WARNING=70, DANGER=71, DISABLED=72, DISABLED_TEXT=73, SHADOW=74, BAR=75, ACTIVE=76, FOCUS=77, SEPARATOR=78, GOLD=79;
static bool inkNight=false;
static const YuanxiangOS::BrandAssets::Theme& theme(){
    return inkNight?YuanxiangOS::BrandAssets::InkNightTheme:YuanxiangOS::BrandAssets::RicePaperTheme;
}
static constexpr uint8_t WHITE=15;
struct Rect { int x,y,w,h; };
enum State { Closed, Normal, Minimized, Maximized };
struct Window { Rect r; State state; const char* title; };
static Window windows[YuanxiangOS::ApplicationManager::RegistryCapacity];
// Z order is owned exclusively by WindowManager.
static int focused=-1, mx=0, my=0;
static bool left=false, right=false, dirty=true;
static bool startOpen=false, aboutOpen=false;
static int context=0, contextApp=-1;
static Rect contextRect;
static int drag=-1, dragX=0, dragY=0;
static int selectedDesktop=-1;
static const FS::Entry* path[8];
static const FS::Entry* entries[32];
static const FS::Entry* opened=nullptr;
static int depth=0, count=0, selected=-1, scroll=0;
static const char* status="Ready";
static int pressedId=0, pressedApp=-1;
static Rect pressedRect;
static int W(){return VGA::width();}
static int H(){return VGA::height();}
static int minv(int a,int b){return a<b?a:b;}
static int maxv(int a,int b){return a>b?a:b;}
static int clamp(int v,int lo,int hi){return maxv(lo,minv(v,hi));}
static int len(const char* s){int n=0;while(s[n])++n;return n;}
static int barHeight(){return H()<300?54:92;}
static int topHeight(){return H()<300?22:28;}
static int workH(){return H()-barHeight();}
static bool compact(){return H()<300 || W()<400;}
static int titleH(){return compact()?24:44;}
static bool hit(Rect r){return r.w>0 && r.h>0 && mx>=r.x && my>=r.y && mx<r.x+r.w && my<r.y+r.h;}
static void fill(Rect r,uint8_t c){if(r.w>0&&r.h>0)VGA::fill_rect(r.x,r.y,r.w,r.h,c);}
static void border(Rect r,uint8_t c){if(r.w>0&&r.h>0)VGA::draw_rect(r.x,r.y,r.w,r.h,c);}
static void rounded(Rect r,int radius,uint8_t c){if(r.w>0&&r.h>0)VGA::fill_rounded_rect(r.x,r.y,r.w,r.h,radius,c);}
static void label(int x,int y,int width,const char* s,uint8_t color,bool mono=false){
    if(!s||width<=0)return;
    const int total=VGA::ui_text_width(s,mono);
    const bool truncated=total>width;
    const int dots=VGA::ui_text_width("...",mono);
    const int limit=truncated&&width>=dots?width-dots:width;
    const int height=VGA::ui_font_height(mono);
    const int top=y-(height-8)/2;
    int used=0;
    for(unsigned i=0;i<1024&&s[i];++i){
        const int advance=VGA::ui_char_width(s[i],mono);
        if(used+advance>limit)break;
        VGA::draw_ui_char(x+used,top,s[i],color,mono,width-used,height);
        used+=advance;
    }
    if(truncated&&width>=dots){
        for(int i=0;i<3;++i){
            VGA::draw_ui_char(x+used,top,'.',color,mono,width-used,height);
            used+=VGA::ui_char_width('.',mono);
        }
    }
}
static void number(uint32_t v,char* out){char rev[11];int n=0;do{rev[n++]=char('0'+v%10);v/=10;}while(v);int i=0;while(n)out[i++]=rev[--n];out[i]=0;}
using AM=YuanxiangOS::ApplicationManager;
using WM=YuanxiangOS::WindowManager;
static const YuanxiangOS::ApplicationDescriptor* descriptor(int id){return id>=0?AM::descriptor_at(static_cast<uint32_t>(id)):nullptr;}
static int appCount(){return static_cast<int>(AM::registered_count());}
static int indexForApp(YuanxiangOS::AppId app){for(int i=0;i<appCount();++i){const auto* d=descriptor(i);if(d&&d->id==app)return i;}return -1;}
static YuanxiangOS::AppInstanceHandle instanceHandle(int id){const auto* d=descriptor(id);return d?AM::find_instance(d->id):0;}
static YuanxiangOS::WindowHandle windowHandle(int id){YuanxiangOS::ApplicationContext c={};return AM::query_context(instanceHandle(id),&c)==YuanxiangOS::Result::Ok?c.window:0;}
static int viewId(YuanxiangOS::WindowHandle h){YuanxiangOS::WindowInfo q={};YuanxiangOS::ApplicationContext c={};if(!h||WM::query(h,&q)!=YuanxiangOS::Result::Ok||AM::query_context(q.owner,&c)!=YuanxiangOS::Result::Ok)return -1;return indexForApp(c.app_id);}
// Presentation snapshots only; WindowManager owns geometry and state.
static void syncWindows(){
    for(int i=0;i<appCount();++i){auto h=windowHandle(i);YuanxiangOS::WindowInfo q={};auto& w=windows[i];
        if(WM::query(h,&q)!=YuanxiangOS::Result::Ok){w={{0,0,0,0},Closed,descriptor(i)->window_title};continue;}
        w.r={q.frame.x,q.frame.y,q.frame.width,q.frame.height};w.title=WM::title(h);
        w.state=q.state==YuanxiangOS::WindowState::Normal?Normal:q.state==YuanxiangOS::WindowState::Maximized?Maximized:q.state==YuanxiangOS::WindowState::Minimized?Minimized:Closed;
    }
    focused=viewId(WM::focused());aboutOpen=WM::modal()!=0;dirty=true;
}
static bool visible(int id){return WM::visible(windowHandle(id));}
static int topAt(){return viewId(WM::hit_test(mx,my));}
static void focus(int id){WM::focus(windowHandle(id));syncWindows();}
static Rect centered(int w,int h){w=minv(w,W()-16);h=minv(h,workH()-topHeight()-12);return {(W()-w)/2,topHeight()+(workH()-topHeight()-h)/2,w,h};}
static YuanxiangOS::WindowHandle pointerTarget=0;
static YuanxiangOS::WindowHandle hoverTarget=0;
static void sendPointer(YuanxiangOS::WindowHandle h,YuanxiangOS::AppEventType type,uint32_t buttons){if(!h)return;YuanxiangOS::AppEvent e={};e.type=type;e.x=mx;e.y=my;e.buttons=buttons;WM::dispatch(h,e);}
static void cancelAppInput(YuanxiangOS::WindowHandle h){if(!h)return;if(pointerTarget==h){sendPointer(h,YuanxiangOS::AppEventType::PointerCancel,0);pointerTarget=0;}if(windowHandle(pressedApp)==h||WM::focused()==h)pressedId=0;if(windowHandle(drag)==h)drag=-1;}
static void sendAction(YuanxiangOS::WindowHandle h,uint32_t action,int arg){YuanxiangOS::AppEvent e={};e.type=YuanxiangOS::AppEventType::ContextAction;e.action_id=action;e.x=arg;WM::dispatch(h,e);}
static void reload(){count=depth?FS::list(path[depth-1],entries,32):0;selected=-1;scroll=0;opened=nullptr;status="Ready";dirty=true;}
static void root(){depth=1;path[0]=FS::root();reload();}
static void enter(const FS::Entry* e){
    using namespace YuanxiangOS::FileOpenPolicy;
    const auto decision=decide(e,YuanxiangOS::Process::UserApplication::registered_id_for);
    switch(decision.action){
    case Action::Directory:
        if(depth>=8){status="Path limit";dirty=true;return;}
        path[depth++]=e;reload();return;
    case Action::Launch:{
        // ApplicationManager defers launch until the current input callback
        // returns, and activates an existing instance instead of duplicating it.
        YuanxiangOS::AppInstanceHandle instance=0;
        const auto result=AM::launch(decision.app_id,&instance);
        opened=nullptr;
        status=result==YuanxiangOS::Result::Ok?"Application launch requested":"Application unavailable";
        break;
    }
    case Action::NotLaunchable:
        opened=nullptr;status="Not a registered desktop application";break;
    case Action::Preview:
        opened=e;status="Text preview";break;
    default:
        opened=nullptr;status="Cannot open file";break;
    }
    dirty=true;
}
static void back(){if(opened){opened=nullptr;dirty=true;}else if(depth>1){--depth;reload();}}
static void openApp(int id){cancelAppInput(pointerTarget);YuanxiangOS::AppInstanceHandle h=0;const auto* d=descriptor(id);if(d)AM::launch(d->id,&h);startOpen=false;context=0;syncWindows();}
static void closeApp(int id){YuanxiangOS::WindowManager::request_close(windowHandle(id));syncWindows();}
static void minimize(int id){YuanxiangOS::ApplicationManager::minimize(instanceHandle(id));syncWindows();}
static void maximize(int id){YuanxiangOS::WindowManager::toggle_maximize(windowHandle(id));syncWindows();}
static Rect startButton(){return {0,0,152,topHeight()};}
// Enumerate registered applications by descriptor flags, not fixed application IDs.
// Normal windows precede modal utilities in both launch surfaces.
static int eligibleCount(bool dock){
    int n=0;
    for(int i=0;i<appCount();++i){const auto* d=descriptor(i);if(d&&(dock?d->show_in_dock:d->show_in_launcher))++n;}
    return n;
}
static int eligibleIndex(int slot,bool dock){
    if(slot<0)return -1;
    for(int pass=0;pass<2;++pass){
        for(int i=0;i<appCount();++i){
            const auto* d=descriptor(i);
            if(!d||!(dock?d->show_in_dock:d->show_in_launcher))continue;
            if((d->kind==YuanxiangOS::AppKind::ModalDialog)!=(pass==1))continue;
            if(slot--==0)return i;
        }
    }
    return -1;
}
static int dockCount(){return minv(eligibleCount(true),maxv(0,(W()-28)/24));}
static int dockIndex(int slot){return slot>=0&&slot<dockCount()?eligibleIndex(slot,true):-1;}
static int launcherCount(){return eligibleCount(false);}
static int launcherIndex(int row){return row>=0&&row<launcherCount()?eligibleIndex(row,false):-1;}
static int menuRows(){return launcherCount()+2;}
static Rect startMenu(){
    const int head=compact()?20:36;
    const int available=maxv(0,workH()-topHeight()-4);
    const int h=minv(head+10+menuRows()*32,available);
    return {8,topHeight()+4,maxv(0,minv(260,W()-16)),h};
}
static Rect menuRow(int i){
    Rect r=startMenu();const int head=compact()?20:36;
    const int rh=maxv(0,minv(32,(r.h-head-10)/menuRows()));
    return {r.x+8,r.y+head+i*rh,maxv(0,r.w-16),rh};
}
static Rect dockRect(){
    const int h=barHeight()-12;
    const int w=maxv(0,minv(W()-16,12+dockCount()*(compact()?54:76)));
    return {(W()-w)/2,H()-h-8,w,h};
}
static Rect taskButton(int slot){
    Rect d=dockRect();const int n=dockCount();
    if(n<=0||slot<0||slot>=n)return {0,0,0,0};
    const int width=(d.w-12)/n;
    return {d.x+6+width*slot,d.y+2,width,d.h-4};
}
static Rect desktopIcon(int){return {-1,-1,0,0};}
static Rect control(int id,int i){Rect r=windows[id].r;int s=compact()?18:22;int slot=i==2?0:i==0?1:2;return {r.x+6+slot*s,r.y+(titleH()-s)/2,s,s};}
static Rect fileBack(){Rect r=windows[indexForApp(YuanxiangOS::FilesAppId)].r;return {r.x+12,r.y+titleH()+6,64,28};}
static Rect fileArea(){Rect r=windows[indexForApp(YuanxiangOS::FilesAppId)].r;int y=r.y+titleH()+(compact()?38:50);return {r.x+12,y,r.w-24,maxv(0,r.y+r.h-26-y)};}
static int navWidth(){return compact()?72:(windows[indexForApp(YuanxiangOS::FilesAppId)].r.w>=640?160:120);}
static Rect fileList(){Rect a=fileArea();int n=navWidth()+12;return {a.x+n,a.y,a.w-n,a.h};}
static int listHeight(){Rect l=fileList();return l.h;}
static int rowCount(){return maxv(0,(listHeight()-(compact()?36:48))/(compact()?16:24));}
static Rect fileRow(int row){Rect r=fileList();int rh=compact()?16:24;return {r.x,r.y+(compact()?12:24)+row*rh,r.w,rh};}
static Rect navRow(int i){Rect a=fileArea();return {a.x,a.y+i*28,navWidth(),28};}
static Rect scrollButton(int i){Rect r=fileList();return {r.x+i*48,r.y+listHeight()-24,44,20};}
static Rect dialog(){return centered(320,160);}
static Rect dialogButton(){Rect r=dialog();return {r.x+r.w-88,r.y+r.h-36,72,28};}
static void palette(){
    const auto& colors=theme().palette;
    for(int i=0;i<24;++i)VGA::set_palette(56+i,(colors[i]>>16)&255,(colors[i]>>8)&255,colors[i]&255);
}

// Shared visual components.
enum Action { None, Start, Launch, Task, Close, Minimize, Maximize, Desktop, Back, Home, Documents, FileEntry, ScrollUp, ScrollDown, About, Shutdown, Dismiss, Refresh, ContextOpen, ToggleTheme, ToggleWallpaperMotion, ToggleWallpaperPower };
static void button(Rect r,const char* text,bool primary=false,bool enabled=true,bool selectedState=false){
    bool hover=enabled&&hit(r);
    bool down=hover&&left&&pressedId!=None;
    uint8_t bg=!enabled?DISABLED:down?(primary?PRESSED:ACTIVE):hover?(primary?HOVER:SOFT):selectedState?ACTIVE:primary?ACCENT:MUTED;
    rounded(r,4,BORDER);
    rounded({r.x+1,r.y+1,r.w-2,r.h-2},3,bg);
    int tw=maxv(0,minv(VGA::ui_text_width(text),r.w-8));
    label(r.x+(r.w-tw)/2,r.y+(r.h-8)/2,tw,text,!enabled?DISABLED_TEXT:primary?(inkNight?NAVY:WHITE):TEXT);
}
static void panel(Rect r,int radius){
    VGA::draw_shadow(r.x,r.y,r.w,r.h,8,SHADOW,true);
    rounded(r,radius,BORDER);
    rounded({r.x+1,r.y+1,r.w-2,r.h-2},maxv(0,radius-1),SURFACE);
}
static void icon(int x,int y,int size,int type,bool enabled=true){
    uint8_t c=enabled?(type==1?GOLD:ACCENT):DISABLED_TEXT;
    if(type==1){
        rounded({x,y+size/4,size,size*3/4},2,c);
        rounded({x+2,y+size/8,size/2,size/3},2,c);
        VGA::draw_hline(x+2,y+size/2,size-4,WHITE);
    }else if(type==0){
        rounded({x,y+1,size,size*3/4},3,c);
        fill({x+3,y+4,size-6,size/2},NAVY);
        VGA::draw_line(x+size/4,y+size/4,x+size/2,y+size/3,WHITE);
        VGA::draw_line(x+size/2,y+size/3,x+size/4,y+size/2,WHITE);
        VGA::draw_hline(x+size/2,y+size/2,size/4,WHITE);
        fill({x+size/2-2,y+size*3/4,4,size/8},c);
        VGA::draw_hline(x+size/4,y+size-1,size/2,c);
    }else if(type==4){
        rounded({x+2,y,size-4,size},2,c);
        for(int i=1;i<=3;++i)VGA::draw_hline(x+5,y+i*size/5,size-10,WHITE);
    }else{
        rounded({x,y,size,size},4,c);
        VGA::draw_char(x+(size-8)/2,y+(size-8)/2,type==2?'?':'*',WHITE);
    }
}

// Native Pacific file icons, independent of font glyph availability.
static void fileIcon(int x,int y,int s,YuanxiangOS::FileDisplayPolicy::Kind kind){
    using Kind=YuanxiangOS::FileDisplayPolicy::Kind;
    const int m=s/2;
    switch(kind){
    case Kind::Folder:
        icon(x,y,s,1);break;
    case Kind::Application:
        rounded({x,y+1,s,s*3/4},2,ACCENT);
        fill({x+2,y+3,s-4,s*3/4-4},NAVY);
        fill({x+m-1,y+s*3/4,3,s/4-1},ACCENT);
        VGA::draw_hline(x+s/4,y+s-1,s/2,ACCENT);
        break;
    case Kind::Service:{
        const uint8_t c=Color::MACOS_PURPLE;
        const int r=maxv(2,s/3);
        VGA::fill_circle(x+m,y+m,r,c);
        fill({x+m-1,y,3,s},c);
        fill({x,y+m-1,s,3},c);
        for(int d=-1;d<=1;d+=2){
            fill({x+m+d*r-1,y+m+r-1,3,3},c);
            fill({x+m+d*r-1,y+m-r-1,3,3},c);
        }
        VGA::fill_circle(x+m,y+m,maxv(1,s/6),WHITE);
        break;
    }
    case Kind::System:
        VGA::draw_circle(x+m,y+s/3,maxv(2,s/4),SUBTEXT);
        rounded({x+1,y+m,s-2,s-m},2,SUBTEXT);
        VGA::fill_circle(x+m,y+m+2,1,WHITE);
        VGA::draw_vline(x+m,y+m+2,3,WHITE);
        break;
    case Kind::Diagnostic:{
        const uint8_t c=Color::MACOS_GREEN;
        VGA::draw_circle(x+s/3+1,y+s/3+1,s/3,c);
        VGA::draw_circle(x+s/3+1,y+s/3+1,maxv(1,s/3-1),c);
        VGA::draw_line(x+s/2,y+s/2,x+s-2,y+s-2,c);
        VGA::draw_line(x+s/2+1,y+s/2,x+s-1,y+s-2,c);
        VGA::draw_hline(x+3,y+s/3+1,maxv(2,s/3),c);
        break;
    }
    case Kind::TextDocument:
        icon(x,y,s,4);break;
    case Kind::Package:
        rounded({x+1,y+2,s-2,s-3},2,SUBTEXT);
        VGA::draw_hline(x+3,y+s/3,s-6,WHITE);
        VGA::draw_vline(x+m,y+s/3,s/3,WHITE);
        break;
    default:
        rounded({x+2,y,s-4,s},2,DISABLED_TEXT);
        break;
    }
}

// Yuanxiang v0.4 high-resolution Song-inspired wallpapers.
static bool wallpaperThemeValid=false;
static bool wallpaperThemeInk=false;
namespace Wallpaper=YuanxiangOS::Graphics::Wallpaper;
static Wallpaper::MotionPolicy wallpaperPolicy;
static Wallpaper::FrameCache wallpaperFrames;
static bool wallpaperAllocationFailed=false;
static bool wallpaperAnimated=false;
static uint32_t wallpaperBudgetUntil=0;
static void drawDesktop(){
    if(wallpaperAnimated&&wallpaperFrames.ready()){
        VGA::blit_rgb(0,0,W(),H(),wallpaperFrames.pixels(),wallpaperFrames.width());
        return;
    }
    if(wallpaperThemeValid&&wallpaperThemeInk==inkNight&&VGA::restore_wallpaper())return;
    using namespace YuanxiangOS::BrandAssets;
    namespace Sampling=YuanxiangOS::Graphics::Wallpaper;
    const uint32_t* image=inkNight?WallpaperInkNight:WallpaperRicePaper;
    int clipX,clipY,clipW,clipH;
    VGA::get_clip(clipX,clipY,clipW,clipH);
    if(clipW<=0||clipH<=0)return;
    const auto mapping=Sampling::cover(WallpaperWidth,WallpaperHeight,W(),H());
    uint32_t sourceY=mapping.offset_y+uint32_t(clipY)*mapping.step;
    for(int y=clipY;y<clipY+clipH;++y,sourceY+=mapping.step){
        uint32_t sourceX=mapping.offset_x+uint32_t(clipX)*mapping.step;
        for(int x=clipX;x<clipX+clipW;++x,sourceX+=mapping.step){
            const uint32_t rgb=Sampling::sample(image,WallpaperWidth,WallpaperHeight,sourceX>>8,sourceY>>8);
            VGA::set_rgb(x,y,rgb);
        }
    }
}
static void drawDockIcon(Rect r,int type){
    bool hover=hit(r);
    int s=minv(r.w-10,r.h-14);
    if(hover)s+=4;
    int x=r.x+(r.w-s)/2,y=r.y+(r.h-s)/2-3;
    VGA::draw_shadow(x,y,s,s,3,SHADOW,true);
    uint32_t color=type==0?0x30493du:type==1?0x496f5cu:theme().raised;
    VGA::blend_rounded_rect(x,y,s,s,s/5,color,255);
    if(type==0){
        int k=s/5;
        VGA::draw_line(x+k,y+k,x+2*k,y+2*k,WHITE);
        VGA::draw_line(x+2*k,y+2*k,x+k,y+3*k,WHITE);
        VGA::draw_hline(x+2*k,y+3*k,2*k,WHITE);
    }else if(type==1){
        VGA::blend_rounded_rect(x+s/6,y+s/4,s*2/3,s/2,4,0xe7e2d4,255);
        VGA::blend_rounded_rect(x+s/6,y+s/5,s/3,s/5,3,0xe7e2d4,255);
        VGA::fill_rgb(x+s/6,y+s/2,s*2/3,s/12,0x97b19f);
    }else if(type==static_cast<int>(YuanxiangOS::IconId::LogViewer)){
        const int left=x+s/4;
        const int width=maxv(6,s/2);
        VGA::draw_hline(left,y+s/4,width,ACCENT);
        VGA::draw_hline(left,y+s*3/8,width,TEXT);
        VGA::draw_hline(left,y+s/2,width,SUCCESS);
        VGA::draw_hline(left,y+s*5/8,width,TEXT);
        VGA::draw_hline(left,y+s*3/4,width,DANGER);
    }else if(type==static_cast<int>(YuanxiangOS::IconId::Generic)){
        const int k=maxv(8,s/3);
        VGA::draw_char(x+(s-8)/2,y+(s-8)/2,'+',TEXT);
        VGA::draw_hline(x+(s-k)/2,y+s/4,k,TEXT);
        VGA::draw_hline(x+(s-k)/2,y+s*3/4,k,TEXT);
    }else VGA::draw_logo(x+s/8,y+s/8,s*3/4,inkNight?0x97b19fu:0x30493du);
}
static void drawTaskbar(){
    VGA::blend_rounded_rect(0,0,W(),topHeight(),0,theme().panel,245);
    VGA::draw_logo(8,2,topHeight()-4,inkNight?0x97b19fu:0x30493du);
    label(36,(topHeight()-8)/2,112,YUANXIANGOS_PRODUCT_NAME,TEXT);
    if(!compact()){
        label(160,(topHeight()-8)/2,146,focused>=0&&descriptor(focused)?descriptor(focused)->name:"Desktop",TEXT);
        char resolution[32],a[11],b[11];number(W(),a);number(H(),b);int p=0;
        for(int i=0;a[i];++i)resolution[p++]=a[i];
        resolution[p++]='x';
        for(int i=0;b[i];++i)resolution[p++]=b[i];
        resolution[p]=0;
        label(W()-248,(topHeight()-8)/2,120,resolution,SUBTEXT);
        label(W()-112,(topHeight()-8)/2,104,status,SUBTEXT);
    }
    Rect d=dockRect();
    VGA::draw_shadow(d.x,d.y,d.w,d.h,8,SHADOW);
    VGA::blend_rounded_rect(d.x,d.y,d.w,d.h,14,theme().line,220);
    VGA::blend_rounded_rect(d.x+1,d.y+1,d.w-2,d.h-2,13,theme().panel,235);
    for(int slot=0;slot<dockCount();++slot){
        const int id=dockIndex(slot);
        const auto* d=descriptor(id);if(!d)continue;
        Rect r=taskButton(slot);drawDockIcon(r,static_cast<int>(d->icon));
        if(d->kind==YuanxiangOS::AppKind::NormalWindow&&instanceHandle(id))VGA::fill_circle(r.x+r.w/2,dockRect().y+dockRect().h-7,2,TEXT);
    }
}
static void drawStartMenu(){
    Rect r=startMenu();panel(r,6);
    label(r.x+12,r.y+(compact()?8:18),r.w-24,YUANXIANGOS_PRODUCT_NAME,TEXT);
    for(int i=0;i<menuRows();++i){
        Rect a=menuRow(i);
        const auto* d=descriptor(launcherIndex(i));
        const bool shutdownRow=i==menuRows()-1;
        if(!d&&!shutdownRow){VGA::draw_hline(a.x,a.y+a.h/2,a.w,SEPARATOR);continue;}
        const bool hot=hit(a),down=hot&&left;
        if(hot)rounded(a,4,down?ACCENT:SOFT);
        const int sz=minv(16,a.h-2);
        if(sz>=8)icon(a.x+8,a.y+(a.h-sz)/2,sz,d?static_cast<int>(d->icon):4,true);
        label(a.x+40,a.y+(a.h-8)/2,a.w-44,d?d->name:"Shutdown",down?WHITE:TEXT);
    }
}

static void drawFrame(int id){
    Window& w=windows[id];Rect r=w.r;
    if(w.state==Maximized)fill(r,SURFACE);else panel(r,14);
    uint8_t tc=focused==id?MUTED:SURFACE;
    rounded({r.x+1,r.y+1,r.w-2,titleH()},11,tc);
    fill({r.x+1,r.y+titleH()/2,r.w-2,titleH()/2},tc);
    VGA::draw_hline(r.x+1,r.y+titleH(),r.w-2,SEPARATOR);
    int tw=VGA::ui_text_width(w.title);
    int tx=maxv(r.x+84,r.x+(r.w-tw)/2);
    label(tx,r.y+(titleH()-8)/2,r.x+r.w-tx-12,w.title,TEXT);
    const uint32_t colors[]={0xae864c,theme().celadon,theme().seal};
    for(int i=0;i<3;++i){
        Rect b=control(id,i);
        bool hot=hit(b)&&topAt()==id&&!startOpen&&!aboutOpen&&!context;
        int cx=b.x+b.w/2,cy=b.y+b.h/2;
        int d=compact()?10:14;
        uint32_t c=focused==id||hot?colors[i]:theme().line;
        VGA::blend_rounded_rect(cx-d/2,cy-d/2,d,d,d/2,c,255);
        if(hot){
            if(i==0)VGA::draw_hline(cx-3,cy,7,TEXT);
            else if(i==1){VGA::draw_line(cx-3,cy+2,cx+2,cy-3,TEXT);VGA::draw_line(cx-2,cy+3,cx+3,cy-2,TEXT);}
            else{VGA::draw_line(cx-3,cy-3,cx+3,cy+3,TEXT);VGA::draw_line(cx-3,cy+3,cx+3,cy-3,TEXT);}
        }
    }
}

static void buildPath(char* out,int capacity){
    int p=0;out[p++]='/';
    for(int i=1;i<depth&&p<capacity-1;++i){
        const char* s=FS::get_name(path[i]);
        if(i>1&&p<capacity-1)out[p++]='/';
        for(int j=0;s[j]&&p<capacity-1;++j)out[p++]=s[j];
    }
    out[p]=0;
}
static void drawPreview(Rect r){
    fill(r,SURFACE);border(r,BORDER);
    if(r.h<24)return;
    label(r.x+8,r.y+8,r.w-16,FS::get_name(opened),ACCENT);
    VGA::draw_hline(r.x+8,r.y+20,r.w-16,SEPARATOR);
    int cols=maxv(1,(r.w-16)/8),rows=maxv(0,(r.h-32)/12),col=0,row=0;
    for(uint32_t i=0;i<opened->size&&row<rows;++i){
        unsigned char c=opened->data[i];
        if(c=='\r')continue;
        if(c=='\n'){col=0;++row;continue;}
        if(col>=cols){col=0;++row;if(row>=rows)break;}
        VGA::draw_ui_char(r.x+8+col*8,r.y+28+row*12,c>=32&&c<127?char(c):'?',TEXT,true,8,12);++col;
    }
}
static void drawFiles(){
    Rect r=windows[indexForApp(YuanxiangOS::FilesAppId)].r,a=fileArea(),l=fileList();
    button(fileBack(),"Back",false,depth>1||opened);
    Rect p={r.x+84,fileBack().y,r.w-96,28};
    rounded(p,4,BORDER);
    rounded({p.x+1,p.y+1,p.w-2,p.h-2},3,SURFACE);
    char pathname[128];buildPath(pathname,sizeof(pathname));
    label(p.x+8,p.y+10,p.w-16,pathname,TEXT);
    VGA::blend_rounded_rect(a.x,a.y,navWidth(),a.h,8,theme().raised,255);
    if(a.h>=28)button(navRow(0),"Home",false,true,depth==1);
    if(a.h>=56)button(navRow(1),compact()?"Docs":"Documents",false,FS::find("/Documents")!=nullptr,depth>1&&path[1]==FS::find("/Documents"));
    if(opened){drawPreview(l);}else{
        fill(l,SURFACE);border(l,BORDER);
        fill({l.x+1,l.y+1,l.w-2,minv(compact()?11:23,l.h-2)},MUTED);
        const bool showType=l.w>=280;
        const bool showSize=l.w>=420;
        const int typeWidth=showType?maxv(112,VGA::ui_text_width("Text Document")+12):0;
        const int sizeWidth=showSize?84:0;
        const int typeX=l.x+l.w-sizeWidth-typeWidth;
        const int headerY=l.y+(compact()?2:8);
        if(l.h>=24){
            label(l.x+8,headerY,maxv(0,l.w-16-typeWidth-sizeWidth),"Name",TEXT);
            if(showType)label(typeX+4,headerY,typeWidth-8,"Type",SUBTEXT);
            if(showSize)label(l.x+l.w-80,headerY,72,"Size (B)",SUBTEXT);
        }
        scroll=clamp(scroll,0,maxv(0,count-maxv(1,rowCount())));
        for(int i=0;i<rowCount()&&i+scroll<count;++i){
            int k=i+scroll;Rect row=fileRow(i);const FS::Entry* e=entries[k];
            if(k==selected||hit(row))rounded({row.x+2,row.y+2,row.w-4,row.h-4},5,k==selected?ACTIVE:SOFT);
            else if(k%2)rounded({row.x+2,row.y+2,row.w-4,row.h-4},5,MUTED);
            int szIcon=compact()?12:16;
            const auto fileAction=YuanxiangOS::FileOpenPolicy::decide(e,YuanxiangOS::Process::UserApplication::registered_id_for);
            const auto kind=YuanxiangOS::FileDisplayPolicy::classify(e,fileAction,FS::find);
            fileIcon(row.x+5,row.y+(row.h-szIcon)/2,szIcon,kind);
            const uint8_t fileColor=fileAction.action==YuanxiangOS::FileOpenPolicy::Action::Launch?ACCENT:
                fileAction.action==YuanxiangOS::FileOpenPolicy::Action::NotLaunchable?SUBTEXT:TEXT;
            const int textY=row.y+(row.h-8)/2;
            label(row.x+28,textY,maxv(0,row.w-32-typeWidth-sizeWidth),FS::get_name(e),fileColor);
            if(showType)label(typeX+4,textY,typeWidth-8,YuanxiangOS::FileDisplayPolicy::label(kind),SUBTEXT);
            if(showSize&&!e->is_directory){
                char sz[11];number(e->size,sz);
                label(row.x+row.w-80,textY,72,sz,SUBTEXT);
            }
            // Finder-style alternating rows replace heavy grid separators.
        }
        if(l.h>=48){
            button(scrollButton(0),"Up",false,scroll>0);
            button(scrollButton(1),"Down",false,scroll+rowCount()<count);
        }
    }
    VGA::draw_hline(r.x+1,r.y+r.h-21,r.w-2,SEPARATOR);
    label(r.x+12,r.y+r.h-14,r.w-24,"Read only",SUBTEXT);
    char n[11];number(count,n);
    label(r.x+100,r.y+r.h-14,32,n,TEXT);
    label(r.x+132,r.y+r.h-14,minv(120,r.w-144),depth&&path[depth-1]->child_count>32?"items (truncated)":"items",SUBTEXT);
    if(r.w>280)label(r.x+256,r.y+r.h-14,r.w-268,status,SUBTEXT);
}

static Rect contextRow(int i){return {contextRect.x+6,contextRect.y+6+i*28,contextRect.w-12,28};}
static void drawContext(){
    panel(contextRect,6);
    const char* desktopItems[]={"Refresh","About",inkNight?"Rice Paper":"Ink Night",
        wallpaperPolicy.mode==Wallpaper::Mode::Automatic?"Motion: On":"Motion: Off",
        wallpaperPolicy.mode==Wallpaper::Mode::LowPower?"Low Power: On":"Low Power: Off"};
    const char* filesItems[]={"Open","Properties","Refresh"};
    int n=context==1?5:3;
    for(int i=0;i<n;++i){
        Rect r=contextRow(i);
        bool enabled=context==1||i==2||(i==0&&selected>=0&&selected<count);
        if(enabled&&hit(r))rounded(r,4,left?ACCENT:SOFT);
        label(r.x+8,r.y+10,r.w-16,context==1?desktopItems[i]:filesItems[i],!enabled?DISABLED_TEXT:hit(r)&&left?WHITE:TEXT);
    }
}
static void drawAbout(){
    Rect r=dialog();panel(r,8);
    rounded({r.x+1,r.y+1,r.w-2,32},7,MUTED);
    label(r.x+16,r.y+12,r.w-32,"About " YUANXIANGOS_PRODUCT_NAME,TEXT);
    label(r.x+16,r.y+48,r.w-32,YUANXIANGOS_PRODUCT_RELEASE,ACCENT);
    label(r.x+16,r.y+64,r.w-32,"Read-only embedded filesystem",TEXT);
    label(r.x+16,r.y+80,r.w-32,"Native framebuffer GUI",SUBTEXT);
    button(dialogButton(),"OK",true);
}
static YuanxiangOS::Graphics::WindowCache dragCache;
static Rect damageRect={0,0,0,0};
static bool partialDamage=false;

static bool intersectsDamage(Rect r){
    if(!partialDamage)return true;
    return r.w>0&&r.h>0&&r.x<damageRect.x+damageRect.w&&r.x+r.w>damageRect.x&&r.y<damageRect.y+damageRect.h&&r.y+r.h>damageRect.y;
}

static void drawManaged(YuanxiangOS::WindowHandle h,bool modal){
    YuanxiangOS::WindowInfo q;if(WM::query(h,&q)!=YuanxiangOS::Result::Ok||!WM::visible(h))return;
    if(!intersectsDamage({q.frame.x-20,q.frame.y-20,q.frame.width+40,q.frame.height+40}))return;
    int id=viewId(h);if(!modal&&id>=0)drawFrame(id);
    int inset=modal?32:titleH();
    YuanxiangOS::Rect client={q.frame.x+1,q.frame.y+inset+1,q.client_size.width,q.client_size.height};
    YuanxiangOS::DrawContext dc={h,q.client_size,q.focused,compact()};
    // Cache only the focused ordinary window while its title bar is dragged.
    // Window decoration and shadows remain separately composed.
    const bool cacheable=!modal&&drag>=0&&id==drag&&q.focused;
    if(cacheable&&dragCache.restore(h,client.x,client.y,client.width,client.height))return;
    if(YuanxiangOS::SystemServices::begin_draw(h,client)==YuanxiangOS::Result::Ok){
        AM::draw(h,dc);
        YuanxiangOS::SystemServices::end_draw();
        if(cacheable)dragCache.capture(h,client.x,client.y,client.width,client.height);
    }
}


static void addDamage(Rect r){
    if(r.w<=0||r.h<=0)return;
    if(!partialDamage){damageRect=r;partialDamage=true;return;}
    const int x=minv(damageRect.x,r.x),y=minv(damageRect.y,r.y);
    const int right=maxv(damageRect.x+damageRect.w,r.x+r.w);
    const int bottom=maxv(damageRect.y+damageRect.h,r.y+r.h);
    damageRect={x,y,right-x,bottom-y};
}

static Rect expanded(Rect r,int pad){
    return {r.x-pad,r.y-pad,r.w+2*pad,r.h+2*pad};
}

static uint32_t fullFrames=0,partialFrames=0,cursorFrames=0;
static uint32_t renderTicks=0,maxRenderTicks=0;
static uint32_t composeOnlyTicks=0,presentOnlyTicks=0,maxPresentTicks=0;
static uint32_t statsStart=0;

static void perfText(const char* text){
    while(*text){
        unsigned spin=0;
        while(!(inb(0x3FD)&0x20)&&spin<10000u)++spin;
        if(spin==10000u)return;
        outb(0x3F8,static_cast<uint8_t>(*text++));
    }
}
static void perfValue(const char* name,uint32_t value){
    char text[11];
    number(value,text);
    perfText(name);perfText(text);
}
static void reportPerformance(){
    const uint32_t now=YuanxiangOS::Platform::Clock::ticks();
    const uint32_t elapsed=now-statsStart;
    if(elapsed<100u)return;
    const uint32_t frames=fullFrames+partialFrames+cursorFrames;
    if(frames){
        perfText("\u005bGUI-PERF\u005d backend=");
        perfText(YuanxiangOS::Graphics::GraphicsBackend::info().name);
        perfValue(" interval_ms=",elapsed*10u);
        perfValue(" fps=",frames*100u/elapsed);
        perfValue(" full=",fullFrames);
        perfValue(" partial=",partialFrames);
        perfValue(" cursor=",cursorFrames);
        perfValue(" mouse_packets_total=",Mouse::packet_sequence());
        perfValue(" mouse_overflows_total=",Mouse::overflow_packets());
        perfValue(" present_calls=",VGA::present_calls());
        perfValue(" pixels=",VGA::presented_pixels());
        perfValue(" bytes=",VGA::presented_bytes());
        perfValue(" avg_compose_ms=",(fullFrames+partialFrames)?renderTicks*10u/(fullFrames+partialFrames):0);
        perfValue(" max_compose_ms=",maxRenderTicks*10u);
        const uint32_t sceneFrames=fullFrames+partialFrames;
        perfValue(" avg_cpu_render_ms=",sceneFrames?composeOnlyTicks*10u/sceneFrames:0);
        perfValue(" avg_present_ms=",sceneFrames?presentOnlyTicks*10u/sceneFrames:0);
        perfValue(" max_present_ms=",maxPresentTicks*10u);
        perfValue(" flip_written_pixels=",YuanxiangOS::Graphics::VBEFlip::copied_pixels());
        perfText("\r\n");
    }
    statsStart=now;
    fullFrames=partialFrames=cursorFrames=0;
    renderTicks=maxRenderTicks=0;
    composeOnlyTicks=presentOnlyTicks=maxPresentTicks=0;
    YuanxiangOS::Graphics::VBEFlip::reset_copy_stats();
    VGA::reset_present_stats();
}

static void render(){
    const uint32_t begin=YuanxiangOS::Platform::Clock::ticks();
    if(partialDamage)++partialFrames;else ++fullFrames;
    VGA::reset_clip();
    VGA::hide_cursor();
    // Rebuild the pure wallpaper cache only after a theme change.
    // Never cache windows, menus or the software cursor.
    if(wallpaperThemeInk!=inkNight){
        wallpaperThemeValid=false;
        partialDamage=false;
        wallpaperFrames.invalidate();
        wallpaperAnimated=false;
        drawDesktop();
        wallpaperThemeValid=VGA::cache_wallpaper();
        wallpaperThemeInk=inkNight;
    }else{
        if(partialDamage)VGA::set_clip(damageRect.x,damageRect.y,damageRect.w,damageRect.h);
        drawDesktop();
    }
    for(uint32_t i=0;i<WM::count();++i){auto h=WM::at_z(i);if(h!=WM::modal())drawManaged(h,false);}
    const Rect dock=dockRect();
    if(intersectsDamage({0,0,W(),topHeight()})||intersectsDamage(expanded(dock,20)))drawTaskbar();
    if(startOpen)drawStartMenu();
    if(context)drawContext();
    if(WM::modal())drawManaged(WM::modal(),true);
    VGA::reset_clip();
    VGA::show_cursor(mx,my);
    const uint32_t presentBegin=YuanxiangOS::Platform::Clock::ticks();
    composeOnlyTicks+=presentBegin-begin;
    if(partialDamage){
        VGA::present_rect(damageRect.x,damageRect.y,damageRect.w,damageRect.h);
    }else VGA::swap_buffers();
    const uint32_t presentElapsed=YuanxiangOS::Platform::Clock::ticks()-presentBegin;
    presentOnlyTicks+=presentElapsed;
    if(presentElapsed>maxPresentTicks)maxPresentTicks=presentElapsed;
    partialDamage=false;
    dirty=false;
    const uint32_t elapsed=YuanxiangOS::Platform::Clock::ticks()-begin;
    renderTicks+=elapsed;
    if(elapsed>maxRenderTicks)maxRenderTicks=elapsed;
    // Decoration must yield when rendering exceeds its 30 ms budget.
    if(wallpaperAnimated&&elapsed>=3u){
        wallpaperBudgetUntil=YuanxiangOS::Platform::Clock::ticks()+500u;
    }
}
static void shutdown(){
    VGA::reset_clip();
    VGA::hide_cursor();
    VGA::clear(Color::BLACK);
    int cx=W()/2,cy=H()/2;
    label(cx-96,cy-8,192,"It is now safe to",Color::LIGHT_GRAY);
    label(cx-104,cy+8,208,"turn off your computer.",Color::LIGHT_GRAY);
    VGA::swap_buffers();
    while(true)asm volatile("hlt");
}
static void capture(Action a,Rect r,int arg=-1){pressedId=a;pressedRect=r;pressedApp=arg;}
static void showAbout(){openApp(indexForApp(YuanxiangOS::AboutAppId));}
static void openContext(int kind,int app){
    context=kind;contextApp=app;startOpen=false;
    int w=180,h=(kind==1?5:3)*28+12;
    contextRect={clamp(mx,0,W()-w),clamp(my,topHeight(),maxv(topHeight(),workH()-h)),w,h};
    dirty=true;
}

static void mouseDown(){
    dragCache.invalidate();
    pressedId=None;dirty=true;
if(aboutOpen){pointerTarget=WM::modal();sendPointer(pointerTarget,YuanxiangOS::AppEventType::MouseDown,1);return;}
    if(context){
        if(hit(contextRect)){
            if(context==1){
                if(hit(contextRow(0)))capture(Refresh,contextRow(0),-1);
                else if(hit(contextRow(1)))capture(About,contextRow(1));
                else if(hit(contextRow(2)))capture(ToggleTheme,contextRow(2));
            else if(hit(contextRow(3)))capture(ToggleWallpaperMotion,contextRow(3));
            else if(hit(contextRow(4)))capture(ToggleWallpaperPower,contextRow(4));
            }else{
                if(hit(contextRow(0))&&selected>=0&&selected<count)capture(FileEntry,contextRow(0),selected);
                else if(hit(contextRow(2)))capture(Refresh,contextRow(2),indexForApp(YuanxiangOS::FilesAppId));
            }
            return;
        }
        context=0;return;
    }
    if(hit(startButton())){capture(Start,startButton());return;}
    if(startOpen){
        if(hit(startMenu())){
            for(int i=0;i<menuRows();++i){
                Rect r=menuRow(i);if(!hit(r))continue;
                const int id=launcherIndex(i);
                if(id>=0)capture(Launch,r,id);
                else if(i==menuRows()-1)capture(Shutdown,r);
                return;
            }
        }else startOpen=false;
        return;
    }
    if(my>=workH()){
        for(int slot=0;slot<dockCount();++slot){int id=dockIndex(slot);if(id>=0&&hit(taskButton(slot))){capture(Task,taskButton(slot),id);return;}}
        return;
    }
    if(my<topHeight())return;
    int id=topAt();
    if(id>=0){
        focus(id);Rect r=windows[id].r;
        for(int i=0;i<3;++i){Rect b=control(id,i);if(hit(b)){capture(i==0?Minimize:i==1?Maximize:Close,b,id);return;}}
        if(hit({r.x,r.y,r.w,titleH()})){
            if(windows[id].state==Normal){drag=id;dragX=mx-r.x;dragY=my-r.y;}
            return;
        }
pointerTarget=windowHandle(id);
sendPointer(pointerTarget,YuanxiangOS::AppEventType::MouseDown,1);
        return;
    }
    for(int i=0;i<appCount();++i)if(hit(desktopIcon(i))){capture(Desktop,desktopIcon(i),i);return;}
    selectedDesktop=-1;
}
static void mouseUp(){
    dragCache.invalidate();
dirty=true;
if(pointerTarget){auto h=pointerTarget;pointerTarget=0;sendPointer(h,YuanxiangOS::AppEventType::MouseUp,0);return;}
    if(drag>=0){drag=-1;pressedId=None;return;}
    Action a=static_cast<Action>(pressedId);int arg=pressedApp;pressedId=None;
    if(a==None||!hit(pressedRect))return;
    switch(a){
        case Start:startOpen=!startOpen;break;
        case Launch:case Task:openApp(arg);break;
        case Close:closeApp(arg);break;
        case Minimize:minimize(arg);break;
        case Maximize:maximize(arg);break;
case Desktop:selectedDesktop=arg;openApp(arg);break;
case FileEntry:sendAction(windowHandle(contextApp),a,arg);context=0;break;
case About:showAbout();break;
        case ToggleWallpaperMotion:
        wallpaperPolicy.mode=wallpaperPolicy.mode==Wallpaper::Mode::Automatic?Wallpaper::Mode::Static:Wallpaper::Mode::Automatic;
        context=0;
        partialDamage=false;
        dirty=true;
        break;
    case ToggleWallpaperPower:
        wallpaperPolicy.mode=wallpaperPolicy.mode==Wallpaper::Mode::LowPower?Wallpaper::Mode::Automatic:Wallpaper::Mode::LowPower;
        context=0;
        partialDamage=false;
        dirty=true;
        break;
    case ToggleTheme:
            inkNight=!inkNight;
            palette();
            context=0;
            partialDamage=false;
            dirty=true;
            break;
case Shutdown:shutdown();break;
case Refresh:if(context==2)sendAction(windowHandle(contextApp),a,arg);context=0;break;
        default:break;
    }
}
static void rightDown(){
    if(aboutOpen||my>=workH()||my<topHeight()||left)return;
    pressedId=None;startOpen=false;context=0;dirty=true;
    int id=topAt();
if(id>=0){focus(id);pointerTarget=windowHandle(id);sendPointer(pointerTarget,YuanxiangOS::AppEventType::MouseDown,2);}
else openContext(1,-1);
}

static void keyEvent(uint8_t c){
    dirty=true;
    if(c==27){pressedId=None;drag=-1;cancelAppInput(pointerTarget);if(context){context=0;return;}if(startOpen){startOpen=false;return;}}
    if(startOpen||context)return;
    if(!aboutOpen&&(c==Keyboard::KeyShiftTab||(c==9&&focused!=indexForApp(6)))){
        cancelAppInput(pointerTarget);
        const int n=appCount();
        for(int i=1;i<=n;++i){int id=(focused+i)%n;if(visible(id)){focus(id);break;}}
        return;
    }
    YuanxiangOS::AppEvent e={};e.type=YuanxiangOS::AppEventType::KeyDown;e.key=c;
    WM::dispatch(WM::focused(),e);
}

static void filesKey(uint8_t c){
    if(c==27){if(opened)back();return;}
    if(c==8||c==Keyboard::KeyLeft){back();return;}
    if(opened||count<=0)return;
    if(c==10||c==Keyboard::KeyRight){if(selected>=0&&selected<count)enter(entries[selected]);return;}
    if(c==Keyboard::KeyUp||c==Keyboard::KeyDown){
        selected=selected<0?0:clamp(selected+(c==Keyboard::KeyUp?-1:1),0,count-1);
        if(selected<scroll)scroll=selected;
        if(selected>=scroll+maxv(1,rowCount()))scroll=selected-maxv(1,rowCount())+1;
    }
}
static YuanxiangOS::Result builtinCreate(YuanxiangOS::Application&,YuanxiangOS::ApplicationContext&){return YuanxiangOS::Result::Ok;}
static YuanxiangOS::Result filesStart(YuanxiangOS::Application&,YuanxiangOS::ApplicationContext&){root();return YuanxiangOS::Result::Ok;}
static void builtinDestroy(YuanxiangOS::Application&,YuanxiangOS::ApplicationContext&){}
static void filesDraw(YuanxiangOS::Application&,const YuanxiangOS::ApplicationContext&,const YuanxiangOS::DrawContext&){drawFiles();}
static void aboutDraw(YuanxiangOS::Application&,const YuanxiangOS::ApplicationContext&,const YuanxiangOS::DrawContext&){drawAbout();}
// Built-in application input adapters. The shell routes raw pointer events;
// each application selects and executes its own controls.
static bool appPressed(const YuanxiangOS::AppEvent& e){return e.type==YuanxiangOS::AppEventType::MouseDown&&(e.buttons&1u);}
static bool appReleased(const YuanxiangOS::AppEvent& e){return e.type==YuanxiangOS::AppEventType::MouseUp;}
static Action takeAppAction(){Action a=static_cast<Action>(pressedId);pressedId=None;return hit(pressedRect)?a:None;}
static void executeFilesAction(Action a,int arg){
    switch(a){
    case Back:back();break;
    case Home:root();break;
    case Documents:root();enter(FS::find("/Documents"));break;
    case FileEntry:if(arg>=0&&arg<count){selected=arg;enter(entries[selected]);}break;
    case ScrollUp:scroll=maxv(0,scroll-1);break;
    case ScrollDown:scroll=minv(maxv(0,count-maxv(1,rowCount())),scroll+1);break;
    case Refresh:reload();break;
    default:break;
    }
}
static void filesEvent(YuanxiangOS::Application&,YuanxiangOS::ApplicationContext&,const YuanxiangOS::AppEvent& e){
    if(e.type==YuanxiangOS::AppEventType::KeyDown){filesKey(e.key);return;}
    if(e.type==YuanxiangOS::AppEventType::PointerCancel){pressedId=None;return;}
    if(e.type==YuanxiangOS::AppEventType::ContextAction){executeFilesAction(static_cast<Action>(e.action_id),e.x);return;}
    if(e.type==YuanxiangOS::AppEventType::MouseDown&&(e.buttons&2u)){
        if(!opened)for(int i=0;i<rowCount()&&i+scroll<count;++i)if(hit(fileRow(i))){selected=i+scroll;break;}
        if(hit(fileArea()))openContext(2,indexForApp(YuanxiangOS::FilesAppId));
        return;
    }
    if(appPressed(e)){
        if((depth>1||opened)&&hit(fileBack()))capture(Back,fileBack());
        else if(fileArea().h>=28&&hit(navRow(0)))capture(Home,navRow(0));
        else if(fileArea().h>=56&&FS::find("/Documents")&&hit(navRow(1)))capture(Documents,navRow(1));
        else if(!opened){
            for(int i=0;i<rowCount()&&i+scroll<count;++i)if(hit(fileRow(i))){capture(FileEntry,fileRow(i),i+scroll);return;}
            if(listHeight()>=48&&scroll>0&&hit(scrollButton(0)))capture(ScrollUp,scrollButton(0));
            else if(listHeight()>=48&&scroll+rowCount()<count&&hit(scrollButton(1)))capture(ScrollDown,scrollButton(1));
        }
    }else if(appReleased(e)){int arg=pressedApp;executeFilesAction(takeAppAction(),arg);}
}
static void aboutEvent(YuanxiangOS::Application&,YuanxiangOS::ApplicationContext& c,const YuanxiangOS::AppEvent& e){
    if(e.type==YuanxiangOS::AppEventType::PointerCancel){pressedId=None;return;}
    if(e.type==YuanxiangOS::AppEventType::KeyDown&&(e.key==10||e.key==27)){AM::request_close(c.instance);return;}
    if(appPressed(e)&&hit(dialogButton()))capture(Dismiss,dialogButton());
    else if(appReleased(e)&&takeAppAction()==Dismiss)AM::request_close(c.instance);
}
static const YuanxiangOS::PacificBuiltinCallbacks filesCallbacks={builtinCreate,filesStart,filesDraw,filesEvent,builtinDestroy};
static const YuanxiangOS::PacificBuiltinCallbacks aboutCallbacks={builtinCreate,builtinCreate,aboutDraw,aboutEvent,builtinDestroy};
}

void GUI::init(){
    using namespace YuanxiangOS::Graphics;
    GraphicsBackend::initialize();
    PCIDevice displayDevices[16];
    const uint32_t displayCount=PCI::find_display_devices(displayDevices,16);
    for(uint32_t i=0;i<displayCount;++i){
        const auto& dev=displayDevices[i];
        perfText("\u005bGPU\u005d PCI display detected");
        perfValue(" vendor=",dev.vendor);
        perfValue(" device=",dev.device);
        perfValue(" bus=",dev.bus);
        perfValue(" slot=",dev.slot);
        perfValue(" function=",dev.function);
        perfText("\r\n");
    }
    // Activate only a successfully initialized supported virtual GPU.
    // Other display devices continue using the bootloader framebuffer.
    for(uint32_t i=0;i<displayCount;++i){
        const auto& dev=displayDevices[i];
        if(dev.vendor!=0x1af4||dev.device!=0x1050)continue;
        perfText("\u005bGPU\u005d Initializing VirtIO GPU 2D\r\n");
        if(VirtioGPU::initialize(dev,VGA::width(),VGA::height())){
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FIXTURE)
            if(!VirtioGPU::lifecycle_test(dev,VGA::width(),VGA::height())){
                VirtioGPU::shutdown();
                continue;
            }
#endif
            const Backend backend={{BackendKind::VirtioGPU2D,"virtio-gpu-2d",true,false,false},VirtioGPU::present};
            if(GraphicsBackend::activate(backend)){
                perfText("\u005bGPU\u005d VirtIO GPU 2D scanout ACTIVE\r\n");
                break;
            }
            VirtioGPU::shutdown();
        }
        perfText("\u005bGPU\u005d VirtIO initialization unavailable; retaining software framebuffer\r\n");
    }
    if(GraphicsBackend::info().kind==BackendKind::SoftwareFramebuffer&&VGA::native_rgb32()){
        for(uint32_t i=0;i<displayCount;++i){
            if(displayDevices[i].vendor!=0x80ee||displayDevices[i].device!=0xbeef)continue;
            const bool flipReady=VBEFlip::initialize(displayDevices[i],VGA::framebuffer_address(),W(),H(),VGA::framebuffer_pitch());
            perfText("\u005bVBE-DIAG\u005d");
            perfValue(" stage=",VBEFlip::diagnostic_stage());
            perfValue(" id=",VBEFlip::diagnostic_register(0));
            perfValue(" xres=",VBEFlip::diagnostic_register(1));
            perfValue(" yres=",VBEFlip::diagnostic_register(2));
            perfValue(" bpp=",VBEFlip::diagnostic_register(3));
            perfValue(" enable=",VBEFlip::diagnostic_register(4));
            perfValue(" virtual_width=",VBEFlip::diagnostic_register(6));
            perfValue(" virtual_height=",VBEFlip::diagnostic_register(7));
            perfValue(" xoffset=",VBEFlip::diagnostic_register(8));
            perfValue(" yoffset=",VBEFlip::diagnostic_register(9));
            perfValue(" memory64k=",VBEFlip::diagnostic_register(10));
            perfText("\r\n");
            if(flipReady){
                const Backend backend={{BackendKind::VBEPageFlip,"vbe-pageflip",false,false,false},VBEFlip::present};
                if(GraphicsBackend::activate(backend)){
                    perfText("\u005bGPU\u005d VBE double-page scanout ACTIVE\r\n");
                    perfText("\u005bVBE\u005d RAM shadow");
                    perfValue(" bytes=",VBEFlip::shadow_bytes());
                    perfText("\r\n");
                    break;
                }
            }
        }
    }
    perfText("\u005bGPU\u005d Active backend: ");
    perfText(GraphicsBackend::info().name);
    perfText("\r\n");
    palette();root();
    // Generate the wallpaper once, before any windows or cursor are drawn.
    VGA::reset_clip();
    drawDesktop();
    wallpaperThemeValid=VGA::cache_wallpaper();
    wallpaperThemeInk=inkNight;
    perfText(wallpaperThemeValid?"[GUI] Wallpaper cache ACTIVE\r\n":"[GUI] Wallpaper cache unavailable; clipped image fallback\r\n");
    YuanxiangOS::WindowManager::init({0,topHeight(),W(),workH()-topHeight()},titleH());
    YuanxiangOS::ApplicationManager::init();
    if(YuanxiangOS::SystemServices::bind_host(cancelAppInput)!=YuanxiangOS::Result::Ok ||
       YuanxiangOS::register_pacific_builtins(filesCallbacks,aboutCallbacks)!=YuanxiangOS::Result::Ok){status="App init failed";}
    mx=Mouse::get_x();my=Mouse::get_y();
    left=Mouse::left_button();right=Mouse::right_button();
    dirty=true;
}
void GUI::update(){
    // Take a coherent snapshot without holding interrupts during rendering.
    const auto flags = YuanxiangOS::X86::save_and_disable_interrupts();
    int x=Mouse::get_x(),y=Mouse::get_y();
    bool l=Mouse::left_button(),r=Mouse::right_button();
    const int wheel=Mouse::take_wheel_delta();
    YuanxiangOS::X86::restore_interrupts(flags);
    bool wasLeft=left,wasRight=right;
    const int oldMx=mx,oldMy=my;
    const bool pointerMoved=(x!=mx||y!=my);
    const bool buttonsChanged=(l!=left||r!=right);
    bool allowPartial=!dirty&&!buttonsChanged;
    partialDamage=false;
    if(buttonsChanged)dirty=true;
    mx=x;my=y;left=l;right=r;
    // Preserve existing hover visuals. Only pointer movement wholly outside
    // interactive surfaces may take the cursor-only path.
    if(pointerMoved){
        const auto touches = [](Rect r, int px, int py) {
            return r.w>0&&r.h>0&&px>=r.x&&py>=r.y&&px<r.x+r.w&&py<r.y+r.h;
        };
        bool interactive=drag>=0||pointerTarget||startOpen||context||aboutOpen;
        if(!interactive){
            Rect d=dockRect();
            interactive=touches(d,x,y)||touches(d,oldMx,oldMy);
        }
        if(!interactive){
            for(int i=0;i<appCount();++i){
                if(!visible(i))continue;
                const Rect r=windows[i].r;
                if(touches(r,x,y)||touches(r,oldMx,oldMy)){interactive=true;break;}
            }
        }
        if(interactive){
            dirty=true;
            if(allowPartial&&!startOpen&&!aboutOpen&&!context){
                const Rect dock=dockRect();
                if(touches(dock,x,y)||touches(dock,oldMx,oldMy))addDamage(expanded(dock,20));
                for(int i=0;i<appCount();++i){
                    if(!visible(i))continue;
                    const Rect r=windows[i].r;
                    if(i==drag||touches(r,x,y)||touches(r,oldMx,oldMy))addDamage(expanded(r,20));
                }
            }
        }
    }
    if(left&&!wasLeft&&!right)mouseDown();
    if(drag>=0&&pointerMoved){WM::move(windowHandle(drag),mx-dragX,my-dragY);}
    if(!left&&wasLeft){if(right){drag=-1;pressedId=None;cancelAppInput(pointerTarget);}else mouseUp();}
    if(right&&!wasRight&&!left)rightDown();
if(left&&right&&pointerTarget)cancelAppInput(pointerTarget);
    if(!right&&wasRight&&pointerTarget&&!left){auto h=pointerTarget;pointerTarget=0;sendPointer(h,YuanxiangOS::AppEventType::MouseUp,0);}
    if(pointerMoved&&pointerTarget&&(left||right))sendPointer(pointerTarget,YuanxiangOS::AppEventType::MouseMove,(left?1u:0u)|(right?2u:0u));
    // Route passive mouse movement to the focused application client area.
    // Preserve existing pointer capture while a mouse button is held.
    YuanxiangOS::WindowHandle nextHover=0;
    if(!left&&!right&&!pointerTarget&&!startOpen&&!aboutOpen&&!context&&drag<0&&my>=topHeight()&&my<workH()){
        const auto h=WM::hit_test(mx,my);
        YuanxiangOS::WindowInfo q={};
        if(h&&h==WM::focused()&&WM::query(h,&q)==YuanxiangOS::Result::Ok){
            const Rect client={q.frame.x+1,q.frame.y+titleH()+1,q.client_size.width,q.client_size.height};
            if(hit(client))nextHover=h;
        }
    }
    if(hoverTarget&&hoverTarget!=nextHover&&hoverTarget!=pointerTarget)
        sendPointer(hoverTarget,YuanxiangOS::AppEventType::PointerCancel,0);
    if(nextHover&&(pointerMoved||nextHover!=hoverTarget))sendPointer(nextHover,YuanxiangOS::AppEventType::MouseMove,0);
    hoverTarget=nextHover;
    if(wheel && nextHover){
        YuanxiangOS::AppEvent e={};
        e.type=YuanxiangOS::AppEventType::MouseWheel;
        e.x=mx;e.y=my;
        e.key=wheel>0?1u:0u;
        e.action_id=static_cast<uint32_t>(wheel>0?wheel:-wheel);
        WM::dispatch(nextHover,e);
    }
    for(int i=0;i<64&&Keyboard::has_key();++i){
        dragCache.invalidate();
        partialDamage=false;
        allowPartial=false;
        keyEvent(static_cast<uint8_t>(Keyboard::get_char()));
    }
    AM::flush_pending();AM::update();AM::flush_pending();
    YuanxiangOS::Rect movement={};
    if(WM::take_move_damage(movement)){
        syncWindows();
        if(allowPartial&&!startOpen&&!aboutOpen&&!context&&!Keyboard::has_key()){
            addDamage({movement.x,movement.y,movement.width,movement.height});
        }
    }
    YuanxiangOS::Rect contentDamage={};
    if(WM::take_content_damage(contentDamage)){
        dragCache.invalidate();
        if(allowPartial&&!startOpen&&!aboutOpen&&!context){
            addDamage({contentDamage.x,contentDamage.y,contentDamage.width,contentDamage.height});
        }else partialDamage=false;
        dirty=true;
    }
    if(WM::take_dirty()){
        dragCache.invalidate();
        // Unknown application or window changes require conservative repaint.
        partialDamage=false;
        if(pointerTarget&&(!WM::visible(pointerTarget)||WM::focused()!=pointerTarget))cancelAppInput(pointerTarget);
        if(context==2&&!WM::visible(windowHandle(contextApp)))context=0;
        syncWindows();
    }
#if defined(__x86_64__)
    const uint32_t wallpaperNow=YuanxiangOS::Platform::Clock::ticks();
    const auto load=YuanxiangOS::Runtime::presentation_load();
    if(load.valid)wallpaperPolicy.sample_load(load.elapsed_ns,load.idle_ns,load.invalid_samples);
    else wallpaperPolicy.invalidate_load();
    bool wallpaperBlocked=drag>=0||pointerTarget||startOpen||context||aboutOpen||left||right||pointerMoved||dirty;
    for(int i=0;i<appCount();++i){
        if(visible(i)&&windows[i].state==Maximized){wallpaperBlocked=true;break;}
    }
    const bool budgetBlocked=int32_t(wallpaperBudgetUntil-wallpaperNow)>0;
    const bool cacheAvailable=wallpaperThemeValid&&VGA::true_color()&&!wallpaperAllocationFailed;
    const bool staticRequested=wallpaperPolicy.mode!=Wallpaper::Mode::Automatic||wallpaperPolicy.overloaded()||budgetBlocked||!cacheAvailable;
    const bool wallpaperDue=wallpaperPolicy.advance(YuanxiangOS::Platform::ClockSource::milliseconds(),wallpaperBlocked||wallpaperFrames.building(),cacheAvailable,budgetBlocked);
    if(staticRequested){
        wallpaperFrames.release();
        if(wallpaperAnimated){
            wallpaperAnimated=false;
            dragCache.invalidate();
            partialDamage=false;
            dirty=true;
        }
    }else if(!wallpaperBlocked){
        if(wallpaperDue&&!wallpaperFrames.building()){
            if(!wallpaperFrames.begin(inkNight,W(),H(),Wallpaper::motion_frame(wallpaperPolicy.phase())))wallpaperAllocationFailed=true;
        }
        if(wallpaperFrames.building()){
            const uint32_t sliceStart=YuanxiangOS::Platform::Clock::ticks();
            const bool complete=wallpaperFrames.step(24);
            if(YuanxiangOS::Platform::Clock::ticks()-sliceStart>=3u){
                wallpaperBudgetUntil=YuanxiangOS::Platform::Clock::ticks()+500u;
                wallpaperFrames.cancel();
            }else if(complete){
                wallpaperAnimated=true;
                dragCache.invalidate();
                partialDamage=false;
                dirty=true;
            }
        }
    }
#endif
    if(dirty){
        if(partialDamage){
            addDamage({oldMx,oldMy,8,16});
            addDamage({mx,my,8,16});
        }
        render();
    }else if(pointerMoved){
        VGA::move_cursor(mx,my);
        ++cursorFrames;
    }
    if(drag<0)dragCache.release();
    reportPerformance();
}
void GUI::presentation_step(){
    YuanxiangOS::Process::UserApplication::flush_pending();
    update();
}

void GUI::run(){
#if defined(__x86_64__)
    YuanxiangOS::Runtime::run(&GUI::presentation_step);
#else
    // Preserve the independent legacy i386 runtime.
    YuanxiangOS::Process::Manager::enable_interactive_scheduling();
    while (true) {
        presentation_step();
        if (!YuanxiangOS::Process::Manager::dispatch_one()) {
            asm volatile("hlt" ::: "memory");
        }
    }
#endif
}
