#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "path_join.h"

/* Tiny portable join — moonlight uses commons util/path which ihsplay doesn't
 * link. POSIX path semantics are enough here (Windows is not a target). */
char *path_join(const char *dir, const char *file) {
    size_t dlen = strlen(dir);
    bool needs_sep = dlen > 0 && dir[dlen - 1] != '/';
    size_t total = dlen + (needs_sep ? 1 : 0) + strlen(file) + 1;
    char *out = malloc(total);
    if (out == NULL) {
        return NULL;
    }
    if (needs_sep) {
        snprintf(out, total, "%s/%s", dir, file);
    } else {
        snprintf(out, total, "%s%s", dir, file);
    }
    return out;
}
