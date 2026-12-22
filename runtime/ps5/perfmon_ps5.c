// PS5 performance numbers (runtime/perfmon.h): frame timing for the performance overlay and Dynamic resolution, plus
// the console's CPU/SoC sensors, clocks and power rails for the overlay's Full mode. The title's libkernel imports
// cannot read the console sensors, so a background thread asks the root storage helper (ps5/storagebroker) once a
// second; the helper runs with the payload SDK and samples libkernel_web/libkernel_sys there. The presenting thread
// only updates the frame ring here.
// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "perfmon_ps5.h"
#include "../hle.h"
#include "../perfmon.h"
#include "../prof.h"
#include "../rt.h"
#include "../../ps5/storagebroker/client.h"

// aid: the latest frames and machine sample.
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_inited;
static PerfStats g_machine;
static Ps5PerfExtra g_extra;

static uint64_t g_last_frame_ns;
static float g_ring[PERF_HISTORY];
static uint64_t g_ring_at[PERF_HISTORY];
static int g_ring_n, g_ring_pos;
static uint64_t g_gen_at[512];
static unsigned g_gen_n;

static void init_locked(void) {
    if (g_inited) return;
    g_inited = true;
    snprintf(g_machine.cpu_name, sizeof g_machine.cpu_name, "PS5 (Zen 2, 8C/16T)");
    snprintf(g_machine.gpu_name, sizeof g_machine.gpu_name, "PlayStation 5 (RDNA 2)");
    g_machine.cpu_total_pct = g_machine.cpu_game_pct = g_machine.cpu_temp_c = -1;
    g_machine.ram_used_mb = g_machine.ram_total_mb = g_machine.ram_game_mb = -1;
    g_machine.gpu_pct = g_machine.gpu_temp_c = g_machine.gpu_power_w = g_machine.gpu_clock_mhz = -1;
    g_machine.vram_used_mb = g_machine.vram_total_mb = -1;
    g_extra.soc_temp_c = g_extra.fan_pct = g_extra.cpu_clock_mhz = -1;
    g_extra.total_power_w = g_extra.gpu_core_power_w = g_extra.gpu_io_power_w = -1;
    g_extra.cpu_soc_power_w = g_extra.cpu_io_power_w = -1;
    g_extra.cpu_cores = 0;
}

static void frames_summary_locked(PerfStats *s) {
    uint64_t now = plat_now_ns();
    int gen = 0;
    for (unsigned i = 0; i < 512 && i < g_gen_n && now - g_gen_at[(g_gen_n - 1 - i) % 512] <= 1000000000ull; i++) gen++;
    s->fps_generated = (float)gen;
    double sum = 0, mx = 0;
    int n = 0;
    for (int i = 0; i < g_ring_n; i++) {
        int k = (g_ring_pos - 1 - i + PERF_HISTORY) % PERF_HISTORY;
        if (now - g_ring_at[k] > 1000000000ull) break;
        sum += g_ring[k];
        if (g_ring[k] > mx) mx = g_ring[k];
        n++;
    }
    s->fps = n && sum > 0 ? (float)(n * 1000.0 / sum) : 0;
    s->frame_ms_avg = n ? (float)(sum / n) : 0;
    s->frame_ms_max = (float)mx;
    for (int i = 0; i < PERF_HISTORY; i++) {
        int age = PERF_HISTORY - 1 - i;
        s->frame_ms[i] = age < g_ring_n ? g_ring[(g_ring_pos - 1 - age + 2 * PERF_HISTORY) % PERF_HISTORY] : 0;
    }
}

void perfmon_frame(void) {
    uint64_t now = plat_now_ns();
    pthread_mutex_lock(&g_lock);
    init_locked();
    if (g_last_frame_ns) {
        g_ring[g_ring_pos] = (float)((now - g_last_frame_ns) / 1e6);
        g_ring_at[g_ring_pos] = now;
        g_ring_pos = (g_ring_pos + 1) % PERF_HISTORY;
        if (g_ring_n < PERF_HISTORY) g_ring_n++;
    }
    g_last_frame_ns = now;
    pthread_mutex_unlock(&g_lock);
}

void perfmon_generated_frame(void) {
    uint64_t now = plat_now_ns();
    pthread_mutex_lock(&g_lock);
    g_gen_at[g_gen_n++ % 512] = now;
    pthread_mutex_unlock(&g_lock);
}

void perfmon_snapshot(PerfStats *out) {
    if (!out) return;
    pthread_mutex_lock(&g_lock);
    init_locked();
    *out = g_machine;
    frames_summary_locked(out);
    pthread_mutex_unlock(&g_lock);
}

void ps5_perfmon_extra(Ps5PerfExtra *out) {
    if (!out) return;
    pthread_mutex_lock(&g_lock);
    init_locked();
    *out = g_extra;
    pthread_mutex_unlock(&g_lock);
}

