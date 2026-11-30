#include <string.h>
#include "main.h"
#include "platform_board.h"

static bus_status_t hal_status_to_bus(HAL_StatusTypeDef st, uint32_t i2c_err)
{
  if (st == HAL_OK)
  {
    return BUS_OK;
  }
  if ((i2c_err & HAL_I2C_ERROR_AF) != 0U)
  {
    return BUS_ERR_NACK;
  }
  if (st == HAL_TIMEOUT)
  {
    return BUS_ERR_TIMEOUT;
  }
  return BUS_ERR_IO;
}

static void i2c1_recover_if_stuck(I2C_HandleTypeDef *hi2c, HAL_StatusTypeDef st)
{
  if (st == HAL_TIMEOUT || st == HAL_BUSY)
  {
    (void)HAL_I2C_DeInit(hi2c);
    (void)HAL_I2C_Init(hi2c);
  }
}

static bus_status_t i2c1_is_ready(void *ctx, uint8_t dev_addr7, uint32_t timeout_ms)
{
  I2C_HandleTypeDef *hi2c = (I2C_HandleTypeDef *)ctx;
  HAL_StatusTypeDef st = HAL_I2C_IsDeviceReady(hi2c, (uint16_t)(dev_addr7 << 1), 2U, timeout_ms);
  uint32_t err = HAL_I2C_GetError(hi2c);
  if (st != HAL_OK)
  {
    i2c1_recover_if_stuck(hi2c, st);
  }
  return hal_status_to_bus(st, err);
}

static bus_status_t i2c1_mem_read(void *ctx, uint8_t dev_addr7, uint8_t reg,
                                  uint8_t *buf, size_t len, uint32_t timeout_ms)
{
  if (buf == NULL || len == 0U)
  {
    return BUS_ERR_PARAM;
  }
  I2C_HandleTypeDef *hi2c = (I2C_HandleTypeDef *)ctx;
  uint16_t addr8 = (uint16_t)(dev_addr7 << 1);
  /* Separate Master_Transmit (reg + STOP) + Master_Receive (START + data + STOP)
   * avoids STM32F1/Wokwi Repeated-START lockup observed on logic analyzer. */
  HAL_StatusTypeDef st = HAL_I2C_Master_Transmit(hi2c, addr8, &reg, 1U, timeout_ms);
  if (st != HAL_OK)
  {
    uint32_t err = HAL_I2C_GetError(hi2c);
    i2c1_recover_if_stuck(hi2c, st);
    return hal_status_to_bus(st, err);
  }
  st = HAL_I2C_Master_Receive(hi2c, addr8, buf, (uint16_t)len, timeout_ms);
  if (st != HAL_OK)
  {
    uint32_t err = HAL_I2C_GetError(hi2c);
    i2c1_recover_if_stuck(hi2c, st);
    return hal_status_to_bus(st, err);
  }
  return BUS_OK;
}

static bus_status_t i2c1_mem_write(void *ctx, uint8_t dev_addr7, uint8_t reg,
                                   const uint8_t *buf, size_t len, uint32_t timeout_ms)
{
  if (buf == NULL || len == 0U || len > 31U)
  {
    return BUS_ERR_PARAM;
  }
  I2C_HandleTypeDef *hi2c = (I2C_HandleTypeDef *)ctx;
  uint8_t tmp[32];
  tmp[0] = reg;
  memcpy(&tmp[1], buf, len);
  HAL_StatusTypeDef st = HAL_I2C_Master_Transmit(hi2c, (uint16_t)(dev_addr7 << 1),
                                                 tmp, (uint16_t)(len + 1U), timeout_ms);
  if (st != HAL_OK)
  {
    uint32_t err = HAL_I2C_GetError(hi2c);
    i2c1_recover_if_stuck(hi2c, st);
    return hal_status_to_bus(st, err);
  }
  return BUS_OK;
}

