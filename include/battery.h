#ifndef BATTERY_H
#define BATTERY_H

#include <stdint.h>

/** Initialize the ADC channel used to measure VDD. Returns 0 on success. */
int battery_init(void);

/** Measure VDD. Returns voltage in mV, or a negative errno on failure. */
int battery_read_mv(void);

/** Map battery voltage [mV] to 0..100 %. */
uint8_t battery_mv_to_percent(int mv);

#endif /* BATTERY_H */
