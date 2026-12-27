"""Executable host regressions for final-flush acknowledgement and fence retirement."""
from pathlib import Path
import re
import shutil
import subprocess
import pytest
ROOT=Path(__file__).resolve().parents[1]


def block(text,declaration):
    start=text.index(declaration);i=text.index('{',start);depth=1;j=i+1
    while depth:
        depth+=(text[j]=='{')-(text[j]=='}');j+=1
    return text[start:j]


def compile_run(tmp_path,source,cpp=False):
    zig=shutil.which('zig')
    if not zig:pytest.skip('zig unavailable')
    src=tmp_path/('check.cpp' if cpp else 'check.c');src.write_text(source,encoding='utf-8');exe=tmp_path/'check.exe'
    r=subprocess.run([zig,'c++' if cpp else 'cc','-std=c++17' if cpp else '-std=c11',str(src),'-o',str(exe)],capture_output=True,text=True)
    assert r.returncode==0,r.stderr
    r=subprocess.run([str(exe)],capture_output=True,text=True)
    assert r.returncode==0,r.stderr


def test_exit_ack_follows_successful_flushes(tmp_path):
    text=(ROOT/'android/host/prey_exit.c').read_text()
    body=block(text,'_Noreturn void prey_process_exit(')
    compile_run(tmp_path,r'''
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>
static jmp_buf done;static int order,fail,exit_code,reported;
struct stat {int st_mode;};
#define STDERR_FILENO 2
#define S_ISREG(x) ((x)==1)
static int frostpunk_android_prepare_exit(void){assert(order++==0);return fail==1?-1:0;}
static int flush(void *p){assert(order++==1);return fail==2?-1:0;}
static int fstat(int fd,struct stat *s){assert(order++==2);s->st_mode=1;return 0;}
static int fsync(int fd){assert(order++==3);return fail==3?-1:0;}
static void prey_start_stopped(const char *reason){assert(order==4);assert(strstr(reason,fail?"code 74":"code 0"));++reported;}
static void frostpunk_android_exiting(uint32_t code){assert(order++==4);assert(code==(fail?74:0));}
static _Noreturn void end(int code){exit_code=code;longjmp(done,1);}
#define fflush flush
#define _exit end
'''+body+r'''
int main(void){for(fail=0;fail<=3;++fail){order=0;if(!setjmp(done))prey_process_exit(0);assert(order==5&&exit_code==(fail?74:0));}assert(reported==4);}
''')
    imports=(ROOT/'android/host/win64.c').read_text()
    assert imports.count('if(prey_process_exit)prey_process_exit(code);')==2
    app=(ROOT/'android/app/app.c').read_text()
    assert 'prey_screenshot_drain' in block(app,'int frostpunk_android_prepare_exit(')
    assert 'prey_rdvk_clean_exit' in block(app,'int frostpunk_android_prepare_exit(')
    assert 'prey_screenshot_drain' not in block(app,'void frostpunk_android_exiting(')


