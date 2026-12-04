#ifndef SD_SPI_H
#define SD_SPI_H

#include <stdbool.h>
#include <stdint.h>
#include "bus_if.h"

#define SD_BLOCK_SIZE   512U

/* Standard SD SPI commands (SD Physical Layer Spec v8.00, sec. 7.3.1.3) */
#define SD_CMD0_GO_IDLE      0U
#define SD_CMD8_SEND_IF_COND 8U
#define SD_CMD17_READ_SINGLE 17U
#define SD_CMD24_WRITE_BLOCK 24U
#define SD_CMD55_APP_CMD     55U
#define SD_CMD58_READ_OCR    58U
#define SD_ACMD41_SEND_OP    41U

#define SD_TOKEN_START_BLOCK 0xFEU

typedef struct {
  const bus_spi_t *bus;
  bool             initialized;
  bool             is_sdhc;
  uint32_t         ocr;
  uint32_t         timeout_ms;
} sd_spi_t;

void         sd_spi_bind(sd_spi_t *dev, const bus_spi_t *bus);
bus_status_t sd_spi_init(sd_spi_t *dev);
bus_status_t sd_spi_read_block(const sd_spi_t *dev, uint32_t lba, uint8_t buf[SD_BLOCK_SIZE]);
bus_status_t sd_spi_write_block(const sd_spi_t *dev, uint32_t lba, const uint8_t buf[SD_BLOCK_SIZE]);

#endif /* SD_SPI_H */
