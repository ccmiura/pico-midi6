#include "tusb.h"
#include <string.h>
static const tusb_desc_device_t device = {
 .bLength=18,.bDescriptorType=TUSB_DESC_DEVICE,.bcdUSB=0x0200,
 .bDeviceClass=0,.bDeviceSubClass=0,.bDeviceProtocol=0,.bMaxPacketSize0=64,
 .idVendor=0xCAFE,.idProduct=0x4066,.bcdDevice=0x0100,
 .iManufacturer=1,.iProduct=2,.iSerialNumber=0,.bNumConfigurations=1
};
uint8_t const *tud_descriptor_device_cb(void){return (uint8_t const*)&device;}
// USB MIDI 1.0: six embedded IN jacks (host -> device), six external OUT
// jacks. One bulk OUT endpoint carries six virtual cables. No MIDI IN to host.
#define WB(x) ((x)&255),(((x)>>8)&255)
#define JACK(n) 6,0x24,2,1,(2*(n)+1),(3+(n)), 9,0x24,3,2,(2*(n)+2),1,(2*(n)+1),1,(3+(n))
#define MS_LEN (7+6*15+9+10)
#define TOTAL (9+9+9+9+MS_LEN)
static const uint8_t config[]={
 9,2,WB(TOTAL),2,1,0,0x80,50,
 9,4,0,0,0,1,1,0,0,
 9,0x24,1,0,1,9,0,1,1,
 9,4,1,0,1,1,3,0,0,
 7,0x24,1,0,1,WB(MS_LEN),
 JACK(0),JACK(1),JACK(2),JACK(3),JACK(4),JACK(5),
 9,5,0x01,2,64,0,0,0,0,
 10,0x25,1,6,1,3,5,7,9,11
};
_Static_assert(sizeof(config)==TOTAL,"descriptor size");
uint8_t const *tud_descriptor_configuration_cb(uint8_t index){(void)index;return config;}
static const char *strings[]={"","DIY","Pico MIDI 6 OUT","MIDI OUT 1","MIDI OUT 2","MIDI OUT 3","MIDI OUT 4","MIDI OUT 5","MIDI OUT 6"};
uint16_t const *tud_descriptor_string_cb(uint8_t index,uint16_t langid){
 (void)langid; static uint16_t buf[32]; unsigned n;
 if(index==0){buf[1]=0x0409;n=1;}else{if(index>=sizeof(strings)/sizeof(strings[0]))return NULL; n=strlen(strings[index]);if(n>31)n=31;for(unsigned i=0;i<n;i++)buf[i+1]=(uint8_t)strings[index][i];}
 buf[0]=(3u<<8)|(2*n+2);return buf;
}
