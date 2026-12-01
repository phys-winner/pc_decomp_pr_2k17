#include "port_logic.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

static void expect(int condition, const char *name) {
    if (!condition) {
        fprintf(stderr, "FAIL %s\n", name);
        ++failures;
    } else {
        printf("ok %s\n", name);
    }
}

static void test_saves(void) {
    char level[128];
    const char *lobby =
        "<Metadata version=\"17\" level=\"campaign/research/lobby\" "
        "sp_levelname=\"campaign/research/lobby\"/>";
    const char *labs =
        "<Metadata version=\"17\" level=\"campaign/research/simulationlabs\" "
        "location=\"@ui_simulationlabs\"/>";
    const char *moon =
        "<Metadata version=\"17\" level=\"campaign/whiplash/crater\" "
        "visitedLevel=\"satellite;crater;\"/>";
    const char *named =
        "<Metadata version=\"17\" level=\"campaign/mooncrash/surface\"/>";
    const char *missing = "<Metadata version=\"17\" location=\"lobby\"/>";
    const char *decoy =
        "<Metadata version=\"17\" screenshot=\"level=nope\" level=\"campaign/research/prototype\"/>";

    expect(prey_save_meta_level(lobby, strlen(lobby), level, sizeof level) == 1, "lobby accepted");
    expect(strcmp(level, "campaign/research/lobby") == 0, "lobby id");
    expect(prey_save_meta_level(labs, strlen(labs), level, sizeof level) == 1, "labs accepted");
    expect(strcmp(level, "campaign/research/simulationlabs") == 0, "labs id");
    expect(prey_save_meta_level(moon, strlen(moon), level, sizeof level) == 0, "whiplash rejected");
    expect(level[0] == 0, "whiplash clears output");
    expect(prey_save_meta_level(named, strlen(named), level, sizeof level) == 0, "mooncrash rejected");
    expect(prey_save_meta_level(missing, strlen(missing), level, sizeof level) == 0, "missing level rejected");
    expect(prey_save_meta_level(decoy, strlen(decoy), level, sizeof level) == 1, "attribute not a substring decoy");
    expect(strcmp(level, "campaign/research/prototype") == 0, "prototype id");
    expect(prey_save_meta_level(lobby, 8, level, sizeof level) == 0, "truncated document rejected");
}

static void test_peak(void) {
    int16_t pcm[3] = {0, 16384, -16384};
    float tone[2] = {0.25f, -0.5f};
    float bad[1] = {NAN};
    uint8_t quiet[4] = {128, 128, 128, 128};
    float pcm_peak = prey_pcm_peak(pcm, sizeof pcm, 1, 16, 1);
    float float_peak = prey_pcm_peak(tone, sizeof tone, 3, 32, 1);
    float nan_peak = prey_pcm_peak(bad, sizeof bad, 3, 32, 1);
    expect(pcm_peak > 0.49f && pcm_peak < 0.51f, "pcm16 peak");
    expect(float_peak > 0.49f && float_peak < 0.51f, "float peak");
    expect(!isfinite(nan_peak), "non-finite sample");
    expect(prey_pcm_peak(pcm, 0, 1, 16, 1) == 0.f, "empty buffer");
    expect(prey_pcm_peak(quiet, sizeof quiet, 1, 8, 1) == 0.f, "silent pcm8");
    expect(prey_pcm_peak(tone, sizeof tone, 1, 32, 1) == 0.f, "unsupported layout");
}

static void test_audio(void) {
    prey_audio_metrics silent = {1, 1, 0.f, 0, 0};
    prey_audio_metrics opened = {0, 1, 0.2f, 0, 0};
    prey_audio_metrics nan_peak = {1, 1, NAN, 1, 4};
    prey_audio_metrics infinite = {1, 0, INFINITY, 1, 4};
    prey_audio_metrics tone = {1, 1, 0.05f, 0, 0};
    prey_audio_metrics source = {1, 1, 0.f, 1, 3};
    prey_audio_metrics idle_source = {1, 1, 0.f, 1, 0};
    expect(!prey_audio_is_playing(&silent), "silent rejected");
    expect(!prey_audio_is_playing(&opened), "device open is not playback");
    expect(!prey_audio_is_playing(&nan_peak), "non-finite peak rejected");
    expect(!prey_audio_is_playing(&infinite), "non-finite flag rejected");
    expect(prey_audio_is_playing(&tone), "nonzero peak accepted");
    expect(prey_audio_is_playing(&source), "playing source that consumes buffers");
    expect(!prey_audio_is_playing(&idle_source), "playing source with no buffers rejected");
    expect(!prey_audio_is_playing(NULL), "null audio rejected");
}

