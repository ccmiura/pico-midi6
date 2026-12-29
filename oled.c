#include "oled.h"

#include <stdbool.h>
#include <string.h>
#include "hardware/i2c.h"
#include "pico/stdlib.h"

#define WIDTH 128u
#define HEIGHT 64u
#define PAGES (HEIGHT / 8u)
#define FRAME_SIZE (WIDTH * PAGES)
#define ACTIVE_US 500000u
#define CHUNK_SIZE 8u
#define INIT_TIMEOUT_US 4000u
#define MAX_CONSECUTIVE_TRANSFER_FAILURES 3u
#if OLED_I2C_BAUDRATE <= 100000u
#define TRANSFER_TIMEOUT_US 2000u
#else
#define TRANSFER_TIMEOUT_US 1000u
#endif

static uint8_t frame[FRAME_SIZE];
static uint8_t displayed[FRAME_SIZE];
static absolute_time_t active_until[6];
static bool active[6];
static bool shown[6];
static bool oled_ready;
static uint8_t consecutive_transfer_failures;
static uint8_t dirty_pages;
static bool page_transfer_active;
static uint8_t flush_page;
static uint8_t flush_col;

static bool write_bytes(const uint8_t *bytes, size_t count, uint timeout_us) {
    return i2c_write_timeout_us(OLED_I2C_PORT, OLED_I2C_ADDRESS, bytes, count,
                                false, timeout_us) == (int)count;
}

static void pixel(unsigned x, unsigned y, bool on) {
    if (x >= WIDTH || y >= HEIGHT) return;
    size_t index = (y / 8u) * WIDTH + x;
    uint8_t mask = (uint8_t)(1u << (y & 7u));
    if (on) frame[index] |= mask;
    else frame[index] &= (uint8_t)~mask;
}

// 5x7 glyphs, with a one-pixel inter-character gap.
static const uint8_t font[][5] = {
    ['6' - 32] = {0x3e,0x49,0x49,0x49,0x32},
    ['D' - 32] = {0x7f,0x41,0x41,0x22,0x1c},
    ['I' - 32] = {0x00,0x41,0x7f,0x41,0x00},
    ['M' - 32] = {0x7f,0x02,0x0c,0x02,0x7f},
    ['P' - 32] = {0x7f,0x09,0x09,0x09,0x06},
    ['c' - 32] = {0x0c,0x12,0x12,0x12,0x00},
    ['i' - 32] = {0x00,0x00,0x7d,0x00,0x00},
    ['o' - 32] = {0x0c,0x12,0x12,0x12,0x0c},
    ['1' - 32] = {0x00,0x42,0x7f,0x40,0x00},
    ['2' - 32] = {0x62,0x51,0x49,0x49,0x46},
    ['3' - 32] = {0x22,0x49,0x49,0x49,0x36},
    ['4' - 32] = {0x18,0x14,0x12,0x7f,0x10},
    ['5' - 32] = {0x2f,0x49,0x49,0x49,0x31},
};

static void draw_char(unsigned x, unsigned y, char ch, bool invert, unsigned scale) {
    if (ch < 32 || ch > 126) return;
    const uint8_t *glyph = font[(unsigned char)ch - 32u];
    for (unsigned col = 0; col < 5; ++col) {
        for (unsigned row = 0; row < 7; ++row) {
            bool ink = ((glyph[col] >> row) & 1u) != 0;
            for (unsigned sy = 0; sy < scale; ++sy)
                for (unsigned sx = 0; sx < scale; ++sx)
                    pixel(x + col * scale + sx, y + row * scale + sy, ink != invert);
        }
    }
}

static unsigned text_width(const char *text, unsigned scale) {
    size_t chars = strlen(text);
    return chars ? (unsigned)(chars * 6u - 1u) * scale : 0;
}

static void draw_text(unsigned x, unsigned y, const char *text, bool invert, unsigned scale) {
    while (*text) {
        draw_char(x, y, *text++, invert, scale);
        x += 6u * scale;
    }
}

static void mark_rect_pages(unsigned y, unsigned height) {
    unsigned first_page = y / 8u;
    unsigned last_page = (y + height - 1u) / 8u;
    for (unsigned pg = first_page; pg <= last_page; ++pg)
        dirty_pages |= (uint8_t)(1u << pg);
}

static void draw_static(void) {
    static const char title[] = "Pico MIDI 6";
    memset(frame, 0, sizeof(frame));
    unsigned title_x = (WIDTH - text_width(title, 1)) / 2u;
    draw_text(title_x, 8, title, false, 1);
    for (unsigned x = 8; x < 120; ++x) pixel(x, 20, true);
    for (unsigned p = 0; p < 6; ++p) {
        unsigned col = p % 3u;
        unsigned row = p / 3u;
        unsigned x = 23u + col * 36u;
        unsigned y = 31u + row * 18u;
        draw_char(x, y, (char)('1' + p), false, 2);
    }
    dirty_pages = 0xff;
}

