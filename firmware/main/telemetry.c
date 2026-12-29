#include "telemetry.h"

#include <math.h>
#include <string.h>
#include "cJSON.h"

static float clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void read_opt_float(const cJSON *root, const char *key, float *val, bool *has)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (cJSON_IsNumber(item) && isfinite(item->valuedouble)) {
        *val = (float)item->valuedouble;
        *has = true;
    } else {
        *has = false;
    }
}

static void read_opt_u32(const cJSON *root, const char *key, uint32_t *val, bool *has)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (cJSON_IsNumber(item) && isfinite(item->valuedouble) && item->valuedouble >= 0.0) {
        *val = (uint32_t)item->valuedouble;
        *has = true;
    } else {
        *has = false;
    }
}

bool telemetry_parse_line(const char *line, telemetry_t *out)
{
    if (!line || !out) return false;

    /* Skip leading whitespace; ignore blank or non-JSON lines */
    while (*line == ' ' || *line == '\t' || *line == '\r' || *line == '\n') {
        line++;
    }
    if (*line != '{') return false;

    cJSON *root = cJSON_Parse(line);
    if (!root || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        return false;
    }

    telemetry_t t;
    memset(&t, 0, sizeof(t));
    /* Sensible defaults when min/max bounds are omitted */
    t.fan_min = 900.0f;
    t.fan_max = 1900.0f;
    t.cpu_mhz_min = 1200.0f;
    t.cpu_mhz_max = 3900.0f;

    read_opt_float(root, "t",    &t.temp_c,       &t.has_temp);
    read_opt_float(root, "tg",   &t.gpu_temp_c,   &t.has_gpu_temp);
    read_opt_float(root, "ta",   &t.amb_temp_c,   &t.has_amb_temp);
    read_opt_float(root, "f",    &t.fan_rpm,      &t.has_fan);
    read_opt_float(root, "fmin", &t.fan_min,      &t.has_fan_min);
    read_opt_float(root, "fmax", &t.fan_max,      &t.has_fan_max);
    read_opt_float(root, "cpu",  &t.cpu_pct,      &t.has_cpu);
    read_opt_float(root, "mhz",  &t.cpu_mhz,      &t.has_mhz);
    read_opt_float(root, "mmin", &t.cpu_mhz_min,  &t.has_mhz_min);
    read_opt_float(root, "mmax", &t.cpu_mhz_max,  &t.has_mhz_max);
    read_opt_float(root, "mu",   &t.mem_used_gb,  &t.has_mem_used);
    read_opt_float(root, "mt",   &t.mem_total_gb, &t.has_mem_total);
    read_opt_float(root, "mp",   &t.mem_pct,      &t.has_mem_pct);
    read_opt_float(root, "su",   &t.swap_used_gb, &t.has_swap_used);
    read_opt_float(root, "st",   &t.swap_total_gb,&t.has_swap_total);
    read_opt_u32(root,   "up",   &t.uptime_sec,   &t.has_uptime);

    const cJSON *tc = cJSON_GetObjectItemCaseSensitive(root, "tc");
    if (cJSON_IsArray(tc)) {
        const cJSON *el = NULL;
        cJSON_ArrayForEach(el, tc) {
            if (t.core_count >= MAX_CORES) break;
            if (cJSON_IsNumber(el) && isfinite(el->valuedouble)) {
                t.core_temps[t.core_count++] = (float)el->valuedouble;
            } else {
                t.core_temps[t.core_count++] = NAN;
            }
        }
    }

    if (t.has_cpu) t.cpu_pct = clampf(t.cpu_pct, 0.0f, 100.0f);
    if (t.has_mem_pct) t.mem_pct = clampf(t.mem_pct, 0.0f, 100.0f);

    cJSON_Delete(root);
    *out = t;
    return true;
}

float telemetry_fan_pct(const telemetry_t *t)
{
    if (!t || !t->has_fan || t->fan_max <= t->fan_min) return 0.0f;
    return clampf(((t->fan_rpm - t->fan_min) / (t->fan_max - t->fan_min)) * 100.0f, 0.0f, 100.0f);
}

float telemetry_mem_pct(const telemetry_t *t)
{
    if (!t) return 0.0f;
    if (t->has_mem_pct) return clampf(t->mem_pct, 0.0f, 100.0f);
    if (t->has_mem_used && t->has_mem_total && t->mem_total_gb > 0.0f) {
        return clampf((t->mem_used_gb / t->mem_total_gb) * 100.0f, 0.0f, 100.0f);
    }
    return 0.0f;
}

float telemetry_swap_pct(const telemetry_t *t)
{
    if (!t || !t->has_swap_used || !t->has_swap_total || t->swap_total_gb <= 0.0f) return 0.0f;
    return clampf((t->swap_used_gb / t->swap_total_gb) * 100.0f, 0.0f, 100.0f);
}

float telemetry_mhz_pct(const telemetry_t *t)
{
    if (!t || !t->has_mhz || t->cpu_mhz_max <= t->cpu_mhz_min) return 0.0f;
    return clampf(((t->cpu_mhz - t->cpu_mhz_min) / (t->cpu_mhz_max - t->cpu_mhz_min)) * 100.0f, 0.0f, 100.0f);
}

void history_init(history_t *h)
{
    if (!h) return;
    memset(h, 0, sizeof(*h));
    for (size_t i = 0; i < HISTORY_SIZE; i++) {
        h->cpu[i] = NAN;
        h->temp[i] = NAN;
        h->fan[i] = NAN;
    }
}

void history_push(history_t *h, const telemetry_t *t)
{
    if (!h || !t) return;
    h->cpu[h->head]  = t->has_cpu  ? clampf(t->cpu_pct, 0.0f, 100.0f) : NAN;
    h->temp[h->head] = t->has_temp ? clampf(t->temp_c, 0.0f, 120.0f)  : NAN;
    h->fan[h->head]  = t->has_fan  ? telemetry_fan_pct(t)             : NAN;

    h->head = (h->head + 1) % HISTORY_SIZE;
    if (h->count < HISTORY_SIZE) {
        h->count++;
    }
}

static size_t history_phys_idx(const history_t *h, size_t logical_idx)
{
    size_t start = (h->count == HISTORY_SIZE) ? h->head : 0;
    return (start + logical_idx) % HISTORY_SIZE;
}

float history_get_cpu(const history_t *h, size_t logical_idx)
{
    if (!h || logical_idx >= h->count) return NAN;
    return h->cpu[history_phys_idx(h, logical_idx)];
}

float history_get_temp(const history_t *h, size_t logical_idx)
{
    if (!h || logical_idx >= h->count) return NAN;
    return h->temp[history_phys_idx(h, logical_idx)];
}

float history_get_fan(const history_t *h, size_t logical_idx)
{
    if (!h || logical_idx >= h->count) return NAN;
    return h->fan[history_phys_idx(h, logical_idx)];
}
