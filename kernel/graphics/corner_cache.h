#ifndef YUANXIANGOS_CORNER_CACHE_H
#define YUANXIANGOS_CORNER_CACHE_H
#include <stdint.h>

namespace YuanxiangOS {
namespace Graphics {

// Cache the exact 4x4 supersampled coverage used by the original renderer.
// A single quadrant is sufficient because coverage is symmetric.
class CornerCache {
    static constexpr int Limit=32;
    static uint8_t coverage(int radius,int dx,int dy){
        int covered=0;
        const int rr=radius*8;
        for(int sy=1;sy<8;sy+=2){
            for(int sx=1;sx<8;sx+=2){
                const int x=dx*8+sx,y=dy*8+sy;
                if(x*x+y*y<=rr*rr)++covered;
            }
        }
        return static_cast<uint8_t>(covered);
    }
public:
    static uint8_t get(int radius,int dx,int dy){
        if(radius<=0)return 16;
        if(dx>=0)dx=-dx-1;
        if(dy>=0)dy=-dy-1;
        if(radius>Limit||dx<-radius||dy<-radius)return coverage(radius,dx,dy);
        static uint8_t masks[Limit+1][Limit*Limit];
        static bool ready[Limit+1];
        if(!ready[radius]){
            for(int y=0;y<radius;++y){
                for(int x=0;x<radius;++x){
                    masks[radius][y*Limit+x]=coverage(radius,x-radius,y-radius);
                }
            }
            ready[radius]=true;
        }
        return masks[radius][(dy+radius)*Limit+dx+radius];
    }
};

}
}
#endif
