// SPDX-License-Identifier: Zlib
//
// love-nds: game filesystem implementation (portable: stdio + dirent work on
// BlocksDS NitroFS and on the host).

#include <dirent.h>
#include <errno.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32                       // host test build on Windows (MinGW)
#include <direct.h>
#define LNDS_MKDIR(p)   _mkdir(p)
#else
#define LNDS_MKDIR(p)   mkdir(p, 0777)
#endif

#include "core/plat.h"
#include "fs/fs.h"

#define LIST_MAX    512         // entries returned by one lnds_fs_list call

bool lnds_fs_normalize(const char *path, char *out, size_t outsz)
{
    size_t o = 0;
    const char *p = path;
    while (*p != '\0')
    {
        while (*p == '/')
            p++;
        const char *seg = p;
        while (*p != '\0' && *p != '/')
            p++;
        size_t len = (size_t)(p - seg);
        if (len == 0 || (len == 1 && seg[0] == '.'))
            continue;
        if (len == 2 && seg[0] == '.' && seg[1] == '.')
            return false;
        if (o + len + 2 > outsz)
            return false;
        if (o > 0)
            out[o++] = '/';
        memcpy(out + o, seg, len);
        o += len;
    }
    if (outsz == 0)
        return false;
    out[o] = '\0';
    return true;
}

bool lnds_fs_native(const char *path, char *out, size_t outsz)
{
    const char *root = lnds_plat_game_root();
    size_t rl = strlen(root);
    if (rl + 1 > outsz)
        return false;
    memcpy(out, root, rl);
    return lnds_fs_normalize(path, out + rl, outsz - rl);
}

static bool info_native(const char *native, lnds_fs_info_t *info)
{
    struct stat st;
    if (stat(native, &st) != 0)
        return false;
    if (S_ISDIR(st.st_mode))
    {
        info->type = LNDS_FS_DIR;
        info->size = -1;
    }
    else
    {
        info->type = LNDS_FS_FILE;
        info->size = (long)st.st_size;
    }
    info->modtime = st.st_mtime > 0 ? (long)st.st_mtime : -1;
    return true;
}

bool lnds_fs_info(const char *path, lnds_fs_info_t *info)
{
    char native[LNDS_FS_PATH_MAX];
    if (!lnds_fs_native(path, native, sizeof(native)))
        return false;
    return info_native(native, info);
}

FILE *lnds_fs_open(const char *path)
{
    char native[LNDS_FS_PATH_MAX];
    if (!lnds_fs_native(path, native, sizeof(native)))
        return NULL;
    return fopen(native, "rb");
}

void *lnds_fs_read_all(const char *path, size_t *size)
{
    FILE *f = lnds_fs_open(path);
    if (f == NULL)
        return NULL;
    long n = -1;
    if (fseek(f, 0, SEEK_END) == 0)
        n = ftell(f);
    if (n < 0 || fseek(f, 0, SEEK_SET) != 0)
    {
        fclose(f);
        return NULL;
    }
    char *buf = malloc((size_t)n + 1);
    if (buf == NULL)
    {
        fclose(f);
        return NULL;
    }
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n)
    {
        free(buf);
        return NULL;
    }
    buf[n] = '\0';
    *size = (size_t)n;
    return buf;
}

static int cmp_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static int list_native(const char *native, void (*fn)(const char *name, void *ud),
                       void *ud)
{
    DIR *d = opendir(native);
    if (d == NULL)
        return -1;

    // Collect, sort, then report: directory order differs between NitroFS
    // and host filesystems, sorted order keeps games deterministic. The
    // list is on the heap: the DS stack is 16 KB of DTCM.
    char **names = malloc(LIST_MAX * sizeof(char *));
    if (names == NULL)
    {
        closedir(d);
        return -1;
    }
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && n < LIST_MAX)
    {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        names[n] = strdup(e->d_name);
        if (names[n] == NULL)
            break;
        n++;
    }
    closedir(d);

    qsort(names, (size_t)n, sizeof(names[0]), cmp_name);
    for (int i = 0; i < n; i++)
    {
        fn(names[i], ud);
        free(names[i]);
    }
    free(names);
    return n;
}

int lnds_fs_list(const char *path, void (*fn)(const char *name, void *ud),
                 void *ud)
{
    char native[LNDS_FS_PATH_MAX];
    if (!lnds_fs_native(path, native, sizeof(native)))
        return -1;
    return list_native(native, fn, ud);
}

// --- Save directory -----------------------------------------------------------

static char save_id[48] = "lovends";

void lnds_save_set_identity(const char *id)
{
    size_t o = 0;
    for (; *id != '\0' && o + 1 < sizeof(save_id); id++)
    {
        char c = *id;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        save_id[o++] = ok ? c : '_';
    }
    save_id[o] = '\0';
    if (o == 0 || strcmp(save_id, ".") == 0 || strcmp(save_id, "..") == 0)
        strcpy(save_id, "lovends");
}

const char *lnds_save_dir(void)
{
    static char dir[LNDS_FS_PATH_MAX];
    const char *root = lnds_plat_save_root();
    if (root == NULL || strlen(root) + strlen(save_id) + 2 > sizeof(dir))
        return "";
    size_t rl = strlen(root), il = strlen(save_id);
    memcpy(dir, root, rl);
    memcpy(dir + rl, save_id, il);
    dir[rl + il] = '/';
    dir[rl + il + 1] = 0;
    return dir;
}

