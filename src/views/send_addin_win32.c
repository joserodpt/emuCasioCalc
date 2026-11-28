/* File > Copy add-in to calculator on Windows (see send_addin.c): the
 * calculator is a removable drive with an @MainMem folder; the add-in is
 * written to it unbuffered, 4 kB at a time, and the drive ejected as
 * Explorer's Eject does. */
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <windows.h>
#include <winioctl.h>

#include "host.h"
#include "send_addin.h"

/* The calculator's USB storage fails transfers over 4 kB on Linux (see
 * send_addin.c): each block here is its own write to the device too. */
#define CALC_BLOCK 4096

#define LOCK_TRIES 20  /* other programs let go of a drive after a moment */
#define LOCK_MS    250

/* Windows' words for an error code. */
static const char *why(DWORD error)
{
    static char text[512];
    wchar_t w[256];
    DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, error, 0, w, 256, NULL);
    while (n && (w[n - 1] == L'\n' || w[n - 1] == L'\r' || w[n - 1] == L' ' || w[n - 1] == L'.'))
        n--;
    int len = n ? WideCharToMultiByte(CP_UTF8, 0, w, (int)n, text, sizeof text - 1, NULL, NULL) : 0;
    if (len > 0)
        text[len] = '\0';
    else
        snprintf(text, sizeof text, "error %lu", (unsigned long)error);
    return text;
}

static bool to_wide(const char *s, wchar_t *w, int cap)
{
    return MultiByteToWideChar(CP_UTF8, 0, s, -1, w, cap) > 0;
}

bool send_find_calculator(char *out, size_t cap)
{
    LOG("looking for a mounted calculator");
    DWORD old_mode;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &old_mode); /* no "insert a disk" boxes */
    DWORD drives = GetLogicalDrives();
    bool found = false;
    for (int i = 0; i < 26 && !found; i++) {
        if (!(drives >> i & 1))
            continue;
        char root[4] = {(char)('A' + i), ':', '\\', '\0'};
        if (GetDriveTypeA(root) != DRIVE_REMOVABLE)
            continue;
        if (send_looks_like_calculator(root)) {
            snprintf(out, cap, "%s", root);
            found = true;
        }
    }
    SetThreadErrorMode(old_mode, NULL);
    if (!found)
        LOG("  no calculator found");
    return found;
}

bool send_free_space(const char *dir, unsigned long long *avail)
{
    wchar_t w[HOST_PATH_MAX];
    ULARGE_INTEGER free_bytes;
    if (!to_wide(dir, w, HOST_PATH_MAX) || !GetDiskFreeSpaceExW(w, &free_bytes, NULL, NULL)) {
        LOG("can't get the free space: %s (going on)", why(GetLastError()));
        return false;
    }
    *avail = free_bytes.QuadPart;
    wchar_t root[MAX_PATH];
    DWORD longest = 0, flags = 0;
    if (GetVolumePathNameW(w, root, MAX_PATH) && GetVolumeInformationW(root, NULL, 0, NULL, &longest, &flags, NULL, 0))
        LOG("free space %llu bytes, read-only: %s, longest name: %lu", *avail,
            flags & FILE_READ_ONLY_VOLUME ? "yes" : "no", (unsigned long)longest);
    else
        LOG("free space %llu bytes", *avail);
    return true;
}

/* Whether files in dir can be written unbuffered in CALC_BLOCK writes: the
 * writes must be whole sectors. */
static bool unbuffered_ok(const wchar_t *path)
{
    wchar_t root[MAX_PATH];
    DWORD cluster_sectors, sector, free_clusters, clusters;
    return GetVolumePathNameW(path, root, MAX_PATH) &&
           GetDiskFreeSpaceW(root, &cluster_sectors, &sector, &free_clusters, &clusters) && sector &&
           CALC_BLOCK % sector == 0;
}

/* Writes src's bytes to out in CALC_BLOCK writes. Unbuffered writes are of
 * whole blocks: the file is cut to its size afterwards. */
static bool write_blocks(FILE *in, HANDLE out, bool unbuffered, const char *src, const char *part,
                         unsigned long long *total, char *err, size_t cap)
{
    /* page-aligned, as unbuffered writes need */
    char *buf = VirtualAlloc(NULL, CALC_BLOCK, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buf) {
        snprintf(err, cap, "Out of memory");
        return false;
    }
    bool ok = true;
    for (;;) {
        size_t n = fread(buf, 1, CALC_BLOCK, in);
        if (ferror(in)) {
            snprintf(err, cap, "Reading %s failed after %llu bytes", src, *total);
            ok = false;
        }
        if (!ok || n == 0)
            break;
        DWORD len = (DWORD)n, written = 0;
        if (unbuffered && n < CALC_BLOCK) {
            memset(buf + n, 0, CALC_BLOCK - n);
            len = CALC_BLOCK;
        }
        if (!WriteFile(out, buf, len, &written, NULL) || written != len) {
            snprintf(err, cap, "Writing %s failed after %llu bytes: %s", part, *total, why(GetLastError()));
            ok = false;
            break;
        }
        *total += n;
        if (n < CALC_BLOCK)
            break;
    }
    VirtualFree(buf, 0, MEM_RELEASE);
    if (ok && unbuffered) {
        FILE_END_OF_FILE_INFO end;
        end.EndOfFile.QuadPart = (LONGLONG)*total;
        if (!SetFileInformationByHandle(out, FileEndOfFileInfo, &end, sizeof end)) {
            snprintf(err, cap, "Setting the size of %s failed: %s", part, why(GetLastError()));
            ok = false;
        }
    }
    return ok;
}

