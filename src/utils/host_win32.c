/* host.h on Windows. Everything goes through the wide-character Win32 and C
 * runtime functions, so paths with any characters work whatever the system's
 * code page is. Files behave as on Linux where the emulator relies on it:
 * open files can be removed or renamed, and renaming replaces. */
#define _CRT_RAND_S /* rand_s, before stdlib.h */
#include <stdlib.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <string.h>
#include <wchar.h>

#include <windows.h>
#include <shellapi.h>

#include "host.h"

/* Antivirus programs and the search indexer open new files for a moment:
 * removing or replacing one is tried again for this long. */
#define RETRIES     20
#define RETRY_MS    10

/* From this length on a path is given to Windows in its \\?\ form, which
 * isn't limited to MAX_PATH (folders must leave room for an 8.3 name). */
#define LONG_PATH   (MAX_PATH - 12)

static void set_errno(DWORD error)
{
    switch (error) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_INVALID_NAME:
    case ERROR_INVALID_DRIVE:
    case ERROR_BAD_NETPATH:
    case ERROR_BAD_NET_NAME:
    case ERROR_BAD_PATHNAME: errno = ENOENT; break;
    case ERROR_ACCESS_DENIED:
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
    case ERROR_WRITE_PROTECT: errno = EACCES; break;
    case ERROR_FILE_EXISTS:
    case ERROR_ALREADY_EXISTS: errno = EEXIST; break;
    case ERROR_DIR_NOT_EMPTY: errno = ENOTEMPTY; break;
    case ERROR_DIRECTORY: errno = ENOTDIR; break;
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL: errno = ENOSPC; break;
    case ERROR_NOT_SAME_DEVICE: errno = EXDEV; break;
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY: errno = ENOMEM; break;
    case ERROR_FILENAME_EXCED_RANGE: errno = ENAMETOOLONG; break;
    default: errno = EIO; break;
    }
}

/*---------------------------------------------------------------------------
 * UTF-8 and UTF-16
 *-------------------------------------------------------------------------*/

/* malloc'd, NULL with errno set. */
static wchar_t *widen(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) { /* not UTF-8: no file has such a name */
        errno = ENOENT;
        return NULL;
    }
    wchar_t *w = malloc((size_t)n * sizeof *w);
    if (!w) {
        errno = ENOMEM;
        return NULL;
    }
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n);
    return w;
}

static bool narrow(const wchar_t *w, char *out, size_t cap)
{
    if (cap > 0x7FFFFFFF)
        cap = 0x7FFFFFFF;
    if (WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL) <= 0) {
        if (cap)
            out[0] = '\0';
        errno = ENAMETOOLONG;
        return false;
    }
    return true;
}

/* A path as Windows takes it (malloc'd), NULL with errno set. */
static wchar_t *wide_path(const char *path)
{
    if (!path[0]) {
        errno = ENOENT;
        return NULL;
    }
    wchar_t *w = widen(path);
    if (!w || !wcsncmp(w, L"\\\\?\\", 4))
        return w;
    DWORD n = GetFullPathNameW(w, 0, NULL, NULL);
    if (n < LONG_PATH) /* short enough, or it failed: as it is */
        return w;
    wchar_t *full = malloc(((size_t)n + 8) * sizeof *full);
    if (!full) {
        free(w);
        errno = ENOMEM;
        return NULL;
    }
    /* "C:\..." -> "\\?\C:\...", "\\server\share" -> "\\?\UNC\server\share" */
    DWORD got = GetFullPathNameW(w, n, full + 6, NULL);
    free(w);
    if (!got || got >= n) {
        free(full);
        errno = ENOENT;
        return NULL;
    }
    if (full[6] == L'\\' && full[7] == L'\\') {
        memcpy(full, L"\\\\?\\UNC", 7 * sizeof *full); /* its '\' is full[7] */
    } else {
        memmove(full + 4, full + 6, ((size_t)got + 1) * sizeof *full);
        memcpy(full, L"\\\\?\\", 4 * sizeof *full);
    }
    return full;
}

