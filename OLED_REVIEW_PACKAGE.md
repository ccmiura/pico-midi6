# Pico MIDI 6 OLED変更レビュー資料

## 修正内容

### フォントと配置

- タイトルで使う `P`, `i`, `c`, `o`, `M`, `I`, `D`, `6` を定義しました。
- 5×7フォント、1px字間、11文字から幅65pxを算出し、タイトル開始位置を`(128 - 65) / 2 = 31`pxにしました。

### ページ更新と転送中の変更

- 10×14pxの番号領域について、`first_page = y / 8`から`last_page = (y + height - 1) / 8`まで全ページをdirtyにします。上段の番号はページ3、4、5が対象です。
- 描画フレーム`frame`と最後に正常送信できたOLED内容`displayed`を別管理します。
- dirtyページを8列ずつ転送し、正常送信したチャンクだけ`displayed`へ反映します。
- ページ転送完了時にページ全体を`frame`と`displayed`で比較します。一致した場合だけdirty bitを消し、差があればそのページを再転送します。転送中に別ページがdirtyになった場合も別bitが残るため、未処理イベントを消しません。
- 転送対象がなくなれば`oled_task()`はOLED通信を行いません。

### SSD1306とI2C異常

- 初期化でページアドレッシングモード`0x20, 0x02`を設定します。更新では`0xB0 + page`でページ、下位/上位カラムコマンドでカラムを指定します。制御バイトはコマンド列に`0x80`、データ列に`0x40`を使用します。
- 起動後100ms待ってから初期化コマンドを書き、全バイト書き込み成功をACK確認として扱います。失敗時は10ms後に1回だけ再試行し、再失敗ならOLEDを無効にします。
- 稼働中は連続失敗数を管理し、成功で0へ戻します。1～2回の失敗ではページdirty状態とチャンク位置を保ち、次の`oled_task()`で1回だけ再試行します。失敗チャンクは`displayed[]`へ反映しません。
- 連続3回失敗した場合だけOLEDを無効化します。失敗ページのdirty bitは残しますが、無効化後は`oled_task()`が即時returnし、I2Cを呼びません。USB MIDI/PIO送信は継続します。
- I2C既定値は100kHzです。内部プルアップは弱いため、モジュールの抵抗有無を確認し、未実装なら配線条件に合う外付け抵抗を使う旨をREADMEに追記しました。400kHzへ変更できるマクロも維持しています。

### MIDI処理とブロッキング

- 表示イベントは引き続き`tx_put()`によるPIO TX FIFO投入直後に発生します。MIDIルーティング、PIO、FIFOデータ、TinyUSB、リングバッファには変更を加えていません。
- 通常のI2C更新は最大8列データを1回に送り、100kHz時のSDKタイムアウトは2msです。1回の`oled_task()`につき最大1トランザクションです。400kHzへ設定するとタイムアウトは1msになります。
- OLED初期化はUSB MIDI初期化前に行います。初期化送信のタイムアウトは1回4ms、最大2回です。起動待ち100msと再試行間隔10msもUSB MIDI開始前です。

## 変更ファイル

- `oled.c`, `oled.h`: OLED実装と設定
- `main.c`: OLED初期化、TXイベント通知、メインループ更新
- `CMakeLists.txt`: `hardware_i2c`と`oled.c`
- `README.md`: 配線、I2Cプルアップと速度、電源の確認事項
- `tests/oled.c`, `tests/mock/hardware/i2c.h`, `tests/mock/pico/stdlib.h`, `tests/run.sh`: OLED模擬テスト

## 検証結果

- `./tests/run.sh`: 成功。既存routerテスト、OLED模擬テスト、UF2イメージ検査が通過。
- OLED模擬テストではタイトル字形・中央幅、初期画面、上段番号の全ページdirty化、転送中の別ポートイベント、転送済み領域があるページの再変更、各ポートの点灯/期限切れ、OLED不在時の初期化再試行、稼働中I2Cエラー後の通信停止を確認。
- 追加確認では単発失敗後の次ループ再送、ページ途中の失敗と表示期限切れが重なるケース、連続2回失敗後の復帰、成功によるカウンタリセット、連続3回失敗時だけのOLED無効化、失敗時に`displayed[]`が変わらないことを確認。
- `cmake --build build -j4`: 成功。
- `git diff --check`: 成功。

模擬テストはSSD1306実機の電気特性、実際の表示品質、実時間のI2C波形を検証しません。

## 電源・実機での確認事項

- OLED型番が未指定のため、3.3V入力対応と最大消費電流は未確認です。
- 参照した基板資料ではPicoの3V3 OUT（物理ピン36）が基板へ未接続です。OLED向け3.3V/GND配線が必要です。
- 既存基板のUSB 100mA申告に対する残り約50mAも未確認です。OLEDを含む最大電流とVBUS/3V3電圧を実機で確認してください。
- OLEDのVCC-GND間に104表記の100nFコンデンサをモジュール近くへ配置してください。
- 実機でアドレス、タイトル、番号反転、複数ポート、150ms復帰、I2C異常時のMIDI継続、MIDI欠落/遅延、電源電流を確認してください。


