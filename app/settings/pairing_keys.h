#pragma once

#include <stdbool.h>
#include <stdint.h>

/**
 * Secret keys negotiated with each paired host. Kept out of ihsplay.ini, in a file only the owner can read.
 */
typedef struct pairing_keys_t pairing_keys_t;

#define PAIRING_KEY_SIZE 32

#define PAIRING_KEYS_INI_NAME "pairing.ini"

/**
 * Load the keys stored in `conf_dir`. NULL keeps keys in memory only.
 */
pairing_keys_t *pairing_keys_create(const char *conf_dir);

void pairing_keys_destroy(pairing_keys_t *keys);

/**
 * Returns false, leaving `key` untouched, if there is no key for the host.
 */
bool pairing_keys_get(const pairing_keys_t *keys, uint64_t client_id, uint8_t key[PAIRING_KEY_SIZE]);

/**
 * Add or replace the key of a host, and write the file. Returns false if it couldn't be saved; the key is still kept
 * in memory then.
 */
bool pairing_keys_set(pairing_keys_t *keys, uint64_t client_id, const uint8_t key[PAIRING_KEY_SIZE]);
