#include <string.h>
#include "fake_bus.h"
#include "mpu6050.h"
#include "ssd1306.h"
#include "sd_spi.h"

static bus_status_t fake_i2c_is_ready(void *vctx, uint8_t addr, uint32_t timeout_ms)
{
  (void)timeout_ms;
  fake_i2c_ctx_t *c = (fake_i2c_ctx_t *)vctx;
  c->last_addr = addr;
  if (c->inject_error != BUS_OK)
  {
    return c->inject_error;
  }
  if (addr == MPU6050_ADDR_DEFAULT && c->mpu_present)
  {
    return BUS_OK;
  }
  if (addr == SSD1306_ADDR_DEFAULT && c->oled_present)
  {
    return BUS_OK;
  }
  return BUS_ERR_NACK;
}

static bus_status_t fake_i2c_mem_read(void *vctx, uint8_t addr, uint8_t reg,
                                      uint8_t *buf, size_t len, uint32_t timeout_ms)
{
  (void)timeout_ms;
  fake_i2c_ctx_t *c = (fake_i2c_ctx_t *)vctx;
  c->last_addr = addr;
  if (c->inject_error != BUS_OK)
  {
    return c->inject_error;
  }
  if (addr != MPU6050_ADDR_DEFAULT || !c->mpu_present)
  {
    return BUS_ERR_NACK;
  }
  for (size_t i = 0U; i < len; i++)
  {
    buf[i] = c->mpu_regs[(reg + i) & 0xFFU];
  }
  return BUS_OK;
}

static bus_status_t fake_i2c_mem_write(void *vctx, uint8_t addr, uint8_t reg,
                                       const uint8_t *buf, size_t len, uint32_t timeout_ms)
{
  (void)timeout_ms;
  fake_i2c_ctx_t *c = (fake_i2c_ctx_t *)vctx;
  c->last_addr = addr;
  if (c->inject_error != BUS_OK)
  {
    return c->inject_error;
  }
  if (addr != MPU6050_ADDR_DEFAULT || !c->mpu_present)
  {
    return BUS_ERR_NACK;
  }
  for (size_t i = 0U; i < len; i++)
  {
    c->mpu_regs[(reg + i) & 0xFFU] = buf[i];
  }
  return BUS_OK;
}

static bus_status_t fake_i2c_write(void *vctx, uint8_t addr,
                                   const uint8_t *buf, size_t len, uint32_t timeout_ms)
{
  (void)timeout_ms;
  fake_i2c_ctx_t *c = (fake_i2c_ctx_t *)vctx;
  c->last_addr = addr;
  if (c->inject_error != BUS_OK)
  {
    return c->inject_error;
  }
  if (addr == SSD1306_ADDR_DEFAULT && c->oled_present)
  {
    c->oled_writes++;
    c->last_oled_ctrl = (len > 0U) ? buf[0] : 0U;
    c->last_oled_len  = len;
    return BUS_OK;
  }
  return BUS_ERR_NACK;
}

void fake_i2c_init(fake_i2c_ctx_t *ctx, bus_i2c_t *bus)
{
  memset(ctx, 0, sizeof(*ctx));
  ctx->mpu_present  = true;
  ctx->oled_present = true;
  ctx->mpu_regs[MPU6050_REG_WHO_AM_I] = MPU6050_WHO_AM_I_VAL;
  /* Default resting 1g on Z axis: 16384 = 0x4000 */
  ctx->mpu_regs[MPU6050_REG_ACCEL_XOUT_H + 4] = 0x40U;
  ctx->mpu_regs[MPU6050_REG_ACCEL_XOUT_H + 5] = 0x00U;

  bus->ctx       = ctx;
  bus->is_ready  = fake_i2c_is_ready;
  bus->mem_read  = fake_i2c_mem_read;
  bus->mem_write = fake_i2c_mem_write;
  bus->write     = fake_i2c_write;
}

static void spi_push_rx(fake_spi_ctx_t *c, uint8_t b)
{
  if (c->rx_tail < sizeof(c->rx_queue))
  {
    c->rx_queue[c->rx_tail++] = b;
  }
}

static uint8_t spi_pop_rx(fake_spi_ctx_t *c)
{
  if (c->rx_head < c->rx_tail)
  {
    uint8_t b = c->rx_queue[c->rx_head++];
    if (c->rx_head == c->rx_tail)
    {
      c->rx_head = 0U;
      c->rx_tail = 0U;
    }
    return b;
  }
  return 0xFFU;
}

static void fake_spi_cs_set(void *vctx, bool active)
{
  fake_spi_ctx_t *c = (fake_spi_ctx_t *)vctx;
  c->cs_active = active;
  if (active)
  {
    c->cs_assert_count++;
    c->cmd_pos = 0U;
  }
  else
  {
    c->expect_write_block = false;
    c->in_write_data      = false;
    c->cmd_pos            = 0U;
  }
}

static void fake_spi_set_fast_clock(void *vctx, bool fast)
{
  fake_spi_ctx_t *c = (fake_spi_ctx_t *)vctx;
  c->fast_clock = fast;
}

