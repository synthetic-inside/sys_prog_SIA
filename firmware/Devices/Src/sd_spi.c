#include "sd_spi.h"

static bus_status_t sd_xfer_byte(const sd_spi_t *dev, uint8_t tx, uint8_t *rx)
{
  uint8_t dummy_rx = 0xFFU;
  bus_status_t st = dev->bus->tx_rx(dev->bus->ctx, &tx, rx ? rx : &dummy_rx, 1U, dev->timeout_ms);
  return st;
}

static bus_status_t sd_wait_ready(const sd_spi_t *dev, uint32_t max_polls)
{
  uint8_t b = 0U;
  for (uint32_t i = 0U; i < max_polls; i++)
  {
    bus_status_t st = sd_xfer_byte(dev, 0xFFU, &b);
    if (st != BUS_OK)
    {
      return st;
    }
    if (b == 0xFFU)
    {
      return BUS_OK;
    }
  }
  return BUS_ERR_TIMEOUT;
}

static bus_status_t sd_send_cmd(const sd_spi_t *dev, uint8_t cmd, uint32_t arg,
                                uint8_t crc, uint8_t *out_r1)
{
  uint8_t frame[6] = {
    (uint8_t)(0x40U | (cmd & 0x3FU)),
    (uint8_t)(arg >> 24),
    (uint8_t)(arg >> 16),
    (uint8_t)(arg >> 8),
    (uint8_t)(arg),
    crc
  };

  bus_status_t st = dev->bus->tx_rx(dev->bus->ctx, frame, NULL, sizeof(frame), dev->timeout_ms);
  if (st != BUS_OK)
  {
    return st;
  }

  /* Poll up to 16 bytes for R1 response (bit 7 == 0) */
  for (uint8_t i = 0U; i < 16U; i++)
  {
    uint8_t r1 = 0xFFU;
    st = sd_xfer_byte(dev, 0xFFU, &r1);
    if (st != BUS_OK)
    {
      return st;
    }
    if ((r1 & 0x80U) == 0U)
    {
      *out_r1 = r1;
      return BUS_OK;
    }
  }
  return BUS_ERR_TIMEOUT;
}

void sd_spi_bind(sd_spi_t *dev, const bus_spi_t *bus)
{
  if (dev == NULL)
  {
    return;
  }
  dev->bus         = bus;
  dev->initialized = false;
  dev->is_sdhc     = false;
  dev->ocr         = 0U;
  dev->timeout_ms  = 100U;
}

