#pragma once
#include <stddef.h>
#include <string.h>

enum { QA_LIVE_CAP = 16384, QA_LIVE_LINE = 1000, QA_LIVE_LINES = QA_LIVE_CAP / 2 };
typedef struct {
    char text[QA_LIVE_CAP + 1];
    unsigned offsets[QA_LIVE_LINES];
    unsigned count, next;
} QaLiveQueue;
typedef void (*QaLiveReject)(const char *reason);

/* A capped final fragment is never executed as a truncated command. */
static inline void prey_qa_live_parse(QaLiveQueue *q, const char *data, size_t size,
                                     int truncated, QaLiveReject reject) {
    size_t used = 0;
    q->count = q->next = 0;
    if (size > QA_LIVE_CAP) { size = QA_LIVE_CAP; truncated = 1; }
    if (truncated && reject) reject("file-cap");
    for (size_t start = 0; start < size;) {
        size_t end = start;
        while (end < size && data[end] != '\n') ++end;
        size_t n = end - start;
        if (end == size && truncated) break;
        if (n && data[start + n - 1] == '\r') --n;
        const char *reason = NULL;
        if (!n || (n >= 2 && data[start] == '/' && data[start + 1] == '/')) {
            start = end + 1;
            continue;
        }
        if (n > QA_LIVE_LINE) reason = "line-too-long";
        for (size_t i = 0; !reason && i < n; ++i)
            if ((unsigned char)data[start + i] < 32 && data[start + i] != '\t')
                reason = "control-char";
        if (reason) { if (reject) reject(reason); }
        else {
            q->offsets[q->count++] = (unsigned)used;
            memcpy(q->text + used, data + start, n);
            used += n;
            q->text[used++] = 0;
        }
        start = end + 1;
    }
}
