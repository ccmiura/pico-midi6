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
