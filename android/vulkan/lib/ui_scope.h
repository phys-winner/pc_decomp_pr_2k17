#pragma once
#include "../ui_scale.h"
#include <dlfcn.h>
#include <atomic>
namespace rdvk {
/* Published once per frame; disabled commands never consult guest TLS. */
inline std::atomic<bool> ui_enabled{false};
inline PreyUiScope ui_scope_get() {
    static auto get = reinterpret_cast<PreyUiScope (*)()>(dlsym(RTLD_DEFAULT,"prey_ui_scope_get"));
    return get ? get() : PreyUiScope{};
}
inline PreyUiScope ui_scope_set(PreyUiScope scope) {
    static auto set = reinterpret_cast<PreyUiScope (*)(PreyUiScope)>(dlsym(RTLD_DEFAULT,"prey_ui_scope_set"));
    return set ? set(scope) : PreyUiScope{};
}
struct UiReplayScope {
    PreyUiScope saved;
    explicit UiReplayScope(PreyUiScope value) : saved(ui_scope_set(value)) {}
    ~UiReplayScope() { ui_scope_set(saved); }
};
inline int ui_percent() {
    static auto get = reinterpret_cast<int (*)()>(dlsym(RTLD_DEFAULT,"prey_ui_percent"));
    return get ? get() : 0;
}
inline int ui_hook_state() {
    static auto get = reinterpret_cast<int (*)()>(dlsym(RTLD_DEFAULT,"prey_ui_hook_state"));
    return get ? get() : 0;
}
inline bool ui_native_size(int& w, int& h) {
    static auto get = reinterpret_cast<int (*)(int*,int*)>(dlsym(RTLD_DEFAULT,"prey_screen_size"));
    return get && get(&w,&h);
}
}
