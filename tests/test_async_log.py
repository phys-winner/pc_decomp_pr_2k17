"""Exercise the actual pipe, ring, writer and barriers in separate processes."""
import os
from pathlib import Path
import re
import shutil
import subprocess


ROOT = Path(__file__).resolve().parents[1]

# On Windows Zig provides the C runtime. Use real anonymous pipes, kernel
# threads and a monotonic timer for the POSIX operations missing from the CRT.
SHIM = r"""
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <process.h>
#include <time.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdatomic.h>
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#define O_CLOEXEC _O_NOINHERIT
#define pipe2(pair,flags) _pipe(pair, 1048576, (flags)|_O_BINARY)
#define fcntl(...) 1048576
#define ftruncate(fd,size) _chsize(fd,size)
#define fchmod(fd,mode) ((void)0)
#define mkostemp(path,flags) (-1)
#define open(path,flags,mode) _open(path,(flags)|_O_BINARY,mode)
#define pthread_mutex_t SRWLOCK
#define PTHREAD_MUTEX_INITIALIZER SRWLOCK_INIT
#define pthread_mutex_lock AcquireSRWLockExclusive
#define pthread_mutex_unlock ReleaseSRWLockExclusive
#define pthread_atfork(...) 0
#define pthread_setname_np(...) ((void)0)
#define pthread_detach CloseHandle
#define pthread_join(t,p) (WaitForSingleObject(t,INFINITE), CloseHandle(t))
#define setpriority(...) ((void)0)
#define pthread_t HANDLE
struct start { void *(*run)(void *); void *arg; };
static unsigned __stdcall worker(void *p) {
    struct start s = *(struct start *)p;
    free(p);
    s.run(s.arg);
    return 0;
}
static int pthread_create(HANDLE *t, void *attr, void *(*run)(void *), void *arg) {
    struct start *s = malloc(sizeof *s);
    *s = (struct start){run, arg};
    *t = (HANDLE)_beginthreadex(NULL, 0, worker, s, 0, NULL);
    return !*t;
}
struct pollfd { int fd, events, revents; };
#define POLLIN 1
/* POSIX poll wakes as soon as a write arrives. Sleep(1) can instead leave
 * the reader asleep for a whole Windows timer tick during the burst test. */
static HANDLE readable;
static int send_bytes(int fd, const void *buf, unsigned n) {
    int result = _write(fd,buf,n);
    if (fd == 1 || fd == 2) SetEvent(readable);
    return result;
}
#define write send_bytes
static int available(int fd, int *n) {
    DWORD bytes;
    if (!PeekNamedPipe((HANDLE)_get_osfhandle(fd),NULL,0,NULL,&bytes,NULL)) return -1;
    *n = (int)bytes;
    return 0;
}
static int poll(struct pollfd *p, int count, int ms) {
    int bytes;
    if (available(p->fd, &bytes) || bytes) return 1;
    if (ms) WaitForSingleObject(readable,(DWORD)ms);
    return available(p->fd, &bytes) || bytes;
}
static void now(struct timespec *t) {
    LARGE_INTEGER n, hz;
    QueryPerformanceCounter(&n);
    QueryPerformanceFrequency(&hz);
    t->tv_sec = n.QuadPart / hz.QuadPart;
    t->tv_nsec = (n.QuadPart % hz.QuadPart) * 1000000000LL / hz.QuadPart;
}
#define clock_gettime(id,t) now(t)
static void nap(const struct timespec *t, void *unused) {
    Sleep((DWORD)(t->tv_sec * 1000 + t->tv_nsec / 1000000));
}
#define nanosleep nap
#else
#include <pthread.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <time.h>
#endif
"""

