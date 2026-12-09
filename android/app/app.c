#include "../host/prey_port_settings.h"
/* NativeActivity host. The glue thread only pumps the looper.
 * Win32 consumes touch through poll_event. Volume keys are not handled. */
#define _GNU_SOURCE
#include "host_api.h"
#include "touch_context.h"
#include "../host/prey_boot.h"
#include "../host/prey_playtest.h"

#include <dlfcn.h>
#include <android/asset_manager.h>
#include <android/log.h>
#include <android/native_activity.h>
#include <android_native_app_glue.h>
#include <android/input.h>
#include <android/keycodes.h>
#include <errno.h>
#include <fcntl.h>
#include <jni.h>
#include <android/native_window.h>
#include <sys/system_properties.h>

static void set_display_height(int height);
static int render_scaled(int value);   /* render scale, defined before set_window() */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../vulkan/a8xx_compat.h"

#define EVENTS 256
static char a8xx_saved_tu[512];
static char a8xx_saved_source[16];
static int a8xx_saved_a8xx, a8xx_saved_forced, a8xx_saved_turnip, a8xx_saved_flags[5], a8xx_saved_ready;

typedef struct {
    struct android_app *app;
    pthread_mutex_t mutex;
    pthread_cond_t changed;
    ANativeWindow *window;
    uint64_t generation;
    uint64_t wake_sequence;
    uint64_t consumed_wake_sequence;
    FrostpunkAndroidEvent events[EVENTS];
    int head;
    int count;
    int stopping;
    int resumed;
    int worker_started;
    pthread_t worker;
    char game[512];
    char profile[512];
    char private_path[512];
    FrostpunkAndroidHost api;
} app_context;

static void log_text(const char *text) {
    if (text) fprintf(stderr, "%s\n", text);
}

static int mkdir_one(const char *path) {
    if (!mkdir(path, 0700) || errno == EEXIST) return 1;
    return 0;
}

static ANativeWindow *acquire_window(void *opaque, uint64_t *generation) {
    app_context *c = opaque;
    pthread_mutex_lock(&c->mutex);
    ANativeWindow *w = c->window;
    if (w) ANativeWindow_acquire(w);
    if (generation) *generation = c->generation;
    pthread_mutex_unlock(&c->mutex);
    return w;
}

static void release_window(ANativeWindow *window) {
    if (window) ANativeWindow_release(window);
}

static int stopping(void *opaque) {
    app_context *c = opaque;
    pthread_mutex_lock(&c->mutex);
    int value = c->stopping;
    pthread_mutex_unlock(&c->mutex);
    return value;
}

static int wait_locked(app_context *c, int timeout) {
    if (c->count || c->stopping || c->wake_sequence != c->consumed_wake_sequence) return 0;
    if (!timeout) return ETIMEDOUT;
    if (timeout < 0) return pthread_cond_wait(&c->changed, &c->mutex);
    struct timespec end;
    clock_gettime(CLOCK_MONOTONIC, &end);
    end.tv_sec += timeout / 1000;
    end.tv_nsec += (long)(timeout % 1000) * 1000000L;
    if (end.tv_nsec >= 1000000000L) { ++end.tv_sec; end.tv_nsec -= 1000000000L; }
    return pthread_cond_timedwait(&c->changed, &c->mutex, &end);
}

static int wait_event(void *opaque, int timeout) {
    app_context *c = opaque;
    pthread_mutex_lock(&c->mutex);
    int status = wait_locked(c, timeout);
    int result = c->stopping ? -1 : c->count ? 1 : status == ETIMEDOUT ? 0 : 1;
    c->consumed_wake_sequence = c->wake_sequence;
    pthread_mutex_unlock(&c->mutex);
    return result;
}

static int poll_event(void *opaque, FrostpunkAndroidEvent *event, int timeout) {
    app_context *c = opaque;
    pthread_mutex_lock(&c->mutex);
    wait_locked(c, timeout);
    int result = c->stopping ? -1 : 0;
    if (c->count) {
        *event = c->events[c->head];
        c->head = (c->head + 1) % EVENTS;
        --c->count;
        result = 1;
    }
    c->consumed_wake_sequence = c->wake_sequence;
    pthread_mutex_unlock(&c->mutex);
    return result;
}

static void wake(void *opaque) {
    app_context *c = opaque;
    pthread_mutex_lock(&c->mutex);
    ++c->wake_sequence;
    pthread_cond_broadcast(&c->changed);
    pthread_mutex_unlock(&c->mutex);
}

static uint64_t event_sequence(void *opaque) {
    app_context *c = opaque;
    pthread_mutex_lock(&c->mutex);
    uint64_t result = c->wake_sequence;
    pthread_mutex_unlock(&c->mutex);
    return result;
}

static void set_status(void *opaque, const char *text) {
    (void)opaque;
    if (text && text[0] && text[0] != '\1') fprintf(stderr, "PREY_STATUS %s\n", text);
}

static jclass pointer_class;
static jmethodID pointer_show;
static jmethodID pointer_fill;

