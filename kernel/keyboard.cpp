// kernel/keyboard.cpp
#include "keyboard.h"
#include "idt.h"
#include "port.h"

volatile uint8_t Keyboard::queue_head=0;
volatile uint8_t Keyboard::queue_tail=0;
volatile char Keyboard::key_queue[64];
static bool extended=false, leftShift=false, rightShift=false, caps=false;
static bool leftCtrl=false, rightCtrl=false;
static int pauseBytes=0;
const char Keyboard::scancode_to_ascii[128]={
    0,27,'1','2','3','4','5','6','7','8','9','0','-','=','\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,'a','s','d','f','g','h','j','k','l',';','\'','`',
    0,'\\','z','x','c','v','b','n','m',',','.','/',0,'*',0,' '
};
void Keyboard::handler(){
    uint8_t s=inb(0x60);
    if(pauseBytes){--pauseBytes;return;}
    if(s==0xE1){pauseBytes=5;extended=false;return;}
    if(s==0xE0){extended=true;return;}
    bool ext=extended;extended=false;
    bool release=(s&0x80)!=0;s&=0x7F;
    if(!ext&&s==0x2A){leftShift=!release;return;}
    if(!ext&&s==0x36){rightShift=!release;return;}
    if(s==0x1D){
        if(ext)rightCtrl=!release;
        else leftCtrl=!release;
        return;
    }
    if(release)return;
    if(!ext&&s==0x3A){caps=!caps;return;}
    bool shift=leftShift||rightShift;
    char c=0;
    if(ext){
        switch(s){case 0x48:c=char(KeyUp);break;case 0x50:c=char(KeyDown);break;case 0x4B:c=char(KeyLeft);break;case 0x4D:c=char(KeyRight);break;case 0x49:c=char(shift?KeyShiftPageUp:KeyPageUp);break;case 0x51:c=char(shift?KeyShiftPageDown:KeyPageDown);break;case 0x1C:c='\n';break;case 0x35:c='/';break;default:return;}
    }else{
        c=scancode_to_ascii[s];
        // Deliver explicit control characters through the existing key queue.
        // Ctrl+C and Ctrl+D must not be interpreted as ordinary letters.
        if(leftCtrl||rightCtrl){
            if(c=='c')c=3;
            else if(c=='d')c=4;
            else return;
        }
        else if(c>='a'&&c<='z'){if(shift!=caps)c=char(c-'a'+'A');}
        else if(shift){
            const char normal[]="1234567890-=[]\\;',./`";
            const char shifted[]="!@#$%^&*()_+{}|:\"<>?~";
            for(int i=0;normal[i];++i)if(c==normal[i]){c=shifted[i];break;}
            if(c=='\t')c=char(KeyShiftTab);
        }
    }
    if(!c)return;
    uint8_t next=(queue_head+1)&63;
    if(next!=queue_tail){key_queue[queue_head]=c;queue_head=next;}
}
char Keyboard::get_char(){
    if(queue_head==queue_tail)return 0;
    char c=key_queue[queue_tail];queue_tail=(queue_tail+1)&63;return c;
}
bool Keyboard::has_key(){return queue_head!=queue_tail;}
void Keyboard::init(){
    queue_head=queue_tail=0;
    extended=leftShift=rightShift=caps=false;
    leftCtrl=rightCtrl=false;
    pauseBytes=0;
    register_irq_handler(1,nullptr);
    for(unsigned i=0;i<256u;++i){
        const uint8_t status=inb(0x64);
        if(status==0xFFu)return;
        if(!(status&1u)){
            register_irq_handler(1,Keyboard::handler);
            return;
        }
        inb(0x60);
    }
}
