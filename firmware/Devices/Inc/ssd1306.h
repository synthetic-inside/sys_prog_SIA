#ifndef SSD1306_H
#define SSD1306_H

#include <stdint.h>
#include "bus_if.h"

#define SSD1306_ADDR_DEFAULT 0x3CU
#define SSD1306_WIDTH        128U
#define SSD1306_HEIGHT       64U
#define SSD1306_PAGES        8U

typedef struct {
  const bus_i2c_t *bus;
  uint8_t          addr7;
  uint32_t         timeout_ms;
} ssd1306_t;

void         ssd1306_bind(ssd1306_t *dev, const bus_i2c_t *bus, uint8_t addr7);
bus_status_t ssd1306_probe(const ssd1306_t *dev);
bus_status_t ssd1306_init(const ssd1306_t *dev);
bus_status_t ssd1306_clear(const ssd1306_t *dev);
bus_status_t ssd1306_draw_text_page(const ssd1306_t *dev, uint8_t page, const char *text);

#endif /* SSD1306_H */
