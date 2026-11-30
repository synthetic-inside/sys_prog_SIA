#include <string.h>
#include "ssd1306.h"

/* Compact 5x7 font subset for digits, uppercase ASCII, and punctuation */
static void glyph_5x7(char c, uint8_t out[5])
{
  memset(out, 0, 5U);
  if (c >= 'a' && c <= 'z')
  {
    c = (char)(c - 'a' + 'A');
  }
  switch (c)
  {
    case '0': out[0]=0x3E; out[1]=0x51; out[2]=0x49; out[3]=0x45; out[4]=0x3E; break;
    case '1': out[0]=0x00; out[1]=0x42; out[2]=0x7F; out[3]=0x40; out[4]=0x00; break;
    case '2': out[0]=0x42; out[1]=0x61; out[2]=0x51; out[3]=0x49; out[4]=0x46; break;
    case '3': out[0]=0x21; out[1]=0x41; out[2]=0x45; out[3]=0x4B; out[4]=0x31; break;
    case '4': out[0]=0x18; out[1]=0x14; out[2]=0x12; out[3]=0x7F; out[4]=0x10; break;
    case '5': out[0]=0x27; out[1]=0x45; out[2]=0x45; out[3]=0x45; out[4]=0x39; break;
    case '6': out[0]=0x3C; out[1]=0x4A; out[2]=0x49; out[3]=0x49; out[4]=0x30; break;
    case '7': out[0]=0x01; out[1]=0x71; out[2]=0x09; out[3]=0x05; out[4]=0x03; break;
    case '8': out[0]=0x36; out[1]=0x49; out[2]=0x49; out[3]=0x49; out[4]=0x36; break;
    case '9': out[0]=0x06; out[1]=0x49; out[2]=0x49; out[3]=0x29; out[4]=0x1E; break;
    case 'A': out[0]=0x7E; out[1]=0x11; out[2]=0x11; out[3]=0x11; out[4]=0x7E; break;
    case 'B': out[0]=0x7F; out[1]=0x49; out[2]=0x49; out[3]=0x49; out[4]=0x36; break;
    case 'C': out[0]=0x3E; out[1]=0x41; out[2]=0x41; out[3]=0x41; out[4]=0x22; break;
    case 'D': out[0]=0x7F; out[1]=0x41; out[2]=0x41; out[3]=0x22; out[4]=0x1C; break;
    case 'E': out[0]=0x7F; out[1]=0x49; out[2]=0x49; out[3]=0x49; out[4]=0x41; break;
    case 'F': out[0]=0x7F; out[1]=0x09; out[2]=0x09; out[3]=0x09; out[4]=0x01; break;
    case 'G': out[0]=0x3E; out[1]=0x41; out[2]=0x49; out[3]=0x49; out[4]=0x7A; break;
    case 'H': out[0]=0x7F; out[1]=0x08; out[2]=0x08; out[3]=0x08; out[4]=0x7F; break;
    case 'I': out[0]=0x00; out[1]=0x41; out[2]=0x7F; out[3]=0x41; out[4]=0x00; break;
    case 'J': out[0]=0x20; out[1]=0x40; out[2]=0x41; out[3]=0x3F; out[4]=0x01; break;
    case 'K': out[0]=0x7F; out[1]=0x08; out[2]=0x14; out[3]=0x22; out[4]=0x41; break;
    case 'L': out[0]=0x7F; out[1]=0x40; out[2]=0x40; out[3]=0x40; out[4]=0x40; break;
    case 'M': out[0]=0x7F; out[1]=0x02; out[2]=0x0C; out[3]=0x02; out[4]=0x7F; break;
    case 'N': out[0]=0x7F; out[1]=0x04; out[2]=0x08; out[3]=0x10; out[4]=0x7F; break;
    case 'O': out[0]=0x3E; out[1]=0x41; out[2]=0x41; out[3]=0x41; out[4]=0x3E; break;
    case 'P': out[0]=0x7F; out[1]=0x09; out[2]=0x09; out[3]=0x09; out[4]=0x06; break;
    case 'Q': out[0]=0x3E; out[1]=0x41; out[2]=0x51; out[3]=0x21; out[4]=0x5E; break;
    case 'R': out[0]=0x7F; out[1]=0x09; out[2]=0x19; out[3]=0x29; out[4]=0x46; break;
    case 'S': out[0]=0x46; out[1]=0x49; out[2]=0x49; out[3]=0x49; out[4]=0x31; break;
    case 'T': out[0]=0x01; out[1]=0x01; out[2]=0x7F; out[3]=0x01; out[4]=0x01; break;
    case 'U': out[0]=0x3F; out[1]=0x40; out[2]=0x40; out[3]=0x40; out[4]=0x3F; break;
    case 'V': out[0]=0x1F; out[1]=0x20; out[2]=0x40; out[3]=0x20; out[4]=0x1F; break;
    case 'W': out[0]=0x3F; out[1]=0x40; out[2]=0x38; out[3]=0x40; out[4]=0x3F; break;
    case 'X': out[0]=0x63; out[1]=0x14; out[2]=0x08; out[3]=0x14; out[4]=0x63; break;
    case 'Y': out[0]=0x07; out[1]=0x08; out[2]=0x70; out[3]=0x08; out[4]=0x07; break;
    case 'Z': out[0]=0x61; out[1]=0x51; out[2]=0x49; out[3]=0x45; out[4]=0x43; break;
    case ':': out[0]=0x00; out[1]=0x36; out[2]=0x36; out[3]=0x00; out[4]=0x00; break;
    case '-': out[0]=0x08; out[1]=0x08; out[2]=0x08; out[3]=0x08; out[4]=0x08; break;
    case '.': out[0]=0x00; out[1]=0x60; out[2]=0x60; out[3]=0x00; out[4]=0x00; break;
    case '=': out[0]=0x14; out[1]=0x14; out[2]=0x14; out[3]=0x14; out[4]=0x14; break;
    case '/': out[0]=0x20; out[1]=0x10; out[2]=0x08; out[3]=0x04; out[4]=0x02; break;
    default:  break;
  }
}

