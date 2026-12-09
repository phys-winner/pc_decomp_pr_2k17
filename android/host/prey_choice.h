#ifndef PREY_CHOICE_H
#define PREY_CHOICE_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { uint64_t until; unsigned command, count, serial, head, used, closed, fifo[4]; char kind[16], labels[4096]; } PreyChoice;
static inline int prey_choice_active(const PreyChoice *s, uint64_t now) { return s->until > now; }
static inline void prey_choice_report(PreyChoice *s, const char *args, uint64_t now) {
    char kind[16]; unsigned n; int offset = 0;
    if (sscanf(args, "1|%15[^|]|%u|%n", kind, &n, &offset) == 2 && offset && strlen(args + 2) < sizeof s->labels && n > 0 && n <= 8 &&
        (!strcmp(kind, "endgame") || !strcmp(kind, "dialog"))) {
        unsigned fields = 1;
        for (const char *p = args + offset; *p; ++p) if (*p == '|') ++fields;
        if (fields < n) { s->until = 0; s->command = 0; s->used = 0; return; }
        if (!prey_choice_active(s, now) || strcmp(s->labels, args + 2)) { s->command = 0; s->head = s->used = 0; }
        const char *id = strrchr(args + offset, '|');
        unsigned serial = id && !strncmp(id, "|id=", 4) ? (unsigned)strtoul(id + 4, NULL, 10) : 0;
        if (s->serial != serial) { s->head = s->used = 0; s->command = 0; }
        s->serial = serial;
        s->count = n;
        snprintf(s->kind, sizeof s->kind, "%s", kind);
        snprintf(s->labels, sizeof s->labels, "%s", args + 2);
        s->until = now + 1500;
    } else { s->until = 0; s->command = 0; s->used = 0; }
}
static inline unsigned prey_choice_consume(PreyChoice *s, uint64_t now) {
    if (!prey_choice_active(s, now)) { s->used = 0; s->command = 0; return 0; }
    if (s->used) {
        unsigned result = s->fifo[s->head]; s->head = (s->head + 1) % 4; --s->used; return result;
    }
    unsigned command = s->command;
    s->command = 0;
    return command;
}
static inline int prey_choice_enqueue(PreyChoice *s, unsigned serial, unsigned command, uint64_t now) {
    if (!serial || serial != s->serial || !prey_choice_active(s, now) || command < 1 || command > 2*s->count+1 || s->used == 4) return 0;
    s->fifo[(s->head + s->used) % 4] = command; ++s->used; return 1;
}
static inline unsigned prey_choice_take(PreyChoice *s, unsigned serial, uint64_t now) {
    return serial == s->serial ? prey_choice_consume(s, now) : 0;
}
#endif
