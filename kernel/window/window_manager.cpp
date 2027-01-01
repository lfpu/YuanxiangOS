#include "window_manager.h"
#include "../apps/application_manager.h"

namespace YuanxiangOS {
namespace {
struct Record {
    WindowInfo info;
    Rect restore;
    WindowState before_min;
    AppKind kind;
    bool minimizable, maximizable, resizable, used, retired;
    uint32_t generation;
    char title[64];
};
Record records[WindowManager::Capacity];
WindowHandle order[WindowManager::Capacity];
uint32_t used_count;
WindowHandle active, modal_window, previous_focus;
Rect work;
int32_t title_height;
bool dirty, initialized;
bool move_dirty=false;
bool content_dirty=false;
Rect content_damage={0,0,0,0};
Rect move_damage={0,0,0,0};
int32_t minv(int32_t a,int32_t b){return a<b?a:b;}
int32_t maxv(int32_t a,int32_t b){return a>b?a:b;}
int32_t clamp(int32_t v,int32_t a,int32_t b){return maxv(a,minv(v,b));}
Record* resolve(WindowHandle h){
    uint32_t i=h&255u;
    if(!i||i>WindowManager::Capacity)return nullptr;
    Record& r=records[i-1];
    return r.used&&r.generation==(h>>8)?&r:nullptr;
}
bool visible_record(const Record& r){return r.info.state==WindowState::Normal||r.info.state==WindowState::Maximized;}
void dimensions(Record& r){
    r.info.client_size={maxv(0,r.info.frame.width-2),maxv(0,r.info.frame.height-(r.kind==AppKind::ModalDialog?32:title_height)-2)};
}
void notify(WindowHandle h,AppEventType type){
    Record* r=resolve(h);if(!r)return;
    AppEvent e={};e.type=type;e.window=h;e.width=r->info.client_size.width;e.height=r->info.client_size.height;
    ApplicationManager::dispatch(r->info.owner,e);
}
void set_focus(WindowHandle h){
    if(active==h)return;
    WindowHandle old=active;active=h;
    Record* a=resolve(old);if(a)a->info.focused=false;
    Record* b=resolve(h);if(b)b->info.focused=true;
    notify(old,AppEventType::FocusLost);notify(h,AppEventType::FocusGained);dirty=true;
}
void select_top(){
    if(modal_window&&WindowManager::visible(modal_window)){set_focus(modal_window);return;}
    for(uint32_t i=used_count;i>0;--i)if(WindowManager::visible(order[i-1])){set_focus(order[i-1]);return;}
    set_focus(0);
}
void raise(WindowHandle h){
    uint32_t p=0;while(p<used_count&&order[p]!=h)++p;
    if(p==used_count)return;
    for(;p+1<used_count;++p)order[p]=order[p+1];
    order[used_count-1]=h;dirty=true;
}
}

void WindowManager::init(Rect area,int32_t height){
    if(initialized)return;
    work=area;title_height=height;
    for(uint32_t i=0;i<Capacity;++i)records[i].generation=1;
    initialized=true;dirty=true;
}
Result WindowManager::create(AppInstanceHandle owner,const WindowSpec& spec,WindowHandle* out){
    if(!out)return Result::InvalidArgument;
    *out=0;
    if(!initialized||!owner||!spec.title||spec.size.width<=0||spec.size.height<=0||work.width<=0||work.height<=0)return Result::InvalidArgument;
    ApplicationContext owner_context;
    if(ApplicationManager::query_context(owner,&owner_context)!=Result::Ok)return Result::InvalidHandle;
    for(uint32_t i=0;i<Capacity;++i)if(records[i].used&&records[i].info.owner==owner)return Result::Duplicate;
    if(spec.kind==AppKind::ModalDialog&&modal_window)return Result::Busy;
    uint32_t i=0;while(i<Capacity&&(records[i].used||records[i].retired))++i;
    if(i==Capacity)return Result::CapacityExceeded;
    Record& r=records[i];WindowHandle h=(r.generation<<8)|(i+1);
    int32_t w=minv(spec.size.width,maxv(1,work.width-16)),height=minv(spec.size.height,maxv(1,work.height-12));
    r.info={h,owner,{work.x+(work.width-w)/2,work.y+(work.height-height)/2,w,height},{},WindowState::Hidden,false};
    r.restore=r.info.frame;r.before_min=WindowState::Normal;r.kind=spec.kind;
    r.minimizable=spec.minimizable;r.maximizable=spec.maximizable;r.resizable=spec.resizable;r.used=true;
    uint32_t n=0;while(n<63&&spec.title[n]){r.title[n]=spec.title[n];++n;}r.title[n]=0;
    dimensions(r);order[used_count++]=h;*out=h;return Result::Ok;
}
Result WindowManager::query(WindowHandle h,WindowInfo* out){
    if(!out)return Result::InvalidArgument;
    *out={};Record* r=resolve(h);if(!r)return Result::InvalidHandle;
    *out=r->info;return Result::Ok;
}
Result WindowManager::show(WindowHandle h){
    Record* r=resolve(h);if(!r)return Result::InvalidHandle;
    if(r->info.state!=WindowState::Hidden)return Result::Busy;
    if(r->kind==AppKind::ModalDialog){if(modal_window)return Result::Busy;previous_focus=active;modal_window=h;}
    r->info.state=WindowState::Normal;dirty=true;return Result::Ok;
}
Result WindowManager::focus(WindowHandle h){
    if(!resolve(h))return Result::InvalidHandle;
    if(!visible(h)||(modal_window&&modal_window!=h))return Result::Busy;
    raise(h);set_focus(h);return Result::Ok;
}
Result WindowManager::destroy(WindowHandle h,AppInstanceHandle owner){
    Record* r=resolve(h);if(!r)return Result::InvalidHandle;
    if(r->info.owner!=owner)return Result::PermissionDenied;
    bool was_modal=modal_window==h;
    if(was_modal)modal_window=0;
    uint32_t p=0;while(p<used_count&&order[p]!=h)++p;
    if(p<used_count){for(;p+1<used_count;++p)order[p]=order[p+1];--used_count;}
    r->used=false;r->info.focused=false;
    if(r->generation==0xFFFFFFu)r->retired=true;else ++r->generation;
    if(active==h){active=0;if(was_modal&&visible(previous_focus))focus(previous_focus);else select_top();}
    if(was_modal)previous_focus=0;
    dirty=true;return Result::Ok;
}

Result WindowManager::minimize(WindowHandle h){
    Record* r=resolve(h);if(!r)return Result::InvalidHandle;
    if(!r->minimizable)return Result::Unsupported;
    if(r->info.state==WindowState::Minimized)return Result::Ok;
    if(!visible(h)||modal_window)return Result::Busy;
    r->before_min=r->info.state;r->info.state=WindowState::Minimized;
    notify(h,AppEventType::Minimized);if(active==h)select_top();dirty=true;return Result::Ok;
}
Result WindowManager::restore(WindowHandle h){
    Record* r=resolve(h);if(!r)return Result::InvalidHandle;
    if(modal_window&&modal_window!=h)return Result::Busy;
    if(r->info.state==WindowState::Hidden)return Result::Busy;
    if(r->info.state==WindowState::Minimized){r->info.state=r->before_min;notify(h,AppEventType::Restored);dirty=true;}
    return focus(h);
}
Result WindowManager::toggle_maximize(WindowHandle h){
    Record* r=resolve(h);if(!r)return Result::InvalidHandle;
    if(!r->maximizable)return Result::Unsupported;
    if(!visible(h)||modal_window)return Result::Busy;
    if(r->info.state==WindowState::Maximized){r->info.frame=r->restore;r->info.state=WindowState::Normal;}
    else{r->restore=r->info.frame;r->info.frame=work;r->info.state=WindowState::Maximized;}
    dimensions(*r);notify(h,AppEventType::Resize);
    notify(h,r->info.state==WindowState::Maximized?AppEventType::Maximized:AppEventType::Restored);
    dirty=true;return Result::Ok;
}
Result WindowManager::move(WindowHandle h,int32_t x,int32_t y){
    Record* r=resolve(h);if(!r)return Result::InvalidHandle;
    if(r->kind==AppKind::ModalDialog||r->info.state!=WindowState::Normal||modal_window)return Result::Unsupported;
    Rect& f=r->info.frame;
    const int32_t nx=clamp(x,work.x,work.x+work.width-f.width);
    const int32_t ny=clamp(y,work.y,work.y+work.height-f.height);
    // Avoid invalidating the desktop when the frame has not moved.
    if(f.x==nx && f.y==ny)return Result::Ok;
    const int32_t left=minv(f.x,nx)-20;
    const int32_t top=minv(f.y,ny)-20;
    const int32_t right=maxv(f.x,nx)+f.width+20;
    const int32_t bottom=maxv(f.y,ny)+f.height+20;
    if(!move_dirty){
        move_damage={left,top,right-left,bottom-top};
    }else{
        const int32_t x1=minv(left,move_damage.x);
        const int32_t y1=minv(top,move_damage.y);
        const int32_t x2=maxv(right,move_damage.x+move_damage.width);
        const int32_t y2=maxv(bottom,move_damage.y+move_damage.height);
        move_damage={x1,y1,x2-x1,y2-y1};
    }
    move_dirty=true;
    f.x=nx;
    f.y=ny;
    return Result::Ok;
}
Result WindowManager::request_close(WindowHandle h){
    Record* r=resolve(h);if(!r)return Result::InvalidHandle;
    return ApplicationManager::request_close(r->info.owner);
}
WindowHandle WindowManager::focused(){return active;}
WindowHandle WindowManager::modal(){return modal_window;}
WindowHandle WindowManager::hit_test(int32_t x,int32_t y){
    for(uint32_t i=used_count;i>0;--i){
        WindowHandle h=order[i-1];if(modal_window&&h!=modal_window)continue;
        Record* r=resolve(h);if(!r||!visible_record(*r))continue;
        const Rect& f=r->info.frame;
        if(x>=f.x&&y>=f.y&&x<f.x+f.width&&y<f.y+f.height)return h;
    }
    return 0;
}
WindowHandle WindowManager::at_z(uint32_t i){return i<used_count?order[i]:0;}
uint32_t WindowManager::count(){return used_count;}
const char* WindowManager::title(WindowHandle h){Record* r=resolve(h);return r?r->title:"";}
Result WindowManager::set_title(WindowHandle h, AppInstanceHandle owner, const char* title) {
    Record* r = resolve(h);
    if (!r) return Result::InvalidHandle;
    if (!owner || r->info.owner != owner) return Result::PermissionDenied;
    if (!title || !title[0]) return Result::InvalidArgument;
    uint32_t n = 0;
    while (n < 63 && title[n]) { r->title[n] = title[n]; ++n; }
    r->title[n] = 0;
    dirty = true;
    return Result::Ok;
}
bool WindowManager::visible(WindowHandle h){Record* r=resolve(h);return r&&visible_record(*r);}
Result WindowManager::dispatch(WindowHandle h,AppEvent e){
    Record* r=resolve(h);if(!r)return Result::InvalidHandle;
    if(e.type!=AppEventType::PointerCancel&&(!visible_record(*r)||(modal_window&&modal_window!=h)))return Result::Busy;
    if((e.type==AppEventType::KeyDown||e.type==AppEventType::KeyUp||e.type==AppEventType::TextInput)&&active!=h)return Result::Busy;
    e.window=h;
    if(e.type==AppEventType::MouseMove||e.type==AppEventType::MouseDown||e.type==AppEventType::MouseUp||e.type==AppEventType::MouseWheel){
        e.x-=r->info.frame.x+1;
        e.y-=r->info.frame.y+(r->kind==AppKind::ModalDialog?32:title_height)+1;
    }
    return ApplicationManager::dispatch(r->info.owner,e);
}
void WindowManager::invalidate(WindowHandle h){
    const Record* record=resolve(h);
    if(!record||!visible_record(*record))return;
    if(record->kind==AppKind::ModalDialog){dirty=true;return;}
    const Rect& frame=record->info.frame;
    const Rect region={frame.x-20,frame.y-20,frame.width+40,frame.height+40};
    if(!content_dirty){content_damage=region;}
    else{
        const int32_t x=minv(content_damage.x,region.x);
        const int32_t y=minv(content_damage.y,region.y);
        const int32_t right=maxv(content_damage.x+content_damage.width,region.x+region.width);
        const int32_t bottom=maxv(content_damage.y+content_damage.height,region.y+region.height);
        content_damage={x,y,right-x,bottom-y};
    }
    content_dirty=true;
}
bool WindowManager::take_dirty(){bool result=dirty;dirty=false;return result;}

} // namespace YuanxiangOS

namespace YuanxiangOS {
bool WindowManager::take_move_damage(Rect& damage){
    if(!move_dirty)return false;
    damage=move_damage;
    move_dirty=false;
    move_damage={0,0,0,0};
    return true;
}
}

namespace YuanxiangOS {
bool WindowManager::take_content_damage(Rect& damage){
    if(!content_dirty)return false;
    damage=content_damage;
    content_dirty=false;
    content_damage={0,0,0,0};
    return true;
}
}