/*---------------------------------------------------------------------------
 * Files and folders
 *-------------------------------------------------------------------------*/

FILE *host_fopen(const char *path, const char *mode)
{
    bool plus = strchr(mode, '+') != NULL, binary = strchr(mode, 'b') != NULL;
    DWORD access, disposition;
    if (mode[0] == 'r') {
        access = GENERIC_READ | (plus ? GENERIC_WRITE : 0);
        disposition = OPEN_EXISTING;
    } else if (mode[0] == 'w') {
        access = GENERIC_WRITE | (plus ? GENERIC_READ : 0);
        disposition = CREATE_ALWAYS;
    } else {
        errno = EINVAL;
        return NULL;
    }
    wchar_t *w = wide_path(path);
    if (!w)
        return NULL;
    /* FILE_SHARE_DELETE is what fopen leaves out */
    HANDLE h = CreateFileW(w, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, disposition,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD error = GetLastError();
    free(w);
    if (h == INVALID_HANDLE_VALUE) {
        set_errno(error);
        return NULL;
    }
    int fd = _open_osfhandle((intptr_t)h, (binary ? _O_BINARY : _O_TEXT) | (access == GENERIC_READ ? _O_RDONLY : 0));
    if (fd < 0) {
        CloseHandle(h);
        errno = EMFILE;
        return NULL;
    }
    FILE *f = _fdopen(fd, mode);
    if (!f)
        _close(fd); /* closes h too */
    return f;
}

/* A FILETIME (100 ns since 1601) as nanoseconds since 1970. */
static void set_times(HostStat *st, FILETIME t)
{
    int64_t ticks = (int64_t)((uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime) - INT64_C(116444736000000000);
    st->mtime = ticks / 10000000 - (ticks % 10000000 < 0);
    st->mtime_ns = ticks * 100;
}

static void fill_stat(HostStat *st, DWORD attributes, DWORD size_high, DWORD size_low, FILETIME written)
{
    st->dir = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    st->regular = !st->dir && !(attributes & FILE_ATTRIBUTE_DEVICE);
    st->size = st->dir ? 0 : (uint64_t)size_high << 32 | size_low;
    set_times(st, written);
}

static bool handle_stat(HANDLE h, HostStat *st)
{
    BY_HANDLE_FILE_INFORMATION i;
    if (!GetFileInformationByHandle(h, &i)) {
        set_errno(GetLastError());
        return false;
    }
    fill_stat(st, i.dwFileAttributes, i.nFileSizeHigh, i.nFileSizeLow, i.ftLastWriteTime);
    return true;
}

/* A handle to ask about a file or a folder, following links. */
static HANDLE open_for_info(const wchar_t *w)
{
    return CreateFileW(w, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
}

bool host_stat(const char *path, HostStat *st)
{
    wchar_t *w = wide_path(path);
    if (!w)
        return false;
    WIN32_FILE_ATTRIBUTE_DATA d;
    bool ok = GetFileAttributesExW(w, GetFileExInfoStandard, &d) != 0;
    if (!ok) {
        set_errno(GetLastError());
    } else if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { /* a link: what it points to */
        HANDLE h = open_for_info(w);
        if (h == INVALID_HANDLE_VALUE) {
            set_errno(GetLastError());
            ok = false;
        } else {
            ok = handle_stat(h, st);
            CloseHandle(h);
        }
    } else {
        fill_stat(st, d.dwFileAttributes, d.nFileSizeHigh, d.nFileSizeLow, d.ftLastWriteTime);
    }
    free(w);
    return ok;
}

bool host_fstat(FILE *f, HostStat *st)
{
    intptr_t h = _get_osfhandle(_fileno(f));
    if (h == -1) {
        errno = EBADF;
        return false;
    }
    return handle_stat((HANDLE)h, st);
}

bool host_mkdir(const char *path)
{
    wchar_t *w = wide_path(path);
    if (!w)
        return false;
    bool ok = CreateDirectoryW(w, NULL) != 0;
    if (!ok) {
        DWORD error = GetLastError();
        /* an existing drive root says "access denied" */
        DWORD a = error == ERROR_ACCESS_DENIED ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
        set_errno(a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) ? ERROR_ALREADY_EXISTS : error);
    }
    free(w);
    return ok;
}

static bool in_use(DWORD error)
{
    return error == ERROR_ACCESS_DENIED || error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION;
}

/* Windows won't remove or replace a read-only file. */
static void clear_read_only(const wchar_t *w)
{
    DWORD a = GetFileAttributesW(w);
    if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY) && (a & FILE_ATTRIBUTE_READONLY))
        SetFileAttributesW(w, a & ~(DWORD)FILE_ATTRIBUTE_READONLY);
}