static void fill_steady(int64_t *ts, int frames, int64_t step_ns) {
    int i;
    ts[0] = 1000000000;
    for (i = 1; i < frames; ++i) ts[i] = ts[0] + (int64_t)i * step_ns;
}

static void test_present(void) {
    int64_t ts[400];
    prey_present_stats stats;
    const int64_t frame_30 = 33333333; /* 30.0000003 fps */
    const int64_t frame_25 = 40000000;
    fill_steady(ts, 300, frame_30);
    expect(prey_present_reduce(ts, 300, &stats) == 1, "30 fps series reduces");
    expect(stats.median_fps >= 30.0 && stats.median_fps < 30.01, "median is 30");
    expect(stats.max_gap_ms < 500.0, "steady gap is short");
    expect(prey_present_accepts(&stats), "30 fps accepted");

    fill_steady(ts, 300, frame_25);
    expect(prey_present_reduce(ts, 300, &stats) == 1, "25 fps series reduces");
    expect(stats.median_fps < 30.0, "median under 30");
    expect(!prey_present_accepts(&stats), "under 30 rejected");

    fill_steady(ts, 300, frame_30);
    ts[150] = ts[149] + 500000000; /* 500 ms */
    /* later frames were computed from the original grid; rebuild the tail so the series stays ordered */
    {
        int i;
        for (i = 151; i < 300; ++i) ts[i] = ts[150] + (int64_t)(i - 150) * frame_30;
    }
    expect(prey_present_reduce(ts, 300, &stats) == 1, "gap series reduces");
    expect(stats.max_gap_ms >= 500.0, "500 ms gap recorded");
    expect(!prey_present_accepts(&stats), "500 ms gap rejected");

    fill_steady(ts, 20, frame_30);
    ts[10] = ts[9] + 499000000; /* 499 ms */
    {
        int i;
        for (i = 11; i < 20; ++i) ts[i] = ts[10] + (int64_t)(i - 10) * frame_30;
    }
    expect(prey_present_reduce(ts, 20, &stats) == 1, "499 ms series reduces");
    expect(prey_present_accepts(&stats), "499 ms gap still accepted");

    ts[1] = ts[0];
    expect(prey_present_reduce(ts, 20, &stats) == 0, "non-increasing timestamps rejected");
    expect(!prey_present_accepts(NULL), "null present stats rejected");
}

static void test_shaders(void) {
    prey_shader_comparison good = {1, 1, 1, 0, NULL};
    prey_shader_comparison blank = {0, 1, 1, 0, NULL};
    prey_shader_comparison no_hud = {1, 1, 0, 0, NULL};
    prey_shader_comparison broken = {1, 1, 1, 1, "tessellation cracks across the station hull"};
    prey_shader_comparison named = {1, 1, 1, 0, "flat lighting washes out the lobby"};
    expect(prey_shader_variant_accept(&good), "faithful mobile variant accepted");
    expect(!prey_shader_variant_accept(&blank), "missing world rejected");
    expect(!prey_shader_variant_accept(&no_hud), "missing hud rejected");
    expect(!prey_shader_variant_accept(&broken), "severe defect rejected");
    expect(!prey_shader_variant_accept(&named), "named defect rejected");
    expect(!prey_shader_variant_accept(NULL), "null comparison rejected");
}

int main(void) {
    test_saves();
    test_peak();
    test_audio();
    test_present();
    test_shaders();
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("all port-logic checks passed\n");
    return 0;
}