static struct android_app *first_frame_app;
static int call_activity(const char *callback, const jint *argument) {
    struct android_app *app = first_frame_app;
    JNIEnv *env = NULL;
    int attached = 0;
    if (!app || !app->activity || !app->activity->vm || !app->activity->clazz) return 0;
    JavaVM *vm = app->activity->vm;
    jint state = (*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6);
    if (state == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return 0;
        attached = 1;
    } else if (state != JNI_OK || !env) {
        return 0;
    }
    jclass cls = (*env)->GetObjectClass(env, app->activity->clazz);
    int result = 0;
    jmethodID method = cls ? (*env)->GetMethodID(env, cls, callback, argument ? "(I)I" : "()V") : NULL;
    if (method && !(*env)->ExceptionCheck(env)) {
        if (argument) result = (*env)->CallIntMethod(env, app->activity->clazz, method, *argument);
        else (*env)->CallVoidMethod(env, app->activity->clazz, method);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    if (!argument) fprintf(stderr, "PREY_ACTIVITY_NOTIFY %s method=%d\n", callback, method ? 1 : 0);
    if (attached) (*vm)->DetachCurrentThread(vm);
    return result;
}

static void notify_activity(const char *callback) {
    call_activity(callback, NULL);
}

/* The Win64 exit imports terminate immediately after this callback. Complete
 * the task-removal binder call before returning to them. */
void frostpunk_android_exiting(uint32_t code) {
    jint argument = (jint)code;
    fflush(NULL);
    call_activity("onGameExit", &argument);
}

int prey_android_display_option(int operation) {
    jint argument = operation;
    return call_activity("retailDisplayOption", &argument);
}

static pthread_mutex_t pad_mu;   /* defined with the gamepad state below */
static int pad_armed;

/* Once per process: Launch.firstFrame signals that the renderer presented an image. */
void prey_android_first_frame(void) {
    static int done;
    if (done || !first_frame_app) return;
    done = 1;
    pthread_mutex_lock(&pad_mu);
    pad_armed = 1;
    pthread_mutex_unlock(&pad_mu);
    prey_port_first_frame();
    notify_activity("onFirstFrame");
}

void prey_android_mooncrash_unavailable(void) {
    notify_activity("onMooncrashUnavailable");
}

/* The selected renderer failed (the launcher's renderer failure policy): GameActivity.onRendererFailed
 * calls Launch.rendererFailed, which records it, opens the launcher (it offers the next renderer) and
 * ends the process.  The caller has written the native record already (renderer_failure.h) and ends the
 * process itself when this returns (no activity yet, or no JNI). */
void prey_android_renderer_failed(const char *reason, int device_lost) {
    struct android_app *app = first_frame_app;
    JNIEnv *env = NULL;
    if (!app || !app->activity || !app->activity->vm || !app->activity->clazz) return;
    JavaVM *vm = app->activity->vm;
    jint state = (*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6);
    if (state == JNI_EDETACHED && (*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return;
    if (!env) return;
    jclass cls = (*env)->GetObjectClass(env, app->activity->clazz);
    jmethodID method = cls ? (*env)->GetMethodID(env, cls, "onRendererFailed", "(Ljava/lang/String;Z)V") : NULL;
    jstring text = (*env)->NewStringUTF(env, reason ? reason : "");
    fprintf(stderr, "PREY_RENDERER_FAILED lost=%d method=%d reason=%s\n", device_lost, method ? 1 : 0, reason ? reason : "");
    fflush(stderr);
    if (method && text && !(*env)->ExceptionCheck(env))
        (*env)->CallVoidMethod(env, app->activity->clazz, method, text, (jboolean)(device_lost ? JNI_TRUE : JNI_FALSE));
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
}

/* bootstrap.c refuses the Qualcomm system driver (PreyLauncherHooks shows why); Turnip and PanVK are their own modes. */
/* Intervals between presented frames for GameActivity's FPS counter (FpsOverlay, from the UT3 port):
 * the newest FRAME_TIMES of them in microseconds. prey_platform.c's prey_present_ok calls this on every
 * accepted present (one presenting thread); the UI thread copies them without a lock. */
#define FRAME_TIMES 304u
static uint32_t frame_times_us[FRAME_TIMES];
static uint64_t frame_intervals, last_present_ns;

JNIEXPORT jlong JNICALL Java_com_prey_staticrecomp_TouchControls_presentedFrames(JNIEnv *env, jclass cls) {
    return (jlong)__atomic_load_n(&frame_intervals, __ATOMIC_ACQUIRE);
}

void prey_android_note_present(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t now = (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
    uint64_t last = __atomic_exchange_n(&last_present_ns, now, __ATOMIC_RELAXED);
    if (!last || now < last) return;
    uint64_t us = (now - last) / 1000u, n = __atomic_load_n(&frame_intervals, __ATOMIC_RELAXED);
    __atomic_store_n(&frame_times_us[n % FRAME_TIMES], us > UINT32_MAX ? UINT32_MAX : (uint32_t)us, __ATOMIC_RELAXED);
    __atomic_store_n(&frame_intervals, n + 1, __ATOMIC_RELEASE);
}

/* The game's cursor display count (win64_window.c ShowCursor): >= 0 while a menu, the inventory,
 * the map or a dialog shows its pointer, < 0 in play. GameActivity polls it to show the touch
 * controls only in play. INT32_MIN until the game first calls ShowCursor. */
static int32_t ui_cursor_count = INT32_MIN;
static uint32_t ui_cursor_changes;
/* Bits 0..1 identify the centre prompt, bit 2 a tutorial, bit 3 the zero-g HUD. */
static uint64_t ui_context_sample;
static int ui_modal, ui_play_seen;

static uint64_t touch_millis(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}
void prey_touch_context(int flags) {
    __atomic_store_n(&ui_context_sample, prey_touch_context_pack(touch_millis(), flags), __ATOMIC_RELEASE);
}
/* A menu fscommand marks a modal only while the game shows its pointer. In play (cursor hidden) HUD,
 * tutorial and keypad movies send the same commands; latching then hid the whole touch overlay until the
 * next cursor edge and every tap became a left click (fire). The ending/shared-modal choice overlay has
 * its own state (nativeChoiceState) and does not need this latch in play. */
void prey_touch_modal(void) {
    if (__atomic_load_n(&ui_cursor_count, __ATOMIC_ACQUIRE) < 0) {
        static uint32_t ignored;
        if (__atomic_add_fetch(&ignored, 1, __ATOMIC_RELAXED) <= 20)
            fprintf(stderr, "PREY_TOUCH_MODAL ignored in play\n");
        return;
    }
    __atomic_store_n(&ui_modal, 1, __ATOMIC_RELEASE);
}
void prey_touch_choice_closed(void) {
    if (__atomic_load_n(&ui_cursor_count, __ATOMIC_ACQUIRE) < 0)
        __atomic_store_n(&ui_modal, 0, __ATOMIC_RELEASE);
}
int prey_touch_is_modal(void) { return __atomic_load_n(&ui_modal, __ATOMIC_ACQUIRE); }
static int touch_context(void) {
    uint64_t sample = __atomic_load_n(&ui_context_sample, __ATOMIC_ACQUIRE);
    return touch_millis() - prey_touch_context_millis(sample) <= 650 ? prey_touch_context_flags(sample) : 0;
}
JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeTouchContext(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    return touch_context();
}
void prey_ui_cursor_count(int32_t count) {
    int32_t old = __atomic_exchange_n(&ui_cursor_count, count, __ATOMIC_RELEASE);
    if ((old >= 0) != (count >= 0) || old == INT32_MIN) {
        if (count < 0) __atomic_store_n(&ui_modal, 0, __ATOMIC_RELEASE);
        uint32_t n = __atomic_add_fetch(&ui_cursor_changes, 1, __ATOMIC_RELAXED);
        if (n <= 400) fprintf(stderr, "PREY_UI_MODE gameplay=%d count=%d n=%u\n", count < 0, (int)count, n);
    }
}

/* The renderer's draws per presented frame (rdvk frame_draws). The title, the loading screens,
 * the post-load prompt and the movies draw a handful of quads with a hidden cursor too; the world
 * draws hundreds. A world frame within the last WORLD_HOLD frames counts. */
#define WORLD_DRAWS 120u
#define WORLD_HOLD 45u
static uint32_t ui_world_hold, ui_draws_logged;
void prey_ui_frame_draws(uint32_t draws) {
    uint32_t hold = __atomic_load_n(&ui_world_hold, __ATOMIC_RELAXED);
    uint32_t next = draws >= WORLD_DRAWS ? WORLD_HOLD : hold ? hold - 1 : 0;
    __atomic_store_n(&ui_world_hold, next, __ATOMIC_RELAXED);
    if (draws >= WORLD_DRAWS) {
        prey_port_world_frame();
        prey_pt_world_frame();
    }
    if ((hold != 0) != (next != 0) || ++ui_draws_logged % 600 == 0)
        fprintf(stderr, "PREY_UI_DRAWS draws=%u world=%d\n", draws, next != 0);
}

/* 1 play, 0 menu (pointer shown, or no world drawn), -1 unknown yet. */
unsigned prey_any_key_prompts(void) __attribute__((weak)); /* full Win64 host */
int prey_info_popups(void) __attribute__((weak));
int prey_world_drawing(void) {
    return __atomic_load_n(&ui_world_hold, __ATOMIC_RELAXED) != 0;
}

int prey_ui_mode(void) {
    if (prey_info_popups && prey_info_popups()) return 0;
    /* The world may already be drawing behind the prompt. Route its touches to the HWND. */
    if (prey_any_key_prompts && prey_any_key_prompts()) return 0;
    int32_t count = __atomic_load_n(&ui_cursor_count, __ATOMIC_ACQUIRE);
    if (count == INT32_MIN) return -1;
    int world = __atomic_load_n(&ui_world_hold, __ATOMIC_RELAXED) != 0;
    if (!world || count < 0) __atomic_store_n(&ui_play_seen, world, __ATOMIC_RELAXED);
    int context = touch_context();
    return world && !(context & 16) && (count < 0 || (__atomic_load_n(&ui_play_seen, __ATOMIC_RELAXED) &&
           !__atomic_load_n(&ui_modal, __ATOMIC_ACQUIRE) && (context & 4)));
}

JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeUiMode(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    return prey_info_popups && prey_info_popups() ? 2 : prey_ui_mode();
}

/* android/host/prey_aaudio_sink.c: pauses only the AAudio stream; Wwise keeps a virtual clock. */
void prey_aasink_pause(int paused);

JNIEXPORT void JNICALL Java_com_prey_staticrecomp_GameActivity_nativeAudioPaused(JNIEnv *env, jclass cls, jboolean paused) {
    (void)env;
    (void)cls;
    prey_aasink_pause(paused ? 1 : 0);
}

JNIEXPORT jlong JNICALL Java_com_prey_staticrecomp_GameActivity_nativeFrameTimes(JNIEnv *env, jclass cls, jintArray out) {
    (void)cls;
    uint64_t n = __atomic_load_n(&frame_intervals, __ATOMIC_ACQUIRE);
    jsize length = out ? (*env)->GetArrayLength(env, out) : 0;
    if (length > (jsize)FRAME_TIMES) length = (jsize)FRAME_TIMES;
    jint values[FRAME_TIMES];
    for (jsize i = 0; i < length; ++i) {
        /* Oldest first; the slots before the first frames stay 0, as DXVK's graph starts. */
        uint64_t back = (uint64_t)(length - i);
        uint32_t us = back <= n ? __atomic_load_n(&frame_times_us[(n - back) % FRAME_TIMES], __ATOMIC_RELAXED) : 0;
        values[i] = us > INT32_MAX ? INT32_MAX : (jint)us;
    }
    if (length) (*env)->SetIntArrayRegion(env, out, 0, length, values);
    return (jlong)n;
}

static void cache_pointer_class(app_context *c) {
    JNIEnv *env = NULL;
    JavaVM *vm = c->app->activity->vm;
    jobject activity = c->app->activity->clazz;
    jclass activity_class = NULL;
    jobject loader = NULL;
    jclass loader_class = NULL;
    jstring name = NULL;
    jclass local = NULL;
    int attached = 0;
    const char *stage = "context";
    /* NDK 27 starts android_main on a detached glue thread. FindClass there
     * also misses classes.dex, so load through the Activity class loader. */
    if (!vm || !activity) goto finish;
    {
        jint state = (*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6);
        if (state == JNI_EDETACHED) {
            stage = "attach";
            if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) { env = NULL; goto finish; }
            attached = 1;
        } else if (state != JNI_OK || !env) {
            fprintf(stderr, "ANDROID_POINTER_CLASS_MISS stage=get_env status=%d\n", (int)state);
            return;
        }
    }
    stage = "activity_class";
    activity_class = (*env)->GetObjectClass(env, activity);
    if (!activity_class || (*env)->ExceptionCheck(env)) goto finish;
    stage = "loader";
    {
        jmethodID get_loader = (*env)->GetMethodID(env, activity_class, "getClassLoader", "()Ljava/lang/ClassLoader;");
        if (!get_loader || (*env)->ExceptionCheck(env)) goto finish;
        loader = (*env)->CallObjectMethod(env, activity, get_loader);
        if (!loader || (*env)->ExceptionCheck(env)) goto finish;
        loader_class = (*env)->GetObjectClass(env, loader);
        if (!loader_class || (*env)->ExceptionCheck(env)) goto finish;
        jmethodID load_class = (*env)->GetMethodID(env, loader_class, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
        name = (*env)->NewStringUTF(env, "com.prey.staticrecomp.Pointer");
        if (!load_class || !name || (*env)->ExceptionCheck(env)) goto finish;
        local = (jclass)(*env)->CallObjectMethod(env, loader, load_class, name);
        if (!local || (*env)->ExceptionCheck(env)) goto finish;
    }
    stage = "method";
    pointer_class = (*env)->NewGlobalRef(env, local);
    pointer_show = (*env)->GetStaticMethodID(env, local, "show", "(Landroid/app/Activity;Z)Z");
    pointer_fill = (*env)->GetStaticMethodID(env, local, "fillDisplay", "(Landroid/app/Activity;)[I");
    if ((*env)->ExceptionCheck(env) || !pointer_class || !pointer_show || !pointer_fill) {
        pointer_show = NULL;
        pointer_fill = NULL;
        goto finish;
    }
    stage = NULL;
    log_text("ANDROID_POINTER_CLASS_OK");
finish:
    if (env && (*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (stage) fprintf(stderr, "ANDROID_POINTER_CLASS_MISS stage=%s\n", stage);
    if (local) (*env)->DeleteLocalRef(env, local);
    if (name) (*env)->DeleteLocalRef(env, name);
    if (loader_class) (*env)->DeleteLocalRef(env, loader_class);
    if (loader) (*env)->DeleteLocalRef(env, loader);
    if (activity_class) (*env)->DeleteLocalRef(env, activity_class);
    if (attached) (*vm)->DetachCurrentThread(vm);
}

static void fill_display(app_context *c) {
    JNIEnv *env = NULL;
    JavaVM *vm = NULL;
    int attached = 0;
    if (!c || !c->app || !c->app->activity || !pointer_class || !pointer_fill) {
        fprintf(stderr, "PREY_DISPLAY_FILL skipped\n");
        return;
    }
    vm = c->app->activity->vm;
    {
        jint state = (*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6);
        if (state == JNI_EDETACHED) {
            if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return;
            attached = 1;
        } else if (state != JNI_OK || !env) return;
    }
    jintArray result = (*env)->CallStaticObjectMethod(env, pointer_class, pointer_fill, c->app->activity->clazz);
    if ((*env)->ExceptionCheck(env) || !result) {
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        fprintf(stderr, "PREY_DISPLAY_FILL call_failed\n");
    } else {
        jint values[2] = {0, 0};
        jsize count = (*env)->GetArrayLength(env, result);
        if (count >= 2) (*env)->GetIntArrayRegion(env, result, 0, 2, values);
        (*env)->DeleteLocalRef(env, result);
        fprintf(stderr, "PREY_DISPLAY_FILL %dx%d\n", (int)values[0], (int)values[1]);
        set_display_height(values[0] < values[1] ? values[0] : values[1]);
        prey_note_display_target(render_scaled((int)values[0]), render_scaled((int)values[1]));
    }
    if (attached) (*vm)->DetachCurrentThread(vm);
}

static int set_pointer_visible(void *opaque, int visible) {
    app_context *c = opaque;
    JNIEnv *env = NULL;
    JavaVM *vm = NULL;
    int attached = 0;
    int accepted = 0;
    const char *stage = "context";
    static unsigned logged;
    if (!c || !c->app || !c->app->activity || !c->app->activity->vm || !c->app->activity->clazz) goto done;
    if (!pointer_class || !pointer_show) { stage = "class_miss"; goto done; }
    if (stopping(c)) { stage = "stopping"; goto done; }
    vm = c->app->activity->vm;
    {
        jint state = (*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6);
        if (state == JNI_EDETACHED) {
            stage = "attach";
            if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) { env = NULL; goto done; }
            attached = 1;
        } else if (state != JNI_OK || !env) {
            env = NULL;
            stage = "get_env";
            goto done;
        }
    }
    stage = "pending_exception";
    if ((*env)->ExceptionCheck(env)) goto done;
    stage = "show_call";
    {
        jboolean result = (*env)->CallStaticBooleanMethod(env, pointer_class, pointer_show,
            c->app->activity->clazz, visible ? JNI_TRUE : JNI_FALSE);
        if ((*env)->ExceptionCheck(env)) goto done;
        accepted = result == JNI_TRUE;
        stage = accepted ? "accepted" : "java_rejected";
    }
done:
    if (env && (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        accepted = 0;
        stage = "exception";
    }
    if (attached && vm && (*vm)->DetachCurrentThread(vm) != JNI_OK) {
        accepted = 0;
        stage = "detach";
    }
    if (logged < 8) {
        ++logged;
        fprintf(stderr, "ANDROID_POINTER_JNI_RESULT visible=%d accepted=%d stage=%s\n", visible != 0, accepted, stage);
    }
    return accepted;
}

static void *vulkan_provider(void *opaque) {
    (void)opaque;
    return NULL;
}

static void push(app_context *c, FrostpunkAndroidEvent event) {
    pthread_mutex_lock(&c->mutex);
    event.window_generation = c->generation;
    if (c->count == EVENTS) c->count = EVENTS - 1;
    c->events[(c->head + c->count) % EVENTS] = event;
    if (c->count < EVENTS) ++c->count;
    ++c->wake_sequence;
    pthread_cond_broadcast(&c->changed);
    pthread_mutex_unlock(&c->mutex);
}

/* UI submits input only; the game consumes it on the existing input path. */
static pthread_mutex_t controls_mu = PTHREAD_MUTEX_INITIALIZER;
static app_context *controls_context;

/* The weapon button holds Prey's "enter_focusmode" (the favourites / weapon wheel). Its default is
 * the middle mouse button, but players rebind it (actionmaps.xml: <action name="enter_focusmode">
 * <rebind device="keyboard" input="lalt" .../>). GameActivity sends mouse bit 4 for the button; it
 * becomes the player's binding, read from the profile at every press. */
/* Positive bindings are Android keycodes. Negative bindings describe mouse buttons
 * (-1/-2/-4) and wheel notches (-5 up, -6 down). Zero means use the default. */
static int binding_device_keycode(const char *profile, const char *action_name, int *rebound, int pad) {
    char path[768];
    *rebound = 0;
    snprintf(path, sizeof path, "%s/Saved Games/Arkane Studios/Prey/Profiles/default/actionmaps.xml", profile);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    static char text[1 << 18];
    size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = 0;
    char needle[96];
    snprintf(needle, sizeof needle, "name=\"%s\"", action_name);
    char *action = strstr(text, needle);
    if (!action) return 0;
    char *end = strstr(action, "</action>");
    char *rebind = strstr(action, pad ? "device=\"xboxpad\"" : "device=\"keyboard\"");
    char *mouse = pad ? NULL : strstr(action, "device=\"mouse\"");
    if (mouse && (!rebind || mouse < rebind)) rebind = mouse;
    char *input = rebind ? strstr(rebind, "input=\"") : NULL;
    if (!input || (end && input > end)) return 0;
    *rebound = 1;
    input += 7;
    char name[32];
    size_t len = 0;
    while (input[len] && input[len] != '"' && len + 1 < sizeof name) { name[len] = input[len]; ++len; }
    name[len] = 0;
    static const struct { const char *name; int keycode; } keys[] = {
        {"xi_x", AKEYCODE_BUTTON_X}, {"xi_y", AKEYCODE_BUTTON_Y},
        {"xi_a", AKEYCODE_BUTTON_A}, {"xi_b", AKEYCODE_BUTTON_B},
        {"mouse1", -1}, {"mouse2", -2}, {"mouse3", -4}, {"mwheel_up", -5}, {"mwheel_down", -6},
        {"escape", AKEYCODE_ESCAPE}, {"lalt", AKEYCODE_ALT_LEFT}, {"ralt", AKEYCODE_ALT_RIGHT}, {"lshift", AKEYCODE_SHIFT_LEFT},
        {"rshift", AKEYCODE_SHIFT_RIGHT}, {"lctrl", AKEYCODE_CTRL_LEFT}, {"rctrl", AKEYCODE_CTRL_RIGHT},
        {"space", AKEYCODE_SPACE}, {"tab", AKEYCODE_TAB}, {"capslock", AKEYCODE_CAPS_LOCK}, {"enter", AKEYCODE_ENTER},
        {"backspace", AKEYCODE_DEL}, {"tilde", AKEYCODE_GRAVE}, {"insert", AKEYCODE_INSERT}, {"delete", AKEYCODE_FORWARD_DEL},
        {"comma", AKEYCODE_COMMA}, {"period", AKEYCODE_PERIOD}, {"slash", AKEYCODE_SLASH},
        {"minus", AKEYCODE_MINUS}, {"equals", AKEYCODE_EQUALS}, {"lbracket", AKEYCODE_LEFT_BRACKET},
        {"rbracket", AKEYCODE_RIGHT_BRACKET}, {"backslash", AKEYCODE_BACKSLASH},
        {"semicolon", AKEYCODE_SEMICOLON}, {"apostrophe", AKEYCODE_APOSTROPHE},
        {"home", AKEYCODE_MOVE_HOME}, {"end", AKEYCODE_MOVE_END}, {"pgup", AKEYCODE_PAGE_UP}, {"pgdn", AKEYCODE_PAGE_DOWN},
        {"up", AKEYCODE_DPAD_UP}, {"down", AKEYCODE_DPAD_DOWN}, {"left", AKEYCODE_DPAD_LEFT}, {"right", AKEYCODE_DPAD_RIGHT},
    };
    for (size_t i = 0; i < sizeof keys / sizeof *keys; ++i) if (!strcmp(name, keys[i].name)) return keys[i].keycode;
    if (len == 1 && name[0] >= 'a' && name[0] <= 'z') return AKEYCODE_A + (name[0] - 'a');
    if (len == 1 && name[0] >= '0' && name[0] <= '9') return AKEYCODE_0 + (name[0] - '0');
    if (name[0] == 'f' && len <= 3 && atoi(name + 1) >= 1 && atoi(name + 1) <= 12) return AKEYCODE_F1 + atoi(name + 1) - 1;
    return 0;
}
static int binding_keycode(const char *profile, const char *action_name, int *rebound) {
    return binding_device_keycode(profile, action_name, rebound, 0);
}
JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeHackPadKey(JNIEnv *env, jclass cls, jstring action, jint fallback) {
    const char *name = (*env)->GetStringUTFChars(env, action, NULL);
    int result = fallback, rebound = 0;
    pthread_mutex_lock(&controls_mu);
    if (name && controls_context) {
        int key = binding_device_keycode(controls_context->profile, name, &rebound, 1);
        if (key) result = key;
    }
    pthread_mutex_unlock(&controls_mu);
    if (name) (*env)->ReleaseStringUTFChars(env, action, name);
    return result;
}
/* A stale controller glyph without a physical controller is rendered as its
 * action's keyboard binding. The live engine resolver itself stays untouched. */
unsigned prey_hack_keyboard_ascii(unsigned face) {
    static const int pads[] = {AKEYCODE_BUTTON_X,AKEYCODE_BUTTON_Y,AKEYCODE_BUTTON_A,AKEYCODE_BUTTON_B};
    static const int defaults[] = {AKEYCODE_Z,AKEYCODE_X,AKEYCODE_C,AKEYCODE_F};
    extern int prey_gamepad_state(uint8_t out[12]);
    uint8_t state[12];
    if (prey_gamepad_state(state)) return 0;
    unsigned result = 0;
    pthread_mutex_lock(&controls_mu);
    for (unsigned i = 0; controls_context && i < 4; ++i) {
        char action[32]; int rebound;
        snprintf(action, sizeof action, "hack_final%u", i + 1);
        int pad = binding_device_keycode(controls_context->profile, action, &rebound, 1);
        if ((pad ? pad : pads[i]) != pads[face]) continue;
        int key = binding_keycode(controls_context->profile, action, &rebound);
        if (!key) key = defaults[i];
        result = key < 0 ? 1 : key >= AKEYCODE_A && key <= AKEYCODE_Z ? 'A' + key - AKEYCODE_A :
                 key >= AKEYCODE_0 && key <= AKEYCODE_9 ? '0' + key - AKEYCODE_0 :
                 key == AKEYCODE_SPACE ? 32 : 256u + (unsigned)key;
        break;
    }
    pthread_mutex_unlock(&controls_mu);
    return result;
}
static int focus_keycode(const char *profile) {
    int rebound;
    int binding = binding_keycode(profile, "enter_focusmode", &rebound);
    return binding ? binding : -4;
}

/* TouchControls: the key the player's profile binds to an action, or the fallback. */
static jint action_binding(JNIEnv *env, jstring action, jint fallback, int allow_mouse) {
    const char *name = action ? (*env)->GetStringUTFChars(env, action, NULL) : NULL;
    int result = fallback, rebound = 0;
    pthread_mutex_lock(&controls_mu);
    if (name && controls_context) {
        int key = binding_keycode(controls_context->profile, name, &rebound);
        if (rebound && (key > 0 || (allow_mouse && key < 0))) result = key;
    }
    pthread_mutex_unlock(&controls_mu);
    if (name) {
        if (result != fallback) fprintf(stderr, "PREY_ACTION_KEY %s=%d (default %d)\n", name, result, fallback);
        (*env)->ReleaseStringUTFChars(env, action, name);
    }
    return result;
}
JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeActionKey(JNIEnv *env, jclass cls, jstring action, jint fallback) {
    return action_binding(env, action, fallback, 0);
}
JNIEXPORT jstring JNICALL Java_com_prey_staticrecomp_GameActivity_nativeHackState(JNIEnv *env, jclass cls) {
    extern void prey_hack_state(char *state, size_t capacity);
    char state[80];
    prey_hack_state(state, sizeof state);
    return (*env)->NewStringUTF(env, state);
}
JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeTouchModal(JNIEnv *env, jclass cls) {
    return prey_touch_is_modal() != 0;
}
JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeWeaponBinding(JNIEnv *env, jclass cls, jstring action, jint fallback) {
    return action_binding(env, action, fallback, 1);
}
static int focus_key_down;   /* resolved binding for the entire hold, 0 none */
static unsigned focus_buttons(unsigned logical) {
    if (!(logical & 4)) return logical;
    return (logical & ~4u) | (focus_key_down < 0 && focus_key_down >= -4 ? (unsigned)-focus_key_down : 0u);
}

/* Pulse a resolved weapon/focus binding without releasing the touch opener or
 * the player's other held touch buttons. Scroll uses the physical mouse pipeline. */
JNIEXPORT void JNICALL Java_com_prey_staticrecomp_GameActivity_nativePulseBinding(JNIEnv *env, jclass cls, jint binding, jint buttons, jint cycle_direction) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    FrostpunkAndroidEvent event = {.time_ns = (uint64_t)now.tv_sec * 1000000000 + now.tv_nsec};
    pthread_mutex_lock(&controls_mu);
    if (controls_context && binding) {
        if (binding > 0) {
            event.type = FP_ANDROID_KEY;
            event.source = AINPUT_SOURCE_KEYBOARD;
            event.keycode = binding;
            event.action = AKEY_EVENT_ACTION_DOWN;
            push(controls_context, event);
            event.action = AKEY_EVENT_ACTION_UP;
            push(controls_context, event);
        } else {
            event.type = FP_ANDROID_RELATIVE;
            event.source = AINPUT_SOURCE_TOUCHSCREEN;
            event.buttons = focus_buttons(buttons);
            if (binding == -5 || binding == -6) {
                event.scroll_y = binding == -5 ? 1 : -1;
                event.pointer_id = cycle_direction;
                push(controls_context, event);
            } else {
                unsigned base = event.buttons, bit = (unsigned)-binding;
                event.buttons = base ^ bit;
                push(controls_context, event);
                event.buttons = base;
                push(controls_context, event);
            }
        }
    }
    pthread_mutex_unlock(&controls_mu);
}

JNIEXPORT void JNICALL Java_com_prey_staticrecomp_GameActivity_submitInput(
    JNIEnv *env, jclass cls, jint key, jboolean down, jfloat dx, jfloat dy, jint buttons) {
    (void)env; (void)cls;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    FrostpunkAndroidEvent event = {
        .type = key ? FP_ANDROID_KEY : FP_ANDROID_RELATIVE,
        .action = down ? AKEY_EVENT_ACTION_DOWN : AKEY_EVENT_ACTION_UP,
        .source = key ? AINPUT_SOURCE_KEYBOARD : AINPUT_SOURCE_TOUCHSCREEN,
        .keycode = key, .x = dx, .y = dy, .buttons = buttons,
        .time_ns = (uint64_t)now.tv_sec * 1000000000 + now.tv_nsec
    };
    pthread_mutex_lock(&controls_mu);
    if (controls_context) {
        if (!key) {
            int wheel = (buttons & 4) != 0;
            if (wheel && !focus_key_down) {
                int bound = focus_keycode(controls_context->profile);
                focus_key_down = bound;
                if (bound > 0) {
                    FrostpunkAndroidEvent press = event;
                    press.type = FP_ANDROID_KEY; press.action = AKEY_EVENT_ACTION_DOWN;
                    press.source = AINPUT_SOURCE_KEYBOARD; press.keycode = (uint32_t)bound; press.x = press.y = 0; press.buttons = 0;
                    push(controls_context, press);
                    fprintf(stderr, "PREY_FOCUS_WHEEL key=%d\n", bound);
                } else if (bound == -5 || bound == -6) event.scroll_y = bound == -5 ? 1 : -1;
            }
            event.buttons = focus_buttons(event.buttons);
            if (!wheel && focus_key_down) {
                if (focus_key_down > 0) {
                    FrostpunkAndroidEvent release = event;
                    release.type = FP_ANDROID_KEY; release.action = AKEY_EVENT_ACTION_UP;
                    release.source = AINPUT_SOURCE_KEYBOARD; release.keycode = (uint32_t)focus_key_down; release.x = release.y = 0; release.buttons = 0;
                    push(controls_context, release);
                }
                focus_key_down = 0;
            }
        }
        push(controls_context, event);
    }
    pthread_mutex_unlock(&controls_mu);
}

/* The port's own input from native code (prey_input_bridge.c: tapped menu prompts), on the same
 * queue as GameActivity.submitInput. */
static void submit_native(FrostpunkAndroidEvent event) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    event.time_ns = (uint64_t)now.tv_sec * 1000000000 + now.tv_nsec;
    pthread_mutex_lock(&controls_mu);
    if (controls_context) push(controls_context, event);
    pthread_mutex_unlock(&controls_mu);
}
void prey_android_submit_key(int keycode, int down) {
    submit_native((FrostpunkAndroidEvent){.type = FP_ANDROID_KEY, .action = down ? AKEY_EVENT_ACTION_DOWN : AKEY_EVENT_ACTION_UP,
                                          .source = AINPUT_SOURCE_KEYBOARD, .keycode = (uint32_t)keycode});
}
/* Mouse buttons 1 left, 2 right, 4 middle, at the current pointer. */
void prey_android_submit_buttons(int buttons) {
    submit_native((FrostpunkAndroidEvent){.type = FP_ANDROID_RELATIVE, .source = AINPUT_SOURCE_TOUCHSCREEN, .buttons = (uint32_t)buttons});
}
/* The options screen's ANDROID tab. */
void prey_android_port_settings(void) { notify_activity("onPortSettings"); }

/* ------------------------------------------------------------------ gamepad and vibration
 * XInput user 0 (win64.c) is an Android gamepad's state, or the port's virtual pad: with the
 * "phone vibration" option on, the game sees a connected controller (that never reports input)
 * and sends its force feedback, which this file plays on the phone's motor (and on the gamepad's
 * own motors when it has them) through GameActivity.onRumble. */
static pthread_mutex_t pad_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pad_cv = PTHREAD_COND_INITIALIZER;
static uint16_t pad_buttons;
static int16_t pad_axes[4];          /* LX, LY, RX, RY in XInput sign (up positive) */
static uint8_t pad_triggers[2];
static int pad_physical, pad_virtual, pad_armed;   /* armed after the first frame: win64.c's boot self-tests expect no pad */
static uint32_t rumble_strong, rumble_weak, rumble_sent_strong = 0xFFFFFFFFu, rumble_sent_weak = 0xFFFFFFFFu;
static int rumble_thread_started;
static struct android_app *rumble_app;

JNIEXPORT void JNICALL Java_com_prey_staticrecomp_GameActivity_nativeHackPadDisconnected(JNIEnv *env, jclass cls) {
    pthread_mutex_lock(&pad_mu);
    pad_physical = 0;
    pad_buttons = 0;
    memset(pad_axes, 0, sizeof pad_axes);
    memset(pad_triggers, 0, sizeof pad_triggers);
    pthread_mutex_unlock(&pad_mu);
}

int prey_gamepad_state(uint8_t out[12]) {
    pthread_mutex_lock(&pad_mu);
    /* A pad the game sees: a real one only (a connected pad switches Prey's prompts to the
     * controller's; the phone's vibration comes from prey_xinput_feedback instead). */
    int connected = pad_armed && pad_physical;
    memcpy(out, &pad_buttons, 2);
    out[2] = pad_triggers[0];
    out[3] = pad_triggers[1];
    memcpy(out + 4, pad_axes, 8);
    pthread_mutex_unlock(&pad_mu);
    return connected;
}

static void *rumble_main(void *opaque) {
    (void)opaque;
    JNIEnv *env = NULL;
    JavaVM *vm = rumble_app && rumble_app->activity ? rumble_app->activity->vm : NULL;
    if (!vm || (*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return NULL;
    jobject activity = rumble_app->activity->clazz;
    jclass cls = (*env)->GetObjectClass(env, activity);
    jmethodID method = cls ? (*env)->GetMethodID(env, cls, "onRumble", "(II)V") : NULL;
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    fprintf(stderr, "PREY_RUMBLE_THREAD method=%d\n", method ? 1 : 0);
    for (;;) {
        pthread_mutex_lock(&pad_mu);
        while (rumble_strong == rumble_sent_strong && rumble_weak == rumble_sent_weak) pthread_cond_wait(&pad_cv, &pad_mu);
        uint32_t strong = rumble_strong, weak = rumble_weak;
        rumble_sent_strong = strong;
        rumble_sent_weak = weak;
        pthread_mutex_unlock(&pad_mu);
        if (method) {
            (*env)->CallVoidMethod(env, activity, method, (jint)strong, (jint)weak);
            if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        }
        /* At most ~30 changes per second reach the vibrator. */
        struct timespec t = {0, 33000000};
        nanosleep(&t, NULL);
    }
    return NULL;
}

void prey_gamepad_rumble(uint16_t strong, uint16_t weak) {
    static unsigned logged;
    pthread_mutex_lock(&pad_mu);
    if (strong != rumble_strong || weak != rumble_weak) {
        rumble_strong = strong;
        rumble_weak = weak;
        if (logged < 40) { ++logged; fprintf(stderr, "PREY_RUMBLE strong=%u weak=%u\n", strong, weak); }
        if (!rumble_thread_started && rumble_app) {
            pthread_t thread;
            rumble_thread_started = !pthread_create(&thread, NULL, rumble_main, NULL);
            if (rumble_thread_started) pthread_detach(thread);
        }
        pthread_cond_broadcast(&pad_cv);
    }
    pthread_mutex_unlock(&pad_mu);
}

/* GameActivity: the port's vibration option (virtual pad on/off). */
JNIEXPORT void JNICALL Java_com_prey_staticrecomp_GameActivity_nativeVirtualGamepad(JNIEnv *env, jclass cls, jboolean on) {
    (void)env; (void)cls;
    pthread_mutex_lock(&pad_mu);
    pad_virtual = on ? 1 : 0;
    pthread_mutex_unlock(&pad_mu);
    fprintf(stderr, "PREY_GAMEPAD virtual=%d\n", on ? 1 : 0);
}

static int pad_source(int32_t source) {
    return (source & AINPUT_SOURCE_GAMEPAD) == AINPUT_SOURCE_GAMEPAD ||
           (source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK;
}

static uint16_t pad_button(int32_t keycode) {
    switch (keycode) {
    case AKEYCODE_BUTTON_A: return 0x1000;
    case AKEYCODE_BUTTON_B: case AKEYCODE_BACK: return 0x2000;
    case AKEYCODE_BUTTON_X: return 0x4000;
    case AKEYCODE_BUTTON_Y: return 0x8000;
    case AKEYCODE_BUTTON_L1: return 0x0100;
    case AKEYCODE_BUTTON_R1: return 0x0200;
    case AKEYCODE_BUTTON_THUMBL: return 0x0040;
    case AKEYCODE_BUTTON_THUMBR: return 0x0080;
    case AKEYCODE_BUTTON_START: case AKEYCODE_MENU: return 0x0010;
    case AKEYCODE_BUTTON_SELECT: return 0x0020;
    case AKEYCODE_DPAD_UP: return 0x0001;
    case AKEYCODE_DPAD_DOWN: return 0x0002;
    case AKEYCODE_DPAD_LEFT: return 0x0004;
    case AKEYCODE_DPAD_RIGHT: return 0x0008;
    default: return 0;
    }
}

static int16_t pad_stick(float value, int invert) {
    if (!(value == value)) value = 0;
    if (value > 1) value = 1;
    if (value < -1) value = -1;
    if (invert) value = -value;
    return (int16_t)(value < 0 ? value * 32768.0f : value * 32767.0f);
}

/* 1 when the event was a gamepad's (consumed). */
static int pad_event(AInputEvent *native) {
    static int title_a_held;
    int32_t source = AInputEvent_getSource(native);
    int type = AInputEvent_getType(native);
    if (!pad_source(source)) return 0;
    if (type == AINPUT_EVENT_TYPE_KEY) {
        int32_t keycode = AKeyEvent_getKeyCode(native);
        uint16_t bit = pad_button(keycode);
        int trigger = keycode == AKEYCODE_BUTTON_L2 ? 0 : keycode == AKEYCODE_BUTTON_R2 ? 1 : -1;
        if (!bit && trigger < 0) return 0;
        int down = AKeyEvent_getAction(native) == AKEY_EVENT_ACTION_DOWN;
        pthread_mutex_lock(&pad_mu);
        if (!pad_physical) fprintf(stderr, "PREY_GAMEPAD physical source=0x%x\n", (unsigned)source);
        pad_physical = 1;
        /* The first XInput poll establishes a baseline and can swallow a held A.
         * While the attract prompt owns the press, use its existing Enter path. */
        if (keycode == AKEYCODE_BUTTON_A && (title_a_held ||
            (down && prey_any_key_prompts && (prey_any_key_prompts() & 1u)))) {
            int enter = down && !title_a_held;
            title_a_held = down;
            pthread_mutex_unlock(&pad_mu);
            if (enter) {
                prey_android_submit_key(AKEYCODE_ENTER, 1);
                prey_android_submit_key(AKEYCODE_ENTER, 0);
                fprintf(stderr, "PREY_GAMEPAD attract_A_enter\n");
            }
            return 1;
        }
        if (bit) { if (down) pad_buttons |= bit; else pad_buttons &= (uint16_t)~bit; }
        else pad_triggers[trigger] = down ? 255 : 0;
        pthread_mutex_unlock(&pad_mu);
        return 1;
    }
    if (type == AINPUT_EVENT_TYPE_MOTION && (source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
        float lt = AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_LTRIGGER, 0);
        float rt = AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_RTRIGGER, 0);
        float brake = AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_BRAKE, 0);
        float gas = AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_GAS, 0);
        if (brake > lt) lt = brake;
        if (gas > rt) rt = gas;
        float hx = AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_HAT_X, 0);
        float hy = AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_HAT_Y, 0);
        pthread_mutex_lock(&pad_mu);
        if (!pad_physical) fprintf(stderr, "PREY_GAMEPAD physical source=0x%x\n", (unsigned)source);
        pad_physical = 1;
        pad_axes[0] = pad_stick(AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_X, 0), 0);
        pad_axes[1] = pad_stick(AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_Y, 0), 1);
        pad_axes[2] = pad_stick(AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_Z, 0), 0);
        pad_axes[3] = pad_stick(AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_RZ, 0), 1);
        pad_triggers[0] = (uint8_t)(lt <= 0 ? 0 : lt >= 1 ? 255 : lt * 255.0f + .5f);
        pad_triggers[1] = (uint8_t)(rt <= 0 ? 0 : rt >= 1 ? 255 : rt * 255.0f + .5f);
        /* A hat d-pad reports through axes, not key events. */
        pad_buttons &= (uint16_t)~0x000F;
        if (hy < -.5f) pad_buttons |= 0x0001;
        if (hy > .5f) pad_buttons |= 0x0002;
        if (hx < -.5f) pad_buttons |= 0x0004;
        if (hx > .5f) pad_buttons |= 0x0008;
        pthread_mutex_unlock(&pad_mu);
        return 1;
    }
    return 0;
}

