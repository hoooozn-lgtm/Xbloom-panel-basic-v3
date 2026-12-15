
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <time.h>

#ifdef _WIN32

// POSIX localtime_r compatibility for Windows simulator
static inline struct tm* localtime_r(const time_t* timer, struct tm* result) {
    if (localtime_s(result, timer) != 0) {
        return nullptr;
    }
    return result;
}

// BSD strlcpy compatibility for Windows simulator
static inline size_t strlcpy(char* dst, const char* src, size_t size) {
    size_t src_len = strlen(src);

    if (size > 0) {
        size_t copy_len = (src_len >= size) ? size - 1 : src_len;
        memcpy(dst, src, copy_len);
        dst[copy_len] = '\0';
    }

    return src_len;
}

#endif

uint32_t millis();

struct SerialStub {
    void println(const char *s) { puts(s); }

    template <typename... A>
    void printf(const char *f, A... a) {
        ::printf(f, a...);
    }
};

static SerialStub Serial;