void perfmon_sample_cost(float *all_ms, float *clock_ms) {
    pthread_mutex_lock(&g_lock);
    *all_ms = 0; *clock_ms = 0;  // (samples come from the helper thread; nothing blocks the presenting thread)
    pthread_mutex_unlock(&g_lock);
}

void perfmon_set_vram_total(uint64_t mb) {
    pthread_mutex_lock(&g_lock);
    init_locked();
    g_machine.vram_total_mb = (float)mb;
    pthread_mutex_unlock(&g_lock);
}

void perfmon_set_gpu_hint(const char *name) {
    if (!name || !*name) return;
    pthread_mutex_lock(&g_lock);
    init_locked();
    snprintf(g_machine.gpu_name, sizeof g_machine.gpu_name, "%s", name);
    pthread_mutex_unlock(&g_lock);
}

bool perfmon_position(float out[3]) {
    (void)out;
    return false;
}

// ---- sensor sampler (through the storage helper)
static _Atomic int g_overlay_sensors, g_benchmark_sensors;
static _Atomic int g_sensors_on;
static _Atomic int g_thread_started;

static void *sensor_thread(void *arg) {
    (void)arg;
    prof_thread_name("perfmon");
    struct sb_client broker = { -1, 0 };
    uint32_t pid = (uint32_t)getpid();
    bool logged = false;
    while (1) {
        if (!atomic_load_explicit(&g_sensors_on, memory_order_acquire)) {
            usleep(200000);
            continue;
        }
        if (broker.fd < 0) {
            int rc = sb_connect(&broker);
            if (rc) {
                if (!logged) {
                    LOG("[perf] sensor helper unavailable: error %d\n", -rc);
                    logged = true;
                }
                usleep(500000);
                continue;
            }
            logged = false;
        }
        struct sb_sensors sample;
        int rc = sb_sensors(&broker, pid, &sample);
        if (rc) {
            sb_close(&broker);
            if (!logged) {
                LOG("[perf] sensor sample failed: error %d\n", -rc);
                logged = true;
            }
            usleep(500000);
            continue;
        }
        pthread_mutex_lock(&g_lock);
        init_locked();
        g_machine.cpu_total_pct = sample.cpu_total_pct;
        g_machine.cpu_game_pct = sample.cpu_game_pct;
        g_machine.cpu_temp_c = sample.cpu_temp_c;
        g_machine.gpu_clock_mhz = sample.gpu_clock_mhz;
        g_machine.gpu_power_w = sample.gpu_power_w;
        g_extra.soc_temp_c = sample.soc_temp_c;
        g_extra.fan_pct = sample.fan_pct;
        g_extra.cpu_clock_mhz = sample.cpu_clock_mhz;
        g_extra.total_power_w = sample.total_power_w;
        g_extra.cpu_cores = (int)sample.cpu_cores;
        pthread_mutex_unlock(&g_lock);
        usleep(1000000);
    }
    return NULL;
}

static void sensor_update(void) {
    bool on = atomic_load_explicit(&g_overlay_sensors, memory_order_acquire) ||
              atomic_load_explicit(&g_benchmark_sensors, memory_order_acquire);
    atomic_store_explicit(&g_sensors_on, on, memory_order_release);
    if (!on) return;
    int expected = 0;
    if (atomic_compare_exchange_strong(&g_thread_started, &expected, 1)) {
        pthread_t t;
        if (pthread_create(&t, NULL, sensor_thread, NULL) == 0) {
            pthread_detach(t);
            LOG("[perf] sensor thread started (CPU load, clocks, temperatures, fan, power)\n");
        } else {
            atomic_store(&g_thread_started, 0);
            static bool logged;
            if (!logged) {
                logged = true;
                LOG("[perf] sensor thread could not start; console sensors stay unavailable\n");
            }
        }
    }
}

void ps5_perfmon_set_sensors(int on) {
    atomic_store_explicit(&g_overlay_sensors, on != 0, memory_order_release);
    sensor_update();
}

void ps5_perfmon_set_benchmark_sensors(int on) {
    atomic_store_explicit(&g_benchmark_sensors, on != 0, memory_order_release);
    sensor_update();
}

RT_ON_RESET(perfmon_ps5_reset) {
    pthread_mutex_lock(&g_lock);
    g_inited = false;
    memset(&g_machine, 0, sizeof g_machine);
    memset(&g_extra, 0, sizeof g_extra);
    init_locked();
    g_last_frame_ns = 0;
    memset(g_ring, 0, sizeof g_ring);
    memset(g_ring_at, 0, sizeof g_ring_at);
    g_ring_n = g_ring_pos = 0;
    memset(g_gen_at, 0, sizeof g_gen_at);
    g_gen_n = 0;
    pthread_mutex_unlock(&g_lock);
}
