// Standalone host integration test; intentionally excluded from kernel build.
#include "system_services.h"
#include "../window/window_manager.h"
#include "../vga.h"
#include <assert.h>
#include <stdio.h>
using namespace YuanxiangOS;
using AM=ApplicationManager;
using WM=WindowManager;
static unsigned creates,starts,destroys,inputs;
static FileHandle file;
static ApplicationContext saved;
static bool fail_start;
int VGA::width(){return 1920;}
int VGA::height(){return 1080;}
int VGA::bits_per_pixel(){return 32;}
bool VGA::true_color(){return true;}
void VGA::set_rgb(int,int,uint32_t){}
uint32_t VGA::get_rgb(int,int){return 0;}
void VGA::fill_rgb(int,int,int,int,uint32_t){}
void VGA::draw_char(int,int,char,uint8_t){}
static void cancel(WindowHandle){}
static Result create(Application& a,ApplicationContext&){++creates;*static_cast<unsigned*>(a.state)=123;return Result::Ok;}
static Result start(Application&,ApplicationContext& c){++starts;saved=c;assert(c.services->open_file(c,"/README.TXT",&file)==Result::Ok);return fail_start?Result::Failed:Result::Ok;}
static void draw(Application&,const ApplicationContext& c,const DrawContext&){assert(c.services->fill_rect(c,{0,0,10,10},0xffffff)==Result::Ok);}
static void event(Application& a,ApplicationContext&,const AppEvent& e){if(e.type==AppEventType::KeyDown){assert(*static_cast<unsigned*>(a.state)==123);++inputs;}}
static void destroy(Application&,ApplicationContext&){++destroys;}
int main(){
    WM::init({0,28,1920,960},44);
    assert(SystemServices::bind_host(cancel)==Result::Ok);
    ApplicationDescriptor d={10,"Test","Test",IconId::Generic,AppKind::NormalWindow,{760,420},{300,120},sizeof(unsigned),alignof(unsigned),true,true,false,true,true,create,start,draw,event,nullptr,nullptr,destroy};
    assert(AM::register_app(d)==Result::Ok);
    assert(AM::register_app(d)==Result::Duplicate);
    AppInstanceHandle h=0;assert(AM::launch(10,&h)==Result::Ok&&h);
    WindowHandle w=saved.window;WindowInfo q;
    assert(WM::query(w,&q)==Result::Ok&&q.owner==h&&q.focused);
    AppInstanceHandle again=0;assert(AM::launch(10,&again)==Result::Ok&&again==h&&creates==1&&starts==1);
    FileInfo list[32];uint32_t n=0;bool truncated=false;
    assert(saved.services->list_files(saved,"/",list,32,&n,&truncated)==Result::Ok&&n==3&&!truncated);
    char buffer[64];assert(saved.services->read_file(saved,file,buffer,sizeof(buffer),&n)==Result::Ok&&n>0);
    assert(saved.services->fill_rect(saved,{0,0,1,1},0)==Result::PermissionDenied);
    assert(SystemServices::begin_draw(w,{q.frame.x+1,q.frame.y+45,q.client_size.width,q.client_size.height})==Result::Ok);
    AM::draw(w,{w,q.client_size,true,false});SystemServices::end_draw();
    assert(WM::toggle_maximize(w)==Result::Ok);
    assert(WM::query(w,&q)==Result::Ok&&q.frame.width==1920&&q.frame.height==960);
    assert(AM::minimize(h)==Result::Ok);
    AppEvent e={};e.type=AppEventType::KeyDown;e.key='a';
    assert(WM::dispatch(w,e)==Result::Busy&&inputs==0);
    assert(AM::restore(h)==Result::Ok);
    assert(WM::query(w,&q)==Result::Ok&&q.state==WindowState::Maximized);
    assert(WM::dispatch(w,e)==Result::Ok&&inputs==1);
    ApplicationContext old=saved;FileHandle old_file=file;
    assert(AM::request_close(h)==Result::Ok&&destroys==1);
    assert(WM::query(w,&q)==Result::InvalidHandle&&WM::count()==0);
    assert(AM::request_close(h)==Result::InvalidHandle);
    assert(AM::launch(10,&again)==Result::Ok&&again!=h&&saved.window!=w);
    assert(saved.services->read_file(saved,old_file,buffer,sizeof(buffer),&n)==Result::InvalidHandle);
    assert(old.services->read_file(old,old_file,buffer,sizeof(buffer),&n)==Result::InvalidHandle);
    assert(AM::request_close(again)==Result::Ok);
    fail_start=true;assert(AM::launch(10,&again)==Result::Failed&&again==0&&WM::count()==0&&destroys==3);
    puts("T04 host integration assertions passed");return 0;
}
