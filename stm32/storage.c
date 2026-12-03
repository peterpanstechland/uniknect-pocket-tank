#include "aquarium.h"
#include "progression.h"
#include "voice.h"
#include "sensors/sensors.h"
#include <stdio.h>
#include <string.h>

/* Write the older slot, close, reopen and validate before promoting it. */
static const char *const paths[] = {"UFS:ptank_a.sav", "UFS:ptank_b.sav"};
enum { CAP = 4000 };
typedef struct { uint32_t magic, seq, len, crc; uint8_t body[CAP]; } record_t;
static record_t record;
static int current = -1;
static int next_slot;
static uint32_t sequence, retry_at;
static bool writable, healthy;
static int64_t unix_sec;
static uint32_t clock_ms;

bool storage_available(void) { return healthy; }

static uint32_t checksum(const record_t *r) {
    uint32_t crc = ~0u;
    const uint8_t *p = (const uint8_t *)r;
    for (size_t i = 0; i < offsetof(record_t, body) + r->len; ++i) {
        if (i >= offsetof(record_t, crc) && i < offsetof(record_t, body)) continue;
        crc ^= p[i];
        for (unsigned b = 0; b < 8; ++b)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static void list_slot(char *row, void *ctx) {
    int *sizes = ctx;
    for (int i = 0; i < 2; ++i) {
        const char *name = paths[i];
        if (strncmp(row, "\"UFS:", 5) != 0) name += 4;
        size_t len = strlen(name);
        if (row[0] == '"' && !strncmp(row+1, name, len) && row[len+1] == '"' && row[len+2] == ',')
            sscanf(row+len+3, "%d", &sizes[i]);
    }
}

static void read_clock(char *s, void *unused) {
    (void)unused;
    int y, m, d, h, min, sec, offset = 0;
    if (sscanf(s, "\"%d/%d/%d,%d:%d:%d%d", &y,&m,&d,&h,&min,&sec,&offset) < 6 ||
        y < 24 || y > 99 || m < 1 || m > 12 || d < 1 || d > 31 || h > 23 || min > 59 || sec > 59) return;
    static const unsigned before[] = {0,31,59,90,120,151,181,212,243,273,304,334};
    int days = 10957 + y*365 + (y+3)/4 + before[m-1] + (m > 2 && y%4 == 0) + d-1;
    unix_sec = (int64_t)days*86400 + h*3600 + min*60 + sec - offset*900;
    clock_ms = now_ms();
}

int64_t clock_port_now_unix(void) {
    if (!unix_sec) return 0;
    uint32_t seconds = (now_ms() - clock_ms) / 1000;
    clock_ms += seconds * 1000;
    unix_sec += seconds;
    return unix_sec;
}

/* A transport error is distinct from a truncated or damaged slot. */
static int read_slot(int slot, int size) {
    if (size < (int)offsetof(record_t, body) || size > (int)sizeof record) return 0;
    int fd = file_open(paths[slot], 2);
    if (fd < 0) return -1;
    int got = file_read(fd, &record, size);
    file_close(fd);
    if (got != size) return -1;
    return record.magic == 0x314b5450 && record.len == size - offsetof(record_t, body) &&
           record.crc == checksum(&record);
}

bool persist_port_load(void *buf, size_t cap, size_t *got) {
    *got = 0;
    int sizes[2] = {-1, -1};
    const unsigned rates[] = {115200, 460800, 230400};
    bool online = false;
    for (unsigned i = 0; i < sizeof rates / sizeof rates[0]; ++i) {
        modem_uart_rate(rates[i]);
        if (at_ok("AT", 500)) { online = true; break; }
    }
    if (!online) return false;
    sensor_at_query("AT+CCLK?", "+CCLK: ", read_clock, NULL);
    if (sensor_at_query("AT+QFLST=\"*\"", "+QFLST: ", list_slot, sizes)) return false;
    bool io_ok = true;
    for (int i = 0; i < 2; ++i) {
        if (sizes[i] < 0) continue;
        int valid = read_slot(i, sizes[i]);
        if (valid < 0) io_ok = false;
        if (valid == 1 && (current < 0 || (int32_t)(record.seq-sequence) > 0)) {
            *got = record.len < cap ? record.len : cap;
            memcpy(buf, record.body, *got);
            current = i;
            sequence = record.seq;
        }
    }
    /* An interrupted very first save can leave one short file. Recover in the empty slot. */
    next_slot = current >= 0 ? 1-current : (sizes[0] < 0 ? 0 : 1);
    writable = io_ok && (current >= 0 || sizes[0] < 0 || sizes[1] < 0);
    healthy = writable;
    if (current >= 0) log_line("TANK SAVE RESTORED");
    return current >= 0;
}

bool persist_port_save(const void *buf, size_t len) {
    if (!writable || len > CAP || (!healthy && (int32_t)(retry_at - now_ms()) > 0)) return false;
    int dst = next_slot;
    record.magic = 0x314b5450;
    record.len = len;
    record.seq = sequence + 1;
    memcpy(record.body, buf, len);
    record.crc = checksum(&record);
    uint32_t expected = record.crc;
    size_t size = offsetof(record_t, body) + len;
    int fd = file_open(paths[dst], 1);
    healthy = fd >= 0 && file_write(fd, &record, size);
    if (fd >= 0) file_close(fd);
    healthy = healthy && read_slot(dst, size) == 1 && expected == record.crc;
    if (!healthy) {
        retry_at = now_ms() + 30000;
        log_line("TANK SAVE FAILED");
        return false;
    }
    current = dst;
    next_slot = 1-dst;
    sequence = record.seq;
    log_line("TANK SAVE VERIFIED");
    return true;
}
