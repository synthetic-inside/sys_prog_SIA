#ifndef JOURNAL_H
#define JOURNAL_H

#include <stdbool.h>
#include <stdint.h>
#include "sd_spi.h"
#include "incident_logic.h"

#define JOURNAL_BASE_LBA  200U
#define JOURNAL_CAPACITY  64U

typedef struct {
  const sd_spi_t *sd;
  uint32_t        head_seq;
  uint32_t        valid_count;
  uint32_t        crc_errors;
} journal_t;

void         journal_bind(journal_t *j, const sd_spi_t *sd);
bus_status_t journal_append(journal_t *j, const incident_record_t *rec);
bus_status_t journal_read_slot(const journal_t *j, uint32_t slot, incident_record_t *out, bool *crc_ok);
uint32_t     journal_scan_integrity(journal_t *j);

#endif /* JOURNAL_H */