void oled_init(void) {
    oled_ready = false;
    consecutive_transfer_failures = 0;
    page_transfer_active = false;
    flush_page = 0;
    flush_col = 0;
    dirty_pages = 0;
    i2c_init(OLED_I2C_PORT, OLED_I2C_BAUDRATE);
    gpio_set_function(OLED_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(OLED_SCL_PIN, GPIO_FUNC_I2C);
    // Weak internal pulls are a fallback only; check for suitable module/external pulls.
    gpio_pull_up(OLED_SDA_PIN);
    gpio_pull_up(OLED_SCL_PIN);

    // Allow the OLED module's power-on reset to complete before probing it.
    sleep_ms(100);
    static const uint8_t init_commands[] = {
        0xae, 0xd5, 0x80, 0xa8, 0x3f, 0xd3, 0x00, 0x40,
        0x8d, 0x14, 0x20, 0x02, 0xa1, 0xc8, 0xda, 0x12,
        0x81, 0x7f, 0xd9, 0xf1, 0xdb, 0x40, 0xa4, 0xa6, 0xaf
    };
    uint8_t packet[sizeof(init_commands) + 1u];
    packet[0] = 0x00; // command stream control byte
    memcpy(&packet[1], init_commands, sizeof(init_commands));

    // A full-length write is the ACK check. Retry once, then leave OLED disabled.
    oled_ready = write_bytes(packet, sizeof(packet), INIT_TIMEOUT_US);
    if (!oled_ready) {
        sleep_ms(10);
        oled_ready = write_bytes(packet, sizeof(packet), INIT_TIMEOUT_US);
    }
    if (!oled_ready) return;

    draw_static();
}

void oled_tx_event(unsigned port) {
    if (!oled_ready || port >= 6) return;
    active_until[port] = make_timeout_time_us(ACTIVE_US);
    active[port] = true;
}

static void refresh_status(void) {
    for (unsigned p = 0; p < 6; ++p) {
        bool now = active[p] && !time_reached(active_until[p]);
        if (active[p] && !now) active[p] = false;
        if (now == shown[p]) continue;
        shown[p] = now;
        unsigned x = 23u + (p % 3u) * 36u;
        unsigned y = 31u + (p / 3u) * 18u;
        const unsigned glyph_width = 10u;
        const unsigned glyph_height = 14u;
        const unsigned background_margin = 1u;
        for (unsigned yy = 0; yy < glyph_height + 2u * background_margin; ++yy)
            for (unsigned xx = 0; xx < glyph_width + 2u * background_margin; ++xx)
                pixel(x - background_margin + xx, y - background_margin + yy, now);
        draw_char(x, y, (char)('1' + p), now, 2);
        mark_rect_pages(y - background_margin,
                        glyph_height + 2u * background_margin);
    }
}

static bool page_matches_frame(uint8_t page) {
    size_t offset = (size_t)page * WIDTH;
    return memcmp(&frame[offset], &displayed[offset], WIDTH) == 0;
}

void oled_task(void) {
    if (!oled_ready) return;
    refresh_status();
    if (!dirty_pages) {
        page_transfer_active = false;
        return;
    }

    if (!page_transfer_active || !(dirty_pages & (1u << flush_page))) {
        for (flush_page = 0; flush_page < PAGES; ++flush_page)
            if (dirty_pages & (1u << flush_page)) break;
        flush_col = 0;
        page_transfer_active = true;
    }

    unsigned count = WIDTH - flush_col;
    if (count > CHUNK_SIZE) count = CHUNK_SIZE;
    uint8_t packet[CHUNK_SIZE + 7u];
    packet[0] = 0x80; // command; one following command byte
    packet[1] = (uint8_t)(0xb0u + flush_page); // select page
    packet[2] = 0x80;
    packet[3] = (uint8_t)(flush_col & 0x0fu); // low column address
    packet[4] = 0x80;
    packet[5] = (uint8_t)(0x10u | (flush_col >> 4u)); // high column address
    packet[6] = 0x40; // data stream
    memcpy(&packet[7], &frame[flush_page * WIDTH + flush_col], count);
    if (!write_bytes(packet, count + 7u, TRANSFER_TIMEOUT_US)) {
        if (consecutive_transfer_failures < MAX_CONSECUTIVE_TRANSFER_FAILURES)
            ++consecutive_transfer_failures;
        if (consecutive_transfer_failures >= MAX_CONSECUTIVE_TRANSFER_FAILURES)
            oled_ready = false;
        return;
    }

    consecutive_transfer_failures = 0;
    memcpy(&displayed[flush_page * WIDTH + flush_col], &packet[7], count);
    flush_col = (uint8_t)(flush_col + count);
    if (flush_col >= WIDTH) {
        // Retain the dirty bit if this page changed after an earlier chunk was sent.
        if (page_matches_frame(flush_page))
            dirty_pages &= (uint8_t)~(1u << flush_page);
        page_transfer_active = false;
        flush_col = 0;
    }
}
