/* Renderer diagnostics for the shared native log. Only the render thread polls
 * settings and level state; loader/queue threads may report individual events. */
#include "rdvk.h"
#include "context.h"
#include "geometry.h"
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <sys/stat.h>

namespace rdvk {
namespace {
using U64 = unsigned long long;
constexpr const char* kinds[] = {"index_range","position","copy_busy","update_busy","stream_wrap","pipeline","pipeline_fallback","shader","texel_ssbo","src1","dummy","vk_result","fence_timeout","device_lost"};
static_assert(sizeof(kinds)/sizeof(*kinds) == size_t(Diag::Count));
std::array<std::atomic<U64>,size_t(Diag::Count)> counts{};
std::atomic<uint64_t> last_vs{}, last_ps{}, last_pass{};
std::atomic<const char*> last_pass_name{"none"};
std::atomic<const char*> last_kind{"none"};
std::string hardware_block, settings;
std::string level = "startup";
std::array<U64,size_t(Diag::Count)> baseline{};
uint64_t initial_draws, initial_skips, initial_reduced;

void write_example(Diag kind, U64 n, const char* format, va_list args) {
    char detail[640];
    vsnprintf(detail, sizeof detail, format, args);
    log("RDVK_DIAG %s n=%llu %s", kinds[size_t(kind)], n, detail);
}
}

void diag_example(Diag kind, uint64_t n, const char* format, ...) {
    va_list args;
    va_start(args, format);
    write_example(kind, n, format, args);
    va_end(args);
}

void diag(Diag kind, const char* format, ...) {
    auto n = counts[size_t(kind)].fetch_add(1, std::memory_order_relaxed) + 1;
    if (n > 3) return;
    va_list args;
    va_start(args, format);
    write_example(kind, n, format, args);
    va_end(args);
}

void diag_pass(const char* name) { last_pass_name.store(name, std::memory_order_relaxed); }

void diag_draw(uint64_t vs, uint64_t ps, uint64_t pass, const char* kind) {
    last_vs.store(vs, std::memory_order_relaxed);
    last_ps.store(ps, std::memory_order_relaxed);
    last_pass.store(pass, std::memory_order_relaxed);
    last_kind.store(kind, std::memory_order_relaxed);
}

void diag_failure(Diag kind, const char* what, int result) {
    diag(kind, "op=%s result=%d marker_completed=%llu fence_proven=%llu last_draw=%s vs=VertexShader_%016llx ps=PixelShader_%016llx pass=%llu pass_name=%s",
        what, result, U64(gpu.completed()), U64(gpu.proven()), last_kind.load(), U64(last_vs.load()), U64(last_ps.load()), U64(last_pass.load()), last_pass_name.load());
}

void diag_level(bool periodic) {
    char name[256] = {};
    host->level_name(name, sizeof name);
    std::string next = name[0] ? name : "startup";
    if (!periodic && next == level) return;
    uint64_t skips, reduced;
    geometry::draw_totals(skips, reduced);
    std::string totals;
    for (size_t i = 0; i < counts.size(); ++i) {
        auto n = i == size_t(Diag::Dummy) ? g_ctx.diag_dummy_binds : counts[i].load(std::memory_order_relaxed);
        totals += " " + std::string(kinds[i]) + "=" + std::to_string(n - baseline[i]);
        if (next != level) baseline[i] = n;
    }
    log("RDVK_DIAG level name=%s event=%s draws=%llu mesh_skip=%llu reduced_ib=%llu%s", level.c_str(),
        next != level ? "end" : "periodic", U64(g_ctx.draws-initial_draws), U64(skips-initial_skips), U64(reduced-initial_reduced), totals.c_str());
    if (next != level) {
        level = next; initial_draws = g_ctx.draws; initial_skips = skips; initial_reduced = reduced;
    }
}

void diag_snapshot(const std::string& hardware) {
    hardware_block = hardware;
    diag_poll();
}

void diag_poll() {
    static const std::string dir = diagnostics_dir();
    static const std::array<std::string,3> paths = {dir + "/prey-port.properties", dir + "/launcher/choices.properties",
        std::string(host->files_dir) + (property("debug.prey.qa_profile") == "1" ? "/profile-qa" : "/profile") + "/Saved Games/Arkane Studios/Prey/game.cfg"};
    static std::array<timespec,3> stamps{};
    static std::string previous_live;
    char live[1024]{};
    host->graphics_snapshot(live,sizeof live);
    bool changed = settings.empty() || previous_live != live;
    previous_live = live;
    for (size_t i = 0; i < paths.size(); ++i) {
        struct stat st{};
        stat(paths[i].c_str(), &st);
        changed |= stamps[i].tv_sec != st.st_mtim.tv_sec || stamps[i].tv_nsec != st.st_mtim.tv_nsec;
        stamps[i] = st.st_mtim;
    }
    if (!changed) return;
    auto env = [](const char* key) { const char* value=getenv(key); return value ? value : "default"; };
    std::string options="options";
    for (const char* key : {"PORT_OPTION_GAME_LANGUAGE", "PORT_OPTION_RENDER_SCALE", "PORT_OPTION_UPSCALER", "PORT_OPTION_FPS_LIMIT", "PORT_OPTION_ADPF", "PORT_OPTION_MODEL_DETAIL", "PORT_OPTION_POTATO_GRAPHICS", "PORT_OPTION_FPS_COUNTER", "PORT_OPTION_PREORDER", "PORT_RESOLUTION_HEIGHT"}) options += " " + std::string(key) + "=" + env(key);
    std::string rows = options + "\n";
    if (*live) rows += std::string(live)+"\n";
    constexpr const char* labels[] = {"panel","launcher","graphics"};
    for (size_t i = 0; i < paths.size(); ++i) {
        std::ifstream file(paths[i]);
        std::string line, row = labels[i];
        while (std::getline(file,line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0]=='#' || line[0]=='-' || line.find('=') == std::string::npos) continue;
            if (i == 1 && line.rfind("option.",0) != 0 && line.rfind("renderer",0) != 0 && line.find("model_detail")==std::string::npos && line.find("render_scale")==std::string::npos) continue;
            if (row.size()+line.size()>750) { rows += row+"\n"; row=labels[i]; }
            row += " " + line.substr(0,700);
        }
        rows += row+"\n";
    }
    if (settings == rows) return;
    log("RDVK_DIAG snapshot reason=%s", settings.empty() ? "startup" : "settings_change");
    settings = rows;
    auto emit = [](const std::string& block) {
        for (size_t pos=0; pos<block.size();) {
            size_t end=block.find('\n',pos);
            log("RDVK_DIAG %s",block.substr(pos,end-pos).c_str());
            if (end==std::string::npos) break;
            pos=end+1;
        }
    };
    emit(hardware_block);
    emit(settings);
}

} // namespace rdvk
