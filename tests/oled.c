#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hardware/i2c.h"
#include "pico/stdlib.h"

i2c_inst_t mock_i2c0 = {0};
static uint64_t clock_us;
static bool bus_fails;
static unsigned writes;
static unsigned init_baud;
static uint8_t sim_display[8][128];
static unsigned sim_page_mode;

absolute_time_t make_timeout_time_us(uint32_t delay_us) {
    return (absolute_time_t)(clock_us + delay_us);
}

bool time_reached(absolute_time_t time) {
    return (int64_t)clock_us >= time;
}

void sleep_ms(uint32_t delay_ms) {
    clock_us += (uint64_t)delay_ms * 1000u;
}

void gpio_set_function(unsigned pin, unsigned function) {
    (void)pin;
    (void)function;
}

void gpio_pull_up(unsigned pin) {
    (void)pin;
}

unsigned i2c_init(i2c_inst_t *i2c, unsigned baudrate) {
    (void)i2c;
    init_baud = baudrate;
    return baudrate;
}

int i2c_write_timeout_us(i2c_inst_t *i2c, uint8_t address,
                         const uint8_t *data, size_t length,
                         bool nostop, uint timeout_us) {
    (void)i2c;
    (void)nostop;
    assert(address == 0x3c);
    assert(timeout_us > 0);
    ++writes;
    if (bus_fails) return -1;

    if (length > 1 && data[0] == 0x00) {
        for (size_t i = 1; i + 1 < length; ++i) {
            if (data[i] == 0x20 && data[i + 1] == 0x02)
                sim_page_mode = 2;
        }
        return (int)length;
    }

    assert(length >= 7);
    assert(data[0] == 0x80 && data[2] == 0x80 && data[4] == 0x80);
    assert(data[6] == 0x40);
    unsigned page = data[1] - 0xb0u;
    unsigned col = (data[3] & 0x0fu) | ((data[5] & 0x0fu) << 4u);
    assert(page < 8 && col + length - 7 <= 128);
    for (size_t i = 7; i < length; ++i)
        sim_display[page][col++] = data[i];
    return (int)length;
}

#include "../oled.c"

static void drain_updates(void) {
    for (unsigned i = 0; i < 512; ++i) {
        oled_task();
        if (!dirty_pages && !page_transfer_active) return;
    }
    assert(!"OLED updates did not converge");
}

static void assert_display_matches_frame(void) {
    assert(memcmp(sim_display, frame, sizeof(frame)) == 0);
}

int main(void) {
    oled_init();
    assert(oled_ready);
    assert(init_baud == 100000u);
    assert(sim_page_mode == 2u);
    assert(font['P' - 32][0] && font['i' - 32][2]);
    assert(font['c' - 32][1] && font['o' - 32][0]);
    assert(font['M' - 32][0] && font['I' - 32][2]);
    assert(font['D' - 32][0] && font['6' - 32][0]);
    assert(text_width("Pico MIDI 6", 1) == 65u);
    assert((WIDTH - text_width("Pico MIDI 6", 1)) / 2u == 31u);

    drain_updates();
    assert_display_matches_frame();

    // An upper-row 10x14 number must dirty all three intersected pages.
    oled_tx_event(0);
    refresh_status();
    assert((dirty_pages & 0x38u) == 0x38u);
    drain_updates();
    assert_display_matches_frame();

    clock_us += 150001u;
    drain_updates();
    assert_display_matches_frame();

    // A second port changes while the first page is being transferred.
    oled_tx_event(0);
    oled_task();
    oled_tx_event(4);
    drain_updates();
    assert_display_matches_frame();
    clock_us += 150001u;
    drain_updates();
    assert_display_matches_frame();

    // Expire the same port after its first page has partly transferred.
    oled_tx_event(0);
    oled_task();
    oled_task();
    oled_task();
    clock_us += 150001u;
    drain_updates();
    assert_display_matches_frame();
    assert(!active[0]);

    // Each remaining port can independently light and settle back to baseline.
    for (unsigned p = 1; p < 6; ++p) {
        oled_tx_event(p);
        drain_updates();
        assert_display_matches_frame();
        clock_us += 150001u;
        drain_updates();
        assert_display_matches_frame();
    }

    // Missing OLED: init retries once, then task and TX events perform no I2C.
    bus_fails = true;
    unsigned before = writes;
    oled_init();
    assert(!oled_ready);
    assert(writes == before + 2u);
    before = writes;
    oled_tx_event(0);
    oled_task();
    assert(writes == before);

    // Runtime I2C fault disables further traffic.
    bus_fails = false;
    oled_init();
    assert(oled_ready);
    bus_fails = true;
    oled_task();
    assert(!oled_ready);
    before = writes;
    oled_task();
    assert(writes == before);

    puts("oled tests passed");
    return 0;
}
