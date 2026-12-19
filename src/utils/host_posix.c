/* host.h on Linux and macOS: the C library's own functions. */
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host.h"

FILE *host_fopen(const char *path, const char *mode)
{
    return fopen(path, mode);
}

static void from_stat(const struct stat *s, HostStat *st)
{
#ifdef __APPLE__
    struct timespec m = s->st_mtimespec;
#else
    struct timespec m = s->st_mtim;
#endif
    st->dir = S_ISDIR(s->st_mode);
    st->regular = S_ISREG(s->st_mode);
    st->size = (uint64_t)s->st_size;
    st->mtime = (int64_t)s->st_mtime;
    st->mtime_ns = (int64_t)m.tv_sec * 1000000000 + m.tv_nsec;
}

bool host_stat(const char *path, HostStat *st)
{
    struct stat s;
    if (stat(path, &s) != 0)
        return false;
    from_stat(&s, st);
    return true;
}

bool host_fstat(FILE *f, HostStat *st)
{
    struct stat s;
    if (fstat(fileno(f), &s) != 0)
        return false;
    from_stat(&s, st);
    return true;
}

bool host_mkdir(const char *path)
{
    return mkdir(path, 0755) == 0;
}

bool host_rmdir(const char *path)
{
    return rmdir(path) == 0;
}

bool host_remove(const char *path)
{
    return remove(path) == 0;
}

bool host_rename(const char *from, const char *to)
{
    return rename(from, to) == 0;
}

struct HostDir {
    DIR *d;
};

HostDir *host_opendir(const char *path)
{
    DIR *d = opendir(path);
    if (!d)
        return NULL;
    HostDir *h = malloc(sizeof *h);
    if (!h) {
        closedir(d);
        errno = ENOMEM;
        return NULL;
    }
    h->d = d;
    return h;
}

const char *host_readdir(HostDir *h)
{
    struct dirent *e = readdir(h->d);
    return e ? e->d_name : NULL;
}

void host_closedir(HostDir *h)
{
    closedir(h->d);
    free(h);
}

bool host_realpath(const char *path, char *out, size_t cap)
{
    char real[PATH_MAX];
    if (!realpath(path, real))
        return false;
    return snprintf(out, cap, "%s", real) < (int)cap;
}

const char *host_basename(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

void host_parent(char *path)
{
    size_t n = (size_t)(host_basename(path) - path);
    while (n > 1 && path[n - 1] == '/')
        n--;
    path[n] = '\0';
}

void host_join(char *out, size_t cap, const char *dir, const char *name)
{
    size_t n = strlen(dir);
    snprintf(out, cap, "%s%s%s", dir, n && dir[n - 1] == '/' ? "" : "/", name);
}

const char *host_dialog_folder(const char *folder, char *out, size_t cap)
{
    (void)out;
    (void)cap;
    return folder;
}

bool host_safe_name(const char *name)
{
    (void)name;
    return true;
}

int host_strcasecmp(const char *a, const char *b)
{
    return strcasecmp(a, b);
}

char *host_strdup(const char *s)
{
    return strdup(s);
}

bool host_localtime(time_t t, struct tm *tm)
{
    return localtime_r(&t, tm) != NULL;
}

time_t host_mktime(struct tm *tm)
{
    return mktime(tm);
}

bool host_random(void *buf, size_t n)
{
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f)
        return false;
    bool ok = fread(buf, 1, n, f) == n;
    fclose(f);
    return ok;
}

void host_start(int *argc, char ***argv)
{
    (void)argc;
    (void)argv;
}

void host_report_failure(void)
{
}

bool host_exe_path(char *out, size_t cap)
{
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    if (n <= 0)
        return false;
    out[n] = '\0';
    return true;
}
