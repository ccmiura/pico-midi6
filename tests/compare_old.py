"""Run the original v1.0.0 loop with a stalled OUT 1 and an OUT 2 Note."""
from pathlib import Path
import subprocess

old = subprocess.check_output(["git", "show", "4045d7eb539fd5c53ba10b61ba3563d1ba08d982:main.c"],
                              text=True)
ring = old[old.index("#define PORTS"):old.index("static void init_tx")]
loop = old[old.index("int main"):].replace("init_tx(); tusb_init();", "")
source = r"""
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
typedef unsigned PIO, uint;
static unsigned depth[6], ticks, reads;
static bool pio_sm_is_tx_fifo_full(PIO io, uint sm) {
    return depth[sm] == 8;
}
static void pio_sm_put(PIO io, uint sm, uint8_t byte) {
    ++depth[sm];
}
static bool tud_midi_packet_read(uint8_t *packet) {
    if (reads < 1365) {
        packet[0] = 4;
        packet[1] = reads ? 1 : 0xf0;
        packet[2] = 0x7d;
        packet[3] = 1;
    } else if (reads == 1365) {
        packet[0] = 5;
        packet[1] = 0xf7;
    } else if (reads == 1366) {
        packet[0] = 0x19;
        packet[1] = 0x91;
        packet[2] = 60;
        packet[3] = 64;
    } else return false;
    ++reads;
    return true;
}
""" + ring + r"""
static void tud_task(void) {
    for (unsigned p = 0; p < PORTS; ++p) sms[p] = p;
    if (++ticks == 201) {
        assert(depth[0] == 8 && depth[1] == 0 && reads < 1366);
        printf("v1.0.0: OUT 2 emitted 0 bytes, shared reader stopped at event %u\n", reads);
    }
}
""" + loop.replace("while(true)", "while(ticks < 201)")
Path("build").mkdir(exist_ok=True)
subprocess.run(["cc", "-std=c11", "-x", "c", "-", "-o", "build/old-test"],
               input=source, text=True, check=True)
subprocess.run(["build/old-test"], check=True)