/* Render scale (launcher option render_scale -> PORT_OPTION_RENDER_SCALE, or debug.prey.renderscale;
 * percent, 20..100).  The game is told that the window and the display are that fraction of the
 * screen (prey_render_scaled() in every host query of the window size), so it creates a smaller
 * back buffer and smaller render targets; DXVK scales the back buffer onto the screen-sized swap
 * chain at present.  The window's own buffer geometry cannot carry the scale: the Vulkan WSI sizes
 * the buffers from the swap chain extent, and ANativeWindow_getWidth keeps the screen size (c1-160).
 * Absolute input stays in screen pixels; win64_window maps it to the actual GetClientRect size. */
static int render_scale_percent = -1, resolution_height;
int prey_resolution_height(void) { return resolution_height; }
static int default_render_percent(int64_t panel_pixels) {
    (void)panel_pixels; /* Auto is 50% on every device, or 20% with potato graphics. */
    const char *potato = getenv("PORT_OPTION_POTATO_GRAPHICS");
    if (potato && !strcmp(potato, "1")) return 20;
    return PREY_DEFAULT_RENDER_SCALE;
}
JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeDefaultGraphicsSpec(JNIEnv *env, jclass cls) {
    (void)env; (void)cls; /* vendor no longer selects the preset */
    return PREY_DEFAULT_SPEC;
}
static int use_qa_profile(void) {
    char value[PROP_VALUE_MAX];
    return __system_property_get("debug.prey.qa_profile", value) > 0 && !strcmp(value, "1");
}
JNIEXPORT jstring JNICALL Java_com_prey_staticrecomp_GameActivity_nativeProfileName(JNIEnv *env, jclass cls) {
    return (*env)->NewStringUTF(env, use_qa_profile() ? "profile-qa" : "profile");
}
JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeDefaultRenderScale(JNIEnv *env, jclass cls, jlong pixels) {
    return default_render_percent(pixels);
}
int prey_render_percent(void) {
    if (render_scale_percent >= 0) return render_scale_percent;
    /* debug.prey.renderscale overrides the launcher option (as debug.prey.geometry does for
     * model_detail): the launcher exports every option, defaults included. */
    const char *option = getenv("PORT_OPTION_RENDER_SCALE");
    int percent = option ? atoi(option) : 0;
    char value[PROP_VALUE_MAX] = {0};
    if (__system_property_get("debug.prey.renderscale", value) > 0 && atoi(value) >= 20 && atoi(value) <= 100)
        percent = atoi(value);
    if (percent < 20 || percent > 100) {
        int w, h;
        prey_screen_size(&w, &h);
        percent = default_render_percent((int64_t)w * h);
    }
    fprintf(stderr, "PREY_RENDER_SCALE_SOURCE option=%s property=%s percent=%d\n", option ? option : "-", value[0] ? value : "-", percent);
    const char *opt = getenv("PORT_RESOLUTION_HEIGHT");
    int target = opt ? atoi(opt) : 0;
    resolution_height = target == 720 || target == 900 || target == 1080 ? target : 0;
    render_scale_percent = percent;
    return percent;
}
static int physical_height, screen_width, screen_height;
static void set_display_height(int height) {
    if (height > 0) __atomic_store_n(&physical_height, height, __ATOMIC_RELEASE);
}
int prey_screen_size(int *width, int *height) {
    int w = __atomic_load_n(&screen_width, __ATOMIC_ACQUIRE);
    int h = __atomic_load_n(&screen_height, __ATOMIC_ACQUIRE);
    if (width) *width = w;
    if (height) *height = h;
    return w > 0 && h > 0;
}
static int render_scaled_requested(int value) {
    int percent = prey_render_percent();
    int physical = __atomic_load_n(&physical_height, __ATOMIC_ACQUIRE);
    int target = resolution_height;
    if (physical > 0 && target && value > 0) {
        int64_t denominator = (int64_t)physical * 100;
        int scaled = (int)(((int64_t)value * target * percent + denominator / 2) / denominator) & ~1;
        return scaled < 2 ? 2 : scaled;
    }
    if (percent >= 100 || value <= 0) return value;
    int scaled = (int)(((int64_t)value * percent + 50) / 100) & ~1;
    return scaled < 2 ? 2 : scaled;
}
static int render_scaled(int value) {
    /* Engine render/client minima are patched to 128x72. Preserve requested
     * even-aligned scaling (at least two pixels) and physical touch mapping. */
    return render_scaled_requested(value);
}
int prey_render_scaled(int value) { return render_scaled(value); }
void prey_render_scale_apply(ANativeWindow *window) {
    if (!window) return;
    ANativeWindow_setBuffersGeometry(window, 0, 0, 0);
    int width = ANativeWindow_getWidth(window), height = ANativeWindow_getHeight(window);
    if (width > 0 && height > 0) {
        __atomic_store_n(&screen_width, width, __ATOMIC_RELEASE);
        __atomic_store_n(&screen_height, height, __ATOMIC_RELEASE);
    }
    set_display_height(width < height ? width : height);
    int scaled_w = render_scaled(width), scaled_h = render_scaled(height);
    if (width <= 0 || height <= 0 || (scaled_w == width && scaled_h == height)) {
        return;
    }
    static int logged;
    if (logged < 8) {
        ++logged;
        fprintf(stderr, "PREY_RENDER_SCALE percent=%d screen=%dx%d game=%dx%d\n",
                prey_render_percent(), width, height, scaled_w, scaled_h);
    }
}