bus_status_t sd_spi_init(sd_spi_t *dev)
{
  if (dev == NULL || dev->bus == NULL ||
      dev->bus->cs_set == NULL || dev->bus->tx_rx == NULL)
  {
    return BUS_ERR_PARAM;
  }

  dev->initialized = false;
  dev->is_sdhc     = false;
  dev->ocr         = 0U;

  if (dev->bus->set_fast_clock != NULL)
  {
    dev->bus->set_fast_clock(dev->bus->ctx, false);
  }

  /* 1. Send >= 74 dummy clock cycles with CS# deasserted (HIGH) */
  dev->bus->cs_set(dev->bus->ctx, false);
  uint8_t dummy[10] = {0xFFU,0xFFU,0xFFU,0xFFU,0xFFU,0xFFU,0xFFU,0xFFU,0xFFU,0xFFU};
  bus_status_t st = dev->bus->tx_rx(dev->bus->ctx, dummy, NULL, sizeof(dummy), dev->timeout_ms);
  if (st != BUS_OK)
  {
    return st;
  }

  /* 2. CMD0: GO_IDLE_STATE (valid CRC = 0x95), expect R1 = 0x01 */
  uint8_t r1 = 0xFFU;
  dev->bus->cs_set(dev->bus->ctx, true);
  st = sd_send_cmd(dev, SD_CMD0_GO_IDLE, 0U, 0x95U, &r1);
  dev->bus->cs_set(dev->bus->ctx, false);
  (void)sd_xfer_byte(dev, 0xFFU, NULL);
  if (st != BUS_OK || r1 != 0x01U)
  {
    return (st != BUS_OK) ? st : BUS_ERR_IO;
  }

  /* 3. CMD8: SEND_IF_COND (0x000001AA, valid CRC = 0x87) */
  uint8_t r7[4] = {0};
  dev->bus->cs_set(dev->bus->ctx, true);
  st = sd_send_cmd(dev, SD_CMD8_SEND_IF_COND, 0x000001AAU, 0x87U, &r1);
  if (st == BUS_OK && r1 == 0x01U)
  {
    st = dev->bus->tx_rx(dev->bus->ctx, NULL, r7, sizeof(r7), dev->timeout_ms);
  }
  dev->bus->cs_set(dev->bus->ctx, false);
  (void)sd_xfer_byte(dev, 0xFFU, NULL);
  if (st != BUS_OK)
  {
    return st;
  }

  bool is_v2 = (r1 == 0x01U && r7[2] == 0x01U && r7[3] == 0xAAU);

  /* 4. ACMD41 initialization loop (CMD55 + ACMD41) */
  bool ready = false;
  for (uint32_t tries = 0U; tries < 200U; tries++)
  {
    dev->bus->cs_set(dev->bus->ctx, true);
    st = sd_send_cmd(dev, SD_CMD55_APP_CMD, 0U, 0x65U, &r1);
    dev->bus->cs_set(dev->bus->ctx, false);
    (void)sd_xfer_byte(dev, 0xFFU, NULL);
    if (st != BUS_OK)
    {
      return st;
    }

    dev->bus->cs_set(dev->bus->ctx, true);
    st = sd_send_cmd(dev, SD_ACMD41_SEND_OP, is_v2 ? 0x40000000U : 0U, 0x77U, &r1);
    dev->bus->cs_set(dev->bus->ctx, false);
    (void)sd_xfer_byte(dev, 0xFFU, NULL);
    if (st != BUS_OK)
    {
      return st;
    }
    if (r1 == 0x00U)
    {
      ready = true;
      break;
    }
  }
  if (!ready)
  {
    return BUS_ERR_TIMEOUT;
  }

  /* 5. CMD58: READ_OCR to detect SDHC (CCS bit 30) */
  if (is_v2)
  {
    uint8_t ocr[4] = {0};
    dev->bus->cs_set(dev->bus->ctx, true);
    st = sd_send_cmd(dev, SD_CMD58_READ_OCR, 0U, 0xFDU, &r1);
    if (st == BUS_OK && r1 == 0x00U)
    {
      st = dev->bus->tx_rx(dev->bus->ctx, NULL, ocr, sizeof(ocr), dev->timeout_ms);
      if (st == BUS_OK)
      {
        dev->ocr = ((uint32_t)ocr[0] << 24) | ((uint32_t)ocr[1] << 16) |
                   ((uint32_t)ocr[2] << 8)  | (uint32_t)ocr[3];
        dev->is_sdhc = ((dev->ocr & 0x40000000U) != 0U);
      }
    }
    dev->bus->cs_set(dev->bus->ctx, false);
    (void)sd_xfer_byte(dev, 0xFFU, NULL);
    if (st != BUS_OK)
    {
      return st;
    }
  }

  if (dev->bus->set_fast_clock != NULL)
  {
    dev->bus->set_fast_clock(dev->bus->ctx, true);
  }
  dev->initialized = true;
  return BUS_OK;
}