static void fake_sd_process_cmd(fake_spi_ctx_t *c)
{
  uint8_t cmd = c->cmd_buf[0] & 0x3FU;
  uint32_t arg = ((uint32_t)c->cmd_buf[1] << 24) |
                 ((uint32_t)c->cmd_buf[2] << 16) |
                 ((uint32_t)c->cmd_buf[3] << 8)  |
                 (uint32_t)c->cmd_buf[4];

  if (c->cmd_log_len < FAKE_SPI_LOG_MAX)
  {
    c->cmd_log[c->cmd_log_len++] = cmd;
  }

  c->rx_head = 0U;
  c->rx_tail = 0U;

  switch (cmd)
  {
    case SD_CMD0_GO_IDLE:
      spi_push_rx(c, 0x01U);
      break;
    case SD_CMD8_SEND_IF_COND:
      spi_push_rx(c, 0x01U);
      spi_push_rx(c, 0x00U);
      spi_push_rx(c, 0x00U);
      spi_push_rx(c, 0x01U);
      spi_push_rx(c, 0xAAU);
      break;
    case SD_CMD55_APP_CMD:
      spi_push_rx(c, 0x01U);
      break;
    case SD_ACMD41_SEND_OP:
      spi_push_rx(c, 0x00U);
      break;
    case SD_CMD58_READ_OCR:
      spi_push_rx(c, 0x00U);
      spi_push_rx(c, c->sdhc_mode ? 0xC0U : 0x80U);
      spi_push_rx(c, 0xFFU);
      spi_push_rx(c, 0x80U);
      spi_push_rx(c, 0x00U);
      break;
    case SD_CMD17_READ_SINGLE:
    {
      uint32_t lba = c->sdhc_mode ? arg : (arg / 512U);
      spi_push_rx(c, 0x00U);
      spi_push_rx(c, SD_TOKEN_START_BLOCK);
      uint32_t slot = lba % FAKE_SD_BLOCKS;
      for (size_t i = 0U; i < 512U; i++)
      {
        spi_push_rx(c, c->storage[slot][i]);
      }
      spi_push_rx(c, 0xAAU);
      spi_push_rx(c, 0x55U);
      break;
    }
    case SD_CMD24_WRITE_BLOCK:
      spi_push_rx(c, 0x00U);
      c->expect_write_block = true;
      c->in_write_data      = false;
      c->write_lba          = c->sdhc_mode ? arg : (arg / 512U);
      c->write_pos          = 0U;
      break;
    default:
      spi_push_rx(c, 0x05U);
      break;
  }
}

static bus_status_t fake_spi_tx_rx(void *vctx, const uint8_t *tx, uint8_t *rx,
                                   size_t len, uint32_t timeout_ms)
{
  (void)timeout_ms;
  fake_spi_ctx_t *c = (fake_spi_ctx_t *)vctx;
  if (c->inject_error != BUS_OK)
  {
    return c->inject_error;
  }

  for (size_t i = 0U; i < len; i++)
  {
    uint8_t out_b = (tx != NULL) ? tx[i] : 0xFFU;
    uint8_t in_b  = 0xFFU;

    if (c->cs_active)
    {
      if (c->in_write_data)
      {
        uint32_t slot = c->write_lba % FAKE_SD_BLOCKS;
        if (c->write_pos < 512U)
        {
          c->storage[slot][c->write_pos++] = out_b;
        }
        else
        {
          c->write_pos++;
          if (c->write_pos == 514U) /* After 2 CRC bytes */
          {
            c->in_write_data      = false;
            c->expect_write_block = false;
            c->rx_head            = 0U;
            c->rx_tail            = 0U;
            spi_push_rx(c, c->force_bad_data_resp ? 0x0DU : 0x05U);
            spi_push_rx(c, 0x00U); /* 1 busy byte before 0xFF ready */
            spi_push_rx(c, 0xFFU);
          }
        }
      }
      else if (c->expect_write_block && out_b == SD_TOKEN_START_BLOCK)
      {
        c->in_write_data = true;
        c->write_pos     = 0U;
      }
      else if (c->cmd_pos > 0U || (out_b & 0xC0U) == 0x40U)
      {
        c->cmd_buf[c->cmd_pos++] = out_b;
        if (c->cmd_pos == 6U)
        {
          fake_sd_process_cmd(c);
          c->cmd_pos = 0U;
        }
      }
      else
      {
        in_b = spi_pop_rx(c);
      }
    }

    if (rx != NULL)
    {
      rx[i] = in_b;
    }
  }
  return BUS_OK;
}

void fake_spi_init(fake_spi_ctx_t *ctx, bus_spi_t *bus)
{
  memset(ctx, 0, sizeof(*ctx));
  ctx->sdhc_mode = true;

  bus->ctx            = ctx;
  bus->cs_set         = fake_spi_cs_set;
  bus->tx_rx          = fake_spi_tx_rx;
  bus->set_fast_clock = fake_spi_set_fast_clock;
}

static bus_status_t fake_adc_read_raw(void *vctx, uint16_t *out_raw)
{
  fake_adc_ctx_t *c = (fake_adc_ctx_t *)vctx;
  if (c->inject_error != BUS_OK)
  {
    return c->inject_error;
  }
  *out_raw = c->raw_value;
  return BUS_OK;
}

void fake_adc_init(fake_adc_ctx_t *ctx, bus_adc_t *bus)
{
  memset(ctx, 0, sizeof(*ctx));
  ctx->raw_value = 2048U;
  bus->ctx       = ctx;
  bus->read_raw  = fake_adc_read_raw;
}

static bus_status_t fake_pwm_set_pulse(void *vctx, uint16_t pulse_us)
{
  fake_pwm_ctx_t *c = (fake_pwm_ctx_t *)vctx;
  if (c->inject_error != BUS_OK)
  {
    return c->inject_error;
  }
  c->last_pulse_us = pulse_us;
  c->call_count++;
  return BUS_OK;
}

void fake_pwm_init(fake_pwm_ctx_t *ctx, bus_pwm_t *bus)
{
  memset(ctx, 0, sizeof(*ctx));
  bus->ctx          = ctx;
  bus->set_pulse_us = fake_pwm_set_pulse;
}