HARNESS = r"""
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static atomic_int blocked, fail_write;
static int fail_at, started, stall;
enum { NORMAL, INTERRUPT, AGAIN, NO_MEMORY, IO_ERROR, END_OF_PIPE, PERSISTENT };
static atomic_int read_fault, poll_fault;
static int inject(atomic_int *fault) {
    switch (atomic_load(fault)) {
    case INTERRUPT: atomic_store(fault, AGAIN); errno = EINTR; return -1;
    case AGAIN: atomic_store(fault, NO_MEMORY); errno = EAGAIN; return -1;
    case NO_MEMORY: atomic_store(fault, NORMAL); errno = ENOMEM; return -1;
    case PERSISTENT: errno = EAGAIN; return -1;
    case IO_ERROR: errno = EIO; return -1;
    case END_OF_PIPE: return 0;
    default: return 1;
    }
}
static int test_poll(struct pollfd *p, int count, int ms) {
    int ready = poll(p, count, ms);
    return ready > 0 ? inject(&poll_fault) : ready;
}
static ssize_t test_read(int fd, void *p, size_t n) {
    int status = inject(&read_fault);
    return status > 0 ? read(fd, p, n) : status;
}
static int make_pipe(int ends[2], int flags) {
    return fail_at == -1 ? -1 : pipe2(ends, flags);
}
static int launch(pthread_t *t, void *a, void *(*f)(void *), void *p) {
    return ++started == fail_at ? EAGAIN : pthread_create(t, a, f, p);
}
static ssize_t test_write(int fd, const void *buf, size_t n) {
    if (fd <= 2) _Exit(98);
    if (atomic_exchange(&fail_write, 0)) { errno = ENOSPC; return -1; }
    if (stall && !atomic_exchange(&blocked, 1))
        nanosleep(&(struct timespec){3, 0}, NULL);
    /* Also force short writes, including across line boundaries. */
    return write(fd, buf, n > 4093 ? 4093 : n);
}
#define pthread_create launch
#undef pipe2
#define pipe2 make_pipe
#define PREY_LOG_WRITE test_write
#define PREY_LOG_CAPACITY 65536
#define read test_read
#define poll test_poll
#include "android/host/prey_log.c"
#undef poll
#undef read

#define PROP_VALUE_MAX 92
#define __system_property_get(key,value) 0
#define __android_log_print(...) ((void)0)
/* APP_LOG_SETUP */

/* Zig release builds define NDEBUG. Keep checks live and report the failing
 * source line in the process status even if stderr is broken. */
#define CHECK(expr) do { if (!(expr)) _Exit(__LINE__); } while (0)

int main(int argc, char **argv) {
    CHECK(argc == 3);
#ifdef _WIN32
    readable = CreateEvent(NULL,FALSE,FALSE,NULL);
    CHECK(readable != NULL);
#endif
    if (!strcmp(argv[1],"restart")) {
        prepare_native_log(0);
        CHECK(write(2,"activity one\n",13) == 13);
        prey_log_drain(1000);
        prepare_native_log(0);
        int extra = open(argv[2], O_CREAT|O_TRUNC|O_WRONLY, 0600);
        CHECK(extra > 2 && !prey_log_start(extra));
        close(extra);
        CHECK(started == 2 && atomic_load(&log_queue.state) == LOG_RUNNING);
        CHECK(write(1,"activity two\n",13) == 13);
        prey_log_drain(1000);
        CHECK(atomic_load(&log_queue.done) == 2);
        _Exit(0);
    }
    int output = open(argv[2], O_CREAT|O_TRUNC|O_WRONLY
#ifdef _WIN32
                      | _O_BINARY
#endif
                      , 0600);
    CHECK(output > 2);
    CHECK(dup2(output, 1) >= 0 && dup2(output, 2) >= 0);
    if (!strcmp(argv[1],"pipe")) fail_at = -1;
    if (!strcmp(argv[1],"reader")) fail_at = 1;
    if (!strcmp(argv[1],"writer")) fail_at = 2;
    stall = !strcmp(argv[1],"stall");
    prey_log_drain(10);
    if (fail_at) {
        CHECK(!prey_log_start(output));
        close(output);
        CHECK(write(2,"fallback\n",9) == 9);
        prey_log_drain(1000);
        return 0;
    }
    CHECK(prey_log_start(output));
    if (!strcmp(argv[1],"write_error")) {
        atomic_store(&fail_write, 1);
        CHECK(write(2,"lost\n",5) == 5);
        prey_log_drain(1000);
        CHECK(log_queue.done == 1 && log_queue.write_failures == 1);
        CHECK(write(2,"saved\n",6) == 6);
    } else if (!strcmp(argv[1],"retry")) {
        atomic_store(&poll_fault, INTERRUPT);
        atomic_store(&read_fault, INTERRUPT);
        CHECK(write(2,"retry\n",6) == 6);
        prey_log_drain(1000);
        CHECK(!atomic_load(&poll_fault) && !atomic_load(&read_fault));
        CHECK(atomic_load(&log_queue.state) == LOG_RUNNING);
        CHECK(write(1,"continue\n",9) == 9);
    } else if (!strcmp(argv[1],"read_error") || !strcmp(argv[1],"eof") ||
               !strcmp(argv[1],"poll_error") || !strcmp(argv[1],"persistent")) {
        CHECK(write(2,"before\n",7) == 7);
        prey_log_drain(1000);
        CHECK(atomic_load(&log_queue.done) == 1);
        if (!strcmp(argv[1],"poll_error")) atomic_store(&poll_fault, IO_ERROR);
        else if (!strcmp(argv[1],"persistent")) atomic_store(&read_fault, PERSISTENT);
        else atomic_store(&read_fault, !strcmp(argv[1],"eof") ? END_OF_PIPE : IO_ERROR);
        CHECK(write(2,"unread\n",7) == 7);
        prey_log_drain(1000);
        CHECK(atomic_load(&log_queue.state) == LOG_OFF);
        CHECK(write(1,"stdout\n",7) == 7 && write(2,"stderr\n",7) == 7);
        /* More than the pipe capacity through each descriptor. The subprocess
         * deadline catches a dead reader even if a small write would succeed. */
        char block[4096];
        memset(block,'x',sizeof block);
        for (int i=0;i<514;i++) CHECK(write(1+i%2,block,sizeof block) == sizeof block);
        _Exit(0);
    } else if (stall) {
        CHECK(write(2,"first\n",6) == 6);
        while (!atomic_load(&blocked)) nanosleep(&(struct timespec){0,1000000},NULL);
#ifdef _WIN32
        /* On a saturated build host a preempted producer can lose a full
         * scheduler quantum. Give just the timed producer a one-step boost. */
        int priority = GetThreadPriority(GetCurrentThread());
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
        int64_t start = log_ns(), worst = 0;
        int late = 0;
        /* More than a 1 MiB pipe, in writes below PIPE_BUF. Even when the
         * file is blocked the reader must keep making forward progress. */
        for (int i=0; i<16000; i+=32) {
            char msg[3000];
            int n = 0;
            for (int j=i; j<i+32; ++j)
                n += snprintf(msg+n,sizeof msg-n,"%06d %080d\n",j,j);
            int64_t before = log_ns();
            CHECK(write(2,msg,n) == n);
            int64_t elapsed = log_ns()-before;
            if (elapsed > worst) worst = elapsed;
            late += elapsed >= 5000000;
            if (i%2048 == 0) nanosleep(&(struct timespec){0,1000000},NULL);
        }
#ifdef _WIN32
        SetThreadPriority(GetCurrentThread(), priority);
#endif
        CHECK(log_ns()-start < 1000000000);
        prey_log_drain(40);
        CHECK(atomic_load(&log_queue.done) == 0);
        prey_log_drain(5000);
        CHECK(atomic_load(&log_queue.done) == 2);
        fprintf(stderr, "recovered\n");
        fflush(stderr);
        char report[100];
        int n = snprintf(report,sizeof report,"worst_ns=%lld late=%d\n",(long long)worst,late);
        CHECK(write(1,report,n) == n);
    } else {
        for (int i=0; i<6000; ++i) {
            char msg[100];
            int n = snprintf(msg,sizeof msg,"%06d %080d\n",i,i);
            CHECK(write(1+i%2,msg,7) == 7);
            CHECK(write(1+i%2,msg+7,n-7) == n-7);
            if (i%500 == 499) prey_log_drain(1000);
        }
        CHECK(write(2,"unterminated",12) == 12);
    }
    prey_log_drain(2000);
    CHECK(atomic_load(&log_queue.done) == atomic_load(&log_queue.requested));
    _Exit(0);
}
"""


