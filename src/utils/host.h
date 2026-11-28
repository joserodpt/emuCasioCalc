#ifndef EMU_HOST_H
#define EMU_HOST_H

/* What differs between the host systems: files and folders, paths, the local
 * time, random bytes and how the program starts. Paths are UTF-8 everywhere
 * (as SDL gives them). Implemented in host_posix.c (Linux, macOS) and
 * host_win32.c (Windows). The functions that fail set errno. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

/* Room for any path realpath can give (Linux's PATH_MAX). */
#define HOST_PATH_MAX 4096

/*---------------------------------------------------------------------------
 * Files and folders
 *-------------------------------------------------------------------------*/

/* fopen, for the modes "r" and "w" with "b" and "+". An open file can be
 * removed or renamed, on Windows too. */
FILE *host_fopen(const char *path, const char *mode);

typedef struct {
    bool dir, regular;
    uint64_t size;
    int64_t mtime;    /* last change, seconds since 1970 */
    int64_t mtime_ns; /* the same in nanoseconds */
} HostStat;

bool host_stat(const char *path, HostStat *st);
bool host_fstat(FILE *f, HostStat *st);

/* false with errno EEXIST if something is there already. */
bool host_mkdir(const char *path);
/* An empty folder; errno ENOTEMPTY (or EEXIST) if it isn't. */
bool host_rmdir(const char *path);
/* A file or an empty folder. */
bool host_remove(const char *path);
/* Renames, replacing a file (or an empty folder, by a folder) at `to`. */
bool host_rename(const char *from, const char *to);

typedef struct HostDir HostDir;
HostDir *host_opendir(const char *path);
/* The next entry's name ("." and ".." included, in no order), NULL after
 * the last; valid until the next call. */
const char *host_readdir(HostDir *d);
void host_closedir(HostDir *d);

/*---------------------------------------------------------------------------
 * Paths
 *-------------------------------------------------------------------------*/

/* The absolute path of something that exists. */
bool host_realpath(const char *path, char *out, size_t cap);
/* The part of a path after its last separator. */
const char *host_basename(const char *path);
/* Cuts a path to the folder it is in ("/" and "C:\" stay whole). */
void host_parent(char *path);
/* dir and name with a separator between them. */
void host_join(char *out, size_t cap, const char *dir, const char *name);
/* A folder as SDL's file dialogs take it to start in: out is the folder
 * itself, or its form with a trailing separator where that is needed. */
const char *host_dialog_folder(const char *folder, char *out, size_t cap);
/* Whether a file or folder can have this name (a single path component):
 * Windows reserves some names and characters. */
bool host_safe_name(const char *name);

/*---------------------------------------------------------------------------
 * Strings, time, random bytes
 *-------------------------------------------------------------------------*/

int host_strcasecmp(const char *a, const char *b);
char *host_strdup(const char *s);

/* localtime_r and mktime, for any year. */
bool host_localtime(time_t t, struct tm *tm);
time_t host_mktime(struct tm *tm);

/* n bytes from the system's random generator; false if it can't be had. */
bool host_random(void *buf, size_t n);

/*---------------------------------------------------------------------------
 * The program
 *-------------------------------------------------------------------------*/

/* First thing in main. On Windows: the arguments become UTF-8, the console
 * shows UTF-8, and the windowed program (emucasiocalcw.exe), which has no
 * console, writes its messages to a log file. */
void host_start(int *argc, char ***argv);
/* The program couldn't start: says so in a message box when there is no
 * console to read the reason on (the windowed program on Windows). */
void host_report_failure(void);
/* The running program's file. */
bool host_exe_path(char *out, size_t cap);

#endif
