#include "tusb.h"
#include <string.h>
static const tusb_desc_device_t device = {
 .bLength=18,.bDescriptorType=TUSB_DESC_DEVICE,.bcdUSB=0x0200,
 .bDeviceClass=0xef,.bDeviceSubClass=2,.bDeviceProtocol=1,.bMaxPacketSize0=64,
 .idVendor=0xCAFE,.idProduct=0x4066,.bcdDevice=0x0110,
 .iManufacturer=1,.iProduct=2,.iSerialNumber=0,.bNumConfigurations=1
};
uint8_t const *tud_descriptor_device_cb(void){return (uint8_t const*)&device;}
// One IAD per AudioControl / MIDIStreaming pair. Only host-to-DIN traffic.
// As in USB-MIDI 1.0 Appendix B and TinyUSB, include EP descriptors in MS_LEN.
#define WB(x) ((x)&255),(((x)>>8)&255)
#define MS_LEN (7+6+9+9+5)
#define FUNCTION_LEN (8+9+9+9+MS_LEN)
#define TOTAL (9+CFG_TUD_MIDI*FUNCTION_LEN)
#define MIDI_OUT(n) \
 8,11,2*(n),2,1,1,0,3+(n), \
 9,4,2*(n),0,0,1,1,0,3+(n), \
 9,0x24,1,0,1,9,0,1,2*(n)+1, \
 9,4,2*(n)+1,0,1,1,3,0,3+(n), \
 7,0x24,1,0,1,WB(MS_LEN), \
 6,0x24,2,1,1,3+(n), \
 9,0x24,3,2,2,1,1,1,3+(n), \
 TUD_MIDI_DESC_EP((n)+1,CFG_TUD_MIDI_EP_BUFSIZE,1),1

_Static_assert(2*CFG_TUD_MIDI <= CFG_TUD_INTERFACE_MAX, "interface limit");
_Static_assert(CFG_TUD_MIDI < CFG_TUD_ENDPPOINT_MAX, "reserve EP0");
static const uint8_t config[]={
 9,2,WB(TOTAL),2*CFG_TUD_MIDI,1,0,0x80,50,
 MIDI_OUT(0), MIDI_OUT(1), MIDI_OUT(2), MIDI_OUT(3), MIDI_OUT(4), MIDI_OUT(5)
};
_Static_assert(sizeof(config)==TOTAL,"descriptor size");
uint8_t const *tud_descriptor_configuration_cb(uint8_t index){(void)index;return config;}
static const char *strings[]={"","DIY","Pico MIDI 6 OUT","MIDI OUT 1","MIDI OUT 2","MIDI OUT 3","MIDI OUT 4","MIDI OUT 5","MIDI OUT 6"};
uint16_t const *tud_descriptor_string_cb(uint8_t index,uint16_t langid){
 (void)langid; static uint16_t buf[32]; unsigned n;
 if(index==0){buf[1]=0x0409;n=1;}else{if(index>=sizeof(strings)/sizeof(strings[0]))return NULL; n=strlen(strings[index]);if(n>31)n=31;for(unsigned i=0;i<n;i++)buf[i+1]=(uint8_t)strings[index][i];}
 buf[0]=(3u<<8)|(2*n+2);return buf;
}