/* Copies src to dst through dst.part, written through to the device, then
 * renamed: an interrupted copy doesn't leave a broken add-in on the
 * calculator. */
bool send_copy_file(const char *src, const char *dst, char *err, size_t cap)
{
    char part[2300];
    wchar_t wpart[2300];
    snprintf(part, sizeof part, "%s.part", dst);
    LOG("opening %s", src);
    FILE *in = host_fopen(src, "rb");
    if (!in) {
        snprintf(err, cap, "Can't read %s: %s", src, strerror(errno));
        LOG("%s", err);
        return false;
    }
    LOG("creating %s", part);
    bool unbuffered = false;
    HANDLE out = INVALID_HANDLE_VALUE;
    if (to_wide(part, wpart, 2300)) {
        unbuffered = unbuffered_ok(wpart);
        DWORD flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH | (unbuffered ? FILE_FLAG_NO_BUFFERING : 0);
        out = CreateFileW(wpart, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, flags, NULL);
    }
    if (out == INVALID_HANDLE_VALUE) {
        snprintf(err, cap, "Can't create %s: %s", part, why(GetLastError()));
        LOG("%s", err);
        fclose(in);
        return false;
    }
    LOG("writing in %d-byte blocks, each sent to the device on its own", CALC_BLOCK);
    unsigned long long total = 0;
    bool ok = write_blocks(in, out, unbuffered, src, part, &total, err, cap);
    if (ok) {
        LOG("wrote %llu bytes", total);
        LOG("syncing to the device");
        if (!FlushFileBuffers(out)) {
            snprintf(err, cap, "Syncing %s to the device failed: %s", part, why(GetLastError()));
            ok = false;
        }
    }
    fclose(in);
    if (!CloseHandle(out) && ok) {
        snprintf(err, cap, "Closing %s failed: %s", part, why(GetLastError()));
        ok = false;
    }
    if (ok) {
        LOG("renaming %s -> %s", part, dst);
        if (!host_rename(part, dst)) {
            snprintf(err, cap, "Can't rename %s to %s: %s", part, dst, strerror(errno));
            ok = false;
        }
    }
    if (!ok) {
        LOG("failed: %s", err);
        LOG("removing %s", part);
        if (!host_remove(part) && errno != ENOENT)
            LOG("  could not remove it: %s", strerror(errno));
        return false;
    }
    HostStat st;
    if (host_stat(dst, &st))
        LOG("done: %s is %llu bytes", dst, (unsigned long long)st.size);
    else
        LOG("done, but %s can't be found: %s", dst, strerror(errno));
    return true;
}

static bool control(HANDLE h, DWORD code, void *in, DWORD size)
{
    DWORD got;
    return DeviceIoControl(h, code, in, size, NULL, 0, &got, NULL) != 0;
}

/* Ejects the removable drive dir is the root of ("E:\"), so the cable can be
 * unplugged and the calculator leaves USB mode. */
bool send_eject_drive(const char *dir, char *reason, size_t cap)
{
    LOG("ejecting %s", dir);
    char letter = dir[0];
    bool root_dir = ((letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z')) && dir[1] == ':' &&
                    (!dir[2] || ((dir[2] == '\\' || dir[2] == '/') && !dir[3]));
    char root[4] = {letter, ':', '\\', '\0'};
    if (!root_dir || GetDriveTypeA(root) != DRIVE_REMOVABLE) {
        snprintf(reason, cap, "%s is not a removable drive", dir);
        LOG("  %s", reason);
        return false;
    }
    char volume[7] = {'\\', '\\', '.', '\\', letter, ':', '\0'};
    HANDLE h = CreateFileA(volume, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        snprintf(reason, cap, "can't open the drive: %s", why(GetLastError()));
        LOG("  %s", reason);
        return false;
    }
    FlushFileBuffers(h);
    bool locked = false;
    for (int i = 0; i < LOCK_TRIES && !(locked = control(h, FSCTL_LOCK_VOLUME, NULL, 0)); i++)
        Sleep(LOCK_MS);
    bool ok = false;
    if (!locked) {
        snprintf(reason, cap, "another program is using the drive: %s", why(GetLastError()));
    } else if (!control(h, FSCTL_DISMOUNT_VOLUME, NULL, 0)) {
        snprintf(reason, cap, "can't dismount the drive: %s", why(GetLastError()));
    } else {
        PREVENT_MEDIA_REMOVAL allow = {FALSE};
        if (!control(h, IOCTL_STORAGE_MEDIA_REMOVAL, &allow, sizeof allow))
            LOG("  allowing removal: %s", why(GetLastError()));
        ok = control(h, IOCTL_STORAGE_EJECT_MEDIA, NULL, 0);
        if (!ok)
            snprintf(reason, cap, "can't eject the drive: %s", why(GetLastError()));
    }
    CloseHandle(h); /* unlocks it */
    LOG("  %s", ok ? "ejected" : reason);
    return ok;
}