static bus_status_t send_cmds(const ssd1306_t *dev, const uint8_t *cmds, size_t n)
{
  uint8_t buf[32];
  if (n + 1U > sizeof(buf))
  {
    return BUS_ERR_PARAM;
  }
  buf[0] = 0x00U; /* Control byte: Co=0, D/C#=0 (command stream) */
  memcpy(&buf[1], cmds, n);
  return dev->bus->write(dev->bus->ctx, dev->addr7, buf, n + 1U, dev->timeout_ms);
}

void ssd1306_bind(ssd1306_t *dev, const bus_i2c_t *bus, uint8_t addr7)
{
  if (dev == NULL)
  {
    return;
  }
  dev->bus        = bus;
  dev->addr7      = addr7;
  dev->timeout_ms = 50U;
}

bus_status_t ssd1306_probe(const ssd1306_t *dev)
{
  if (dev == NULL || dev->bus == NULL || dev->bus->is_ready == NULL)
  {
    return BUS_ERR_PARAM;
  }
  return dev->bus->is_ready(dev->bus->ctx, dev->addr7, dev->timeout_ms);
}

bus_status_t ssd1306_init(const ssd1306_t *dev)
{
  if (dev == NULL || dev->bus == NULL || dev->bus->write == NULL)
  {
    return BUS_ERR_PARAM;
  }
  static const uint8_t init_seq[] = {
    0xAEU,       /* Display OFF */
    0xD5U, 0x80U,/* Display clock divide */
    0xA8U, 0x3FU,/* Multiplex 1/64 */
    0xD3U, 0x00U,/* Display offset = 0 */
    0x40U,       /* Start line = 0 */
    0x8DU, 0x14U,/* Enable charge pump */
    0x20U, 0x02U,/* Page addressing mode */
    0xA1U,       /* Segment remap */
    0xC8U,       /* COM scan dir remapped */
    0xDAU, 0x12U,/* COM pins */
    0x81U, 0xCFU,/* Contrast */
    0xD9U, 0xF1U,/* Pre-charge */
    0xDBU, 0x40U,/* VCOMH deselect */
    0xA4U,       /* Resume RAM content */
    0xA6U,       /* Normal display */
    0xAFU        /* Display ON */
  };
  bus_status_t st = send_cmds(dev, init_seq, sizeof(init_seq));
  if (st != BUS_OK)
  {
    return st;
  }
  return ssd1306_clear(dev);
}

bus_status_t ssd1306_clear(const ssd1306_t *dev)
{
  for (uint8_t p = 0U; p < SSD1306_PAGES; p++)
  {
    bus_status_t st = ssd1306_draw_text_page(dev, p, "");
    if (st != BUS_OK)
    {
      return st;
    }
  }
  return BUS_OK;
}

bus_status_t ssd1306_draw_text_page(const ssd1306_t *dev, uint8_t page, const char *text)
{
  if (dev == NULL || dev->bus == NULL || dev->bus->write == NULL ||
      page >= SSD1306_PAGES || text == NULL)
  {
    return BUS_ERR_PARAM;
  }

  uint8_t addr_cmds[3] = {
    (uint8_t)(0xB0U | page),
    0x00U, /* Lower column start = 0 */
    0x10U  /* Higher column start = 0 */
  };
  bus_status_t st = send_cmds(dev, addr_cmds, sizeof(addr_cmds));
  if (st != BUS_OK)
  {
    return st;
  }

  uint8_t line[1U + SSD1306_WIDTH];
  memset(line, 0, sizeof(line));
  line[0] = 0x40U; /* Control byte: data stream */

  size_t col = 0U;
  for (size_t i = 0U; text[i] != '\0' && (col + 6U) <= SSD1306_WIDTH; i++)
  {
    uint8_t glyph[5];
    glyph_5x7(text[i], glyph);
    memcpy(&line[1U + col], glyph, 5U);
    col += 6U;
  }

  return dev->bus->write(dev->bus->ctx, dev->addr7, line, sizeof(line), dev->timeout_ms);
}
