#pragma once

#include <stdbool.h>
#include <stdint.h>

/* LDN key material lives in the `keys` flash partition, not in the app image.
 * A prebuilt firmware package can therefore be shared without prod.keys: the
 * installer script writes the user's keys into that partition. */
#define LDN_KEYS_PARTITION_LABEL "keys"
#define LDN_KEYS_PARTITION_SUBTYPE 0x40
#define LDN_KEYS_VERSION 1
#define LDN_KEYS_BLOB_SIZE 0x1000

extern uint8_t g_kek_gen[16];
extern uint8_t g_key_gen[16];
extern uint8_t g_master_00[16];
extern uint8_t g_master_12[16];

/* Reads and validates the keys partition. Safe to call more than once. */
bool ldn_keys_load(void);

/* True after ldn_keys_load() found a complete, checksummed key blob. */
bool ldn_keys_ready(void);
