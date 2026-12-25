/* Stand-in for the POSIX header dsd expects: its sample input and audio output become our callbacks. */
#pragma once
#include <stddef.h>
#include <io.h>
#include <string.h>
typedef ptrdiff_t ssize_t;
int dv_read(void* buffer, int bytes);
int dv_write(const void* buffer, int bytes);
#define read(fd, buffer, bytes) dv_read(buffer, (int)(bytes))
#define write(fd, buffer, bytes) dv_write(buffer, (int)(bytes))
