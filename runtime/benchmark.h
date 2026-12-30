// In-game fixed-view performance benchmark (runtime/benchmark.c, runtime/ui/benchmark_ui.mm).
// Measures the canonical scenes from tools/perf_routes.py (or the player's current spot) directly from the F1 menu:
// teleport -> hold sky/fly -> aim camera -> warm up -> sample per-frame deltas -> compute percentiles/lows/hitches -> restore.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BENCH_ROUTE_COUNT 7
#define BENCH_MAX_RESULTS 8
#define BENCH_SPARK_LEN 120
#define BENCH_MAX_FRAMES 32768

enum BenchMode {
    BENCH_MODE_FULL = 0,    // all 7 canonical routes
    BENCH_MODE_QUICK = 1,   // Plateau, Kakariko, Korok Forest
    BENCH_MODE_SINGLE = 2,  // one chosen canonical route
    BENCH_MODE_SPOT = 3,    // Link's current position and view (no teleport)
    BENCH_MODE_CHOOSE = 4,  // Video > Automatic (benchmark): the quality levels, measured one by one in two places
};

typedef enum {
    BENCH_IDLE = 0,
    BENCH_TELEPORTING,
    BENCH_AIMING,
    BENCH_SETTLING,
    BENCH_MEASURING,
    BENCH_RESTORING,
    BENCH_DONE,
    BENCH_CANCELLED,
} BenchPhase;

typedef struct {
    int mode;          // BenchMode
    int single_route;  // 0..BENCH_ROUTE_COUNT-1 (BENCH_MODE_SINGLE)
    int duration_s;    // sample window per route (seconds)
    int settle_s;      // warm-up settle window before sampling (seconds)
    bool uncap_fps;    // uncap fps_limit, vsync, frame_gen and perf_overlay during the run
    bool camera_pan;   // gently sweep camera yaw during measurement on canonical routes
    bool cover;        // an opaque screen over the game for the run, with the progress on it (#1733)
    bool mute;         // no sound for the run (#1733)
    bool all;          // BENCH_MODE_CHOOSE: what the player set by hand is measured and changed as the levels have it
} BenchConfig;

typedef struct {
    const char *id;
    const char *name;
    float x, y, z;
    double yaw, pitch;
    float hour;
    bool hover;
} BenchRouteInfo;

typedef struct {
    char id[32];
    char name[64];
    bool valid;
    bool failed;
    char fail_reason[96];
    uint32_t frames;
    double duration_s;
    double avg_fps;
    double low_1pct_fps;
    double low_01pct_fps;
    double avg_ms;
    double median_ms;
    double p95_ms;
    double p99_ms;
    double min_ms;
    double max_ms;
    uint32_t hitches;
    uint32_t hist[4];  // frame-time bins: <8.33ms (>=120fps), 8.33-16.67ms, 16.67-33.33ms, >33.33ms (<30fps)
    float spark_ms[BENCH_SPARK_LEN];
    int spark_n;
    float vram_peak_mb;
    float ram_peak_mb;
    float gpu_load_avg;
    float gpu_temp_peak;
    float gpu_clock_avg;
} BenchRouteStats;

// What Video > Automatic (benchmark) did in its last run (auto_quality.h aq_next). The settings are already the level's.
#define BENCH_CHOICE_PLACES 2
typedef struct {
    int serial;            // one more with each run that ended (0: none yet)
    bool ok;               // false: cancelled, or no place could be measured; the settings are as they were
    int before, after;     // levels (auto_quality.h AQ_*)
    uint32_t changed, kept;  // settings (auto_quality_plan.h AQF_*): what it set, what it left to the player
    int places;
    const char *place[BENCH_CHOICE_PLACES];
    float fps_before[BENCH_CHOICE_PLACES], fps_after[BENCH_CHOICE_PLACES];  // (0: that level wasn't measured there)
    float target;
} BenchChoice;

