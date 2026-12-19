// PS5 performance numbers (runtime/perfmon.h): frame timing for the performance overlay and Dynamic resolution, plus
// the console's CPU/SoC sensors, clocks and power rails for the overlay's Full mode. Sensor calls run on a background
// thread only once Full mode asks for them; the presenting thread only updates the frame ring here.
// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "perfmon_ps5.h"
#include "../hle.h"
#include "../perfmon.h"
#include "../prof.h"
#include "../rt.h"

// libkernel_sys exports (no public header carries these PS5-only entry points).
extern int sceKernelGetCpuTemperature(int *celsius);
extern int sceKernelGetSocSensorTemperature(int channel, int *celsius);
extern int sceKernelGetCpuUsage(void *threads, int32_t *size);
extern int sceKernelGetThreadName(uint32_t id, char *name);
extern int sceKernelGetSocClock(uint32_t *domains);
extern int sceKernelGetSocPowerConsumption(void *out);
extern int sceKernelGetCurrentFanDuty(uint16_t *duty, uint64_t *chassis);
extern int sceKernelGetCpuCoreClock(int *mhz);
extern long sceKernelGetCpuFrequency(void);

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

// ---- sensor sampler
typedef struct {
    int64_t sec, usec;
} ProcTime;

typedef struct {
    uint32_t pid, tid;
    ProcTime user, system;
} ProcStats;

typedef struct {
    int32_t count;
    ProcStats t[3072];
} ThreadSample;

static _Atomic int g_sensors_on;
static _Atomic int g_thread_started;
static ThreadSample g_samples[2] __attribute__((aligned(64)));

static double proc_seconds(const ProcStats *p) {
    return (double)p->user.sec + (double)p->user.usec / 1e6 + (double)p->system.sec + (double)p->system.usec / 1e6;
}

static bool take_thread_sample(ThreadSample *s, uint64_t *at_ns) {
    s->count = (int32_t)(sizeof s->t / sizeof s->t[0]);
    if (sceKernelGetCpuUsage(s->t, &s->count) != 0 || s->count <= 0 ||
        s->count > (int32_t)(sizeof s->t / sizeof s->t[0]))
        return false;
    *at_ns = plat_now_ns();
    return true;
}

static void resolve_idle_lanes(const ThreadSample *s, uint32_t ids[16]) {
    memset(ids, 0, sizeof(uint32_t) * 16);
    char name[64];
    for (int32_t i = 0; i < s->count; i++) {
        memset(name, 0, sizeof name);
        if (sceKernelGetThreadName(s->t[i].tid, name) != 0) continue;
        if (!strcmp(name, "SceIdleCpuRv")) {
            if (!ids[13]) ids[13] = s->t[i].tid;
            continue;
        }
        int lane = -1;
        if (sscanf(name, "SceIdleCpu%d", &lane) == 1 && lane >= 0 && lane < 16 && lane != 13 && !ids[lane])
            ids[lane] = s->t[i].tid;
    }
}

static const ProcStats *find_proc(const ThreadSample *s, uint32_t tid) {
    for (int32_t i = 0; i < s->count; i++)
        if (s->t[i].tid == tid) return &s->t[i];
    return NULL;
}

static void sample_cpu_load(ThreadSample **prev_buf, ThreadSample **cur_buf, uint64_t *prev_ns,
                            uint32_t idle_ids[16], bool *have_prev) {
    uint64_t now_ns;
    if (!take_thread_sample(*cur_buf, &now_ns)) {
        *have_prev = false;
        return;
    }
    ThreadSample *cur = *cur_buf, *prev = *prev_buf;
    bool need_ids = !*have_prev;
    for (int i = 0; i < 16 && !need_ids; i++) need_ids = !idle_ids[i];
    if (need_ids) {
        uint32_t cur_ids[16];
        resolve_idle_lanes(cur, cur_ids);
        for (int i = 0; i < 16; i++) if (!idle_ids[i]) idle_ids[i] = cur_ids[i];
    }
    if (*have_prev) {
        double dt = (double)(now_ns - *prev_ns) / 1e9;
        double sum = 0;
        int n = 0;
        if (dt > 0.05 && dt < 30.0) {
            uint32_t pid = (uint32_t)getpid();
            double game_cpu = 0;
            for (int32_t i = 0; i < cur->count; i++) {
                if (cur->t[i].pid != pid) continue;
                const ProcStats *before = find_proc(prev, cur->t[i].tid);
                if (!before) continue;
                double d = proc_seconds(&cur->t[i]) - proc_seconds(before);
                if (d > 0) game_cpu += d;
            }
            for (int lane = 0; lane < 16; lane++) {
                if (!idle_ids[lane]) continue;
                const ProcStats *a = find_proc(prev, idle_ids[lane]);
                const ProcStats *b = find_proc(cur, idle_ids[lane]);
                if (!a || !b) continue;
                double load = 100.0 * (1.0 - (proc_seconds(b) - proc_seconds(a)) / dt);
                if (load < 0) load = 0;
                if (load > 100) load = 100;
                sum += load;
                n++;
            }
            if (n > 0) {
                pthread_mutex_lock(&g_lock);
                init_locked();
                g_machine.cpu_total_pct = (float)(sum / n);
                g_machine.cpu_game_pct = (float)(100.0 * game_cpu / (dt * 16.0));
                g_extra.cpu_cores = n;
                pthread_mutex_unlock(&g_lock);
            }
        }
    }
    *prev_ns = now_ns;
    *have_prev = true;
    ThreadSample *tmp = *prev_buf;
    *prev_buf = *cur_buf;
    *cur_buf = tmp;
}

