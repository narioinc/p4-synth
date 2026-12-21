#pragma once
/* Minimal POSIX execinfo.h shim for unmodified FM-1 firmwares compiled with -DHOST on ESP32-P4 */
static inline int backtrace(void **buf, int size) { (void)buf; (void)size; return 0; }
static inline void backtrace_symbols_fd(void *const *buf, int size, int fd) { (void)buf; (void)size; (void)fd; }