/* PERF-PLAN 2.4: ask for a refresh rate that is a multiple of the frame limit (rdvk present.cpp):
 * 120 Hz for 60 and 40 FPS, 90 Hz for 45, 60 Hz for 30.  The system may still choose otherwise
 * (power saving, the user's refresh setting); the FPS counter shows the mode in use. */
static void apply_frame_rate(ANativeWindow *window) {
    char v[PROP_VALUE_MAX] = {0};
    const char *option = getenv("PORT_OPTION_FPS_LIMIT");
    int limit = __system_property_get("debug.prey.fpslimit", v) > 0 && v[0] ? atoi(v) : option && *option ? atoi(option) : 60;
    float rate = limit == 45 ? 90.0f : limit == 30 ? 60.0f : 120.0f;
    /* CHANGE_FRAME_RATE_ALWAYS (API 31): the default ONLY_IF_SEAMLESS kept this phone at 60 Hz. */
    typedef int32_t (*with_strategy_fn)(ANativeWindow *, float, int8_t, int8_t);
    static with_strategy_fn with_strategy;
    static int looked;
    if (!looked) {
        looked = 1;
        void *lib = dlopen("libnativewindow.so", RTLD_NOW);
        if (!lib) lib = dlopen("libandroid.so", RTLD_NOW);
        if (lib) with_strategy = (with_strategy_fn)dlsym(lib, "ANativeWindow_setFrameRateWithChangeStrategy");
    }
    int status = with_strategy ? with_strategy(window, rate, ANATIVEWINDOW_FRAME_RATE_COMPATIBILITY_DEFAULT, 1)
                               : ANativeWindow_setFrameRate(window, rate, ANATIVEWINDOW_FRAME_RATE_COMPATIBILITY_DEFAULT);
    fprintf(stderr, "PREY_FRAME_RATE limit=%d requested_hz=%.0f status=%d\n", limit, rate, status);
}

