#pragma once

/**
 * Join `dir` and `file` with a '/' if needed. The result is owned by the caller; NULL when out of memory.
 */
char *path_join(const char *dir, const char *file);
