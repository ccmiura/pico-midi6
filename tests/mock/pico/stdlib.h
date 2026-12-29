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
