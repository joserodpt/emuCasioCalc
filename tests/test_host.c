/* Tests of the host side: host.h (files, paths, time), which differs between
 * systems, and the storage and main memory syscalls on the host's files.
 * Runs in the folder it is started in, under host-test/ (removed first). */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "emu.h"
#include "host.h"
#include "send_addin.h"
#include "syscalls_impl.h"
#ifdef _WIN32
#include <windows.h>
#endif

#define ROOT "host-test"

static int failures, checks;

static void check(bool ok, const char *what, int line)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL line %d: %s (errno %d: %s)\n", line, what, errno, strerror(errno));
    }
}
#define CHECK(x) check((x), #x, __LINE__)

/* Removes a folder and everything in it. */
static void remove_tree(const char *path)
{
    HostDir *d = host_opendir(path);
    if (d) {
        const char *name;
        while ((name = host_readdir(d))) {
            if (!strcmp(name, ".") || !strcmp(name, ".."))
                continue;
            char sub[1200];
            host_join(sub, sizeof sub, path, name);
            remove_tree(sub);
        }
        host_closedir(d);
    }
    host_remove(path);
}

/* Under Wine, a rename that only changes a name's case does nothing. */
static bool under_wine(void)
{
#ifdef _WIN32
    return GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version") != NULL;
#else
    return false;
#endif
}

static bool put(const char *path, const char *text)
{
    FILE *f = host_fopen(path, "wb");
    if (!f)
        return false;
    bool ok = fwrite(text, 1, strlen(text), f) == strlen(text);
    return fclose(f) == 0 && ok;
}

/* The whole file is exactly these bytes. */
static bool holds(const char *path, const void *bytes, size_t n)
{
    FILE *f = host_fopen(path, "rb");
    if (!f)
        return false;
    char buf[256];
    size_t got = fread(buf, 1, sizeof buf, f);
    fclose(f);
    return got == n && !memcmp(buf, bytes, n);
}

static bool exists(const char *path)
{
    HostStat st;
    return host_stat(path, &st);
}

/* How many entries a folder has, "." and ".." left out; *found: whether one
 * is called name. */
static int entries(const char *path, const char *name, bool *found)
{
    HostDir *d = host_opendir(path);
    if (!d)
        return -1;
    int n = 0;
    const char *e;
    if (found)
        *found = false;
    while ((e = host_readdir(d))) {
        if (!strcmp(e, ".") || !strcmp(e, ".."))
            continue;
        n++;
        if (found && name && !strcmp(e, name))
            *found = true;
    }
    host_closedir(d);
    return n;
}