## 収録ソース

以下はレビュー対象ソースとOLEDテストの全文です。


### `oled.h`

```c
#pragma once

#include <stdint.h>

// OLED wiring can be changed here without touching the MIDI pin map.
#define OLED_I2C_PORT i2c0
#define OLED_SDA_PIN 8u
#define OLED_SCL_PIN 9u
#define OLED_I2C_ADDRESS 0x3cu
#define OLED_I2C_BAUDRATE 100000u

void oled_init(void);
void oled_tx_event(unsigned port);
void oled_task(void);
```


### `oled.c`

```c
#include "oled.h"

#include <stdbool.h>
#include <string.h>
#include "hardware/i2c.h"
#include "pico/stdlib.h"

#define WIDTH 128u
#define HEIGHT 64u
#define PAGES (HEIGHT / 8u)
#define FRAME_SIZE (WIDTH * PAGES)
#define ACTIVE_US 150000u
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
    ['6' - 32] = {0x3e,0x51,0x49,0x45,0x3e},
    ['D' - 32] = {0x7f,0x41,0x41,0x22,0x1c},
    ['I' - 32] = {0x00,0x41,0x7f,0x41,0x00},
    ['M' - 32] = {0x7f,0x02,0x0c,0x02,0x7f},
    ['P' - 32] = {0x7f,0x09,0x09,0x09,0x06},
    ['c' - 32] = {0x0c,0x12,0x12,0x12,0x00},
    ['i' - 32] = {0x00,0x12,0x5f,0x02,0x00},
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
        for (unsigned yy = 0; yy < glyph_height; ++yy)
            for (unsigned xx = 0; xx < glyph_width; ++xx)
                pixel(x + xx, y + yy, now);
        draw_char(x, y, (char)('1' + p), now, 2);
        mark_rect_pages(y, glyph_height);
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
```


### `main.c`

```c
#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "tusb.h"
#include "midi_tx.pio.h"
#include "oled.h"
#define PORTS 6
_Static_assert(CFG_TUD_MIDI == PORTS, "one MIDI instance per DIN output");
static const uint pins[PORTS] = {0, 1, 2, 3, 4, 5};
static PIO pios[PORTS];
static uint sms[PORTS];
static inline bool tx_full(unsigned p) {
    return pio_sm_is_tx_fifo_full(pios[p], sms[p]);
}
static inline void tx_put(unsigned p, uint8_t byte) {
    pio_sm_put(pios[p], sms[p], byte);
    oled_tx_event(p);
}
static inline void tx_clear(unsigned p) {
    pio_sm_clear_fifos(pios[p], sms[p]);
}

#include "midi_router.h"

static void init_tx(void) {
    uint offsets[2]={pio_add_program(pio0,&midi_tx_program),pio_add_program(pio1,&midi_tx_program)};
    for(unsigned p=0;p<PORTS;p++) {
        uint bank=p/4, pin=pins[p]; PIO io=bank?pio1:pio0;
        uint sm=pio_claim_unused_sm(io,true); pios[p]=io; sms[p]=sm;
        gpio_init(pin); gpio_pull_down(pin);
        pio_sm_config c=midi_tx_program_get_default_config(offsets[bank]);
        sm_config_set_out_pins(&c,pin,1); sm_config_set_sideset_pins(&c,pin);
        sm_config_set_out_shift(&c,true,false,32);
        sm_config_set_fifo_join(&c,PIO_FIFO_JOIN_TX);
        sm_config_set_clkdiv(&c,(float)clock_get_hz(clk_sys)/(31250.0f*8.0f));
        pio_sm_init(io,sm,offsets[bank],&c);
        pio_sm_set_pins_with_mask(io,sm,1u<<pin,1u<<pin);
        pio_gpio_init(io,pin);
        gpio_set_outover(pin,GPIO_OVERRIDE_INVERT);
        pio_sm_set_consecutive_pindirs(io,sm,pin,1,true);
        pio_sm_set_enabled(io,sm,true);
    }
}
int main(void) {
    init_tx();
    oled_init();
    tusb_init();
    while (true) {
        tud_task();
        service_midi();
        oled_task();
    }
}
```


### `CMakeLists.txt`

```cmake
cmake_minimum_required(VERSION 3.13)
if(NOT PICO_SDK_PATH)
    set(PICO_SDK_PATH "$ENV{PICO_SDK_PATH}")
endif()
if(NOT PICO_SDK_PATH)
    set(PICO_SDK_PATH "$ENV{HOME}/pico-sdk")
endif()
if(NOT EXISTS "${PICO_SDK_PATH}/external/pico_sdk_import.cmake")
    message(FATAL_ERROR "Pico SDK not found at '${PICO_SDK_PATH}'. Set -DPICO_SDK_PATH=/path/to/pico-sdk")
endif()
include("${PICO_SDK_PATH}/external/pico_sdk_import.cmake")
project(pico_midi6 C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()
add_executable(pico_midi6 main.c oled.c usb_descriptors.c)
pico_generate_pio_header(pico_midi6 ${CMAKE_CURRENT_LIST_DIR}/midi_tx.pio)
target_include_directories(pico_midi6 PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(pico_midi6 pico_stdlib pico_unique_id hardware_pio hardware_i2c tinyusb_device tinyusb_board)
pico_enable_stdio_usb(pico_midi6 0)
pico_enable_stdio_uart(pico_midi6 0)
pico_add_extra_outputs(pico_midi6)
```


