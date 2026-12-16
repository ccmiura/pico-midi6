#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "tusb.h"
#include "midi_tx.pio.h"
#define PORTS 6
#define QSIZE 1024
static const uint pins[PORTS] = {0, 1, 2, 3, 4, 5};
static PIO pios[PORTS];
static uint sms[PORTS];
static uint8_t queue[PORTS][QSIZE];
static unsigned head[PORTS], tail[PORTS];
static unsigned free_space(unsigned p) { return (tail[p]-head[p]-1u)&(QSIZE-1u); }
static void push(unsigned p, uint8_t b) { queue[p][head[p]]=b; head[p]=(head[p]+1)&(QSIZE-1); }
static void service_tx(void) {
    for(unsigned p=0;p<PORTS;p++) {
        while(head[p]!=tail[p] && !pio_sm_is_tx_fifo_full(pios[p],sms[p])) {
            pio_sm_put(pios[p],sms[p],queue[p][tail[p]]);
            tail[p]=(tail[p]+1)&(QSIZE-1);
        }
    }
}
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
    init_tx(); tusb_init();
    static const uint8_t cin_len[16]={0,0,2,3,3,1,2,3,3,3,3,3,2,2,3,1};
    uint8_t packet[4]; bool pending=false;
    while(true) {
        tud_task(); service_tx();
        for(unsigned n=0;n<64;n++) {
            if(!pending && !tud_midi_packet_read(packet)) break;
            unsigned p=packet[0]>>4, len=cin_len[packet[0]&15];
            if(p>=PORTS || !len) { pending=false; continue; }
            if(free_space(p)<len) { pending=true; break; }
            for(unsigned i=0;i<len;i++) push(p,packet[i+1]);
            pending=false;
        }
    }
}