static void set_window(app_context *c, ANativeWindow *window) {
    pthread_mutex_lock(&c->mutex);
    ANativeWindow *old = c->window;
    if (window) ANativeWindow_acquire(window);
    if (window) prey_render_scale_apply(window);
    if (window) apply_frame_rate(window);
    c->window = window;
    ++c->generation;
    pthread_mutex_unlock(&c->mutex);
    if (old) ANativeWindow_release(old);
    push(c, (FrostpunkAndroidEvent){.type = FP_ANDROID_WINDOW, .width = window ? render_scaled(ANativeWindow_getWidth(window)) : 0,
                                    .height = window ? render_scaled(ANativeWindow_getHeight(window)) : 0});
    if (window) fprintf(stderr, "PREY_WINDOW %dx%d game=%dx%d\n", ANativeWindow_getWidth(window), ANativeWindow_getHeight(window),
                        render_scaled(ANativeWindow_getWidth(window)), render_scaled(ANativeWindow_getHeight(window)));
}

static void *game_worker(void *opaque) {
    app_context *c = opaque;
    int rc = prey_android_main(&c->api);
    fprintf(stderr, "PREY_MAIN_RETURNED %d\n", rc);
    fflush(stderr);
    if (!stopping(c)) frostpunk_android_exiting((uint32_t)rc);
    return NULL;
}