static void test_files(void)
{
    CHECK(host_mkdir(ROOT));
    errno = 0;
    CHECK(!host_mkdir(ROOT) && errno == EEXIST);
    CHECK(!exists(ROOT "/nothing"));
    errno = 0;
    CHECK(!host_fopen(ROOT "/nothing", "rb") && errno == ENOENT);
    CHECK(!host_fopen(ROOT "/nothing", "r+b"));

    /* binary files keep their bytes; stat and fstat agree */
    CHECK(put(ROOT "/a.bin", "a\r\n\x1a" "b\n"));
    CHECK(holds(ROOT "/a.bin", "a\r\n\x1a" "b\n", 6));
    HostStat st, st2;
    CHECK(host_stat(ROOT "/a.bin", &st) && st.regular && !st.dir && st.size == 6);
    CHECK(st.mtime > 1700000000 && st.mtime_ns / 1000000000 == st.mtime);
    FILE *f = host_fopen(ROOT "/a.bin", "r+b");
    CHECK(f && host_fstat(f, &st2) && st2.size == 6 && st2.mtime == st.mtime && st2.regular);
    if (f)
        fclose(f);
    CHECK(host_stat(ROOT, &st) && st.dir && !st.regular);

    /* "w" truncates */
    CHECK(put(ROOT "/a.bin", "xy") && holds(ROOT "/a.bin", "xy", 2));

    /* text files: written and read back as text */
    f = host_fopen(ROOT "/t.txt", "w");
    CHECK(f && fprintf(f, "one\ntwo\n") > 0);
    if (f)
        fclose(f);
    char line[32] = "";
    f = host_fopen(ROOT "/t.txt", "r");
    CHECK(f && fgets(line, sizeof line, f) && !strcmp(line, "one\n"));
    if (f)
        fclose(f);

    /* renaming replaces a file */
    CHECK(put(ROOT "/b.bin", "bee"));
    CHECK(host_rename(ROOT "/b.bin", ROOT "/a.bin"));
    CHECK(!exists(ROOT "/b.bin") && holds(ROOT "/a.bin", "bee", 3));
    errno = 0;
    CHECK(!host_rename(ROOT "/nothing", ROOT "/a.bin") && errno == ENOENT);
    CHECK(holds(ROOT "/a.bin", "bee", 3));
    /* onto itself, and to another case of its name */
    CHECK(host_rename(ROOT "/a.bin", ROOT "/a.bin") && holds(ROOT "/a.bin", "bee", 3));
    CHECK(host_rename(ROOT "/a.bin", ROOT "/A.BIN"));
    bool found;
    CHECK(entries(ROOT, "A.BIN", &found) == 2 && (found || under_wine()));

    /* folders */
    CHECK(host_mkdir(ROOT "/d") && put(ROOT "/d/in", "i"));
    errno = 0;
    CHECK(!host_rmdir(ROOT "/d") && (errno == ENOTEMPTY || errno == EEXIST));
    CHECK(!host_remove(ROOT "/d"));
    CHECK(host_mkdir(ROOT "/empty"));
    CHECK(!host_rename(ROOT "/empty", ROOT "/d")); /* not empty */
    CHECK(exists(ROOT "/d/in"));
    CHECK(host_rename(ROOT "/d", ROOT "/empty")); /* replaces an empty folder */
    CHECK(!exists(ROOT "/d") && exists(ROOT "/empty/in"));
    CHECK(!host_rename(ROOT "/A.BIN", ROOT "/empty")); /* a file onto a folder */
    CHECK(!host_rename(ROOT "/empty", ROOT "/A.BIN")); /* and the reverse */
    CHECK(exists(ROOT "/empty/in") && exists(ROOT "/A.BIN"));
    CHECK(host_remove(ROOT "/empty/in") && host_remove(ROOT "/empty") && !exists(ROOT "/empty"));
    CHECK(host_mkdir(ROOT "/e") && host_rmdir(ROOT "/e"));
    errno = 0;
    CHECK(!host_remove(ROOT "/nothing") && errno == ENOENT);
    CHECK(entries(ROOT "/nothing", NULL, NULL) == -1);
    CHECK(entries(ROOT "/A.BIN", NULL, NULL) == -1);

    /* open files can be removed and renamed */
    CHECK(put(ROOT "/open", "o"));
    f = host_fopen(ROOT "/open", "r+b");
    CHECK(f && host_rename(ROOT "/open", ROOT "/moved"));
    CHECK(f && host_remove(ROOT "/moved"));
    CHECK(f && fgetc(f) == 'o');
    if (f)
        fclose(f);
    CHECK(!exists(ROOT "/moved") && !exists(ROOT "/open"));

    /* names in other alphabets */
    const char *utf8 = ROOT "/caf\xc3\xa9 \xe4\xb8\xad\xce\xb1";
    CHECK(host_mkdir(utf8));
    char inside[200];
    host_join(inside, sizeof inside, utf8, "\xc3\xbc.bin");
    CHECK(put(inside, "u") && holds(inside, "u", 1));
    CHECK(entries(utf8, "\xc3\xbc.bin", &found) == 1 && found);
    CHECK(entries(ROOT, "caf\xc3\xa9 \xe4\xb8\xad\xce\xb1", &found) > 0 && found);
    char real[HOST_PATH_MAX];
    CHECK(host_realpath(inside, real, sizeof real) && !strcmp(host_basename(real), "\xc3\xbc.bin") && exists(real));
    host_parent(real);
    CHECK(!strcmp(host_basename(real), "caf\xc3\xa9 \xe4\xb8\xad\xce\xb1") && exists(real));
    CHECK(!host_realpath(ROOT "/nothing", real, sizeof real));

    /* paths longer than Windows' 260 characters */
    char deep[1024] = ROOT;
    for (int i = 0; i < 10; i++) {
        size_t n = strlen(deep);
        snprintf(deep + n, sizeof deep - n, "/folder-with-a-rather-long-name-%02d", i);
        CHECK(host_mkdir(deep));
    }
    char file[1100], other[1100];
    snprintf(file, sizeof file, "%s/file.bin", deep);
    snprintf(other, sizeof other, "%s/other.bin", deep);
    CHECK(strlen(file) > 300);
    CHECK(put(file, "long") && holds(file, "long", 4));
    CHECK(host_stat(file, &st) && st.size == 4);
    CHECK(host_rename(file, other) && entries(deep, "other.bin", &found) == 1 && found);
    CHECK(host_realpath(other, real, sizeof real));
    CHECK(host_remove(other));
}

