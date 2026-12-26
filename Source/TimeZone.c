#include "TimeZone.h"

#include <stddef.h>
#include <string.h>

#define SECONDS_PER_DAY 86400

static const timezone_entry_t k_zones[] = {
    { "Pacific/Honolulu",    "ホノルル",         "HST10" },
    { "America/Anchorage",   "アンカレッジ",     "AKST9AKDT,M3.2.0,M11.1.0" },
    { "America/Los_Angeles", "ロサンゼルス",     "PST8PDT,M3.2.0,M11.1.0" },
    { "America/Denver",      "デンバー",         "MST7MDT,M3.2.0,M11.1.0" },
    { "America/Chicago",     "シカゴ",           "CST6CDT,M3.2.0,M11.1.0" },
    { "America/New_York",    "ニューヨーク",     "EST5EDT,M3.2.0,M11.1.0" },
    { "America/Sao_Paulo",   "サンパウロ",       "<-03>3" },
    { "Etc/UTC",             "協定世界時 (UTC)", "UTC0" },
    { "Europe/London",       "ロンドン",         "GMT0BST,M3.5.0/1,M10.5.0" },
    { "Europe/Paris",        "パリ",             "CET-1CEST,M3.5.0,M10.5.0/3" },
    { "Europe/Berlin",       "ベルリン",         "CET-1CEST,M3.5.0,M10.5.0/3" },
    { "Europe/Helsinki",     "ヘルシンキ",       "EET-2EEST,M3.5.0/3,M10.5.0/4" },
    { "Africa/Johannesburg", "ヨハネスブルグ",   "SAST-2" },
    { "Europe/Istanbul",     "イスタンブール",   "<+03>-3" },
    { "Asia/Dubai",          "ドバイ",           "<+04>-4" },
    { "Asia/Kolkata",        "コルカタ",         "IST-5:30" },
    { "Asia/Bangkok",        "バンコク",         "<+07>-7" },
    { "Asia/Shanghai",       "上海",             "CST-8" },
    { "Asia/Singapore",      "シンガポール",     "<+08>-8" },
    { "Asia/Taipei",         "台北",             "CST-8" },
    { "Asia/Seoul",          "ソウル",           "KST-9" },
    { "Asia/Tokyo",          "東京",             "JST-9" },
    { "Australia/Sydney",    "シドニー",         "AEST-10AEDT,M10.1.0,M4.1.0/3" },
    { "Pacific/Auckland",    "オークランド",     "NZST-12NZDT,M9.5.0,M4.1.0/3" },
};

typedef struct {
    int32_t month;
    int32_t week;
    int32_t weekday;
    int32_t seconds;
} change_t;

const timezone_entry_t *timezone_entries(uint32_t *count)
{
    if (count != NULL) *count = (uint32_t)(sizeof(k_zones) / sizeof(k_zones[0]));
    return k_zones;
}

const timezone_entry_t *timezone_find(const char *name)
{
    uint32_t count = 0u;
    const timezone_entry_t *zones = timezone_entries(&count);
    for (uint32_t i = 0u; name != NULL && i < count; ++i) {
        if (strcmp(zones[i].name, name) == 0) return &zones[i];
    }
    return NULL;
}

static const char *skip_name(const char *p)
{
    if (*p == '<') {
        while (*p != '\0' && *p != '>') ++p;
        return *p == '>' ? p + 1 : p;
    }
    while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) ++p;
    return p;
}

static const char *read_number(const char *p, int32_t *out)
{
    int32_t value = 0;
    while (*p >= '0' && *p <= '9' && value < 100000) {
        value = value * 10 + (*p++ - '0');
    }
    *out = value;
    return p;
}

static const char *read_seconds(const char *p, int32_t *out)
{
    int32_t sign = 1;
    if (*p == '-' || *p == '+') sign = *p++ == '-' ? -1 : 1;
    int32_t part = 0;
    p = read_number(p, &part);
    int32_t total = part * 3600;
    if (*p == ':') {
        p = read_number(p + 1, &part);
        total += part * 60;
    }
    *out = sign * total;
    return p;
}

static const char *read_change(const char *p, change_t *out)
{
    if (p[0] != ',' || p[1] != 'M') return NULL;
    p = read_number(p + 2, &out->month);
    if (*p != '.') return NULL;
    p = read_number(p + 1, &out->week);
    if (*p != '.') return NULL;
    p = read_number(p + 1, &out->weekday);
    out->seconds = 2 * 3600;
    return *p == '/' ? read_seconds(p + 1, &out->seconds) : p;
}

static int64_t days_from_civil(int64_t year, int32_t month, int32_t day)
{
    year -= month <= 2 ? 1 : 0;
    const int64_t era = (year >= 0 ? year : year - 399) / 400;
    const int64_t yoe = year - era * 400;
    const int64_t doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static int64_t change_time(int32_t year, const change_t *change)
{
    const int64_t first = days_from_civil(year, change->month, 1);
    const int32_t next_month = change->month == 12 ? 1 : change->month + 1;
    const int64_t end = days_from_civil(change->month == 12 ? year + 1 : year,
                                        next_month, 1);
    const int32_t first_weekday = (int32_t)(((first % 7) + 11) % 7);
    int64_t day = first + (change->weekday - first_weekday + 7) % 7 +
                  (int64_t)(change->week - 1) * 7;
    while (day >= end) day -= 7;
    return day * SECONDS_PER_DAY + change->seconds;
}

int32_t timezone_offset(const char *rule, time_t utc)
{
    if (rule == NULL) return 0;
    int32_t west = 0;
    const char *p = read_seconds(skip_name(rule), &west);
    const int32_t standard = -west;
    if (*p == '\0') return standard;

    p = skip_name(p);
    int32_t summer = standard + 3600;
    if (*p != ',' && *p != '\0') {
        p = read_seconds(p, &west);
        summer = -west;
    }
    change_t start, stop;
    p = read_change(p, &start);
    if (p == NULL || read_change(p, &stop) == NULL) return standard;

    const time_t local = utc + standard;
    struct tm parts;
    if (gmtime_r(&local, &parts) == NULL) return standard;
    const int32_t year = parts.tm_year + 1900;
    const int64_t begins = change_time(year, &start) - standard;
    const int64_t ends = change_time(year, &stop) - summer;
    const bool in_summer = begins < ends
                               ? (int64_t)utc >= begins && (int64_t)utc < ends
                               : (int64_t)utc >= begins || (int64_t)utc < ends;
    return in_summer ? summer : standard;
}

bool timezone_local(const char *rule, time_t utc, struct tm *out)
{
    const time_t local = utc + timezone_offset(rule, utc);
    return gmtime_r(&local, out) != NULL;
}