static void start_worker(app_context *c) {
    pthread_mutex_lock(&c->mutex);
    int started = c->worker_started;
    if (!started && c->window) c->worker_started = 1;
    pthread_mutex_unlock(&c->mutex);
    if (started || !c->window) return;
    /* Same host-stack budget as CreateThread. Continue overflowed the
     * 1 MiB default on c1-51 before the location was resident. */
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    int sized = pthread_attr_setstacksize(&attr, 16u * 1024u * 1024u);
    int created = sized ? sized : pthread_create(&c->worker, &attr, game_worker, c);
    pthread_attr_destroy(&attr);
    if (created) {
        pthread_mutex_lock(&c->mutex);
        c->worker_started = 0;
        pthread_mutex_unlock(&c->mutex);
        log_text("PREY_WORKER_FAIL");
    } else {
        fprintf(stderr, "PREY_HOST_STACK worker=16777216\n");
    }
}

static void command(struct android_app *app, int32_t value) {
    app_context *c = app->userData;
    if (value == APP_CMD_INIT_WINDOW || value == APP_CMD_WINDOW_RESIZED) {
        set_window(c, app->window);
        start_worker(c);
    } else if (value == APP_CMD_TERM_WINDOW) {
        set_window(c, NULL);
    } else if (value == APP_CMD_GAINED_FOCUS || value == APP_CMD_LOST_FOCUS) {
        fprintf(stderr, "PREY_FOCUS window=%d resumed=%d\n", value == APP_CMD_GAINED_FOCUS, c->resumed);
        if (value == APP_CMD_LOST_FOCUS) push(c, (FrostpunkAndroidEvent){.type = FP_ANDROID_CANCEL_INPUT});
    } else if (value == APP_CMD_RESUME || value == APP_CMD_PAUSE || value == APP_CMD_STOP) {
        int resumed = value == APP_CMD_RESUME;
        if (c->resumed != resumed) {
            c->resumed = resumed;
            fprintf(stderr, "PREY_FOCUS lifecycle=%s guest=%d\n", resumed ? "resume" : "pause/stop", resumed);
            push(c, (FrostpunkAndroidEvent){.type = FP_ANDROID_FOCUS, .focused = resumed});
        }
    } else if (value == APP_CMD_DESTROY) {
        pthread_mutex_lock(&c->mutex);
        c->stopping = 1;
        pthread_cond_broadcast(&c->changed);
        pthread_mutex_unlock(&c->mutex);
        push(c, (FrostpunkAndroidEvent){.type = FP_ANDROID_DESTROY});
    }
}

