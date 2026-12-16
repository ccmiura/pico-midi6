// Native test. Use TinyUSB's real MIDI class, packet API and non-overwriting
// FIFO. Mock the controller below the class and drain each PIO one byte/tick.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "tusb.h"
#include "device/usbd_pvt.h"
#define PORTS 6

static bool mounted;
static struct {
    uint8_t *armed;
    uint8_t input[120000], expected[90000], fifo[8];
    unsigned bytes, sent, length, out, depth;
} port[PORTS];
static unsigned events, checked;

bool tud_mounted(void) { return mounted; }
bool usbd_edpt_open(uint8_t r, const tusb_desc_endpoint_t *ep) {
    assert(!r && ep->bEndpointAddress >= 1 && ep->bEndpointAddress <= PORTS);
    assert(ep->bmAttributes.xfer == TUSB_XFER_BULK && ep->wMaxPacketSize == 64);
    return true;
}
bool usbd_edpt_claim(uint8_t r, uint8_t ep) {
    assert(!r && ep >= 1 && ep <= PORTS);
    return !port[ep-1].armed;
}
bool usbd_edpt_release(uint8_t r, uint8_t ep) {
    return usbd_edpt_claim(r, ep);
}
bool usbd_edpt_xfer(uint8_t r, uint8_t ep, uint8_t *buf, uint16_t size) {
    assert(usbd_edpt_claim(r, ep) && size == 64);
    port[ep-1].armed = buf;
    return true;
}

static bool tx_full(unsigned p) { return port[p].depth == 8; }
static void tx_put(unsigned p, uint8_t b) {
    assert(!tx_full(p));
    port[p].fifo[port[p].depth++] = b;
}
static void tx_clear(unsigned p) { port[p].depth = 0; }
#include "midi_router.h"

static void configure(void) {
    const uint8_t *cfg = tud_descriptor_configuration_cb(0);
    unsigned end = cfg[2] + 256u * cfg[3], pos = 9;
    for (unsigned p = 0; p < PORTS; ++p) {
        assert(cfg[pos] == 8 && cfg[pos+1] == 11 && cfg[pos+2] == 2*p);
        pos += 8;
        unsigned len = midid_open(0, (const tusb_desc_interface_t *)(cfg+pos), end-pos);
        assert(len == 63 && port[p].armed);
        pos += len;
    }
    assert(pos == end);
    mounted = true;
    tud_mount_cb();
}

static void event(unsigned p, uint8_t cin, const uint8_t *data, unsigned n) {
    unsigned i = port[p].bytes;
    assert(i+4 <= sizeof port[p].input && n <= 3);
    port[p].input[i] = cin;
    memset(port[p].input+i+1, 0xdd, 3); // detect accidental padding
    memcpy(port[p].input+i+1, data, n);
    port[p].bytes += 4;
    if (cin < 16) {
        assert(port[p].length+n <= sizeof port[p].expected);
        memcpy(port[p].expected+port[p].length, data, n);
        port[p].length += n;
    }
    ++events;
}
#define SEND(p,cin,...) event(p,cin,(uint8_t[]){__VA_ARGS__},sizeof((uint8_t[]){__VA_ARGS__}))

static void sysex(unsigned p, const uint8_t *msg, unsigned len) {
    for (unsigned i = 0; i < len; i += 3) {
        unsigned left = len-i, n = left > 3 ? 3 : left;
        uint8_t data[3];
        for (unsigned j = 0; j < n; ++j) {
            unsigned k = i+j;
            data[j] = msg ? msg[k] : !k ? 0xf0 : k == len-1 ? 0xf7 :
                      k == 1 ? 0x7d : (k + (k >> 7) + p*13) & 127;
        }
        event(p, left > 3 ? 4 : 4+n, data, n);
    }
}

static void tick(int frozen) {
    for (int p = 0; p < PORTS; ++p) {
        if (p != frozen && port[p].depth) {
            assert(port[p].out < port[p].length);
            assert(port[p].fifo[0] == port[p].expected[port[p].out]);
            ++port[p].out;
            ++checked;
            memmove(port[p].fifo, port[p].fifo+1, --port[p].depth);
        }
        unsigned n = port[p].bytes - port[p].sent;
        if (!n || !port[p].armed) continue;
        if (n > 64) n = 64;
        assert(tud_midi_n_available(p,0) + n <= 256);
        memcpy(port[p].armed, port[p].input+port[p].sent, n);
        port[p].sent += n;
        port[p].armed = NULL;
        assert(midid_xfer_cb(0, p+1, XFER_RESULT_SUCCESS, n));
    }
    service_midi();
}

static bool done(unsigned p) {
    return port[p].sent == port[p].bytes && !tud_midi_n_available(p,0) &&
           head[p] == tail[p] && !port[p].depth && port[p].out == port[p].length;
}