def harness_source():
    app = (ROOT / "android/app/app.c").read_text(encoding="utf-8")
    start = app.index("static void prepare_native_log(")
    setup = app[start:app.index("\n}", start)+2]
    return "#define _GNU_SOURCE\n" + SHIM + HARNESS.replace("/* APP_LOG_SETUP */", setup)


def test_dialog_callbacks_do_not_drain():
    app = (ROOT / "android/app/app.c").read_text(encoding="utf-8")
    for name in ("edition", "mooncrash"):
        body = app.split(f"void prey_android_{name}_unavailable(void) {{", 1)[1].split("\n}", 1)[0]
        assert "notify_activity(" in body and "prey_log_drain(" not in body


def test_async_log(tmp_path):
    source = tmp_path / "test.c"
    source.write_text(harness_source(), encoding="utf-8")
    binary = tmp_path / ("async.exe" if os.name == "nt" else "async")
    cc = [shutil.which("zig") or "zig", "cc"] if os.name == "nt" else ["cc", "-pthread"]
    subprocess.run([*cc, "-std=c11", "-O2", "-I", ROOT, source, "-o", binary],
                   check=True, timeout=40)

    def run(mode):
        path = tmp_path / (mode + ".log")
        subprocess.run([binary, mode, path], check=True, timeout=10,
                       env=dict(os.environ, PREY_PORT_DIR=str(tmp_path)))
        return path.read_bytes()

    for mode in ("pipe", "reader", "writer"):
        assert run(mode) == b"fallback\n"
    native = tmp_path / "native.log"
    native.write_bytes(b"old process\n")
    assert run("restart") == b""
    assert native.read_bytes() == b"activity one\nactivity two\n"
    assert (tmp_path / "native.log.previous").read_bytes() == b"old process\n"
    assert not (tmp_path / "native.log.previous2").exists()
    assert run("retry") == b"retry\ncontinue\n"
    assert run("write_error") == b"saved\n"
    for mode in ("read_error", "eof", "poll_error", "persistent"):
        assert run(mode) == b"before\nstdout\nstderr\n" + b"x" * (514 * 4096)
    lines = [f"{i:06d} {i:080d}\n".encode() for i in range(16000)]
    assert run("order") == b"".join(lines[:6000]) + b"unterminated"
    output = run("stall").splitlines(keepends=True)
    assert output[0] == b"first\n"
    kept = [line for line in output if line[:1].isdigit()]
    assert kept and kept == lines[:len(kept)]
    assert len(output) == len(kept) + 5
    assert output[-2] == b"recovered\n"
    expected = sum(map(len, lines[len(kept):]))
    assert expected and f"PREY_LOG event=dropped bytes={expected}\n".encode() in output
    slow = next(l for l in output if l.startswith(b"PREY_LOG event=slow_write"))
    assert int(re.fullmatch(rb"PREY_LOG event=slow_write ms=(\d+) bytes=6\n", slow)[1]) >= 2990
    worst, late = map(int, re.fullmatch(rb"worst_ns=(\d+) late=(\d+)\n", output[-1]).groups())
    print(f"max producer call {worst} ns, {late} of 500 over 5 ms, dropped {expected} bytes")
    # The file stalls for 3 s: a producer that waits for it is late by that much.
    # A busy build host may preempt a few calls for a scheduler quantum each.
    assert worst < 500_000_000 and late <= 5
