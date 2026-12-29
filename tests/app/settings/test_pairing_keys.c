/* The checks are asserts, keep them in release builds */
#undef NDEBUG

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "settings/pairing_keys.h"
#include "util/path_join.h"
#include "logging.h"

#define HOST_A 0x0123456789abcdefULL
#define HOST_B 0xfedcba9876543210ULL

#define HEX_KEY_11 "1111111111111111111111111111111111111111111111111111111111111111"
#define HEX_KEY_22 "2222222222222222222222222222222222222222222222222222222222222222"

static char dir[256];

static void make_dir() {
    const char *tmp = getenv("TMPDIR");
    snprintf(dir, sizeof(dir), "%s/ihsplay_test_XXXXXX", tmp != NULL ? tmp : "/tmp");
    assert(mkdtemp(dir) != NULL);
}

static void remove_dir() {
    char *path = path_join(dir, PAIRING_KEYS_INI_NAME);
    unlink(path);
    free(path);
    /* Fails if anything else, like a temporary file, was left behind */
    assert(rmdir(dir) == 0);
}

static void expect_key(const pairing_keys_t *keys, uint64_t client_id, uint8_t fill) {
    uint8_t key[PAIRING_KEY_SIZE], expected[PAIRING_KEY_SIZE];
    memset(key, 0, sizeof(key));
    memset(expected, fill, sizeof(expected));
    assert(pairing_keys_get(keys, client_id, key));
    assert(memcmp(key, expected, sizeof(key)) == 0);
}

static void expect_unknown(const pairing_keys_t *keys, uint64_t client_id) {
    uint8_t key[PAIRING_KEY_SIZE], untouched[PAIRING_KEY_SIZE];
    memset(key, 0xA5, sizeof(key));
    memset(untouched, 0xA5, sizeof(untouched));
    assert(!pairing_keys_get(keys, client_id, key));
    assert(memcmp(key, untouched, sizeof(key)) == 0);
}

static bool set_key(pairing_keys_t *keys, uint64_t client_id, uint8_t fill) {
    uint8_t key[PAIRING_KEY_SIZE];
    memset(key, fill, sizeof(key));
    return pairing_keys_set(keys, client_id, key);
}

/* What the app does when it is restarted */
static pairing_keys_t *reload(pairing_keys_t *keys) {
    pairing_keys_destroy(keys);
    return pairing_keys_create(dir);
}

static void test_persistence() {
    make_dir();
    pairing_keys_t *keys = pairing_keys_create(dir);
    expect_unknown(keys, HOST_A);
    assert(set_key(keys, HOST_A, 0x11));
    keys = reload(keys);
    expect_key(keys, HOST_A, 0x11);
    expect_unknown(keys, HOST_B);

    assert(set_key(keys, HOST_B, 0x22));
    keys = reload(keys);
    expect_key(keys, HOST_A, 0x11);
    expect_key(keys, HOST_B, 0x22);

    /* Pairing again */
    assert(set_key(keys, HOST_A, 0x33));
    expect_key(keys, HOST_A, 0x33);
    keys = reload(keys);
    expect_key(keys, HOST_A, 0x33);
    expect_key(keys, HOST_B, 0x22);
    pairing_keys_destroy(keys);
    remove_dir();
}

static void test_file_mode() {
    make_dir();
    mode_t old_mask = umask(0);
    pairing_keys_t *keys = pairing_keys_create(dir);
    char *path = path_join(dir, PAIRING_KEYS_INI_NAME);
    struct stat st;
    assert(set_key(keys, HOST_A, 0x11));
    assert(stat(path, &st) == 0);
    assert((st.st_mode & 07777) == 0600);

    /* A temporary file left by a power cut must not pass its permissions on */
    char *tmp_path = path_join(dir, PAIRING_KEYS_INI_NAME ".tmp");
    FILE *fp = fopen(tmp_path, "w");
    assert(fp != NULL);
    fclose(fp);
    assert(set_key(keys, HOST_B, 0x22));
    assert(stat(path, &st) == 0);
    assert((st.st_mode & 07777) == 0600);

    umask(old_mask);
    free(tmp_path);
    free(path);
    pairing_keys_destroy(keys);
    remove_dir();
}

static void test_malformed() {
    make_dir();
    char *path = path_join(dir, PAIRING_KEYS_INI_NAME);
    FILE *fp = fopen(path, "w");
    assert(fp != NULL);
    fputs("key = " HEX_KEY_11 "\n"
          "[0000000000000001]\nkey = " HEX_KEY_11 "\n"
          "[2]\nkey = " HEX_KEY_11 "\n"
          "[000000000000000g]\nkey = " HEX_KEY_11 "\n"
          "[00000000000000030]\nkey = " HEX_KEY_11 "\n"
          "[0000000000000004]\nkey = 1111\n"
          "[0000000000000005]\nkey = " HEX_KEY_11 "11\n"
          "[0000000000000006]\nkey = zz11111111111111111111111111111111111111111111111111111111111111\n"
          "[0000000000000007]\nother = " HEX_KEY_11 "\n"
          "garbage\n"
          "[0000000000000008]\nkey = " HEX_KEY_22 "\n", fp);
    assert(fclose(fp) == 0);
    free(path);

    pairing_keys_t *keys = pairing_keys_create(dir);
    expect_key(keys, 0x1, 0x11);
    expect_key(keys, 0x8, 0x22);
    for (uint64_t id = 0; id <= 7; id++) {
        if (id != 1) {
            expect_unknown(keys, id);
        }
    }
    expect_unknown(keys, 0x30);
    pairing_keys_destroy(keys);
    remove_dir();
}

static void test_memory_only() {
    pairing_keys_t *keys = pairing_keys_create(NULL);
    expect_unknown(keys, HOST_A);
    assert(set_key(keys, HOST_A, 0x11));
    expect_key(keys, HOST_A, 0x11);
    pairing_keys_destroy(keys);
}

static void test_write_failure() {
    make_dir();
    char *missing = path_join(dir, "missing");
    pairing_keys_t *keys = pairing_keys_create(missing);
    assert(!set_key(keys, HOST_A, 0x11));
    expect_key(keys, HOST_A, 0x11);
    pairing_keys_destroy(keys);
    free(missing);

    /* The file can't be replaced by the temporary one: a directory is in the way */
    char *path = path_join(dir, PAIRING_KEYS_INI_NAME);
    assert(mkdir(path, 0700) == 0);
    keys = pairing_keys_create(dir);
    assert(!set_key(keys, HOST_A, 0x11));
    expect_key(keys, HOST_A, 0x11);
    pairing_keys_destroy(keys);
    assert(rmdir(path) == 0);
    free(path);
    remove_dir();
}

int main() {
    commons_logging_init("test");
    test_persistence();
    test_file_mode();
    test_malformed();
    test_memory_only();
    test_write_failure();
    commons_logging_deinit();
    return 0;
}