static void test_paths(void)
{
    char out[100], p[100];
    CHECK(!strcmp(host_basename("a/b/c.g3a"), "c.g3a"));
    CHECK(!strcmp(host_basename("c.g3a"), "c.g3a"));
    CHECK(!strcmp(host_basename("a/"), ""));
    strcpy(p, "/a/b");
    host_parent(p);
    CHECK(!strcmp(p, "/a"));
    host_parent(p);
    CHECK(!strcmp(p, "/"));
    CHECK(!host_strcasecmp("Game.G3A", "game.g3a") && host_strcasecmp("a", "b") < 0);
    char *copy = host_strdup("text");
    CHECK(copy && !strcmp(copy, "text"));
    free(copy);
#ifdef _WIN32
    CHECK(!strcmp(host_basename("C:\\a\\b.g3a"), "b.g3a"));
    CHECK(!strcmp(host_basename("C:\\a/b.g3a"), "b.g3a"));
    CHECK(!strcmp(host_basename("C:b.g3a"), "b.g3a"));
    strcpy(p, "C:\\a\\b");
    host_parent(p);
    CHECK(!strcmp(p, "C:\\a"));
    host_parent(p);
    CHECK(!strcmp(p, "C:\\"));
    host_parent(p);
    CHECK(!strcmp(p, "C:\\"));
    host_join(out, sizeof out, "E:\\", "x.g3a");
    CHECK(!strcmp(out, "E:\\x.g3a"));
    host_join(out, sizeof out, "C:\\a", "x.g3a");
    CHECK(!strcmp(out, "C:\\a\\x.g3a"));
    const char *dialog = host_dialog_folder("C:/a/b", out, sizeof out);
    CHECK(dialog && !strcmp(dialog, "C:\\a\\b\\"));
    dialog = host_dialog_folder("C:\\", out, sizeof out);
    CHECK(dialog && !strcmp(dialog, "C:\\"));
    static const char *const bad[] = {"CON", "con", "nul.txt", "Aux.tar.gz", "COM1", "lpt9.x", "NUL .txt",
                                      "a.", "a ", "a?b", "a*", "a<b", "a|b", "a\"b", "a:b", "..."};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        check(!host_safe_name(bad[i]), bad[i], __LINE__);
    static const char *const good[] = {".", "CONSOLE", "a.con", "COM", "COM10", "nulls", "a b", ".hidden", "@MainMem"};
    for (size_t i = 0; i < sizeof good / sizeof good[0]; i++)
        check(host_safe_name(good[i]), good[i], __LINE__);
    char exe[HOST_PATH_MAX];
    CHECK(host_exe_path(exe, sizeof exe) && exists(exe) && strstr(host_basename(exe), "test_host"));
#else
    host_join(out, sizeof out, "/media/CALC", "x.g3a");
    CHECK(!strcmp(out, "/media/CALC/x.g3a"));
    host_join(out, sizeof out, "/", "x.g3a");
    CHECK(!strcmp(out, "/x.g3a"));
    CHECK(host_safe_name("CON"));
#endif
}

static void round_trip(int year, int month, int day, int hour)
{
    struct tm tm = {.tm_year = year - 1900, .tm_mon = month - 1, .tm_mday = day, .tm_hour = hour, .tm_min = 34,
                    .tm_sec = 56, .tm_isdst = -1};
    time_t t = host_mktime(&tm);
    struct tm back;
    bool ok = t != (time_t)-1 && host_localtime(t, &back) && back.tm_year == year - 1900 &&
              back.tm_mon == month - 1 && back.tm_mday == day && back.tm_hour == hour && back.tm_min == 34 &&
              back.tm_sec == 56 && back.tm_wday == tm.tm_wday;
    char what[64];
    snprintf(what, sizeof what, "time round trip %04d-%02d-%02d %02d h", year, month, day, hour);
    check(ok, what, __LINE__);
}

