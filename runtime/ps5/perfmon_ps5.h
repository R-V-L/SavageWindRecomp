// PS5 hardware numbers for the runtime performance overlay (runtime/ps5/perfmon_ps5.c).
// The paired frame numbers come from runtime/perfmon.h; the console-specific sensors are separate so the desktop
// PerfStats layout stays unchanged.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float soc_temp_c;        // sceKernelGetSocSensorTemperature(0), C
    float fan_pct;           // fan duty percentage sampled by the root helper
    float cpu_clock_mhz;     // average active core clock reported by sceKernelGetCpuCoreClock
    float total_power_w;     // sum of the 8 SoC power rails (console-reported rails, not wall power)
    float gpu_core_power_w;
    float gpu_io_power_w;
    float cpu_soc_power_w;
    float cpu_io_power_w;
    int cpu_cores;           // logical lanes with a sampled load (16 on PS5)
} Ps5PerfExtra;

// The latest sensor values; fields the console does not report stay negative (-1).
void ps5_perfmon_extra(Ps5PerfExtra *out);

// Start/stop sensor sampling. The sampler thread only runs while enabled (the overlay calls this for its Full mode;
// the benchmark calls the separate setter so its power numbers do not depend on the overlay setting).
void ps5_perfmon_set_sensors(int on);
void ps5_perfmon_set_benchmark_sensors(int on);

#ifdef __cplusplus
}
#endif
