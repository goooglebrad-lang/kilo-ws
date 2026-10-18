#include "shared/data/storage.h"

#include <string.h>

#include "shared/comm/crc24.h"

void irr_storage_init(irr_storage_t *s)
{
    for (int i = 0; i < IRR_STORAGE_MAX_RECORDS; i++) {
        s->records[i].valid = false;
    }
}

static irr_storage_record_t *find_slot(irr_storage_t *s, uint32_t key)
{
    for (int i = 0; i < IRR_STORAGE_MAX_RECORDS; i++) {
        if (s->records[i].valid && s->records[i].key == key) {
            return &s->records[i];
        }
    }
    return NULL;
}

static irr_storage_record_t *free_slot(irr_storage_t *s)
{
    for (int i = 0; i < IRR_STORAGE_MAX_RECORDS; i++) {
        if (!s->records[i].valid) {
            return &s->records[i];
        }
    }
    return NULL;
}

bool irr_storage_put(irr_storage_t *s, uint32_t key, const uint8_t *data, uint8_t length)
{
    if (length > IRR_STORAGE_RECORD_DATA) {
        return false;
    }
    irr_storage_record_t *rec = find_slot(s, key);
    if (rec == NULL) {
        rec = free_slot(s);
        if (rec == NULL) {
            return false; /* full */
        }
    }

    uint8_t header[5];
    header[0] = (uint8_t)(key & 0xFF);
    header[1] = (uint8_t)((key >> 8) & 0xFF);
    header[2] = (uint8_t)((key >> 16) & 0xFF);
    header[3] = (uint8_t)((key >> 24) & 0xFF);
    header[4] = length;

    /* Compute CRC over key + length + data. */
    uint8_t composite[IRR_STORAGE_RECORD_DATA + 5];
    memcpy(composite, header, 5);
    memcpy(composite + 5, data, length);

    rec->key = key;
    memcpy(rec->data, data, length);
    rec->length = length;
    rec->crc = irr_crc24(composite, 5 + length);
    rec->valid = true;
    return true;
}

bool irr_storage_get(irr_storage_t *s, uint32_t key, uint8_t *data, uint8_t *length)
{
    irr_storage_record_t *rec = find_slot(s, key);
    if (rec == NULL) {
        return false;
    }

    uint8_t composite[IRR_STORAGE_RECORD_DATA + 5];
    uint8_t header[5];
    header[0] = (uint8_t)(key & 0xFF);
    header[1] = (uint8_t)((key >> 8) & 0xFF);
    header[2] = (uint8_t)((key >> 16) & 0xFF);
    header[3] = (uint8_t)((key >> 24) & 0xFF);
    header[4] = rec->length;
    memcpy(composite, header, 5);
    memcpy(composite + 5, rec->data, rec->length);

    if (irr_crc24(composite, 5 + rec->length) != rec->crc) {
        return false; /* corruption detected */
    }

    memcpy(data, rec->data, rec->length);
    *length = rec->length;
    return true;
}

bool irr_storage_put_u32(irr_storage_t *s, uint32_t key, uint32_t value)
{
    uint8_t data[4];
    data[0] = (uint8_t)(value & 0xFF);
    data[1] = (uint8_t)((value >> 8) & 0xFF);
    data[2] = (uint8_t)((value >> 16) & 0xFF);
    data[3] = (uint8_t)((value >> 24) & 0xFF);
    return irr_storage_put(s, key, data, 4);
}

bool irr_storage_get_u32(irr_storage_t *s, uint32_t key, uint32_t *value)
{
    uint8_t data[4];
    uint8_t length = 0;
    if (!irr_storage_get(s, key, data, &length) || length != 4) {
        return false;
    }
    *value = (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
             ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
    return true;
}