static void test_time(void)
{
    round_trip(2026, 1, 1, 12);
    round_trip(2000, 2, 29, 0);
    round_trip(2038, 6, 15, 12); /* past 32-bit time */
    round_trip(1970, 1, 1, 12);
    round_trip(1969, 7, 20, 12); /* before 1970 */
    round_trip(1950, 3, 10, 12);
    round_trip(3500, 3, 10, 12); /* past what the Windows runtime converts */
    struct tm tm = {.tm_year = 126, .tm_mon = 0, .tm_mday = 1, .tm_hour = 12, .tm_isdst = -1};
    CHECK(host_mktime(&tm) != (time_t)-1 && tm.tm_wday == 4); /* a Thursday */
    struct tm zero;
    CHECK(host_localtime(0, &zero) && (zero.tm_year == 69 || zero.tm_year == 70));

    uint8_t a[24] = {0}, b[24] = {0};
    CHECK(host_random(a, sizeof a) && host_random(b, sizeof b) && memcmp(a, b, sizeof a));
}

/*---------------------------------------------------------------------------
 * File > Copy add-in to calculator, to a folder standing for the drive
 *-------------------------------------------------------------------------*/

/* The two files have the same n bytes. */
static bool same_bytes(const char *a, const char *b, size_t n)
{
    HostStat x, y;
    if (!host_stat(a, &x) || !host_stat(b, &y) || x.size != n || y.size != n)
        return false;
    FILE *f = host_fopen(a, "rb"), *g = host_fopen(b, "rb");
    bool same = f && g;
    for (size_t i = 0; same && i < n; i++)
        same = fgetc(f) == fgetc(g);
    if (f)
        fclose(f);
    if (g)
        fclose(g);
    return same;
}

static void test_copy(void)
{
    const char *drive = ROOT "/drive Ã©";
    CHECK(host_mkdir(drive));
    CHECK(!send_looks_like_calculator(drive));
    CHECK(host_mkdir(ROOT "/drive Ã©/@MainMem"));
    CHECK(send_looks_like_calculator(drive));
    unsigned long long avail = 0;
    CHECK(send_free_space(drive, &avail) && avail > 0);

    /* around the 4 kB blocks it writes; each copy replaces the one before */
    static const size_t SIZES[] = {9000, 0, 1, 4095, 4096, 4097, 8192, 139568};
    char src[256], dst[256], part[300], err[5000];
    snprintf(src, sizeof src, "%s", ROOT "/add-in.g3a");
    host_join(dst, sizeof dst, drive, "add-in.g3a");
    snprintf(part, sizeof part, "%s.part", dst);
    for (size_t k = 0; k < sizeof SIZES / sizeof SIZES[0]; k++) {
        FILE *f = host_fopen(src, "wb");
        CHECK(f != NULL);
        for (size_t i = 0; f && i < SIZES[k]; i++)
            fputc((int)((i * 31 + i / 4096 + k) & 0xFF), f);
        if (f)
            fclose(f);
        err[0] = '\0';
        bool ok = send_copy_file(src, dst, err, sizeof err);
        char what[5100];
        snprintf(what, sizeof what, "copy of %zu bytes %s", SIZES[k], err);
        check(ok && same_bytes(src, dst, SIZES[k]) && !exists(part), what, __LINE__);
    }
    /* a failed copy leaves the add-in that was there */
    CHECK(!send_copy_file(ROOT "/nothing.g3a", dst, err, sizeof err) && err[0]);
    CHECK(same_bytes(src, dst, 139568) && !exists(part));
    host_join(part, sizeof part, ROOT "/no-folder", "x.g3a");
    CHECK(!send_copy_file(src, part, err, sizeof err));
#ifdef _WIN32
    /* only a removable drive is ever ejected */
    char reason[600] = "";
    CHECK(!send_eject_drive("C:\\", reason, sizeof reason) && reason[0]);
    CHECK(!send_eject_drive(drive, reason, sizeof reason));
    CHECK(!send_eject_drive("", reason, sizeof reason));
#endif
}

