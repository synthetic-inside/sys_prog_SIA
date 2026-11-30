#include <string.h>
#include "journal.h"

static uint8_t s_blk_buf[SD_BLOCK_SIZE];

void journal_bind(journal_t *j, const sd_spi_t *sd)
{
  if (j == NULL)
  {
    return;
  }
  j->sd          = sd;
  j->head_seq    = 0U;
  j->valid_count = 0U;
  j->crc_errors  = 0U;
}

bus_status_t journal_append(journal_t *j, const incident_record_t *rec)
{
  if (j == NULL || j->sd == NULL || rec == NULL)
  {
    return BUS_ERR_PARAM;
  }
  uint32_t slot = j->head_seq % JOURNAL_CAPACITY;
  memset(s_blk_buf, 0, sizeof(s_blk_buf));
  memcpy(s_blk_buf, rec, sizeof(*rec));

  bus_status_t st = sd_spi_write_block(j->sd, JOURNAL_BASE_LBA + slot, s_blk_buf);
  if (st == BUS_OK)
  {
    j->head_seq++;
    if (j->valid_count < JOURNAL_CAPACITY)
    {
      j->valid_count++;
    }
  }
  return st;
}

bus_status_t journal_read_slot(const journal_t *j, uint32_t slot, incident_record_t *out, bool *crc_ok)
{
  if (j == NULL || j->sd == NULL || out == NULL || slot >= JOURNAL_CAPACITY)
  {
    return BUS_ERR_PARAM;
  }
  bus_status_t st = sd_spi_read_block(j->sd, JOURNAL_BASE_LBA + slot, s_blk_buf);
  if (st != BUS_OK)
  {
    return st;
  }
  memcpy(out, s_blk_buf, sizeof(*out));
  if (crc_ok != NULL)
  {
    *crc_ok = incident_verify_record(out);
  }
  return BUS_OK;
}

uint32_t journal_scan_integrity(journal_t *j)
{
  if (j == NULL || j->sd == NULL)
  {
    return 0U;
  }
  uint32_t valid = 0U;
  uint32_t bad   = 0U;
  uint32_t max_seq = 0U;

  for (uint32_t slot = 0U; slot < JOURNAL_CAPACITY; slot++)
  {
    incident_record_t rec;
    bool ok = false;
    if (journal_read_slot(j, slot, &rec, &ok) == BUS_OK)
    {
      if (rec.magic == INCIDENT_MAGIC)
      {
        if (ok)
        {
          valid++;
          if (rec.seq >= max_seq)
          {
            max_seq = rec.seq + 1U;
          }
        }
        else
        {
          bad++;
        }
      }
    }
  }
  j->valid_count = valid;
  j->crc_errors  = bad;
  j->head_seq    = max_seq;
  return valid;
}
