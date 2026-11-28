/*
 * Loads the LDN key material from the `keys` partition.
 *
 * The prebuilt ESP32 package is keyless on purpose: prod.keys is copyrighted
 * console data and must never be part of a release zip. The flash helper writes
 * a small, checksummed blob into this partition; the firmware reads it at boot.
 */
#include <stddef.h>
#include <string.h>

#include "esp_log.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"

#include "ldn_keys.h"

static const char *TAG = "ldnkeys";

typedef struct __attribute__((packed)) {
    uint8_t magic[4];
    uint16_t version;
    uint16_t reserved;
    uint8_t kek_gen[16];
    uint8_t key_gen[16];
    uint8_t master_00[16];
    uint8_t master_12[16];
    uint32_t crc;
} ldn_keys_blob_t;

uint8_t g_kek_gen[16];
uint8_t g_key_gen[16];
uint8_t g_master_00[16];
uint8_t g_master_12[16];

static bool s_ready;

bool ldn_keys_ready(void) {
    return s_ready;
}

bool ldn_keys_load(void) {
    s_ready = false;

    const esp_partition_t *part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA,
        (esp_partition_subtype_t)LDN_KEYS_PARTITION_SUBTYPE,
        LDN_KEYS_PARTITION_LABEL);
    if (!part) {
        ESP_LOGE(TAG, "no `%s` partition: flash keys.bin (full flash needed)",
                 LDN_KEYS_PARTITION_LABEL);
        return false;
    }

    ldn_keys_blob_t blob;
    esp_err_t err = esp_partition_read(part, 0, &blob, sizeof(blob));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "keys partition read failed: %s", esp_err_to_name(err));
        return false;
    }

    if (memcmp(blob.magic, "CIVK", 4) != 0 ||
        blob.version != LDN_KEYS_VERSION) {
        ESP_LOGE(TAG, "keys partition is empty or has the wrong version");
        return false;
    }

    uint32_t crc = esp_rom_crc32_le(
        0, (const uint8_t *)&blob, (uint32_t)offsetof(ldn_keys_blob_t, crc));
    if (crc != blob.crc) {
        ESP_LOGE(TAG, "keys partition checksum mismatch");
        return false;
    }

    memcpy(g_kek_gen, blob.kek_gen, sizeof(g_kek_gen));
    memcpy(g_key_gen, blob.key_gen, sizeof(g_key_gen));
    memcpy(g_master_00, blob.master_00, sizeof(g_master_00));
    memcpy(g_master_12, blob.master_12, sizeof(g_master_12));

    s_ready = true;
    ESP_LOGI(TAG, "LDN keys loaded from `%s`", LDN_KEYS_PARTITION_LABEL);
    return true;
}
