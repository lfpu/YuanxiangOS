#include "system_services.h"
#include "../window/window_manager.h"
#include "../fs.h"
#include "../vga.h"

namespace YuanxiangOS {
namespace {
using WM = WindowManager;
using AM = ApplicationManager;
struct FileSlot { FS::Handle file; AppInstanceHandle owner; uint32_t generation; bool retired; };
FileSlot files[64];
WindowHandle drawing_window;
Rect clip;

bool valid_context(const ApplicationContext& c){
    ApplicationContext actual;
    return AM::query_context(c.instance,&actual)==Result::Ok && actual.app_id==c.app_id && actual.window==c.window && actual.services==c.services;
}
Result query(const ApplicationContext& c,WindowInfo* out){
    if(!valid_context(c))return Result::InvalidHandle;
    return WM::query(c.window,out);
}
Result close_app(const ApplicationContext& c){return valid_context(c)?AM::request_close(c.instance):Result::InvalidHandle;}
Result invalidate(const ApplicationContext& c){if(!valid_context(c))return Result::InvalidHandle;WM::invalidate(c.window);return Result::Ok;}
Result system_info(SystemInfo* out){if(!out)return Result::InvalidArgument;*out={uint32_t(VGA::width()),uint32_t(VGA::height()),uint32_t(VGA::bits_per_pixel()),VGA::true_color()};return Result::Ok;}
bool valid_path(const char* p){
    if(!p||p[0]!='/')return false;
    uint32_t segment=0;
    for(uint32_t i=1;i<256;++i){if(!p[i])return true;if(p[i]=='/')segment=0;else if(++segment>31)return false;}
    return false;
}
void copy_info(const FS::Entry& e,FileInfo& out){
    uint32_t i=0;while(i<31&&e.name[i]){out.name[i]=e.name[i];++i;}
    out.name[i]=0;out.size=e.size;out.is_directory=e.is_directory;
}
Result list_files(const ApplicationContext& c,const char* path,FileInfo* out,uint32_t cap,uint32_t* written,bool* truncated){
    if(!written||!truncated)return Result::InvalidArgument;
    *written=0;*truncated=false;
    if(!valid_context(c))return Result::InvalidHandle;
    if(!valid_path(path)||(!out&&cap))return Result::InvalidArgument;
    const FS::Entry* e=FS::find(path);if(!e)return Result::NotFound;
    if(!e->is_directory)return Result::InvalidArgument;
    uint32_t n=e->child_count<cap?e->child_count:cap;
    for(uint32_t i=0;i<n;++i)copy_info(e->children[i],out[i]);
    *written=n;*truncated=n<e->child_count;return Result::Ok;
}
Result stat_file(const ApplicationContext& c,const char* path,FileInfo* out){
    if(!valid_context(c))return Result::InvalidHandle;
    if(!out||!valid_path(path))return Result::InvalidArgument;
    const FS::Entry* e=FS::find(path);if(!e)return Result::NotFound;
    copy_info(*e,*out);return Result::Ok;
}
FileSlot* resolve_file(FileHandle h,AppInstanceHandle owner){
    uint32_t i=h&255u;if(!i||i>64)return nullptr;
    FileSlot& f=files[i-1];return f.owner==owner&&owner&&f.generation==(h>>8)?&f:nullptr;
}
void release(FileSlot& f){f.owner=0;f.file={};if(f.generation==0xFFFFFFu)f.retired=true;else ++f.generation;}
Result open_file(const ApplicationContext& c,const char* path,FileHandle* out){
    if(!out)return Result::InvalidArgument;
    *out=0;if(!valid_context(c))return Result::InvalidHandle;
    if(!valid_path(path))return Result::InvalidArgument;
    const FS::Entry* e=FS::find(path);if(!e)return Result::NotFound;
    if(e->is_directory)return Result::InvalidArgument;
    uint32_t owned=0,index=64;
    for(uint32_t i=0;i<64;++i){if(files[i].owner==c.instance)++owned;if(!files[i].owner&&!files[i].retired&&index==64)index=i;}
    if(owned>=8||index==64)return Result::CapacityExceeded;
    FileSlot& f=files[index];if(!FS::open(path,&f.file))return Result::Failed;
    if(!f.generation)f.generation=1;
    f.owner=c.instance;*out=(f.generation<<8)|(index+1);return Result::Ok;
}
Result read_file(const ApplicationContext& c,FileHandle h,void* buffer,uint32_t cap,uint32_t* read){
    if(!read)return Result::InvalidArgument;
    *read=0;if(!valid_context(c))return Result::InvalidHandle;
    FileSlot* f=resolve_file(h,c.instance);if(!f)return Result::InvalidHandle;
    if(!buffer&&cap)return Result::InvalidArgument;
    if(cap)*read=FS::read(&f->file,buffer,cap);
    return Result::Ok;
}
Result close_file(const ApplicationContext& c,FileHandle h){
    if(!valid_context(c))return Result::InvalidHandle;
    FileSlot* f=resolve_file(h,c.instance);if(!f)return Result::InvalidHandle;
    release(*f);return Result::Ok;
}

bool draw_allowed(const ApplicationContext& c){return drawing_window&&c.window==drawing_window&&valid_context(c);}
int32_t minv(int32_t a,int32_t b){return a<b?a:b;}
int32_t maxv(int32_t a,int32_t b){return a>b?a:b;}
bool bounded(int32_t n){return n>=-8192&&n<=8192;}
bool valid_rect(Rect r){return bounded(r.x)&&bounded(r.y)&&r.width>=0&&r.width<=8192&&r.height>=0&&r.height<=8192;}
void pixel(int32_t x,int32_t y,uint32_t rgb){if(x>=0&&y>=0&&x<clip.width&&y<clip.height)VGA::set_rgb(clip.x+x,clip.y+y,rgb&0xFFFFFFu);}
Result fill_rect(const ApplicationContext& c,Rect r,uint32_t rgb){
    if(!draw_allowed(c))return Result::PermissionDenied;
    if(!valid_rect(r))return Result::InvalidArgument;
    int32_t x=maxv(0,r.x),y=maxv(0,r.y),right=minv(clip.width,r.x+r.width),bottom=minv(clip.height,r.y+r.height);
    if(right>x&&bottom>y)VGA::fill_rgb(clip.x+x,clip.y+y,right-x,bottom-y,rgb&0xFFFFFFu);
    return Result::Ok;
}
Result draw_rect(const ApplicationContext& c,Rect r,uint32_t rgb){
    if(!draw_allowed(c))return Result::PermissionDenied;
    if(!valid_rect(r))return Result::InvalidArgument;
    if(!r.width||!r.height)return Result::Ok;
    for(int32_t x=maxv(0,r.x);x<minv(clip.width,r.x+r.width);++x){pixel(x,r.y,rgb);pixel(x,r.y+r.height-1,rgb);}
    for(int32_t y=maxv(0,r.y);y<minv(clip.height,r.y+r.height);++y){pixel(r.x,y,rgb);pixel(r.x+r.width-1,y,rgb);}
    return Result::Ok;
}
Result draw_line(const ApplicationContext& c,int32_t x,int32_t y,int32_t x2,int32_t y2,uint32_t rgb){
    if(!draw_allowed(c))return Result::PermissionDenied;
    if(!bounded(x)||!bounded(y)||!bounded(x2)||!bounded(y2))return Result::InvalidArgument;
    int32_t dx=x2>x?x2-x:x-x2,dy=y2>y?y-y2:y2-y,sx=x<x2?1:-1,sy=y<y2?1:-1,err=dx+dy;
    for(;;){pixel(x,y,rgb);if(x==x2&&y==y2)break;int32_t e=2*err;if(e>=dy){err+=dy;x+=sx;}if(e<=dx){err+=dx;y+=sy;}}
    return Result::Ok;
}
Result rounded_rect(const ApplicationContext& c,Rect r,int32_t radius,uint32_t rgb){
    if(!draw_allowed(c))return Result::PermissionDenied;
    if(!valid_rect(r)||radius<0)return Result::InvalidArgument;
    radius=minv(radius,minv(r.width,r.height)/2);
    for(int32_t y=maxv(0,r.y);y<minv(clip.height,r.y+r.height);++y){
        for(int32_t x=maxv(0,r.x);x<minv(clip.width,r.x+r.width);++x){
            int32_t px=x-r.x,py=y-r.y;
            int32_t dx=px<radius?radius-1-px:px>=r.width-radius?px-(r.width-radius):0;
            int32_t dy=py<radius?radius-1-py:py>=r.height-radius?py-(r.height-radius):0;
            if(dx*dx+dy*dy<=radius*radius)pixel(x,y,rgb);
        }
    }
    return Result::Ok;
}

// Direct grayscale glyph blending preserves the existing RGB background.
// Retain the SDK's fixed eight-pixel advance and clip to the owned client.
Result draw_text(const ApplicationContext& c,int32_t x,int32_t y,const char* text,uint32_t rgb){
    if(!draw_allowed(c))return Result::PermissionDenied;
    if(!text||!bounded(x)||!bounded(y))return Result::InvalidArgument;
    const int height=VGA::ui_font_height(true);
    for(uint32_t i=0;i<1024&&text[i]&&x<clip.width;++i,x+=8){
        if(x<0||y<0||x+8>clip.width||y+height>clip.height)continue;
        // Preserve the eight-pixel SDK advance while using proportional UI glyphs.
        const int advance=VGA::ui_char_width(text[i]);
        if(advance>8||y<2){
            VGA::draw_ui_char_rgb(clip.x+x,clip.y+y,text[i],rgb,true,8,height);
        }else{
            const int offset=(8-advance)/2;
            VGA::draw_ui_char_rgb(clip.x+x+offset,clip.y+y-2,text[i],rgb,false,8-offset,height+2);
        }
    }
    return Result::Ok;
}

const AppServices services={query,close_app,invalidate,system_info,fill_rect,draw_rect,draw_text,rounded_rect,draw_line,list_files,stat_file,open_file,read_file,close_file};
Result create_window(const ApplicationContext& c,const ApplicationDescriptor& d,WindowHandle* out){
    bool compact=VGA::height()<300||VGA::width()<400;
    Size size=compact?d.compact_size:d.default_size;
    if(d.kind==AppKind::NormalWindow){
        // Descriptor dimensions are upper bounds; retain Pacific screen margins.
        size.width=minv(size.width,VGA::width()-(compact?16:(d.icon==IconId::Terminal?64:48)));
        if(compact)size.height=minv(size.height,VGA::height()-80);
    }
    WindowSpec spec={d.window_title,size,d.kind,d.minimizable,d.maximizable,d.resizable};
    return WM::create(c.instance,spec,out);
}
void destroy_window(WindowHandle h,AppInstanceHandle owner){WM::destroy(h,owner);}
}

const AppServices& SystemServices::interface(){return services;}
Result SystemServices::bind_host(void (*cancel_input)(WindowHandle)){
    ApplicationHost host={&services,create_window,WM::show,WM::focus,WM::minimize,WM::restore,WM::visible,cancel_input,release_resources,destroy_window,WM::invalidate};
    return AM::bind_host(host);
}
Result SystemServices::begin_draw(WindowHandle h,Rect client){
    if(drawing_window)return Result::Busy;
    WindowInfo w;if(WM::query(h,&w)!=Result::Ok||!WM::visible(h))return Result::InvalidHandle;
    const Rect expected={w.frame.x+1,w.frame.y+w.frame.height-w.client_size.height-1,w.client_size.width,w.client_size.height};
    if(!valid_rect(client)||client.x!=expected.x||client.y!=expected.y||client.width!=expected.width||client.height!=expected.height)return Result::InvalidArgument;
    clip=client;drawing_window=h;return Result::Ok;
}
void SystemServices::end_draw(){drawing_window=0;clip={};}
void SystemServices::release_resources(AppInstanceHandle owner){if(owner)for(uint32_t i=0;i<64;++i)if(files[i].owner==owner)release(files[i]);}

} // namespace YuanxiangOS
