#include "../../kernel/apps/file_display_policy.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace YuanxiangOS;
namespace D=FileDisplayPolicy;
namespace P=FileOpenPolicy;
namespace {
const uint8_t payload[]={0x7f,'E','L','F'};
const FS::Entry apps[]={
    {"Counter.xap",payload,sizeof(payload),false,nullptr,0},
    {"UserProbe.xap",payload,sizeof(payload),false,nullptr,0},
    {"CounterUser.xap",payload,sizeof(payload),false,nullptr,0},
    {"ColorDemo.xap",payload,sizeof(payload),false,nullptr,0},
    {"Terminal.xap",payload,sizeof(payload),false,nullptr,0},
    {"SSHService.xap",payload,sizeof(payload),false,nullptr,0},
    {"ShellWorker.xap",payload,sizeof(payload),false,nullptr,0},
    {"HTTPService.xap",payload,sizeof(payload),false,nullptr,0},
    {"WebManagement.xap",payload,sizeof(payload),false,nullptr,0}
};
const FS::Entry* lookup(const char* path){
    constexpr char prefix[]="/Applications/";
    if(std::strncmp(path,prefix,sizeof(prefix)-1))return nullptr;
    for(const auto& e:apps)if(!std::strcmp(path+sizeof(prefix)-1,e.name))return &e;
    return nullptr;
}
AppId resolve(const FS::Entry* e){
    for(unsigned i=2;i<=4;++i)if(e==&apps[i])return static_cast<AppId>(i+2);
    return 0;
}
void expect(const FS::Entry* entry,D::Kind kind,P::Action action){
    auto decision=P::decide(entry,resolve);
    assert(decision.action==action);
    assert(D::classify(entry,decision,lookup)==kind);
}
}
int main(){
    using K=D::Kind;
    using A=P::Action;
    const K expected[]={K::Diagnostic,K::Diagnostic,K::Application,K::Application,K::Application,K::Service,K::System,K::Service,K::Service};
    for(unsigned i=0;i<sizeof(apps)/sizeof(apps[0]);++i){
        expect(&apps[i],expected[i],i>=2&&i<=4?A::Launch:A::NotLaunchable);
        const FS::Entry copy=apps[i];
        expect(&copy,K::Package,A::NotLaunchable);
    }
    const FS::Entry text={"README.TxT",payload,sizeof(payload),false,nullptr,0};
    const FS::Entry directory={"Folder.xap",nullptr,0,true,nullptr,0};
    const FS::Entry unknown={"Other.XAP",payload,sizeof(payload),false,nullptr,0};
    const FS::Entry generic={"Data.bin",payload,sizeof(payload),false,nullptr,0};
    const FS::Entry broken={"Broken.txt",nullptr,1,false,nullptr,0};
    expect(&text,K::TextDocument,A::Preview);
    expect(&directory,K::Folder,A::Directory);
    expect(&unknown,K::Package,A::NotLaunchable);
    expect(&generic,K::File,A::Preview);
    expect(&broken,K::File,A::Invalid);
    expect(nullptr,K::File,A::Invalid);
    assert(D::classify(&apps[5],P::decide(&apps[5],resolve),nullptr)==K::Package);
    const char* names[]={"File","Folder","Application","Service","System","Diagnostic","Text Document","Package"};
    for(unsigned i=0;i<8;++i)assert(!std::strcmp(D::label(static_cast<K>(i)),names[i]));
    std::puts("PASS: file display categories, labels, canonical identity and unchanged launch permissions");
}
