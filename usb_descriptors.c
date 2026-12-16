#include "tusb.h"
#include "device/usbd_pvt.h"
#include "pico/unique_id.h"
#include <string.h>

enum { SERIAL_INDEX = 9 }; // Keep port labels at string indices 3 through 8.
static const tusb_desc_device_t device = {
 .bLength=18,.bDescriptorType=TUSB_DESC_DEVICE,.bcdUSB=0x0200,
 .bDeviceClass=0xef,.bDeviceSubClass=2,.bDeviceProtocol=1,.bMaxPacketSize0=64,
 .idVendor=0xCAFE,.idProduct=0x4066,.bcdDevice=0x0113,
 .iManufacturer=1,.iProduct=2,.iSerialNumber=SERIAL_INDEX,.bNumConfigurations=1
};
uint8_t const *tud_descriptor_device_cb(void){return (uint8_t const*)&device;}
// Include EP descriptors in MS length as in USB-MIDI 1.0 Appendix B.
#define WB(x) ((x)&255),(((x)>>8)&255)
#define IN_JACK(n) (2*(n)+1)
#define OUT_JACK(n) (2*(n)+2)
#define JACK_PAIR(n) \
 6,0x24,2,1,IN_JACK(n),3+(n), \
 9,0x24,3,2,OUT_JACK(n),1,IN_JACK(n),1,3+(n)
#define OUT_EP(n) TUD_MIDI_DESC_EP((n)+1,CFG_TUD_MIDI_EP_BUFSIZE,1),IN_JACK(n)
#define AC_PAIR(ac,label) \
 9,4,(ac),0,0,1,1,0,(label), \
 9,0x24,1,0,1,9,0,1,(ac)+1
#define MS_HEAD(ms,label,count) \
 9,4,(ms),0,(count),1,3,0,(label), \
 7,0x24,1,0,1,WB(7+(count)*(6+9+9+5))
#define SIX(m) m(0),m(1),m(2),m(3),m(4),m(5)

_Static_assert(CFG_TUD_MIDI == 6, "six physical outputs");
_Static_assert(CFG_TUD_MIDI < CFG_TUD_ENDPPOINT_MAX, "reserve EP0");

_Static_assert(CFG_TUD_INTERFACE_MAX >= 2, "AudioControl and MIDIStreaming");
// A single Windows audio function with six independent pipes, each with CN 0.
#define TOTAL (9+8+9+9+9+7+6*(6+9+9+5))
static const uint8_t config[] = {
 9,2,WB(TOTAL),2,1,0,0x80,50,
 8,11,0,2,1,1,0,2,
 AC_PAIR(0,2), MS_HEAD(1,2,6),
 SIX(JACK_PAIR),
 SIX(OUT_EP)
};

// TinyUSB 0.18 stores only one OUT address per midid_open(). Give it a
// single-EP view per instance. Only config[] is sent to the host. The app
// driver is tried first and usbd.c binds both IFs and all six EPs to it.
#define PORT_VIEW(n) { AC_PAIR(0,2), MS_HEAD(1,2,1), JACK_PAIR(n), OUT_EP(n) }
static const uint8_t views[][63] = { SIX(PORT_VIEW) };
static uint16_t open_ports(uint8_t rhport, const tusb_desc_interface_t *itf, uint16_t len) {
    if ((const uint8_t *)itf != config + 9 + 8 || len != sizeof(config) - 9 - 8)
        return 0;
    for (unsigned p = 0; p < CFG_TUD_MIDI; ++p) {
        const tusb_desc_interface_t *view = (const tusb_desc_interface_t *)views[p];
        if (midid_open(rhport, view, sizeof views[p]) != sizeof views[p]) return 0;
    }
    return len;
}

// The built-in MIDI driver still runs midid_init/reset/deinit exactly once.
static void adapter_init(void) {}
static void adapter_reset(uint8_t rhport) { (void)rhport; }
const usbd_class_driver_t *usbd_app_driver_get_cb(uint8_t *count) {
    static const usbd_class_driver_t driver = {
        .name = "MIDI6",
        .init = adapter_init,
        .reset = adapter_reset,
        .open = open_ports,
        .control_xfer_cb = midid_control_xfer_cb,
        .xfer_cb = midid_xfer_cb,
    };
    *count = 1;
    return &driver;
}
_Static_assert(sizeof(config)==TOTAL,"descriptor size");
uint8_t const *tud_descriptor_configuration_cb(uint8_t index){(void)index;return config;}
static const char *strings[]={"","DIY","Pico MIDI 6 OUT","Pico MIDI OUT 1","Pico MIDI OUT 2","Pico MIDI OUT 3","Pico MIDI OUT 4","Pico MIDI OUT 5","Pico MIDI OUT 6"};
_Static_assert(sizeof(strings) / sizeof(strings[0]) == SERIAL_INDEX, "serial index");

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    static uint16_t buf[32];
    unsigned n;
    if (index == 0) {
        buf[1] = 0x0409;
        n = 1;
    } else {
        char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
        const char *text;
        if (index == SERIAL_INDEX) {
            // The SDK caches the flash ID at boot. All six functions share it.
            pico_get_unique_board_id_string(serial, sizeof serial);
            text = serial;
        } else if (index < SERIAL_INDEX) {
            text = strings[index];
        } else {
            return NULL;
        }
        n = strlen(text);
        if (n > 31) n = 31;
        for (unsigned i = 0; i < n; ++i) buf[i+1] = (uint8_t)text[i];
    }
    buf[0] = (TUSB_DESC_STRING << 8) | (2*n + 2);
    return buf;
}