static bool remove_wide(const wchar_t *w, bool folder)
{
    if (!folder)
        clear_read_only(w);
    DWORD error = 0;
    for (int i = 0; i < RETRIES; i++) {
        if (folder ? RemoveDirectoryW(w) : DeleteFileW(w))
            return true;
        error = GetLastError();
        if (!in_use(error))
            break;
        Sleep(RETRY_MS);
    }
    set_errno(error);
    return false;
}

bool host_rmdir(const char *path)
{
    wchar_t *w = wide_path(path);
    if (!w)
        return false;
    bool ok = remove_wide(w, true);
    free(w);
    return ok;
}

bool host_remove(const char *path)
{
    wchar_t *w = wide_path(path);
    if (!w)
        return false;
    bool ok = false;
    DWORD a = GetFileAttributesW(w);
    if (a == INVALID_FILE_ATTRIBUTES)
        set_errno(GetLastError());
    else
        ok = remove_wide(w, (a & FILE_ATTRIBUTE_DIRECTORY) != 0);
    free(w);
    return ok;
}

/* Whether two paths name the same file or folder ("a.txt" and "A.TXT"). */
static bool same_file(const wchar_t *a, const wchar_t *b)
{
    HANDLE x = open_for_info(a), y = open_for_info(b);
    BY_HANDLE_FILE_INFORMATION i, j;
    bool same = x != INVALID_HANDLE_VALUE && y != INVALID_HANDLE_VALUE && GetFileInformationByHandle(x, &i) &&
                GetFileInformationByHandle(y, &j) && i.dwVolumeSerialNumber == j.dwVolumeSerialNumber &&
                i.nFileIndexHigh == j.nFileIndexHigh && i.nFileIndexLow == j.nFileIndexLow;
    if (x != INVALID_HANDLE_VALUE)
        CloseHandle(x);
    if (y != INVALID_HANDLE_VALUE)
        CloseHandle(y);
    return same;
}