static bus_status_t i2c1_write(void *ctx, uint8_t dev_addr7,
                               const uint8_t *buf, size_t len, uint32_t timeout_ms)
{
  if (buf == NULL || len == 0U)
  {
    return BUS_ERR_PARAM;
  }
  I2C_HandleTypeDef *hi2c = (I2C_HandleTypeDef *)ctx;
  HAL_StatusTypeDef st = HAL_I2C_Master_Transmit(hi2c, (uint16_t)(dev_addr7 << 1),
                                                 (uint8_t *)buf, (uint16_t)len, timeout_ms);
  uint32_t err = HAL_I2C_GetError(hi2c);
  if (st != HAL_OK)
  {
    i2c1_recover_if_stuck(hi2c, st);
  }
  return hal_status_to_bus(st, err);
}

static void spi1_cs_set(void *ctx, bool active)
{
  SPI_HandleTypeDef *hspi = (SPI_HandleTypeDef *)ctx;
  if (hspi != NULL)
  {
    while (__HAL_SPI_GET_FLAG(hspi, SPI_FLAG_BSY) != RESET)
    {
    }
  }
  /* Small settling guard (~2 us @ 72 MHz) so final SCK edge settles before CS# toggles */
  for (volatile uint32_t d = 0U; d < 32U; d++)
  {
  }
  /* CS# is active LOW */
  HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, active ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static bus_status_t spi1_tx_rx(void *ctx, const uint8_t *tx, uint8_t *rx,
                               size_t len, uint32_t timeout_ms)
{
  if (len == 0U || (tx == NULL && rx == NULL))
  {
    return BUS_ERR_PARAM;
  }
  SPI_HandleTypeDef *hspi = (SPI_HandleTypeDef *)ctx;
  HAL_StatusTypeDef st = HAL_OK;

  if (tx != NULL && rx != NULL)
  {
    st = HAL_SPI_TransmitReceive(hspi, (uint8_t *)tx, rx, (uint16_t)len, timeout_ms);
  }
  else
  {
    /* Full-duplex TransmitReceive drains RXNE on every byte, prevents stale DR/OVR,
     * and guarantees all 8 SCK clocks finish before CS# changes. */
    for (size_t i = 0U; i < len; i++)
    {
      uint8_t tx_b = (tx != NULL) ? tx[i] : 0xFFU;
      uint8_t rx_b = 0xFFU;
      st = HAL_SPI_TransmitReceive(hspi, &tx_b, &rx_b, 1U, timeout_ms);
      if (st != HAL_OK)
      {
        break;
      }
      if (rx != NULL)
      {
        rx[i] = rx_b;
      }
    }
  }

  while (__HAL_SPI_GET_FLAG(hspi, SPI_FLAG_BSY) != RESET)
  {
  }

  if (st == HAL_OK)
  {
    return BUS_OK;
  }
  return (st == HAL_TIMEOUT) ? BUS_ERR_TIMEOUT : BUS_ERR_IO;
}

static void spi1_set_fast_clock(void *ctx, bool fast)
{
  SPI_HandleTypeDef *hspi = (SPI_HandleTypeDef *)ctx;
  uint32_t prescaler = fast ? SPI_BAUDRATEPRESCALER_32 : SPI_BAUDRATEPRESCALER_256;
  if (hspi->Init.BaudRatePrescaler != prescaler)
  {
    __HAL_SPI_DISABLE(hspi);
    hspi->Init.BaudRatePrescaler = prescaler;
    MODIFY_REG(hspi->Instance->CR1, SPI_CR1_BR, prescaler);
    __HAL_SPI_ENABLE(hspi);
  }
}

static bus_status_t adc1_read_raw(void *ctx, uint16_t *out_raw)
{
  if (out_raw == NULL)
  {
    return BUS_ERR_PARAM;
  }
  ADC_HandleTypeDef *hadc = (ADC_HandleTypeDef *)ctx;
  platform_probe_set(0U, true);
  HAL_StatusTypeDef st = HAL_ADC_Start(hadc);
  if (st == HAL_OK)
  {
    st = HAL_ADC_PollForConversion(hadc, 20U);
    if (st == HAL_OK)
    {
      *out_raw = (uint16_t)HAL_ADC_GetValue(hadc);
    }
    (void)HAL_ADC_Stop(hadc);
  }
  platform_probe_set(0U, false);
  return (st == HAL_OK) ? BUS_OK : BUS_ERR_TIMEOUT;
}

static bus_status_t pwm_servo_set_pulse(void *ctx, uint16_t pulse_us)
{
  TIM_HandleTypeDef *htim = (TIM_HandleTypeDef *)ctx;
  __HAL_TIM_SET_COMPARE(htim, TIM_CHANNEL_2, pulse_us);
  return BUS_OK;
}

static bus_i2c_t s_i2c1;
static bus_spi_t s_spi1;
static bus_adc_t s_adc1;
static bus_pwm_t s_pwm_servo;

void platform_board_init(void)
{
  s_i2c1.ctx       = &hi2c1;
  s_i2c1.is_ready  = i2c1_is_ready;
  s_i2c1.mem_read  = i2c1_mem_read;
  s_i2c1.mem_write = i2c1_mem_write;
  s_i2c1.write     = i2c1_write;

  s_spi1.ctx            = &hspi1;
  s_spi1.cs_set         = spi1_cs_set;
  s_spi1.tx_rx          = spi1_tx_rx;
  s_spi1.set_fast_clock = spi1_set_fast_clock;

  s_adc1.ctx      = &hadc1;
  s_adc1.read_raw = adc1_read_raw;

  s_pwm_servo.ctx          = &htim2;
  s_pwm_servo.set_pulse_us = pwm_servo_set_pulse;
}

const bus_i2c_t *platform_get_i2c1(void)      { return &s_i2c1; }
const bus_spi_t *platform_get_spi1(void)      { return &s_spi1; }
const bus_adc_t *platform_get_adc1(void)      { return &s_adc1; }
const bus_pwm_t *platform_get_pwm_servo(void) { return &s_pwm_servo; }

void platform_led_set(platform_led_t led, bool on)
{
  switch (led)
  {
    case PLATFORM_LED_HEARTBEAT:
      HAL_GPIO_WritePin(LED_HEARTBEAT_GPIO_Port, LED_HEARTBEAT_Pin, on ? GPIO_PIN_RESET : GPIO_PIN_SET);
      break;
    case PLATFORM_LED_ARM:
      HAL_GPIO_WritePin(LED_ARM_GPIO_Port, LED_ARM_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
      break;
    case PLATFORM_LED_ALARM:
      HAL_GPIO_WritePin(LED_ALARM_GPIO_Port, LED_ALARM_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
      break;
    default:
      break;
  }
}

void platform_led_toggle(platform_led_t led)
{
  switch (led)
  {
    case PLATFORM_LED_HEARTBEAT:
      HAL_GPIO_TogglePin(LED_HEARTBEAT_GPIO_Port, LED_HEARTBEAT_Pin);
      break;
    case PLATFORM_LED_ARM:
      HAL_GPIO_TogglePin(LED_ARM_GPIO_Port, LED_ARM_Pin);
      break;
    case PLATFORM_LED_ALARM:
      HAL_GPIO_TogglePin(LED_ALARM_GPIO_Port, LED_ALARM_Pin);
      break;
    default:
      break;
  }
}

void platform_probe_set(uint8_t ch, bool high)
{
  GPIO_PinState st = high ? GPIO_PIN_SET : GPIO_PIN_RESET;
  switch (ch)
  {
    case 0U: HAL_GPIO_WritePin(PROBE0_GPIO_Port, PROBE0_Pin, st); break;
    case 1U: HAL_GPIO_WritePin(PROBE1_GPIO_Port, PROBE1_Pin, st); break;
    case 2U: HAL_GPIO_WritePin(PROBE2_GPIO_Port, PROBE2_Pin, st); break;
    case 3U: HAL_GPIO_WritePin(PROBE3_GPIO_Port, PROBE3_Pin, st); break;
    default: break;
  }
}

uint32_t platform_get_tick_ms(void)
{
  return HAL_GetTick();
}

void platform_delay_ms(uint32_t ms)
{
  HAL_Delay(ms);
}

int platform_uart_getc_nonblocking(void)
{
  if (__HAL_UART_GET_FLAG(&huart1, UART_FLAG_RXNE) != RESET)
  {
    return (int)(huart1.Instance->DR & 0xFFU);
  }
  return -1;
}

void platform_uart_write(const char *str)
{
  if (str != NULL)
  {
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)str, (uint16_t)strlen(str), 100U);
  }
}