### `tests/oled.c`

```c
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
static unsigned failures_remaining;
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
    if (failures_remaining) {
        --failures_remaining;
        return -1;
    }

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

    // A mid-page failure keeps the page dirty; expiration changes already sent bytes.
    oled_tx_event(0);
    oled_task();
    oled_task();
    oled_task();
    assert(page_transfer_active && flush_page == 3 && flush_col == 24);
    clock_us += 150001u;
    uint8_t mid_page_displayed[FRAME_SIZE];
    memcpy(mid_page_displayed, displayed, sizeof(displayed));
    failures_remaining = 1;
    oled_task();
    assert(oled_ready && consecutive_transfer_failures == 1);
    assert(page_transfer_active && flush_page == 3 && flush_col == 24);
    assert(dirty_pages & (1u << 3));
    assert(memcmp(displayed, mid_page_displayed, sizeof(displayed)) == 0);
    oled_task();
    assert(oled_ready && consecutive_transfer_failures == 0);
    drain_updates();
    assert_display_matches_frame();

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

    // A single runtime failure preserves the page and retries on the next task.
    bus_fails = false;
    oled_init();
    assert(oled_ready);
    drain_updates();
    oled_tx_event(0);
    refresh_status();
    uint8_t displayed_before[FRAME_SIZE];
    memcpy(displayed_before, displayed, sizeof(displayed));
    uint8_t dirty_before = dirty_pages;
    failures_remaining = 1;
    oled_task();
    assert(oled_ready && consecutive_transfer_failures == 1);
    assert(dirty_pages == dirty_before);
    assert(page_transfer_active && (dirty_pages & (1u << flush_page)));
    uint8_t page_before = flush_page;
    uint8_t col_before = flush_col;
    assert(memcmp(displayed, displayed_before, sizeof(displayed)) == 0);
    oled_task();
    assert(oled_ready && consecutive_transfer_failures == 0);
    assert(flush_page == page_before && flush_col == col_before + CHUNK_SIZE);
    drain_updates();
    assert_display_matches_frame();

    // Two consecutive failures remain recoverable; the following success resets.
    oled_tx_event(1);
    refresh_status();
    failures_remaining = 2;
    oled_task();
    oled_task();
    assert(oled_ready && consecutive_transfer_failures == 2);
    assert(dirty_pages != 0);
    oled_task();
    assert(oled_ready && consecutive_transfer_failures == 0);
    drain_updates();
    assert_display_matches_frame();

    // Only three consecutive failures disable OLED, without clearing dirty state.
    oled_tx_event(2);
    refresh_status();
    dirty_before = dirty_pages;
    failures_remaining = 3;
    oled_task();
    assert(oled_ready && consecutive_transfer_failures == 1);
    oled_task();
    assert(oled_ready && consecutive_transfer_failures == 2);
    oled_task();
    assert(!oled_ready && consecutive_transfer_failures == 3);
    assert(dirty_pages == dirty_before);
    before = writes;
    oled_task();
    assert(writes == before);

    puts("oled tests passed");
    return 0;
}
```


### `tests/mock/hardware/i2c.h`

```c
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct { unsigned instance; } i2c_inst_t;
typedef unsigned int uint;
extern i2c_inst_t mock_i2c0;
#define i2c0 (&mock_i2c0)

unsigned i2c_init(i2c_inst_t *i2c, unsigned baudrate);
int i2c_write_timeout_us(i2c_inst_t *i2c, uint8_t address,
                         const uint8_t *data, size_t length,
                         bool nostop, uint timeout_us);
```


### `tests/mock/pico/stdlib.h`

```c
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef int64_t absolute_time_t;
#define GPIO_FUNC_I2C 3u

absolute_time_t make_timeout_time_us(uint32_t delay_us);
bool time_reached(absolute_time_t time);
void sleep_ms(uint32_t delay_ms);
void gpio_set_function(unsigned pin, unsigned function);
void gpio_pull_up(unsigned pin);
```


### `tests/run.sh`

```sh
#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tiny="${PICO_SDK_PATH:-$HOME/pico-sdk}/lib/tinyusb/src"
mkdir -p build
cc -ffunction-sections -Wl,--gc-sections -std=c11 -O2 -Wall -Wextra -Werror -I. -Itests/mock -isystem "$tiny" \
    tests/router.c usb_descriptors.c "$tiny/class/midi/midi_device.c" \
    "$tiny/tusb.c" "$tiny/device/usbd.c" "$tiny/device/usbd_control.c" \
    "$tiny/common/tusb_fifo.c" -o build/router-test
build/router-test
cc -std=c11 -O2 -Wall -Wextra -Werror -Itests/mock -I. tests/oled.c -o build/oled-test
build/oled-test
python3 tests/check_image.py
```
