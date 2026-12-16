// Native test. Use TinyUSB's real MIDI class, packet API and non-overwriting
// FIFO. Mock the controller below the class and drain each PIO one byte/tick.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "tusb.h"
#include "pico/unique_id.h"
#include "device/dcd.h"
#define PORTS 6

static bool status_stage;
static struct {
    uint8_t *armed;
    uint8_t input[120000], expected[90000], fifo[8];
    unsigned bytes, sent, length, out, depth;
} port[PORTS];
static unsigned events, checked;

bool dcd_init(uint8_t r, const tusb_rhport_init_t *init) {
    return r == 0 && init->role == TUSB_ROLE_DEVICE;
}
void dcd_int_enable(uint8_t r) { (void)r; }
void dcd_int_disable(uint8_t r) { (void)r; }
void dcd_set_address(uint8_t r, uint8_t addr) { (void)r; (void)addr; }
void dcd_sof_enable(uint8_t r, bool enable) { (void)r; (void)enable; }
void dcd_edpt_close_all(uint8_t r) { (void)r; }
void dcd_edpt_stall(uint8_t r, uint8_t ep) { (void)r; (void)ep; assert(0); }
void dcd_edpt_clear_stall(uint8_t r, uint8_t ep) { (void)r; (void)ep; }
void dcd_remote_wakeup(uint8_t r) { (void)r; }
bool dcd_edpt_open(uint8_t r, const tusb_desc_endpoint_t *ep) {
    assert(!r && ep->bEndpointAddress >= 1 && ep->bEndpointAddress <= PORTS);
    assert(ep->bmAttributes.xfer == TUSB_XFER_BULK && ep->wMaxPacketSize == 64);
    return true;
}
bool dcd_edpt_xfer(uint8_t r, uint8_t ep, uint8_t *buf, uint16_t size) {
    assert(!r);
    if (ep == 0x80 && size == 0) {
        status_stage = true;
        return true;
    }
    assert(ep >= 1 && ep <= PORTS && size == 64 && !port[ep-1].armed);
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
    // Exercise TinyUSB's real SET_CONFIGURATION, driver selection and EP bindings.
    const uint8_t setup[] = {0, TUSB_REQ_SET_CONFIGURATION, 1,0, 0,0, 0,0};
    status_stage = false;
    dcd_event_bus_reset(0, TUSB_SPEED_FULL, false);
    dcd_event_setup_received(0, setup, false);
    tud_task();
    assert(status_stage && tud_mounted());
    dcd_event_xfer_complete(0, 0x80, 0, XFER_RESULT_SUCCESS, false);
    tud_task();
    for (unsigned p = 0; p < PORTS; ++p) assert(port[p].armed);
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
        dcd_event_xfer_complete(0, p+1, n, XFER_RESULT_SUCCESS, false);
    }
    tud_task();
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

static const char *mock_id;

void pico_get_unique_board_id_string(char *id_out, unsigned len) {
    assert(len == 17);
    memcpy(id_out, mock_id, len);
}

static void check_serial(const char *id) {
    mock_id = id;
    const uint8_t *device = tud_descriptor_device_cb();
    assert(device[16] == 9);
    const uint16_t *str = tud_descriptor_string_cb(device[16], 0x0409);
    assert(str && str[0] == 0x0322);
    for (unsigned i = 0; i < 16; ++i) assert(str[i+1] == (uint16_t)id[i]);
}

int main(void) {
    check_serial("00123456789ABCDE");
    for (unsigned p = 0; p < PORTS; ++p) {
        char name[] = "Pico MIDI OUT 1";
        name[sizeof name - 2] += p;
        const uint16_t *str = tud_descriptor_string_cb(3+p, 0x0409);
        assert(str && str[0] == (0x0300 | (2 * sizeof name)));
        for (unsigned i = 0; i < sizeof name - 1; ++i)
            assert(str[i+1] == (uint16_t)name[i]);
    }
    puts("PASS: Pico MIDI OUT 1 through 6 (USB strings)");
    check_serial("00123456789ABCDE");
    check_serial("FEDCBA9876543210");
    assert(!tud_descriptor_string_cb(10, 0x0409));
    puts("PASS: stable 16-digit USB serial, two mock board IDs");
    assert(tud_init(0));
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
        if (mode == 0) {
            dcd_event_bus_reset(0, TUSB_SPEED_FULL, false);
            tud_task();
            service_midi();
        } else if (mode == 1) {
            dcd_event_bus_signal(0, DCD_EVENT_UNPLUGGED, false);
            tud_task();
        }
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