static int32_t input(struct android_app *app, AInputEvent *native) {
    app_context *c = app->userData;
    if (pad_event(native)) return 1;
    int type = AInputEvent_getType(native);
    /* A captured mouse (GameActivity requests pointer capture in play when a mouse is connected):
     * relative motion turns the camera, its buttons are the game's mouse buttons, the wheel scrolls. */
    if (type == AINPUT_EVENT_TYPE_MOTION &&
        (AInputEvent_getSource(native) & AINPUT_SOURCE_MOUSE_RELATIVE) == AINPUT_SOURCE_MOUSE_RELATIVE) {
        int32_t state = AMotionEvent_getButtonState(native);
        int buttons = ((state & AMOTION_EVENT_BUTTON_PRIMARY) ? 1 : 0) | ((state & AMOTION_EVENT_BUTTON_SECONDARY) ? 2 : 0) |
                      ((state & AMOTION_EVENT_BUTTON_TERTIARY) ? 4 : 0);
        float dx = 0, dy = 0;
        size_t history = AMotionEvent_getHistorySize(native);
        for (size_t h = 0; h < history; ++h) {
            dx += AMotionEvent_getHistoricalX(native, 0, h);
            dy += AMotionEvent_getHistoricalY(native, 0, h);
        }
        dx += AMotionEvent_getX(native, 0);
        dy += AMotionEvent_getY(native, 0);
        float wheel = (AMotionEvent_getAction(native) & AMOTION_EVENT_ACTION_MASK) == AMOTION_EVENT_ACTION_SCROLL ?
            AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_VSCROLL, 0) : 0;
        if (wheel) dx = dy = 0;
        push(c, (FrostpunkAndroidEvent){
            .type = FP_ANDROID_RELATIVE, .source = (uint32_t)AInputEvent_getSource(native),
            .x = dx, .y = dy, .buttons = (uint32_t)buttons, .scroll_y = wheel,
            .time_ns = (uint64_t)AMotionEvent_getEventTime(native)
        });
        return 1;
    }
    if (type == AINPUT_EVENT_TYPE_MOTION) {
        int action = AMotionEvent_getAction(native);
        int kind = action & AMOTION_EVENT_ACTION_MASK;
        size_t count = (size_t)AMotionEvent_getPointerCount(native);
        size_t selected = (size_t)((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
        for (size_t i = 0; i < count; ++i) {
            if (kind != AMOTION_EVENT_ACTION_MOVE && kind != AMOTION_EVENT_ACTION_CANCEL && i != selected) continue;
            if (kind != AMOTION_EVENT_ACTION_MOVE && kind <= AMOTION_EVENT_ACTION_POINTER_UP) {
                char trace[PROP_VALUE_MAX];
                if (__system_property_get("debug.prey.touch_trace", trace) && !strcmp(trace, "1"))
                    fprintf(stderr,"PREY_TOUCH action=%d screen=%.1f,%.1f id=%d time=%llu\n",kind,
                            AMotionEvent_getX(native,i),AMotionEvent_getY(native,i),AMotionEvent_getPointerId(native,i),
                            (unsigned long long)AMotionEvent_getEventTime(native)/1000000);
            }
            push(c, (FrostpunkAndroidEvent){
                .type = FP_ANDROID_MOTION,
                .action = (uint32_t)kind,
                .source = (uint32_t)AInputEvent_getSource(native),
                .meta = (uint32_t)AMotionEvent_getMetaState(native),
                .buttons = (uint32_t)AMotionEvent_getButtonState(native),
                .scroll_y = kind == AMOTION_EVENT_ACTION_SCROLL ? AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_VSCROLL, i) : 0,
                .scroll_x = kind == AMOTION_EVENT_ACTION_SCROLL ? AMotionEvent_getAxisValue(native, AMOTION_EVENT_AXIS_HSCROLL, i) : 0,
                .time_ns = (uint64_t)AMotionEvent_getEventTime(native),
                .pointer_id = AMotionEvent_getPointerId(native, i),
                .width = __atomic_load_n(&screen_width, __ATOMIC_ACQUIRE),
                .height = __atomic_load_n(&screen_height, __ATOMIC_ACQUIRE),
                .x = AMotionEvent_getX(native, i),
                .y = AMotionEvent_getY(native, i)
            });
        }
        return 1;
    }
    if (type == AINPUT_EVENT_TYPE_KEY) {
        int keycode = AKeyEvent_getKeyCode(native);
        if (keycode == AKEYCODE_VOLUME_UP || keycode == AKEYCODE_VOLUME_DOWN || keycode == AKEYCODE_VOLUME_MUTE) return 0;
        push(c, (FrostpunkAndroidEvent){
            .type = FP_ANDROID_KEY,
            .action = (uint32_t)AKeyEvent_getAction(native),
            .source = (uint32_t)AInputEvent_getSource(native),
            .keycode = (uint32_t)keycode,
            .scancode = (uint32_t)AKeyEvent_getScanCode(native),
            .meta = (uint32_t)AKeyEvent_getMetaState(native),
            .repeat = (uint32_t)AKeyEvent_getRepeatCount(native),
            .time_ns = (uint64_t)AKeyEvent_getEventTime(native)
        });
        return 1;
    }
    return 0;
}

/* PORT_PHONE_VIBRATION=1 (GameActivity, port setting phoneVibration): the profile's own option
 * Option.i_forcefeedback (the game's "Vibration", greyed out in its menu without a gamepad) is
 * switched on, so the engine produces force feedback; prey_input_bridge.c plays it on the phone. */
static void enable_force_feedback(app_context *c) {
    const char *want = getenv("PORT_PHONE_VIBRATION");
    if (!want || strcmp(want, "1")) return;
    char path[768], temp[800];
    snprintf(path, sizeof path, "%s/Saved Games/Arkane Studios/Prey/Profiles/default/attributes.xml", c->profile);
    FILE *in = fopen(path, "rb");
    if (!in) return;
    char *text = NULL;
    long size = 0;
    if (!fseek(in, 0, SEEK_END) && (size = ftell(in)) > 0 && size < (1 << 22) && !fseek(in, 0, SEEK_SET)) {
        text = malloc((size_t)size + 1);
        if (text && fread(text, 1, (size_t)size, in) != (size_t)size) { free(text); text = NULL; }
    }
    fclose(in);
    if (!text) return;
    text[size] = 0;
    static const char off[] = "name=\"Option.i_forcefeedback\" value=\"0\"";
    char *at = strstr(text, off);
    if (at) {
        at[sizeof off - 3] = '1';
        snprintf(temp, sizeof temp, "%s.port", path);
        FILE *out = fopen(temp, "wb");
        int ok = out && fwrite(text, 1, (size_t)size, out) == (size_t)size;
        if (out && fclose(out)) ok = 0;
        if (ok && !rename(temp, path)) fprintf(stderr, "PREY_FORCE_FEEDBACK profile option enabled\n");
        else unlink(temp);
    }
    free(text);
}

static void prepare_dirs(app_context *c) {
    char path[640];
    const char *saved[] = {"AppData", "Pictures", "Temp", "Documents", "Saved Games", "Saved Games/Arkane Studios", "Saved Games/Arkane Studios/Prey"};
    mkdir_one(c->game);
    mkdir_one(c->profile);
    const char *index = getenv("PORT_MOUNT_GAME");
    if (index && *index) {
        snprintf(path, sizeof path, "%s/user", c->profile);
        mkdir_one(path);
    }
    for (unsigned i = 0; i < sizeof saved / sizeof saved[0]; ++i) {
        snprintf(path, sizeof path, "%s/%s", c->profile, saved[i]);
        mkdir_one(path);
    }
}

