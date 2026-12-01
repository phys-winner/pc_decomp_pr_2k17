/* Host side, compiled into libprey_app.so. The NDK glue enters here before
 * android_main starts the game thread. RDVK loads later through dlopen. */
#include <android_native_app_glue.h>
#include <stdatomic.h>

static _Atomic(AAssetManager*) manager;

__attribute__((visibility("default")))
AAssetManager* prey_shader_asset_manager(void) {
    return atomic_load(&manager);
}

void prey_shader_app_main(struct android_app* app) {
    atomic_store(&manager, app->activity->assetManager);
    android_main(app);
    atomic_store(&manager, NULL);
}
