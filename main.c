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