/*---------------------------------------------------------------------------
 * The syscalls, with their arguments in the emulated machine's memory
 *-------------------------------------------------------------------------*/

static Emu emu;

#define HEAP    0x8C400000u
#define NAME(i) (HEAP + 0x400u * (uint32_t)(i)) /* strings */
#define BUF     (HEAP + 0x4000u)
#define SCRATCH     (HEAP + 0x5000u)

/* The 16-bit string the Bfile calls take. */
static uint32_t name16(int slot, const char *s)
{
    size_t i = 0;
    do
        mem_write16(&emu.mem, NAME(slot) + 2 * (uint32_t)i, (uint8_t)s[i]);
    while (s[i++]);
    return NAME(slot);
}

static uint32_t string8(int slot, const char *s)
{
    size_t i = 0;
    do
        mem_write8(&emu.mem, NAME(slot) + (uint32_t)i, (uint8_t)s[i]);
    while (s[i++]);
    return NAME(slot);
}

static void bytes_in(uint32_t addr, const char *s)
{
    for (size_t i = 0; s[i]; i++)
        mem_write8(&emu.mem, addr + (uint32_t)i, (uint8_t)s[i]);
}

static bool bytes_are(uint32_t addr, const void *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (mem_read8(&emu.mem, addr + (uint32_t)i) != ((const uint8_t *)s)[i])
            return false;
    return true;
}

static int32_t call(uint32_t (*fn)(Emu *, const uint32_t *), uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                    uint32_t e)
{
    uint32_t args[SYSCALL_ARGS] = {a, b, c, d, e};
    return (int32_t)fn(&emu, args);
}

static int32_t create_file(const char *name, uint32_t size)
{
    mem_write32(&emu.mem, SCRATCH, size);
    return call(sc_bfile_create, name16(0, name), 1, SCRATCH, 0, 0);
}

static int32_t open_file(const char *name, uint32_t mode)
{
    return call(sc_bfile_open, name16(0, name), mode, 0, 0, 0);
}