bus_status_t sd_spi_read_block(const sd_spi_t *dev, uint32_t lba, uint8_t buf[SD_BLOCK_SIZE])
{
  if (dev == NULL || !dev->initialized || buf == NULL)
  {
    return BUS_ERR_PARAM;
  }

  uint32_t addr = dev->is_sdhc ? lba : (lba * SD_BLOCK_SIZE);
  uint8_t  r1   = 0xFFU;

  dev->bus->cs_set(dev->bus->ctx, true);
  bus_status_t st = sd_send_cmd(dev, SD_CMD17_READ_SINGLE, addr, 0xFFU, &r1);
  if (st != BUS_OK || r1 != 0x00U)
  {
    dev->bus->cs_set(dev->bus->ctx, false);
    (void)sd_xfer_byte(dev, 0xFFU, NULL);
    return (st != BUS_OK) ? st : BUS_ERR_IO;
  }

  /* Wait for start-of-data token 0xFE */
  uint8_t token = 0xFFU;
  for (uint32_t i = 0U; i < 2000U; i++)
  {
    st = sd_xfer_byte(dev, 0xFFU, &token);
    if (st != BUS_OK)
    {
      break;
    }
    if (token == SD_TOKEN_START_BLOCK)
    {
      break;
    }
  }

  if (st == BUS_OK && token == SD_TOKEN_START_BLOCK)
  {
    st = dev->bus->tx_rx(dev->bus->ctx, NULL, buf, SD_BLOCK_SIZE, dev->timeout_ms);
    if (st == BUS_OK)
    {
      /* Discard 16-bit CRC */
      uint8_t crc_bytes[2];
      st = dev->bus->tx_rx(dev->bus->ctx, NULL, crc_bytes, 2U, dev->timeout_ms);
    }
  }
  else if (st == BUS_OK)
  {
    st = BUS_ERR_TIMEOUT;
  }

  dev->bus->cs_set(dev->bus->ctx, false);
  (void)sd_xfer_byte(dev, 0xFFU, NULL);
  return st;
}

bus_status_t sd_spi_write_block(const sd_spi_t *dev, uint32_t lba, const uint8_t buf[SD_BLOCK_SIZE])
{
  if (dev == NULL || !dev->initialized || buf == NULL)
  {
    return BUS_ERR_PARAM;
  }

  uint32_t addr = dev->is_sdhc ? lba : (lba * SD_BLOCK_SIZE);
  uint8_t  r1   = 0xFFU;

  dev->bus->cs_set(dev->bus->ctx, true);
  bus_status_t st = sd_send_cmd(dev, SD_CMD24_WRITE_BLOCK, addr, 0xFFU, &r1);
  if (st != BUS_OK || r1 != 0x00U)
  {
    dev->bus->cs_set(dev->bus->ctx, false);
    (void)sd_xfer_byte(dev, 0xFFU, NULL);
    return (st != BUS_OK) ? st : BUS_ERR_IO;
  }

  /* Send 1 dummy byte, data start token 0xFE, 512 bytes payload, 2 dummy CRC bytes */
  (void)sd_xfer_byte(dev, 0xFFU, NULL);
  st = sd_xfer_byte(dev, SD_TOKEN_START_BLOCK, NULL);
  if (st == BUS_OK)
  {
    st = dev->bus->tx_rx(dev->bus->ctx, buf, NULL, SD_BLOCK_SIZE, dev->timeout_ms);
  }
  if (st == BUS_OK)
  {
    uint8_t crc_dummy[2] = {0xFFU, 0xFFU};
    st = dev->bus->tx_rx(dev->bus->ctx, crc_dummy, NULL, 2U, dev->timeout_ms);
  }

  if (st == BUS_OK)
  {
    uint8_t data_resp = 0xFFU;
    for (uint8_t tries = 0U; tries < 8U; tries++)
    {
      st = sd_xfer_byte(dev, 0xFFU, &data_resp);
      if (st != BUS_OK || data_resp != 0xFFU)
      {
        break;
      }
    }
    if (st == BUS_OK && (data_resp & 0x1FU) != 0x05U)
    {
      st = BUS_ERR_IO;
    }
    if (st == BUS_OK)
    {
      st = sd_wait_ready(dev, 10000U);
    }
  }

  dev->bus->cs_set(dev->bus->ctx, false);
  (void)sd_xfer_byte(dev, 0xFFU, NULL);
  return st;
}