static int clamp_temp(int t) { return t > 0 && t < 150 ? t : -1; }

static void sample_hardware(void) {
    int cpu_t = -1, soc_t = -1;
    if (sceKernelGetCpuTemperature(&cpu_t) != 0) cpu_t = -1;
    if (sceKernelGetSocSensorTemperature(0, &soc_t) != 0) soc_t = -1;
    cpu_t = clamp_temp(cpu_t);
    soc_t = clamp_temp(soc_t);

    uint16_t duty = 0xFFFF;
    uint64_t chassis = 0;
    bool have_fan = sceKernelGetCurrentFanDuty(&duty, &chassis) == 0 && duty <= 1024;

    uint32_t clocks[26];
    memset(clocks, 0, sizeof clocks);
    bool have_clocks = sceKernelGetSocClock(clocks) == 0;
    int gfxclk = have_clocks && clocks[20] > 0 && clocks[20] < 10000 ? (int)clocks[20] : -1;

    int cores[32];
    memset(cores, 0, sizeof cores);
    float cpu_mhz = -1;
    if (sceKernelGetCpuCoreClock(cores) == 0) {
        int sum = 0, n = 0;
        for (int i = 0; i < 16; i++)
            if (cores[i] > 0 && cores[i] < 10000) sum += cores[i], n++;
        if (n) cpu_mhz = (float)sum / (float)n;
    }
    if (cpu_mhz < 0) {
        long hz = sceKernelGetCpuFrequency();
        if (hz > 0) cpu_mhz = (float)hz / 1e6f;
    }

    uint32_t power[32] __attribute__((aligned(64)));
    memset(power, 0, sizeof power);
    bool have_power = sceKernelGetSocPowerConsumption(power) == 0;
    float rails[4] = {-1, -1, -1, -1}, total = -1;
    if (have_power) {
        uint64_t sum = 0;
        for (int r = 0; r < 8; r++) {
            uint32_t mw = power[r * 3];
            if (mw < 500000) sum += mw;
            if (r < 4) rails[r] = mw > 0 && mw < 400000 ? (float)mw / 1000.0f : -1;
        }
        if (sum) total = (float)sum / 1000.0f;
    }

    pthread_mutex_lock(&g_lock);
    init_locked();
    if (cpu_t > 0) g_machine.cpu_temp_c = (float)cpu_t;
    if (soc_t > 0) g_extra.soc_temp_c = (float)soc_t;
    if (have_fan) g_extra.fan_pct = (float)duty * 100.0f / 1024.0f;
    if (gfxclk > 0) g_machine.gpu_clock_mhz = (float)gfxclk;
    if (cpu_mhz > 0) g_extra.cpu_clock_mhz = cpu_mhz;
    if (have_power) {
        if (rails[0] > 0) g_machine.gpu_power_w = rails[0];
        g_extra.gpu_core_power_w = rails[0];
        g_extra.gpu_io_power_w = rails[1];
        g_extra.cpu_soc_power_w = rails[2];
        g_extra.cpu_io_power_w = rails[3];
        if (total > 0) g_extra.total_power_w = total;
    }
    pthread_mutex_unlock(&g_lock);
}

static void *sensor_thread(void *arg) {
    (void)arg;
    prof_thread_name("perfmon");
    ThreadSample *a = &g_samples[0], *b = &g_samples[1];
    uint64_t prev_ns = 0;
    uint32_t idle_ids[16] = {0};
    bool have_prev = false;
    while (1) {
        if (!atomic_load_explicit(&g_sensors_on, memory_order_acquire)) {
            usleep(200000);
            continue;
        }
        sample_cpu_load(&a, &b, &prev_ns, idle_ids, &have_prev);
        sample_hardware();
        usleep(1000000);
    }
    return NULL;
}

void ps5_perfmon_set_sensors(int on) {
    atomic_store_explicit(&g_sensors_on, on != 0, memory_order_release);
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