void android_main(struct android_app *app) {
    app_context *c = calloc(1, sizeof *c);
    pthread_condattr_t attr;
    char log[640];
    int output;
    if (!c) return;
    c->app = app;
    pthread_mutex_init(&c->mutex, NULL);
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    pthread_cond_init(&c->changed, &attr);
    pthread_condattr_destroy(&attr);
    snprintf(c->private_path, sizeof c->private_path, "%s", app->activity->internalDataPath ? app->activity->internalDataPath : "/data/local/tmp");
    /* Keep caches private. PreyStorage publishes the diagnostics path before native startup. */
    if (!getenv("PREY_PORT_DIR")) setenv("PREY_PORT_DIR", c->private_path, 1);
    setenv("PREY_FILES_DIR", c->private_path, 1);
    {
        /* Turnip's (Mesa's) on-disk shader cache: without HOME/XDG_CACHE_HOME it is off in an app,
         * so every session compiled every shader variant again, in play (combat hitches). */
        char cache[600];
        snprintf(cache, sizeof cache, "%s/mesa-shader-cache", c->private_path);
        mkdir(cache, 0700);
        setenv("MESA_SHADER_CACHE_DIR", cache, 0);
        setenv("MESA_SHADER_CACHE_MAX_SIZE", "1G", 0);
        setenv("XDG_CACHE_HOME", c->private_path, 0);
    }
    {
        /* GPU experiments (PERF-PLAN 4.1): Turnip reads TU_DEBUG once, at the first vkCreateInstance.
         * debug.prey.tu_debug replaces the whole value. Otherwise the fixed 8xx policy merges into any
         * TU_DEBUG already set (Launch.attach may have set it). */
        char tu_prop[PROP_VALUE_MAX] = {0};
        int tu_prop_set = __system_property_get("debug.prey.tu_debug", tu_prop) > 0 && tu_prop[0];
        char force[PROP_VALUE_MAX] = {0};
        __system_property_get("debug.prey.force_a8xx", force);
        char kgsl[64] = {0};
        FILE *kgsl_file = fopen("/sys/class/kgsl/kgsl-3d0/gpu_model", "r");
        if (kgsl_file) {
            if (!fgets(kgsl, sizeof kgsl, kgsl_file)) kgsl[0] = 0;
            fclose(kgsl_file);
            size_t n = strlen(kgsl);
            while (n && (kgsl[n - 1] == '\n' || kgsl[n - 1] == '\r')) kgsl[--n] = 0;
        }
        int a8xx = 0, forced = 0;
        const char *source = "none";
        a8xx_detect(&a8xx, &forced, &source, force, getenv("PORT_GPU_RENDERER"), kgsl);
        static const char *const flag_names[] = {"nolrz", "noubwc", "nocb", "sysmem", "flushall"};
        const char *renderer = getenv("PORT_RENDERER");
        int turnip = a8xx_driver_turnip(renderer);
        int flag_on[5];
        a8xx_policy_flags(flag_on, a8xx, turnip, NULL, NULL, NULL, NULL, NULL);
        char merged[512];
        const char *existing = getenv("TU_DEBUG");
        if (tu_prop_set) snprintf(merged, sizeof merged, "%s", tu_prop);
        else a8xx_tu_debug_build(merged, sizeof merged, existing, flag_names, flag_on, 5);
        if (merged[0]) setenv("TU_DEBUG", merged, 1);
        snprintf(a8xx_saved_tu, sizeof a8xx_saved_tu, "%s", merged);
        snprintf(a8xx_saved_source, sizeof a8xx_saved_source, "%s", source);
        a8xx_saved_a8xx = a8xx; a8xx_saved_forced = forced; a8xx_saved_turnip = turnip;
        for (int i = 0; i < 5; ++i)
            a8xx_saved_flags[i] = turnip && a8xx_token_present(merged, flag_names[i]);
        a8xx_saved_ready = 1;
        static const char *const knobs[][2] = {{"debug.prey.tu_autotune", "TU_AUTOTUNE_ALGO"},
                                               {"debug.prey.tu_autotune_flags", "TU_AUTOTUNE_FLAGS"}};
        for (size_t i = 0; i < sizeof knobs / sizeof *knobs; ++i) {
            char value[PROP_VALUE_MAX] = {0};
            if (__system_property_get(knobs[i][0], value) > 0 && value[0])
                setenv(knobs[i][1], value, 1);
        }
    }
    {
        /* Shader seeds the APK carries (tools/shader_seed.py, made by playing every level once):
         * the SPIR-V translations of the game's DXBC shaders and the driver's pipeline cache. Copied
         * only when the file is missing; rdvk validates both and drops what does not fit. */
        static const char *const seeds[] = {"rdvk-spirv-cache.bin", "rdvk-pipeline-cache.bin", "rdvk-pipeline-warm.bin"};
        for (size_t i = 0; i < sizeof seeds / sizeof *seeds; ++i) {
            char path[640], part[660];
            snprintf(path, sizeof path, "%s/%s", c->private_path, seeds[i]);
            if (access(path, F_OK) == 0) continue;
            AAsset *asset = AAssetManager_open(app->activity->assetManager, seeds[i], AASSET_MODE_STREAMING);
            if (!asset) continue;
            snprintf(part, sizeof part, "%s.part", path);
            FILE *f = fopen(part, "wb");
            long total = 0;
            int ok = f != NULL;
            char buffer[1 << 16];
            int n;
            while (ok && (n = AAsset_read(asset, buffer, sizeof buffer)) > 0) { ok = fwrite(buffer, 1, (size_t)n, f) == (size_t)n; total += n; }
            if (f) ok = fclose(f) == 0 && ok;
            AAsset_close(asset);
            if (ok && rename(part, path) == 0) fprintf(stderr, "PREY_SHADER_SEED %s bytes=%ld\n", seeds[i], total);
            else unlink(part);
        }
    }
    int qa_profile = use_qa_profile();
    /* qa_saves.py compares the original English menu and tutorial screenshots. */
    if (qa_profile) {
        char language[PROP_VALUE_MAX] = {0};
        __system_property_get("debug.prey.qa_language", language);
        setenv("PORT_OPTION_GAME_LANGUAGE", !strcmp(language, "russian") ? "russian" : "english", 1);
    }
    /* Java resolves migration/fallback and QA before NativeActivity starts. All consumers
     * (host roots, bindings and attributes.xml) share this exact profile path. */
    const char *profile = getenv("PREY_PROFILE_DIR");
    if (!profile || profile[0] != '/' || strlen(profile) >= sizeof c->profile) {
        __android_log_print(ANDROID_LOG_ERROR, "PreyPort", "Missing or invalid PREY_PROFILE_DIR");
        return;
    }
    snprintf(c->profile, sizeof c->profile, "%s", profile);
    {
        /* The launcher's game folder (port.json part "game"), else the folder the port always used. */
        const char *part = getenv("PORT_PART_GAME");
        const char *index = getenv("PORT_MOUNT_GAME");
        /* For an all-stored ZIP the launcher deliberately has no sidecar.
         * Creating it here would change Install.textureCacheRoot on relaunch
         * (game.canWrite), stranding a cache converted before the first Play. */
        if (part && index && *index && access(part, F_OK) && errno == ENOENT) {
            snprintf(c->game, sizeof c->game, "%s/archive-game", c->private_path);
            setenv("PORT_PART_GAME", c->game, 1);
        } else if (part && part[0] == '/')
            snprintf(c->game, sizeof c->game, "%s", part);
        else if (app->activity->externalDataPath)
            snprintf(c->game, sizeof c->game, "%s/game", app->activity->externalDataPath);
        else
            snprintf(c->game, sizeof c->game, "%s/game", c->private_path);
    }
    first_frame_app = app;
    rumble_app = app;
    prepare_dirs(c);
    enable_force_feedback(c);
    snprintf(log, sizeof log, "%s/%s", getenv("PREY_PORT_DIR"), qa_profile ? "native-qa.log" : "native.log");
    /* A relaunch after a native stop must not discard the only fault record. */
    char previous[sizeof log + sizeof ".previous"];
    snprintf(previous, sizeof previous, "%s.previous", log);
    if (rename(log, previous) != 0 && errno != ENOENT)
        __android_log_print(ANDROID_LOG_WARN, "PreyPort", "Could not rotate native log: %s", strerror(errno));
    output = open(log, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0660);
    if (output >= 0) {
        /* Android 16 external app storage keeps the mode bits: 0600 hides the log from adb's
         * ext_data_rw group (realme RMX3851, SDK 36). The app umask would drop the group bits. */
        fchmod(output, 0660);
        dup2(output, STDOUT_FILENO);
        dup2(output, STDERR_FILENO);
        close(output);
        setvbuf(stderr, NULL, _IOLBF, 0);
        setvbuf(stdout, NULL, _IOLBF, 0);
    }
    if (a8xx_saved_ready) {
        if (a8xx_saved_tu[0]) fprintf(stderr, "PREY_TURNIP_ENV TU_DEBUG=%s\n", a8xx_saved_tu);
        if (a8xx_saved_turnip) {
            extern char **environ;
            fprintf(stderr, "PREY_TU_ENV");
            for (char **env = environ; env && *env; ++env)
                if (!strncmp(*env, "TU_", 3) || !strncmp(*env, "MESA_", 5)) fprintf(stderr, " %s", *env);
            fprintf(stderr, "\n");
        }
        fprintf(stderr, "PREY_TU_DEBUG value=%s applied=%d driver=%s\n",
            a8xx_saved_tu[0] ? a8xx_saved_tu : "-", a8xx_saved_turnip && a8xx_saved_tu[0] ? 1 : 0,
            a8xx_saved_turnip ? "turnip" : "other");
        {
            int gpu_sync, map_wait, clear_fold, fsr_full, diagnostics;
            a8xx_policy_flags(NULL, a8xx_saved_a8xx, 0, &gpu_sync, &map_wait, &clear_fold, &fsr_full, &diagnostics);
            fprintf(stderr, "PREY_A8XX_COMPAT a8xx=%d forced=%d source=policy detection=%s gpu_sync_safe=%d map_wait_safe=%d clear_fold_off=%d fsr_full_precision=%d turnip_nolrz=%d turnip_noubwc=%d turnip_nocb=%d turnip_sysmem=%d turnip_flushall=%d gpu_diagnostics=%d\n",
                a8xx_saved_a8xx, a8xx_saved_forced, a8xx_saved_source,
                gpu_sync, map_wait, clear_fold, fsr_full,
                a8xx_saved_flags[0], a8xx_saved_flags[1], a8xx_saved_flags[2], a8xx_saved_flags[3], a8xx_saved_flags[4],
                diagnostics);
        }
    }
    fprintf(stderr, "PREY_PORT_DIR %s\n", getenv("PREY_PORT_DIR"));
    const char *storage_status = getenv("PREY_STORAGE_STATUS");
    if (storage_status) fprintf(stderr, "%s\n", storage_status);
    fprintf(stderr, "PREY_GAME_ROOT %s\n", c->game);
    c->api = (FrostpunkAndroidHost){
        .abi_version = 1,
        .struct_size = sizeof(FrostpunkAndroidHost),
        .context = c,
        .acquire_window = acquire_window,
        .release_window = release_window,
        .poll_event = poll_event,
        .wait = wait_event,
        .wake = wake,
        .is_stopping = stopping,
        .set_status = set_status,
        .game_path = c->game,
        .profile_path = c->profile,
        .private_path = c->private_path,
        .vulkan_provider = vulkan_provider,
        .set_pointer_visible = set_pointer_visible,
        .event_sequence = event_sequence
    };
    pthread_mutex_lock(&controls_mu);
    controls_context = c;
    pthread_mutex_unlock(&controls_mu);
    app->userData = c;
    app->onAppCmd = command;
    app->onInputEvent = input;
    log_text("PREY_NATIVE_MAIN");
    cache_pointer_class(c);
    fill_display(c);
    while (!app->destroyRequested && !stopping(c)) {
        struct android_poll_source *source = NULL;
        int events = 0;
        int ident = ALooper_pollOnce(-1, NULL, &events, (void **)&source);
        if (ident == ALOOPER_POLL_ERROR) { log_text("PREY_LOOPER_FAIL"); break; }
        if (source) source->process(app, source);
    }
    pthread_mutex_lock(&c->mutex);
    c->stopping = 1;
    int started = c->worker_started;
    pthread_cond_broadcast(&c->changed);
    pthread_mutex_unlock(&c->mutex);
    pthread_mutex_lock(&controls_mu);
    controls_context = NULL;
    pthread_mutex_unlock(&controls_mu);
    if (started) pthread_join(c->worker, NULL);
    set_window(c, NULL);
    pthread_cond_destroy(&c->changed);
    pthread_mutex_destroy(&c->mutex);
    free(c);
}
