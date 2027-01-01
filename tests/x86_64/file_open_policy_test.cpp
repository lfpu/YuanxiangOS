#include "../../kernel/apps/file_open_policy.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace YuanxiangOS;
namespace P=FileOpenPolicy;
namespace {
const uint8_t payload[]={0x7f,'E','L','F'};
const FS::Entry terminal={"Terminal.xap",payload,sizeof(payload),false,nullptr,0};
const FS::Entry colors={"ColorDemo.XAP",payload,sizeof(payload),false,nullptr,0};
unsigned lookups=0;
AppId resolve(const FS::Entry* entry){
    ++lookups;
    if(entry==&terminal)return 6;
    if(entry==&colors)return 5;
    return 0;
}
void expect(const FS::Entry* entry,P::Action action,AppId id=0){
    const auto result=P::decide(entry,resolve);
    assert(result.action==action && result.app_id==id);
}
}
int main(){
    expect(&terminal,P::Action::Launch,6);
    expect(&colors,P::Action::Launch,5);
    const FS::Entry copied=terminal;
    expect(&copied,P::Action::NotLaunchable);
    for(const char* name:{"Counter.xap","UserProbe.xap","SSHService.xap","ShellWorker.xap","HTTPService.xap","WebManagement.xap","Unknown.XaP"}){
        const FS::Entry file={name,payload,sizeof(payload),false,nullptr,0};
        expect(&file,P::Action::NotLaunchable);
    }
    std::puts("PASS: registered identity, case-insensitive extension and background/legacy rejection");
    const unsigned before=lookups;
    for(const char* name:{"README.TXT","NOTES.TXT","Terminal.xap.txt","Terminal.gapp",".xap","xap","a"}){
        const FS::Entry file={name,payload,sizeof(payload),false,nullptr,0};
        expect(&file,P::Action::Preview);
    }
    const FS::Entry directory={"Folder.xap",nullptr,0,true,nullptr,0};
    expect(&directory,P::Action::Directory);
    const FS::Entry empty={"Empty.TXT",nullptr,0,false,nullptr,0};
    expect(&empty,P::Action::Preview);
    expect(nullptr,P::Action::Invalid);
    const FS::Entry broken={"Broken.TXT",nullptr,1,false,nullptr,0};
    expect(&broken,P::Action::Invalid);
    const FS::Entry noimage={"Broken.xap",nullptr,0,false,nullptr,0};
    expect(&noimage,P::Action::NotLaunchable);
    assert(lookups==before);
    assert(P::decide(&terminal,nullptr).action==P::Action::NotLaunchable);
    std::puts("PASS: ordinary text preview, directory navigation and fail-closed invalid entries");
    std::puts("File open policy acceptance PASS");
}
