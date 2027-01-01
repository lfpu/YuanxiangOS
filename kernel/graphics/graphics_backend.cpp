#include "graphics_backend.h"

namespace YuanxiangOS {
namespace Graphics {
namespace {
const Backend software={
    {BackendKind::SoftwareFramebuffer,"software",false,false,false},
    nullptr
};
Backend active=software;
}

void GraphicsBackend::initialize(){use_software();}
const BackendInfo& GraphicsBackend::info(){return active.info;}
void GraphicsBackend::use_software(){active=software;}

bool GraphicsBackend::activate(const Backend& backend){
    if(!backend.present||!backend.info.name||backend.info.kind==BackendKind::SoftwareFramebuffer)return false;
    active=backend;
    return true;
}

bool GraphicsBackend::present(const uint32_t* pixels,int stride,int x,int y,int w,int h){
    if(!active.present)return false;
    if(active.present(pixels,stride,x,y,w,h))return true;
    use_software();
    return false;
}

}
}