bool lnds_save_native(const char *path, char *out, size_t outsz)
{
    const char *dir = lnds_save_dir();
    size_t dl = strlen(dir);
    if (dl == 0 || dl + 1 > outsz)
        return false;
    memcpy(out, dir, dl);
    return lnds_fs_normalize(path, out + dl, outsz - dl);
}

bool lnds_save_info(const char *path, lnds_fs_info_t *info)
{
    char native[LNDS_FS_PATH_MAX];
    return lnds_save_native(path, native, sizeof(native)) && info_native(native, info);
}

FILE *lnds_save_open(const char *path)
{
    char native[LNDS_FS_PATH_MAX];
    if (!lnds_save_native(path, native, sizeof(native)))
        return NULL;
    return fopen(native, "rb");
}

int lnds_save_list(const char *path, void (*fn)(const char *name, void *ud),
                   void *ud)
{
    char native[LNDS_FS_PATH_MAX];
    if (!lnds_save_native(path, native, sizeof(native)))
        return -1;
    return list_native(native, fn, ud);
}

// mkdir -p on a native path; components up to and including `skip` bytes are
// the storage root and are not created ("fat:/" does not exist as a directory).
static bool mkdirs_native(char *native, size_t skip, const char **err)
{
    for (char *p = native + skip; ; p++)
    {
        if (*p != '/' && *p != '\0')
            continue;
        char saved = *p;
        *p = '\0';
        if (p > native + skip && LNDS_MKDIR(native) != 0 && errno != EEXIST)
        {
            struct stat st;
            if (stat(native, &st) != 0 || !S_ISDIR(st.st_mode))
            {
                *p = saved;
                *err = "Could not create directory.";
                return false;
            }
        }
        *p = saved;
        if (saved == '\0')
            return true;
    }
}

static bool ensure_save_dir(const char **err)
{
    if (lnds_plat_save_root() == NULL)
    {
        *err = "No SD card available: cannot write save files.";
        return false;
    }
    char dir[LNDS_FS_PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", lnds_save_dir());
    // The platform root itself (e.g. "fat:/") is not created; "love/data" and
    // the identity folder are.
    size_t skip = strchr(dir, '/') ? (size_t)(strchr(dir, '/') - dir) + 1 : 0;
    return mkdirs_native(dir, skip, err);
}

FILE *lnds_save_open_write(const char *path, bool append, const char **err)
{
    static const char *dummy;
    if (err == NULL)
        err = &dummy;
    char native[LNDS_FS_PATH_MAX];
    if (lnds_plat_save_root() == NULL)
    {
        *err = "No SD card available: cannot write save files.";
        return NULL;
    }
    if (!lnds_save_native(path, native, sizeof(native)) || lnds_save_dir()[0] == '\0')
    {
        *err = "Invalid file name.";
        return NULL;
    }
    if (!ensure_save_dir(err))
        return NULL;
    // Parent directories inside the save directory.
    char *slash = strrchr(native + strlen(lnds_save_dir()), '/');
    if (slash != NULL)
    {
        *slash = '\0';
        bool ok = mkdirs_native(native, strlen(lnds_save_dir()), err);
        *slash = '/';
        if (!ok)
            return NULL;
    }
    struct stat st;
    if (stat(native, &st) == 0 && S_ISDIR(st.st_mode))
    {
        *err = "Could not open file: it is a directory.";
        return NULL;
    }
    FILE *f = fopen(native, append ? "ab" : "wb");
    if (f == NULL)
        *err = "Could not open file for writing.";
    return f;
}

bool lnds_save_mkdir(const char *path, const char **err)
{
    static const char *dummy;
    if (err == NULL)
        err = &dummy;
    char native[LNDS_FS_PATH_MAX];
    if (lnds_plat_save_root() == NULL)
    {
        *err = "No SD card available: cannot write save files.";
        return false;
    }
    if (!lnds_save_native(path, native, sizeof(native)))
    {
        *err = "Invalid directory name.";
        return false;
    }
    if (!ensure_save_dir(err))
        return false;
    return mkdirs_native(native, strlen(lnds_save_dir()), err);
}

bool lnds_save_remove(const char *path, const char **err)
{
    static const char *dummy;
    if (err == NULL)
        err = &dummy;
    char native[LNDS_FS_PATH_MAX];
    if (!lnds_save_native(path, native, sizeof(native)) ||
        strcmp(native, lnds_save_dir()) == 0 ||
        native[strlen(native) - 1] == '/')
    {
        *err = "Could not remove: invalid path or not in the save directory.";
        return false;
    }
    struct stat st;
    if (stat(native, &st) != 0)
    {
        *err = "Could not remove: it does not exist in the save directory.";
        return false;
    }
    int rc = S_ISDIR(st.st_mode) ? rmdir(native) : unlink(native);
    if (rc != 0)
    {
        *err = S_ISDIR(st.st_mode) ? "Could not remove directory (is it empty?)."
                                   : "Could not remove file.";
        return false;
    }
    return true;
}