static bool rename_wide(const wchar_t *from, const wchar_t *to)
{
    DWORD a = GetFileAttributesW(from);
    if (a == INVALID_FILE_ATTRIBUTES) {
        set_errno(GetLastError());
        return false;
    }
    DWORD b = GetFileAttributesW(to);
    bool from_dir = (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
    bool to_there = b != INVALID_FILE_ATTRIBUTES, to_dir = to_there && (b & FILE_ATTRIBUTE_DIRECTORY);
    DWORD flags = 0;
    bool removed = false;
    if (to_there && !same_file(from, to)) {
        if (from_dir != to_dir) {
            errno = to_dir ? EISDIR : ENOTDIR;
            return false;
        }
        if (to_dir) { /* MoveFileEx can't replace a folder: only an empty one goes */
            if (!remove_wide(to, true))
                return false;
            removed = true;
        } else {
            clear_read_only(to);
            flags = MOVEFILE_REPLACE_EXISTING;
        }
    }
    DWORD error = 0;
    for (int i = 0; i < RETRIES; i++) {
        if (MoveFileExW(from, to, flags))
            return true;
        error = GetLastError();
        if (!in_use(error))
            break;
        Sleep(RETRY_MS);
    }
    if (removed)
        CreateDirectoryW(to, NULL); /* as it was */
    set_errno(error);
    return false;
}

bool host_rename(const char *from, const char *to)
{
    wchar_t *a = wide_path(from);
    if (!a)
        return false;
    wchar_t *b = wide_path(to);
    bool ok = b && rename_wide(a, b);
    free(a);
    free(b);
    return ok;
}

struct HostDir {
    HANDLE h; /* INVALID_HANDLE_VALUE: nothing to list */
    WIN32_FIND_DATAW data;
    bool pending;             /* data holds an entry not returned yet */
    char name[MAX_PATH * 4];  /* the last one returned, in UTF-8 */
};

HostDir *host_opendir(const char *path)
{
    size_t n = strlen(path);
    char *pattern = malloc(n + 3);
    if (!pattern) {
        errno = ENOMEM;
        return NULL;
    }
    bool sep = n && (path[n - 1] == '/' || path[n - 1] == '\\');
    snprintf(pattern, n + 3, "%s%s", path, sep ? "*" : "\\*");
    HostStat st;
    wchar_t *w = n && host_stat(path, &st) ? wide_path(pattern) : NULL;
    free(pattern);
    if (!w) {
        if (!n)
            errno = ENOENT;
        return NULL;
    }
    if (!st.dir) {
        free(w);
        errno = ENOTDIR;
        return NULL;
    }
    HostDir *d = malloc(sizeof *d);
    if (!d) {
        free(w);
        errno = ENOMEM;
        return NULL;
    }
    d->h = FindFirstFileW(w, &d->data);
    DWORD error = GetLastError();
    free(w);
    d->pending = d->h != INVALID_HANDLE_VALUE;
    /* an empty drive has not even "." and ".." */
    if (!d->pending && error != ERROR_FILE_NOT_FOUND) {
        free(d);
        set_errno(error);
        return NULL;
    }
    return d;
}

const char *host_readdir(HostDir *d)
{
    while (d->h != INVALID_HANDLE_VALUE) {
        if (!d->pending && !FindNextFileW(d->h, &d->data))
            break;
        d->pending = false;
        if (narrow(d->data.cFileName, d->name, sizeof d->name))
            return d->name;
    }
    return NULL;
}

void host_closedir(HostDir *d)
{
    if (d->h != INVALID_HANDLE_VALUE)
        FindClose(d->h);
    free(d);
}

/*---------------------------------------------------------------------------
 * Paths
 *-------------------------------------------------------------------------*/

static bool is_sep(char c)
{
    return c == '\\' || c == '/';
}

bool host_realpath(const char *path, char *out, size_t cap)
{
    HostStat st;
    if (!host_stat(path, &st))
        return false;
    wchar_t *w = widen(path);
    if (!w)
        return false;
    wchar_t full[HOST_PATH_MAX];
    DWORD n = GetFullPathNameW(w, HOST_PATH_MAX, full, NULL);
    free(w);
    if (!n || n >= HOST_PATH_MAX) {
        errno = ENAMETOOLONG;
        return false;
    }
    return narrow(full, out, cap);
}

const char *host_basename(const char *path)
{
    const char *name = path[0] && path[1] == ':' ? path + 2 : path;
    for (const char *s = name; *s; s++)
        if (is_sep(*s))
            name = s + 1;
    return name;
}

void host_parent(char *path)
{
    size_t n = (size_t)(host_basename(path) - path);
    while (n > 1 && is_sep(path[n - 1]) && !(n == 3 && path[1] == ':'))
        n--;
    path[n] = '\0';
}

void host_join(char *out, size_t cap, const char *dir, const char *name)
{
    size_t n = strlen(dir);
    snprintf(out, cap, "%s%s%s", dir, n && is_sep(dir[n - 1]) ? "" : "\\", name);
}

/* SDL splits the folder to start in at its last separator, and the shell
 * only takes backslashes. */
const char *host_dialog_folder(const char *folder, char *out, size_t cap)
{
    size_t n = strlen(folder);
    if (!n || n + 2 > cap)
        return NULL;
    memmove(out, folder, n + 1); /* may be the same buffer */
    for (char *s = out; *s; s++)
        if (*s == '/')
            *s = '\\';
    if (out[n - 1] != '\\') {
        out[n] = '\\';
        out[n + 1] = '\0';
    }
    return out;
}

bool host_safe_name(const char *name)
{
    if (!strcmp(name, "."))
        return true;
    size_t n = strlen(name);
    /* Windows drops trailing dots and spaces: "a." would be "a" */
    if (!n || name[n - 1] == '.' || name[n - 1] == ' ')
        return false;
    for (const char *s = name; *s; s++)
        if ((unsigned char)*s < 0x20 || strchr("<>:\"/\\|?*", *s))
            return false;
    /* Devices, also with an extension: "NUL", "com1.txt" */
    size_t k = strcspn(name, ".");
    while (k && name[k - 1] == ' ')
        k--;
    static const char *const DEVICES[] = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$", "CLOCK$"};
    for (size_t i = 0; i < sizeof DEVICES / sizeof DEVICES[0]; i++)
        if (k == strlen(DEVICES[i]) && !_strnicmp(name, DEVICES[i], k))
            return false;
    return !(k == 4 && (!_strnicmp(name, "COM", 3) || !_strnicmp(name, "LPT", 3)) && name[3] >= '0' &&
             name[3] <= '9');
}

/*---------------------------------------------------------------------------
 * Strings, time, random bytes
 *-------------------------------------------------------------------------*/

int host_strcasecmp(const char *a, const char *b)
{
    return _stricmp(a, b);
}

char *host_strdup(const char *s)
{
    return _strdup(s);
}

/* The C runtime only converts times from 1970 to 3000. The Gregorian
 * calendar repeats every 400 years (146097 days, whole weeks), so a time
 * outside that range is moved by whole cycles into it and back. */
#define CYCLE_S     INT64_C(12622780800)
#define EARLIEST_S  INT64_C(172800)      /* 1970-01-03: any time zone is past 1970 */
#define LATEST_S    INT64_C(32503680000) /* 3000-01-01 */

bool host_localtime(time_t t, struct tm *tm)
{
    int64_t s = (int64_t)t, cycles = 0;
    if (s < EARLIEST_S)
        cycles = (EARLIEST_S - s + CYCLE_S - 1) / CYCLE_S;
    else if (s >= LATEST_S)
        cycles = -((s - LATEST_S) / CYCLE_S + 1);
    __time64_t moved = s + cycles * CYCLE_S;
    if (_localtime64_s(tm, &moved) != 0) {
        memset(tm, 0, sizeof *tm);
        tm->tm_year = 70;
        tm->tm_mday = 1;
        return false;
    }
    tm->tm_year -= (int)(cycles * 400);
    return true;
}

time_t host_mktime(struct tm *tm)
{
    int64_t year = (int64_t)tm->tm_year + 1900, cycles = 0;
    if (year < 1971)
        cycles = (1971 - year + 399) / 400;
    else if (year > 2999)
        cycles = -((year - 2999 + 399) / 400);
    struct tm moved = *tm;
    moved.tm_year = (int)(year + cycles * 400 - 1900);
    __time64_t t = _mktime64(&moved);
    if (t == -1)
        return (time_t)-1;
    moved.tm_year -= (int)(cycles * 400);
    *tm = moved;
    return (time_t)(t - cycles * CYCLE_S);
}

bool host_random(void *buf, size_t n)
{
    unsigned char *p = buf;
    while (n) {
        unsigned int r;
        if (rand_s(&r) != 0)
            return false;
        size_t k = n < sizeof r ? n : sizeof r;
        memcpy(p, &r, k);
        p += k;
        n -= k;
    }
    return true;
}

/*---------------------------------------------------------------------------
 * The program
 *-------------------------------------------------------------------------*/

static bool windowed;              /* linked as a Windows (not console) program */
static wchar_t log_path[MAX_PATH]; /* where its messages go, "" if elsewhere */
static UINT console_codepage;

static bool is_windowed(void)
{
    const BYTE *base = (const BYTE *)GetModuleHandleW(NULL);
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    return nt->OptionalHeader.Subsystem == IMAGE_SUBSYSTEM_WINDOWS_GUI;
}

static void restore_console(void)
{
    SetConsoleOutputCP(console_codepage);
}

static bool no_handle(DWORD which)
{
    HANDLE h = GetStdHandle(which);
    return !h || h == INVALID_HANDLE_VALUE || GetFileType(h) == FILE_TYPE_UNKNOWN;
}

/* Opened from Explorer's "Open with", a program starts in the system folder,
 * where storage/ can't be written: use the program's own folder then. */
static void leave_system_folder(void)
{
    wchar_t here[MAX_PATH], system[MAX_PATH], exe[MAX_PATH];
    DWORD n = GetCurrentDirectoryW(MAX_PATH, here);
    UINT s = GetSystemDirectoryW(system, MAX_PATH);
    if (!n || n >= MAX_PATH || !s || s >= MAX_PATH || _wcsicmp(here, system))
        return;
    DWORD e = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!e || e >= MAX_PATH)
        return;
    wchar_t *slash = wcsrchr(exe, L'\\');
    if (slash) {
        slash[1] = L'\0';
        SetCurrentDirectoryW(exe);
    }
}

