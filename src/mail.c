#include "mail.h"
#include "world.h"
#include "clock.h"
#include "credits.h"

#include <stdio.h>
#include <string.h>

static MailRecord* M(void) { return &world.mail; }

int mail_send(MailKind kind, const char* from, const char* subject, const char* body, int credits) {
    int slot = -1;
    for (int i = 0; i < MAIL_MAX && slot < 0; i++)
        if (!M()->items[i].used) slot = i;
    // Full: the oldest already opened goes.
    for (int i = 0; i < MAIL_MAX && slot < 0; i++)
        if (M()->items[i].state == MAIL_READ &&
            (slot < 0 || M()->items[i].day < M()->items[slot].day)) slot = i;
    if (slot < 0) return 0;
    Mail* m = &M()->items[slot];
    memset(m, 0, sizeof(*m));
    m->used = 1;
    m->kind = (unsigned char)kind;
    m->state = MAIL_WAITING;
    m->day = clock_day();
    m->credits = credits;
    snprintf(m->from, sizeof(m->from), "%s", from ? from : "");
    snprintf(m->subject, sizeof(m->subject), "%s", subject ? subject : "");
    snprintf(m->body, sizeof(m->body), "%s", body ? body : "");
    return 1;
}

// The box in order, newest first.
static int order(int out[MAIL_MAX]) {
    int n = 0;
    for (int i = 0; i < MAIL_MAX; i++)
        if (M()->items[i].used) out[n++] = i;
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && M()->items[out[j]].day > M()->items[out[j - 1]].day; j--) {
            int t = out[j]; out[j] = out[j - 1]; out[j - 1] = t;
        }
    return n;
}

int mail_count(void) {
    int o[MAIL_MAX];
    return order(o);
}

const Mail* mail_get(int index) {
    int o[MAIL_MAX];
    int n = order(o);
    return index >= 0 && index < n ? &M()->items[o[index]] : NULL;
}

int mail_waiting(void) {
    int n = 0;
    for (int i = 0; i < MAIL_MAX; i++)
        if (M()->items[i].used && M()->items[i].state == MAIL_WAITING) n++;
    return n;
}

int mail_open(int index) {
    int o[MAIL_MAX];
    int n = order(o);
    if (index < 0 || index >= n) return 0;
    Mail* m = &M()->items[o[index]];
    if (m->state == MAIL_READ) return 0;
    m->state = MAIL_READ;
    int c = m->kind == MAIL_PACKAGE ? m->credits : 0;
    if (c > 0) credits_add(c);
    return c;
}
