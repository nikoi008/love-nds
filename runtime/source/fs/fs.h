// SPDX-License-Identifier: Zlib
//
// love-nds: game filesystem (portable).
//
// The game's files are read-only: NitroFS on the DS, a directory in the host
// test build. Paths are LÖVE paths: relative to the game root and separated
// by '/'. A leading '/' and "." components are accepted; ".." is rejected
// (as PhysFS does in LÖVE).
//
// Converted assets sit next to their originals (written by lovends):
//   gfx/a.png       -> gfx/a.png.dtex        (texture, see docs/07-formats.md)
//   fonts/b.ttf 12  -> fonts/b.ttf@12.dfnt   (bitmap font atlas)

#ifndef LNDS_FS_FS_H
#define LNDS_FS_FS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#define LNDS_FS_PATH_MAX    256

typedef enum
{
    LNDS_FS_NONE,
    LNDS_FS_FILE,
    LNDS_FS_DIR,
} lnds_fs_type_t;

typedef struct
{
    lnds_fs_type_t type;
    long size;              // bytes, -1 for directories
    long modtime;           // seconds since the epoch, -1 if unknown
} lnds_fs_info_t;

// Normalise a LÖVE path into `out` (no leading '/', no "." components, no
// repeated slashes). Returns false if it contains ".." or is too long.
bool lnds_fs_normalize(const char *path, char *out, size_t outsz);

// Native path (game root + normalised path). Returns false like
// lnds_fs_normalize.
bool lnds_fs_native(const char *path, char *out, size_t outsz);

// Returns false if the path does not exist or is invalid.
bool lnds_fs_info(const char *path, lnds_fs_info_t *info);

// fopen(path, "rb") on the game filesystem, NULL on failure.
FILE *lnds_fs_open(const char *path);

// Read a whole file into memory from malloc (8-byte aligned, plus a NUL
// byte after the data). Returns NULL if it cannot be read. Free with free().
void *lnds_fs_read_all(const char *path, size_t *size);

// Calls fn(name) for every entry of a directory except "." and "..", in
// sorted order. Returns the number of entries, or -1 if the directory
// cannot be opened. Names are only valid during the callback.
int lnds_fs_list(const char *path, void (*fn)(const char *name, void *ud),
                 void *ud);

// --- Save directory (writable, SD card on the DS) ---------------------------
//
// <plat save root>/<identity>/..., where the identity is love.filesystem's
// (set by the game, default "lovends"). Everything here returns false / -1
// when there is no writable storage.

// Set the identity (any character outside [A-Za-z0-9._-] becomes '_').
void lnds_save_set_identity(const char *id);

// Native path of a LÖVE path inside the save directory. Does not touch the
// storage, but fails (false) if there is none.
bool lnds_save_native(const char *path, char *out, size_t outsz);

// Native path of the save directory itself ("" if unavailable).
const char *lnds_save_dir(void);

bool lnds_save_info(const char *path, lnds_fs_info_t *info);
FILE *lnds_save_open(const char *path);         // "rb"
int lnds_save_list(const char *path, void (*fn)(const char *name, void *ud),
                   void *ud);

// Open for writing, creating missing parent directories ("wb" or "ab").
// NULL on failure; *err gets a short message.
FILE *lnds_save_open_write(const char *path, bool append, const char **err);

// Create a directory and its parents. Succeeds if it already exists.
bool lnds_save_mkdir(const char *path, const char **err);

// Remove a file or an empty directory.
bool lnds_save_remove(const char *path, const char **err);

#endif // LNDS_FS_FS_H