typedef struct {
    BenchPhase phase;
    BenchConfig cfg;
    int route_idx;   // 0-based index in the current suite
    int route_total;
    char current_route_name[64];
    double phase_elapsed_s;
    double phase_target_s;
    float live_fps;
    float live_ms;
    float live_spark[BENCH_SPARK_LEN];
    int live_spark_n;
    bool has_results;
    int nresults;
    BenchRouteStats results[BENCH_MAX_RESULTS];
    BenchRouteStats overall;
    char gpu_name[96];
    char cpu_name[64];
    int width, height;
    char settings_summary[256];
    int level;       // BENCH_MODE_CHOOSE: the level being measured
    BenchChoice choice;
} BenchSnapshot;

int bench_route_count(void);
const BenchRouteInfo *bench_route_info(int i);

bool bench_start(const BenchConfig *cfg);
void bench_cancel(void);
bool bench_waiting_for_play(void);  // started from the pause menu: runs once it closes (#1330)
bool bench_active(void);
bool bench_settled(void);  // no run, and what it had set for itself (Link safe) is given back: the settings can be saved
// A write to the save folder happens now: true when it belongs to a save the benchmark caused (drop it)
bool bench_drops_save(void);
bool bench_hud_visible(void);
bool bench_muted(void);   // the run under way asked for no sound (the audio threads)
void bench_snapshot(BenchSnapshot *out);
void bench_frame(uint64_t frame);
void bench_control_init(void);

void bench_compute_stats(const uint32_t *frame_us, uint32_t count, double duration_s, BenchRouteStats *out);
size_t bench_format_markdown(const BenchSnapshot *snap, char *buf, size_t n);
bool bench_save_csv(const BenchSnapshot *snap, char *out_path, size_t out_path_n);

bool benchmark_on(void);  // benchmark.txt is there (checked once)
// runtime/hle/input.c, once per presented frame: the route's controller (true while the benchmark drives it)
bool benchmark_input(uint64_t *buttons, int32_t *lx, int32_t *ly, int32_t *rx, int32_t *ry);
const char *benchmark_save_dir(void);  // runtime/services/fs.c: the copy of the saves the game uses; NULL: off
// runtime/frametime.c: each presented frame (its number, length, render thread and guest CPU; the hitch cause or
// NULL), and each frame's GPU time once known
void benchmark_frame(uint64_t frame, uint64_t dt_ns, uint64_t render_ns, uint64_t guest_ns, const char *hitch);
void benchmark_gpu(uint64_t frame, uint64_t ns);
#ifdef __PROSPERO__
int benchmark_gpu_load(void);  // requested GPU load in ms during the first 20 measured seconds, otherwise zero
#endif
// vulkan/device.c: each present (any thread; generated: the first of frame generation's pair, the generated frame or
// the game's shown early on a cut), and the frame generator's GPU time for each generated frame (MihawkGen)
void benchmark_present(bool generated);
void benchmark_fg_gpu(uint64_t ns);
// vulkan/device.c, each presented frame: request pairs during the loaded 720p route (PS5) and fast motion;
// *count pairs, one every *every game frames.
bool benchmark_fg_capture(int *count, int *every);
// vulkan/device.c, each game frame's present: the render thread's CPU time in it and, of that, in frame generation's
// recording (vk_fg_generate); fg: the frame was presented with a generated one
void benchmark_render_cpu(uint64_t present_ns, uint64_t fg_ns, bool fg);
// The route's part now: -1 not measuring, 1 the camera turning (route seconds 5-51), 0 still (vulkan/rprof.c)
int benchmark_segment(void);
// Elapsed measured-route seconds, or -1 outside the route.
double benchmark_route_seconds(void);
int benchmark_route_frame(void);  // measured real frames so far, or -1 outside the route
// lines of its own the summary gets (vulkan/rprof.c: the render-thread profile), written into out when it is made
void benchmark_extra(void (*lines)(char *out, size_t n));


#ifdef __cplusplus
}
#endif