/* %APPDATA%\emuCasioCalc\emucasiocalc.log (beside the settings), for the
 * messages the console program prints. */
static void open_log(void)
{
    wchar_t dir[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", dir, MAX_PATH);
    if (!n || n + 40 >= MAX_PATH)
        return;
    wcscat(dir, L"\\emuCasioCalc");
    CreateDirectoryW(dir, NULL);
    wcscat(dir, L"\\emucasiocalc.log");
    if (!_wfreopen(dir, L"w", stdout))
        return;
    /* stderr into the same file: first give it a descriptor to replace */
    int out = _fileno(stdout);
    if (_wfreopen(L"NUL", L"w", stderr))
        _dup2(out, _fileno(stderr));
    /* perror and some libraries write to descriptors 1 and 2 themselves,
     * whichever the streams got */
    for (int fd = 1; fd <= 2; fd++)
        if (fd != out)
            _dup2(out, fd);
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    wcscpy(log_path, dir);
}

/* The command line in UTF-8; the program keeps it until it ends. */
static void utf8_arguments(int *argc, char ***argv)
{
    int n = 0;
    wchar_t **w = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!w)
        return;
    char **a = calloc((size_t)n + 1, sizeof *a);
    bool ok = a != NULL;
    for (int i = 0; ok && i < n; i++) {
        int len = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, NULL, 0, NULL, NULL);
        a[i] = len > 0 ? malloc((size_t)len) : NULL;
        ok = a[i] && narrow(w[i], a[i], (size_t)len);
    }
    LocalFree(w);
    if (ok) {
        *argc = n;
        *argv = a;
    }
}

void host_start(int *argc, char ***argv)
{
    windowed = is_windowed();
    if (windowed) {
        leave_system_folder();
        if (no_handle(STD_OUTPUT_HANDLE) && no_handle(STD_ERROR_HANDLE))
            open_log();
    } else {
        console_codepage = GetConsoleOutputCP(); /* 0: no console */
        if (console_codepage && console_codepage != CP_UTF8 && SetConsoleOutputCP(CP_UTF8))
            atexit(restore_console);
    }
    utf8_arguments(argc, argv);
}

void host_report_failure(void)
{
    if (!log_path[0])
        return;
    wchar_t text[MAX_PATH + 100];
    _snwprintf(text, MAX_PATH + 99, L"emuCasioCalc could not start.\n\nThe reason is in %ls", log_path);
    text[MAX_PATH + 99] = L'\0';
    MessageBoxW(NULL, text, L"emuCasioCalc", MB_OK | MB_ICONERROR);
}

bool host_exe_path(char *out, size_t cap)
{
    wchar_t exe[HOST_PATH_MAX];
    DWORD n = GetModuleFileNameW(NULL, exe, HOST_PATH_MAX);
    if (!n || n >= HOST_PATH_MAX)
        return false;
    return narrow(exe, out, cap);
}