static void drain(void) {
    for (unsigned t = 0; t < 100000; ++t) {
        tick(-1);
        unsigned p = 0;
        while (p < PORTS && done(p)) ++p;
        if (p == PORTS) {
            for (p = 0; p < PORTS; ++p) {
                port[p].bytes = port[p].sent = port[p].length = port[p].out = 0;
            }
            return;
        }
    }
    assert(0 && "stalled");
}

static void basic(unsigned p) {
    event(p,0,(uint8_t[]){0},0);
    event(p,1,(uint8_t[]){0},0);
    SEND(p,0x19,0x90,60,64); // invalid CN
    SEND(p,2,0xf1,0); SEND(p,2,0xf3,1); SEND(p,3,0xf2,1,2);
    SEND(p,5,0xf6); SEND(p,9,0x90+p,60,64); SEND(p,8,0x80+p,60,0);
    SEND(p,9,0x90+p,61,0); SEND(p,10,0xa0+p,60,40);
    SEND(p,11,0xb0+p,7,0); SEND(p,12,0xc0+p,0);
    SEND(p,13,0xd0+p,50); SEND(p,14,0xe0+p,0,64);
    uint8_t raw[] = {0x90,60,64,0xf8,62,64,0xfa,0xfb,0xfc,0xfe,0xff};
    for (unsigned i = 0; i < sizeof raw; ++i) SEND(p,15,raw[i]);
    SEND(p,4,0xf0,0x7d,1); SEND(p,15,0xf8); SEND(p,6,2,0xf7);
    sysex(p,(uint8_t[]){0xf0,0x41,16,0x42,0x12,64,0,127,0,65,0xf7},11);
    sysex(p,(uint8_t[]){0xf0,0x43,16,0x4c,0,0,126,0,0xf7},9);
    sysex(p,(uint8_t[]){0xf0,126,127,9,1,0xf7},6);
    unsigned lengths[] = {3,4,5,6,7,8,9,10,46,47,48,49,50,191,192,193,
                          1022,1023,1024,1025,4096,65536};
    for (unsigned i = 0; i < sizeof lengths/sizeof *lengths; ++i)
        sysex(p,NULL,lengths[i]);
}

static void saturate(unsigned p) {
    SEND(p,12,0xc0+p,1); // Align 3-byte events to fill 1023 + 8 exactly.
    sysex(p,NULL,65536);
    for (unsigned i = 0; i < 100; ++i) tick(p);
    assert(!port[p].armed && tx_full(p) && tud_midi_n_available(p,0) >= 196);
    assert(((tail[p]-head[p]-1u)&QMASK) == 0);
}

int main(void) {
    midid_init();
    configure();
    for (unsigned p = 0; p < PORTS; ++p) basic(p);
    drain();
    sysex(0,NULL,4096);
    for (unsigned i = 0; i < 100; ++i) tick(0);
    SEND(1,9,0x91,60,64);
    for (unsigned i = 0; i < 100; ++i) tick(0);
    assert(done(1) && !done(0) && !port[0].armed);
    puts("PASS: OUT 2 emitted 3 bytes while OUT 1 remained blocked (4 KiB)");
    drain();
    for (unsigned hot = 0; hot < PORTS; ++hot) {
        saturate(hot);
        unsigned sent = port[hot].sent;
        for (unsigned i = 0; i < 128; ++i) {
            for (unsigned p = 0; p < PORTS; ++p) if (p != hot) {
                SEND(p,9,0x90+p,i,64); SEND(p,15,0xf8); SEND(p,8,0x80+p,i,0);
            }
            for (unsigned t = 0; t < 8; ++t) tick(hot);
            for (unsigned p = 0; p < PORTS; ++p) if (p != hot) assert(done(p));
            assert(port[hot].sent == sent);
        }
        drain();
    }
    printf("PASS: %u events, %u DIN bytes, all six blocked-port rotations\n",events,checked);
    for (unsigned mode = 0; mode < 3; ++mode) {
        saturate(mode);
        midid_reset(0);
        mounted = false;
        if (mode == 0) service_midi(); // BUS_RESET
        if (mode == 1) tud_umount_cb(); // disconnect
        // mode 2: reconfigure before next service_midi()
        for (unsigned p = 0; p < PORTS; ++p) port[p].armed = NULL;
        configure();
        for (unsigned p = 0; p < PORTS; ++p) {
            assert(!port[p].depth && head[p] == tail[p] && !tud_midi_n_available(p,0));
            port[p].bytes = port[p].sent = port[p].length = port[p].out = 0;
            SEND(p,12,0xc0+p,7);
        }
        drain();
    }
    puts("PASS: reset, unplug, immediate reconfiguration");
}
