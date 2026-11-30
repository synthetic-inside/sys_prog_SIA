#include "light_sensor.h"

void light_sensor_bind(light_sensor_t *dev, const bus_adc_t *adc)
{
  if (dev != NULL)
  {
    dev->adc = adc;
  }
}

void light_sensor_convert(uint16_t raw, light_sample_t *out)
{
  if (out == NULL)
  {
    return;
  }
  if (raw > LIGHT_ADC_MAX_RAW)
  {
    raw = LIGHT_ADC_MAX_RAW;
  }
  out->raw     = raw;
  out->mv      = (uint16_t)(((uint32_t)raw * LIGHT_VREF_MV) / LIGHT_ADC_MAX_RAW);
  out->percent = (uint8_t)(((uint32_t)raw * 100U) / LIGHT_ADC_MAX_RAW);
}

bus_status_t light_sensor_read(const light_sensor_t *dev, light_sample_t *out)
{
  if (dev == NULL || dev->adc == NULL || dev->adc->read_raw == NULL || out == NULL)
  {
    return BUS_ERR_PARAM;
  }
  uint16_t raw = 0U;
  bus_status_t st = dev->adc->read_raw(dev->adc->ctx, &raw);
  if (st != BUS_OK)
  {
    return st;
  }
  light_sensor_convert(raw, out);
  return BUS_OK;
}
