#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "config.h"

typedef struct {
    bool     has_temp;
    float    temp_c;

    uint8_t  core_count;
    float    core_temps[MAX_CORES];

    bool     has_gpu_temp;
    float    gpu_temp_c;

    bool     has_amb_temp;
    float    amb_temp_c;

    bool     has_fan;
    float    fan_rpm;
    bool     has_fan_min;
    float    fan_min;
    bool     has_fan_max;
    float    fan_max;

    bool     has_cpu;
    float    cpu_pct;

    bool     has_mhz;
    float    cpu_mhz;
    bool     has_mhz_min;
    float    cpu_mhz_min;
    bool     has_mhz_max;
    float    cpu_mhz_max;

    bool     has_mem_used;
    float    mem_used_gb;
    bool     has_mem_total;
    float    mem_total_gb;
    bool     has_mem_pct;
    float    mem_pct;

    bool     has_swap_used;
    float    swap_used_gb;
    bool     has_swap_total;
    float    swap_total_gb;

    bool     has_uptime;
    uint32_t uptime_sec;
} telemetry_t;

typedef struct {
    float  cpu[HISTORY_SIZE];
    float  temp[HISTORY_SIZE];
    float  fan[HISTORY_SIZE]; /* normalized 0..100% of fan_min..fan_max */
    size_t head;
    size_t count;
} history_t;

bool  telemetry_parse_line(const char *line, telemetry_t *out);
float telemetry_fan_pct(const telemetry_t *t);
float telemetry_mem_pct(const telemetry_t *t);
float telemetry_swap_pct(const telemetry_t *t);
float telemetry_mhz_pct(const telemetry_t *t);

void  history_init(history_t *h);
void  history_push(history_t *h, const telemetry_t *t);
float history_get_cpu(const history_t *h, size_t logical_idx);
float history_get_temp(const history_t *h, size_t logical_idx);
float history_get_fan(const history_t *h, size_t logical_idx);
