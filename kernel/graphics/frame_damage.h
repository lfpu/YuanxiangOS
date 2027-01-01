#ifndef YUANXIANGOS_FRAME_DAMAGE_H
#define YUANXIANGOS_FRAME_DAMAGE_H
#include <stdint.h>

namespace YuanxiangOS {
namespace Graphics {

// Compare the desired frame against a RAM shadow of the target scanout page.
// The VRAM itself is never read. Track differences in 16-pixel blocks to
// avoid expensive writes of unchanged pixels and unchanged wallpaper.
class FrameDamage {
public:
    static constexpr int BlockPixels=16;
    static bool changed(const uint32_t* source,const uint32_t* shadow,int count){
        for(int i=0;i<count;++i){
            if(source[i]!=shadow[i])return true;
        }
        return false;
    }
};

}
}
#endif
