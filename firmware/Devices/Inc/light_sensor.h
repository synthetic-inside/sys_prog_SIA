#ifndef LIGHT_SENSOR_H
#define LIGHT_SENSOR_H

#include <stdint.h>
#include "bus_if.h"

#define LIGHT_ADC_MAX_RAW 4095U
#define LIGHT_VREF_MV     3300U

typedef struct {
  uint16_t raw;
  uint16_t mv;
  uint8_t  percent;
} light_sample_t;

typedef struct {
  const bus_adc_t *adc;
} light_sensor_t;

void         light_sensor_bind(light_sensor_t *dev, const bus_adc_t *adc);
void         light_sensor_convert(uint16_t raw, light_sample_t *out);
bus_status_t light_sensor_read(const light_sensor_t *dev, light_sample_t *out);

#endif /* LIGHT_SENSOR_H */
