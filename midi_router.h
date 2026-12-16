#pragma once

// Single owner: the main loop and TinyUSB callbacks dispatched by tud_task().
#define QSIZE 1024u
#define QMASK (QSIZE - 1u)
_Static_assert((QSIZE & QMASK) == 0, "ring size must be a power of two");
static uint8_t queue[PORTS][QSIZE];
static unsigned head[PORTS], tail[PORTS], first_port;
static bool active;

static void end_session(void) {
    if (!active) return;
    for (unsigned p = 0; p < PORTS; ++p) {
        head[p] = tail[p] = 0;
        tx_clear(p); // Leave any byte already shifting on the wire intact.
    }
    first_port = 0;
    active = false;
}

void tud_mount_cb(void) {
    // A bus reset and reconfiguration can both occur within one tud_task().
    end_session();
    active = true;
}

void tud_umount_cb(void) {
    end_session();
}

static void service_port(unsigned p) {
    // Reserve room for the longest event BEFORE consuming it. The unread
    // event stays in this instance's RX FIFO, so no pending slot is needed.
    static const uint8_t cin_len[16] = {0,0,2,3,3,1,2,3,3,3,3,3,2,2,3,1};
    for (unsigned n = 0; n < 8 && ((tail[p] - head[p] - 1u) & QMASK) >= 3; ++n) {
        uint8_t packet[4];
        if (!tud_midi_n_packet_read(p, packet)) break;
        if (packet[0] >> 4) continue; // Only cable 0 exists on this EP.
        unsigned len = cin_len[packet[0] & 15];
        for (unsigned i = 1; i <= len; ++i) {
            queue[p][head[p]] = packet[i];
            head[p] = (head[p] + 1u) & QMASK;
        }
    }
    // At most one joined PIO TX FIFO per visit.
    for (unsigned n = 0; n < 8 && head[p] != tail[p] && !tx_full(p); ++n) {
        tx_put(p, queue[p][tail[p]]);
        tail[p] = (tail[p] + 1u) & QMASK;
    }
}

static void service_midi(void) {
    // TinyUSB 0.18.0 does not call tud_umount_cb on BUS_RESET.
    if (!tud_mounted()) {
        end_session();
        return;
    }
    for (unsigned i = 0; i < PORTS; ++i) {
        service_port((first_port + i) % PORTS);
    }
    first_port = (first_port + 1u) % PORTS;
}