def test_last_capture_retires_without_frame_recycle(tmp_path):
    text=(ROOT/'android/vulkan/lib/device.cpp').read_text()
    retire=block(text,'void Gpu::retire_completed()')
    present=(ROOT/'android/vulkan/lib/present.cpp').read_text();cancel=block(present,'void screenshot_retire()')
    capture=(ROOT/'android/vulkan/lib/screenshot.inc').read_text();ready=block(capture,'static std::shared_ptr<ScreenshotFrame> screenshot_ready(')
    compile_run(tmp_path,r'''
#include <cassert>
#include <cstdint>
#include <atomic>
#include <vector>
#include <memory>
#include <mutex>
#include <functional>
#define VK_SUCCESS 0
struct Vk {bool signaled=false;int vkGetFenceStatus(int,int){return signaled?0:1;}} vk;
struct Gpu {
 std::mutex submissions_mutex_,garbage_mutex_;std::vector<int> submissions_;bool submitting_=false;int device=1;
 uint64_t serial_=2;struct Frame{uint64_t serial=0;int fence=1;std::vector<std::function<void()>> garbage;};Frame frames_[3];
 uint64_t serial(){return serial_;}void retire_completed();
} gpu;
struct ScreenshotFrame {uint32_t id=1;uint64_t serial=0,generation=1;int w=1,h=1,format=1,transform=1,color_space=1,failed=0;std::atomic<bool> cancelled{false};void fail(){failed++;}};
struct SwapChainObject {uint64_t generation=1;int out_width=1,out_height=1,format=1,transform=1,color_space=1;};
struct Host {bool (*screenshot_valid)(uint32_t)=nullptr;} host_value,*host=&host_value;
static std::mutex screenshot_prepare_mutex;
static std::shared_ptr<ScreenshotFrame> screenshot_prepared;
static std::vector<std::weak_ptr<ScreenshotFrame>> screenshot_recorded;
static std::atomic<bool> screenshot_preparing{false},screenshot_prepared_ready{false};
'''+retire+cancel+ready+r'''
int main(){
 int delivered=0;gpu.frames_[0].serial=1;gpu.frames_[0].garbage.push_back([&]{++delivered;});
 gpu.retire_completed();assert(delivered==0);vk.signaled=true;
 gpu.submissions_.push_back(1);gpu.retire_completed();assert(delivered==0);gpu.submissions_.clear();
 gpu.submitting_=true;gpu.retire_completed();assert(delivered==0);gpu.submitting_=false;
 auto submitted=std::make_shared<ScreenshotFrame>();submitted->serial=1;
 auto unsubmitted=std::make_shared<ScreenshotFrame>();unsubmitted->serial=2;
 auto prepared=std::make_shared<ScreenshotFrame>();screenshot_prepared=prepared;screenshot_prepared_ready=true;
 screenshot_recorded={submitted,unsubmitted};screenshot_retire();
 assert(delivered==1&&submitted->failed==0&&!submitted->cancelled);
 assert(unsubmitted->failed==1&&unsubmitted->cancelled&&prepared->failed==1&&!screenshot_prepared_ready);
 gpu.retire_completed();assert(delivered==1);
 // The current slot's fence can be signaled from prior use; never retire its unsubmitted commands.
 gpu.frames_[1].serial=2;gpu.frames_[1].garbage.push_back([&]{delivered+=100;});gpu.retire_completed();assert(delivered==1);
 // Same dimensions after recreation still invalidate the old generation.
 auto stale=std::make_shared<ScreenshotFrame>();stale->generation=1;screenshot_prepared=stale;screenshot_prepared_ready=true;
 SwapChainObject surface;surface.generation=2;assert(!screenshot_ready(&surface)&&stale->failed==1);
}
''',cpp=True)


def test_driver_retry_waits_for_foreground():
    source=(ROOT/'android/launcher/android/src/port/launcher/LauncherActivity.java').read_text()
    for name in ['private void play(', 'private boolean startEdition(']:
        body=block(source,name)
        assert body.index('!launchForeground()')<body.index('Launch.start(') if 'Launch.start(' in body else 'playRequestedPending = true' in body
    body=block(source,'private boolean launchWhenReady(')
    assert body.index('!launchForeground()')<body.index('playRequestedPending = false')


def test_sgsr_fp16_ftz_normalization():
    import math
    source=(ROOT/'android/vulkan/shaders/sgsr1_common.glsl').read_text()
    assert 'dot(vec2(delta), vec2(delta))' in source
    # Equal opposing edges give zero delta. Flush half subnormals to zero as mobile GPUs do.
    epsilon=6.103515625e-5
    for dx,dy in [(0,0),(1,0),(0,1),(-1,1),(1e-8,-1e-8)]:
        scale=1/math.sqrt(dx*dx+dy*dy+epsilon)
        assert math.isfinite(scale) and abs(dx*scale)<=1 and abs(dy*scale)<=1
    assert 'abs(float(aWY.x))' in source and '65504.0' in source
