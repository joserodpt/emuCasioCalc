#ifndef EMU_SEND_ADDIN_H
#define EMU_SEND_ADDIN_H

/* Shared by send_addin.c and, on Windows, send_addin_win32.c. */

#include <stdbool.h>
#include <stddef.h>

/* "copy to calculator: ..." on the terminal. */
void send_log(const char *fmt, ...);
#define LOG send_log

/* A calculator's storage memory has an @MainMem folder at its root. */
bool send_looks_like_calculator(const char *dir);

/* What differs between the systems: */

/* A mounted calculator's drive, if there is one. */
bool send_find_calculator(char *out, size_t cap);
/* The bytes free in dir; false if they can't be had. */
bool send_free_space(const char *dir, unsigned long long *avail);
/* Copies src to dst on the calculator, in blocks it accepts, through
 * dst.part; false with why in err. */
bool send_copy_file(const char *src, const char *dst, char *err, size_t cap);
/* Ejects the calculator's drive mounted at dir; false with why in reason. */
bool send_eject_drive(const char *dir, char *reason, size_t cap);

#endif