static void test_bfile(void)
{
    CHECK(call(sc_bfile_create, name16(0, "\\\\fls0\\DIR"), 5, 0, 0, 0) == 0);
    CHECK(create_file("\\\\fls0\\DIR\\A.txt", 8) == 0);
    CHECK(create_file("\\\\fls0\\DIR\\A.txt", 8) < 0); /* already there */
    CHECK(holds(ROOT "/storage/fls0/DIR/A.txt", "\0\0\0\0\0\0\0\0", 8));

    /* write, then read back; read, then write at the new position */
    int32_t h = open_file("\\\\fls0\\DIR\\A.txt", 3);
    CHECK(h >= 0);
    bytes_in(BUF, "abcd");
    CHECK(call(sc_bfile_write, (uint32_t)h, BUF, 4, 0, 0) == 4);
    CHECK(call(sc_bfile_read, (uint32_t)h, SCRATCH, 4, 0, 0) == 4 && bytes_are(SCRATCH, "abcd", 4));
    CHECK(call(sc_bfile_read, (uint32_t)h, SCRATCH, 1, 1, 0) >= 0 && bytes_are(SCRATCH, "b", 1));
    bytes_in(BUF, "XY");
    CHECK(call(sc_bfile_write, (uint32_t)h, BUF, 2, 0, 0) == 2); /* straight after a read */
    CHECK(call(sc_bfile_tell, (uint32_t)h, 0, 0, 0, 0) == 4);
    CHECK(call(sc_bfile_read, (uint32_t)h, SCRATCH, 1, (uint32_t)-1, 0) >= 0 && bytes_are(SCRATCH, "\0", 1));
    bytes_in(BUF, "Z");
    CHECK(call(sc_bfile_write, (uint32_t)h, BUF, 1, 0, 0) == 1);
    CHECK(call(sc_bfile_size, (uint32_t)h, 0, 0, 0, 0) == 8);
    CHECK(call(sc_bfile_seek, (uint32_t)h, 2, 0, 0, 0) == 6);
    CHECK(call(sc_bfile_block_address, (uint32_t)h, 0, SCRATCH, 0, 0) == 0);
    CHECK(call(sc_bfile_close, (uint32_t)h, 0, 0, 0, 0) == 0);
    CHECK(holds(ROOT "/storage/fls0/DIR/A.txt", "abXY\0Z\0\0", 8));

    /* reading past the end gives zeros; a read-only handle can't write */
    h = open_file("\\\\fls0\\DIR\\A.txt", 1);
    CHECK(h >= 0);
    CHECK(call(sc_bfile_write, (uint32_t)h, BUF, 1, 0, 0) == 0);
    CHECK(call(sc_bfile_read, (uint32_t)h, SCRATCH, 12, 0, 0) == 12 && bytes_are(SCRATCH, "abXY\0Z\0\0\0\0\0\0", 12));
    CHECK(call(sc_bfile_close, (uint32_t)h, 0, 0, 0, 0) == 0);

    /* rename, also over another file; delete, also an open file */
    CHECK(create_file("\\\\fls0\\DIR\\B.txt", 2) == 0);
    CHECK(call(sc_bfile_rename, name16(0, "\\\\fls0\\DIR\\A.txt"), name16(1, "\\\\fls0\\DIR\\B.txt"), 0, 0, 0) == 0);
    CHECK(!exists(ROOT "/storage/fls0/DIR/A.txt"));
    CHECK(holds(ROOT "/storage/fls0/DIR/B.txt", "abXY\0Z\0\0", 8));
    CHECK(call(sc_bfile_rename, name16(0, "\\\\fls0\\DIR\\A.txt"), name16(1, "\\\\fls0\\DIR\\C.txt"), 0, 0, 0) == -1);
    h = open_file("\\\\fls0\\DIR\\B.txt", 1);
    CHECK(h >= 0 && call(sc_bfile_delete, name16(0, "\\\\fls0\\DIR\\B.txt"), 0, 0, 0, 0) == 0);
    CHECK(call(sc_bfile_close, (uint32_t)h, 0, 0, 0, 0) == 0);
    CHECK(!exists(ROOT "/storage/fls0/DIR/B.txt"));
    CHECK(call(sc_bfile_delete, name16(0, "\\\\fls0\\DIR\\B.txt"), 0, 0, 0, 0) == -1);

    /* searching: folders first, then files by name, any case */
    CHECK(create_file("\\\\fls0\\DIR\\b.TXT", 3) == 0);
    CHECK(create_file("\\\\fls0\\DIR\\a.txt", 1) == 0);
    CHECK(call(sc_bfile_create, name16(0, "\\\\fls0\\DIR\\sub"), 5, 0, 0, 0) == 0);
    uint32_t handle = SCRATCH, found = SCRATCH + 0x100, info = SCRATCH + 0x400;
    CHECK(call(sc_bfile_find_first, name16(0, "\\\\fls0\\DIR\\*"), handle, found, info, 0) == 0);
    uint32_t s = mem_read32(&emu.mem, handle);
    CHECK(bytes_are(found, "\0s\0u\0b\0\0", 8));
    CHECK(call(sc_bfile_find_next, s, found, info, 0, 0) == 0 && bytes_are(found, "\0a\0.\0t\0x\0t\0\0", 12));
    CHECK(call(sc_bfile_find_next, s, found, info, 0, 0) == 0 && bytes_are(found, "\0b\0.\0T\0X\0T\0\0", 12));
    CHECK(mem_read32(&emu.mem, info + 4) == 3);
    CHECK(call(sc_bfile_find_next, s, found, info, 0, 0) == -16);
    CHECK(call(sc_bfile_find_close, s, 0, 0, 0, 0) == 0);
    CHECK(call(sc_bfile_media_free, name16(0, "\\\\fls0"), SCRATCH, 0, 0, 0) == 0);
    CHECK(mem_read32(&emu.mem, SCRATCH) == (16u << 20) - 4);

    /* folders: not removed while they have files */
    CHECK(call(sc_bfile_delete, name16(0, "\\\\fls0\\DIR"), 0, 0, 0, 0) < 0);
    CHECK(call(sc_bfile_delete, name16(0, "\\\\fls0\\DIR\\sub"), 0, 0, 0, 0) == 0);
    CHECK(call(sc_bfile_delete, name16(0, "\\\\fls0\\DIR\\a.txt"), 0, 0, 0, 0) == 0);
    CHECK(call(sc_bfile_delete, name16(0, "\\\\fls0\\DIR\\b.TXT"), 0, 0, 0, 0) == 0);
    CHECK(call(sc_bfile_delete, name16(0, "\\\\fls0\\DIR"), 0, 0, 0, 0) == 0);

    /* nothing outside the storage folder, and no devices */
    CHECK(create_file("\\\\fls0\\..\\..\\out.bin", 1) < 0 && !exists("out.bin"));
    CHECK(create_file("\\\\fls0\\C:\\out.bin", 1) < 0);
#ifdef _WIN32
    CHECK(create_file("\\\\fls0\\NUL", 1) < 0);
    CHECK(create_file("\\\\fls0\\com1.sav", 1) < 0);
    CHECK(open_file("\\\\fls0\\CON", 1) < 0);
#else
    CHECK(create_file("\\\\fls0\\NUL", 1) == 0);
#endif
}

