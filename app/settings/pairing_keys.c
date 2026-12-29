#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <ini.h>
#include "ini_writer.h"

#include "pairing_keys.h"

#include "util/path_join.h"
#include "logging.h"

#define CLIENT_ID_HEX_LEN 16
#define KEY_HEX_LEN (PAIRING_KEY_SIZE * 2)

typedef struct pairing_key_t {
    uint64_t client_id;
    uint8_t key[PAIRING_KEY_SIZE];
    struct pairing_key_t *next;
} pairing_key_t;

struct pairing_keys_t {
    /** NULL when keys are kept in memory only */
    char *path;
    pairing_key_t *head;
};

static int load_handler(void *user, const char *section, const char *name, const char *value);

static bool put_key(pairing_keys_t *keys, uint64_t client_id, const uint8_t *key);

static bool save(const pairing_keys_t *keys);

static bool write_file(const pairing_keys_t *keys, const char *path);

static int hex_digit(char c);

static void wipe(void *data, size_t len);

pairing_keys_t *pairing_keys_create(const char *conf_dir) {
    pairing_keys_t *keys = calloc(1, sizeof(pairing_keys_t));
    if (keys == NULL || conf_dir == NULL) {
        return keys;
    }
    keys->path = path_join(conf_dir, PAIRING_KEYS_INI_NAME);
    if (keys->path != NULL && ini_parse(keys->path, load_handler, keys) == -1 && errno != ENOENT) {
        commons_log_warn("PairingKeys", "Can't open %s: %s", keys->path, strerror(errno));
    }
    return keys;
}

void pairing_keys_destroy(pairing_keys_t *keys) {
    pairing_key_t *item = keys->head;
    while (item != NULL) {
        pairing_key_t *next = item->next;
        wipe(item, sizeof(pairing_key_t));
        free(item);
        item = next;
    }
    free(keys->path);
    free(keys);
}

bool pairing_keys_get(const pairing_keys_t *keys, uint64_t client_id, uint8_t key[PAIRING_KEY_SIZE]) {
    for (const pairing_key_t *item = keys->head; item != NULL; item = item->next) {
        if (item->client_id == client_id) {
            memcpy(key, item->key, PAIRING_KEY_SIZE);
            return true;
        }
    }
    return false;
}

bool pairing_keys_set(pairing_keys_t *keys, uint64_t client_id, const uint8_t key[PAIRING_KEY_SIZE]) {
    if (!put_key(keys, client_id, key)) {
        commons_log_warn("PairingKeys", "Can't store key: out of memory");
        return false;
    }
    return keys->path == NULL || save(keys);
}

/* Malformed entries are skipped. Always returns 1, so they don't count as parse errors. */
static int load_handler(void *user, const char *section, const char *name, const char *value) {
    if (strcmp(name, "key") != 0 || strlen(section) != CLIENT_ID_HEX_LEN ||
        strspn(section, "0123456789abcdef") != CLIENT_ID_HEX_LEN || strlen(value) != KEY_HEX_LEN) {
        return 1;
    }
    uint8_t key[PAIRING_KEY_SIZE];
    for (int i = 0; i < PAIRING_KEY_SIZE; i++) {
        int high = hex_digit(value[i * 2]), low = hex_digit(value[i * 2 + 1]);
        if (high < 0 || low < 0) {
            return 1;
        }
        key[i] = (uint8_t) (high << 4 | low);
    }
    put_key(user, strtoull(section, NULL, 16), key);
    wipe(key, sizeof(key));
    return 1;
}

static bool put_key(pairing_keys_t *keys, uint64_t client_id, const uint8_t *key) {
    pairing_key_t **link = &keys->head;
    while (*link != NULL && (*link)->client_id != client_id) {
        link = &(*link)->next;
    }
    if (*link == NULL) {
        *link = calloc(1, sizeof(pairing_key_t));
        if (*link == NULL) {
            return false;
        }
        (*link)->client_id = client_id;
    }
    memcpy((*link)->key, key, PAIRING_KEY_SIZE);
    return true;
}

/* Replace the file as a whole, so a power cut leaves either the old keys or the new ones. */
static bool save(const pairing_keys_t *keys) {
    size_t tmp_size = strlen(keys->path) + sizeof(".tmp");
    char *tmp_path = malloc(tmp_size);
    if (tmp_path == NULL) {
        commons_log_warn("PairingKeys", "Can't save %s: out of memory", keys->path);
        return false;
    }
    snprintf(tmp_path, tmp_size, "%s.tmp", keys->path);
    bool saved = write_file(keys, tmp_path) && rename(tmp_path, keys->path) == 0;
    if (!saved) {
        commons_log_warn("PairingKeys", "Can't save %s: %s", keys->path, strerror(errno));
        unlink(tmp_path);
    }
    free(tmp_path);
    return saved;
}

/* On failure, errno tells why. */
static bool write_file(const pairing_keys_t *keys, const char *path) {
    /* A leftover file could have looser permissions, so always create a new one. */
    unlink(path);
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        return false;
    }
    FILE *fp = fdopen(fd, "w");
    if (fp == NULL) {
        int err = errno;
        close(fd);
        errno = err;
        return false;
    }
    for (const pairing_key_t *item = keys->head; item != NULL; item = item->next) {
        char section[CLIENT_ID_HEX_LEN + 1];
        snprintf(section, sizeof(section), "%016" PRIx64, item->client_id);
        char hex[KEY_HEX_LEN + 1];
        for (int i = 0; i < PAIRING_KEY_SIZE; i++) {
            snprintf(&hex[i * 2], 3, "%02x", item->key[i]);
        }
        ini_write_section(fp, section);
        ini_write_string(fp, "key", hex);
        wipe(hex, sizeof(hex));
    }
    bool written = fflush(fp) == 0 && !ferror(fp) && fsync(fd) == 0;
    int err = errno;
    if (fclose(fp) != 0 && written) {
        return false;
    }
    errno = err;
    return written;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    } else if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    } else if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static void wipe(void *data, size_t len) {
    volatile uint8_t *p = data;
    while (len-- > 0) {
        *p++ = 0;
    }
}
