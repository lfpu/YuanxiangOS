#include "pacific_builtin.h"
#include "../loader/application_discovery.h"

namespace GraphOS {
namespace {
Result register_builtin(AppId id,const char* name,const char* title,IconId icon,AppKind kind,Size normal,Size compact,const PacificBuiltinCallbacks& cb){
    const bool regular=kind==AppKind::NormalWindow;
    const ApplicationDescriptor descriptor={id,name,title,icon,kind,normal,compact,0,1,true,true,false,regular,regular,cb.create,cb.start,cb.draw,cb.event,nullptr,nullptr,cb.destroy};
    return ApplicationManager::register_app(descriptor);
}
}
Result register_pacific_builtins(const PacificBuiltinCallbacks& terminal,const PacificBuiltinCallbacks& files,const PacificBuiltinCallbacks& about){
    Result r=register_builtin(TerminalAppId,"Terminal","GraphOS Terminal",IconId::Terminal,AppKind::NormalWindow,{760,420},{1920,1080},terminal);
    if(r!=Result::Ok)return r;
    r=register_builtin(FilesAppId,"Files","Files",IconId::Files,AppKind::NormalWindow,{960,600},{1920,1080},files);
    if(r!=Result::Ok)return r;
    r=register_builtin(AboutAppId,"About","About GraphOS",IconId::About,AppKind::ModalDialog,{320,160},{320,160},about);
    if(r!=Result::Ok)return r;
    // Discover independent applications before the desktop starts routing input.
    if (!Loader::module_self_test()) return Result::Failed;
    Loader::discover_applications();
    return Result::Ok;
}
} // namespace GraphOS