static void test_mcs(void)
{
    /* "CON" is a device on Windows: kept apart there, and read back as is */
    static const char *const DIRS[] = {"SAVE", "CON"};
    static const char *const ITEMS[] = {"DATA", "AUX"};
    for (int i = 0; i < 2; i++) {
        uint32_t dir = string8(0, DIRS[i]), item = string8(1, ITEMS[i]);
        CHECK(call(sc_mcs_create_dir, dir, 0, 0, 0, 0) == 0);
        bytes_in(BUF, "12345678");
        CHECK(call(sc_mcs_put_var2, dir, item, 8, BUF, 0) == 0);
        CHECK(call(sc_mcs_get_dlen2, dir, item, SCRATCH, 0, 0) == 0 && mem_read32(&emu.mem, SCRATCH) == 8);
        CHECK(call(sc_mcs_get_data1, 2, 4, SCRATCH, 0, 0) == 0 && bytes_are(SCRATCH, "3456", 4));
        CHECK(call(sc_mcs_get_open_item, SCRATCH, 0, 0, 0, 0) == 0 && bytes_are(SCRATCH, ITEMS[i], strlen(ITEMS[i]) + 1));
        bytes_in(BUF, "ab");
        CHECK(call(sc_mcs_ovw_dat2, dir, item, 2, BUF, 6) == 0);
        CHECK(call(sc_mcs_get_data1, 0, 8, SCRATCH, 0, 0) == 0 && bytes_are(SCRATCH, "123456ab", 8));
        CHECK(call(sc_mcs_write_item, dir, item, 0, 4, BUF) == 0);
        CHECK(call(sc_mcs_get_state, SCRATCH, SCRATCH + 4, SCRATCH + 8, 0, 0) == 0 && mem_read32(&emu.mem, SCRATCH + 4) == 4);
        CHECK(call(sc_mcs_delete_dir, dir, 0, 0, 0, 0) == 0x45); /* not empty */
        CHECK(call(sc_mcs_del_var2, dir, item, 0, 0, 0) == 0);
        CHECK(call(sc_mcs_delete_dir, dir, 0, 0, 0, 0) == 0);
        CHECK(call(sc_mcs_delete_dir, dir, 0, 0, 0, 0) == 0x40); /* gone */
    }
    for (int k = 0; k < 12; k++)
        mem_write8(&emu.mem, BUF + (uint32_t)k, (uint8_t)(k + 1));
    CHECK(call(sc_alpha_set, 'B', BUF, 0, 0, 0) == 0);
    CHECK(call(sc_alpha_get, 'B', SCRATCH, 0, 0, 0) == 0 && bytes_are(SCRATCH, "\1\2\3\4\5\6\7\10\11\12\13\14", 12));
    bytes_in(BUF, "clip");
    CHECK(call(sc_clip_store, BUF, 4, 0, 0, 0) == 0 && holds(ROOT "/storage/mcs/@REV2/CLIP", "clip", 4));
}

int main(int argc, char **argv)
{
    host_start(&argc, &argv);
    remove_tree(ROOT);
    test_files();
    test_paths();
    test_time();
    test_copy();
    if (!emu_init(&emu, MODEL_CG50)) {
        printf("out of memory\n");
        return 1;
    }
    emu.data_dir = ROOT "/storage";
    CHECK(host_mkdir(ROOT "/storage") && host_mkdir(ROOT "/storage/fls0"));
    test_bfile();
    test_mcs();
    emu_free(&emu);
    if (!failures)
        remove_tree(ROOT);
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
