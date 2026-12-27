/* Compiled with the actual restricted walk and its resume fragment. */
#include "cpu64.h"
#include <stdio.h>
#include <time.h>
#include <float.h>
typedef void (*PreyGuestFn)(CPU *);
void oracle_walk(CPU *), oracle_resume(CPU *);
static PreyGuestFn hot_raw(uint64_t);
static int enabled=1, native_testing;
#define native_use(k) enabled
#define HOT_VA(base, moon) (MOON ? (moon) : (base))
#include "prey_native_pathfinder.inc"

#define P(x) ((uint64_t)(uintptr_t)(x))
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr,"case %u line %d: %s\n",cases,__LINE__,#x); exit(1); } } while (0)
enum { MAX_N = 65536, STRIDE = 0xe8 };
static _Alignas(16) uint8_t pool[MAX_N][STRIDE], nil[STRIDE], job[0x2c0], request[320], frame[1664];
#define work (job+0x238)
static uint64_t order[MAX_N];
static unsigned seed=28117, cases, inserted, stop, hits;
static uint8_t goal[STRIDE];
static CPU before_insert;
static uint32_t rng(void) {
    seed ^= seed<<13; seed ^= seed>>17; seed ^= seed<<5; return seed;
}

static void fake_insert(CPU *c) {
    before_insert=*c;
    ++inserted;
    wr64(c->r8,P(goal));
    c->r9=0xdead;
    c->rax=1;
    c->rsp+=8;
}
void observe_insert(CPU *c) { path_insert_entry(c); }
void record_exit(CPU *c, int tag) {
    /* Each continuation stores its own RIP on entry. */
    c->rip=PATH_WALK+(tag==1 ? 0x18d : 0x1a7);
    stop=tag;
}
static PreyGuestFn hot_raw(uint64_t va) {
    if (va==PATH_WALK) return oracle_walk;
    if (va==PATH_INSERT) return fake_insert;
    if (va==PATH_RESUME) { ++hits; return oracle_resume; }
    abort();
}

/* Use the actual node offsets, with addresses shuffled independently of
 * inorder position. Balance like a red-black tree with a partial last row. */
static uint64_t link_range(unsigned lo, unsigned hi, uint64_t parent) {
    if (lo==hi) return P(nil);
    unsigned mid=lo+(hi-lo)/2;
    uint64_t p=order[mid];
    wr64(p,link_range(lo,mid,p));
    wr64(p+8,parent);
    wr64(p+16,link_range(mid+1,hi,p));
    wr8(p+0x19,0);
    wr32(p+0x1c,1);
    wr32(p+0x20,47);
    wr32(p+0x24,mid+1);
    wr32(p+0x28,0);
    return p;
}
static void tree(unsigned n) {
    for (unsigned i=0;i<n;++i) {
        unsigned j=rng()%(i+1);
        order[i]=order[j];
        order[j]=P(pool[i]);
    }
    wr8(P(nil)+0x19,1);
    wr64(P(nil),n ? order[0] : P(nil));
    wr64(P(nil)+8,link_range(0,n,P(nil)));
    wr64(P(nil)+16,n ? order[n-1] : P(nil));
    wr64(P(work)+0x50,P(nil));
    wr64(P(work)+0x58,n);
    for (unsigned i=0;i<n;++i) wrss(order[i]+0xe0,(float)(rng()%127));
}

static CPU setup(unsigned match) {
    CPU c={0};
    for (unsigned i=0;i<sizeof frame;++i) frame[i]=(uint8_t)rng();
    for (int i=0;i<16;++i)
        for (int j=0;j<4;++j) c.xmm[i].u32[j]=rng();
    c.rsp=P(frame)+32;
    c.rbp=c.rsp+0x100;
    c.r12=P(request);
    c.r14=P(work);
    c.r13=rng(); c.r15=rng(); c.r9=rng();
    c.r8=c.xmm[10].u32[2];
    c.xmm[9].f32[0]=FLT_MAX;
    for (unsigned k=0;k<3;++k) wr32(c.r12+0x14+4*k,c.xmm[10].u32[k]+(match==k));
    wrxm(c.rbp-0x68,c.xmm[10]);
    return c;
}

static void check(CPU initial) {
    uint8_t saved[sizeof frame], ref[sizeof frame], output[sizeof goal];
    ++cases;
    memset(goal,0x55,sizeof goal);
    memcpy(saved,frame,sizeof frame);
    CPU a=initial,b=initial;
    stop=inserted=0;
    oracle_walk(&a);
    unsigned want=inserted, end=stop;
    CPU call=before_insert;
    REQUIRE(end && want<=1);
    memcpy(ref,frame,sizeof frame);
    memcpy(output,goal,sizeof goal);
    memcpy(frame,saved,sizeof frame);
    memset(goal,0x55,sizeof goal);
    stop=inserted=0;
    path_walk_entry(&b);
    REQUIRE(stop==end && inserted==want);
    REQUIRE(!want || !memcmp(&call,&before_insert,sizeof call));
    REQUIRE(!memcmp(&a,&b,sizeof a));
    REQUIRE(!memcmp(ref,frame,sizeof frame));
    REQUIRE(!memcmp(output,goal,sizeof goal));
    if (!MUTATE) REQUIRE(path_trials!=-2);
}

static void check_damaged_links(void) {
    uint64_t root=rd64(P(nil)+8), left=rd64(root), right=rd64(root+16);
    unsigned prev=hits;
    PathPick pick={0x1234,17}, saved=pick;
    REQUIRE(!path_minimum(0,10001,FLT_MAX,&pick));
    REQUIRE(pick.value==saved.value && pick.cost==saved.cost);
    /* The original starts at head.left and never needs head.parent. */
    wr64(P(nil)+8,0);
    check(setup(2));
    REQUIRE(hits==prev && !path_minimum(P(nil),10001,FLT_MAX,&pick));
    wr64(P(nil)+8,root);
    /* root.left is also unused by this inorder successor walk. */
    wr64(root,0);
    check(setup(2));
    REQUIRE(hits==prev && !path_minimum(P(nil),10001,FLT_MAX,&pick));
    wr64(root,root);
    check(setup(2));
    REQUIRE(hits==prev && !path_minimum(P(nil),10001,FLT_MAX,&pick));
    wr64(root,left);
    /* A null right link faults in the original: exercise only rejection. */
    wr64(root+16,0);
    REQUIRE(!path_minimum(P(nil),10001,FLT_MAX,&pick));
    wr64(root+16,right);
    uint8_t marker=rd8(left+0x19);
    wr8(left+0x19,1);
    REQUIRE(!path_minimum(P(nil),10001,FLT_MAX,&pick));
    wr8(left+0x19,marker);
    wr8(root+0x19,1);
    REQUIRE(!path_minimum(P(nil),10001,FLT_MAX,&pick));
    wr8(root+0x19,0);
    REQUIRE(pick.value==saved.value && pick.cost==saved.cost);
}

/* Generate cost snapshots from six-connected grids. A sealed plane in
 * alternate cases prevents reaching the far corner. Index keys stay sorted. */
static void grid(int sealed) {
    enum { W=12, H=10, D=8, N=W*H*D };
    int dist[N], queue[N], front=0, back=1;
    for (int i=0;i<N;++i) dist[i]=(rng()%8==0 || (sealed && i%W==W/2)) ? -2 : -1;
    dist[0]=0; queue[0]=0;
    while (front<back) {
        int p=queue[front++];
        int neighbor[]={p-1,p+1,p-W,p+W,p-W*H,p+W*H};
        for (int k=0;k<6;++k) {
            int v=neighbor[k];
            if (v<0 || v>=N || dist[v]!=-1) continue;
            if ((k<2 && p/W!=v/W) || (k<4 && p/(W*H)!=v/(W*H))) continue;
            dist[v]=dist[p]+1;
            queue[back++]=v;
        }
    }
    if (sealed) REQUIRE(dist[N-1]<0);
    tree(back);
    int j=0;
    for (int i=0;i<N;++i) if (dist[i]>=0) {
        uint64_t p=order[j++];
        wr32(p+0x24,i+1);
        int h=W+H+D-3-i%W-i/W%H-i/(W*H);
        wrss(p+0xe0,(float)(dist[i]+h));
    }
    check(setup(2));
}

static void bench(unsigned n) {
    tree(n);
    CPU start=setup(2);
    unsigned reps=4000000/n;
    double samples[2][5];
    uint64_t ref=0;
    for (int pass=0;pass<10;++pass) {
        int fast=(pass^(pass>>1))&1;
        clock_t t=clock();
        uint64_t sum=0;
        for (unsigned i=0;i<reps;++i) {
            CPU c=start;
            if (fast) path_walk_entry(&c); else oracle_walk(&c);
            sum+=before_insert.r9;
        }
        double ns=(clock()-t)*1e9/CLOCKS_PER_SEC/n/reps;
        int pos=pass/2;
        while (pos && samples[fast][pos-1]>ns) {
            samples[fast][pos]=samples[fast][pos-1]; --pos;
        }
        samples[fast][pos]=ns;
        if (!pass) ref=sum;
        else REQUIRE(ref==sum);
    }
    printf("moon=%d n=%u lift=%.2f kernel=%.2f ns/node\n",MOON,n,samples[0][2],samples[1][2]);
}

int main(void) {
    if (getenv("PREY_NATIVE_BENCH_ONLY")) {
        path_trials=PATH_TRIALS;
        bench(128); bench(1024); bench(10001); bench(32768); bench(MAX_N);
        return 0;
    }
    tree(10001);
    enabled=0; check(setup(2)); enabled=1;
    native_testing=1; check(setup(0)); native_testing=0;
    REQUIRE(!path_trials && !hits);
    if (!MUTATE) {
        check_damaged_links();
        REQUIRE(!path_trials && !hits);
    }
    check(setup(2));
    if (MUTATE) {
        REQUIRE(path_trials==-2);
        for (int i=0;i<50;++i) check(setup(1));
        REQUIRE(!hits && path_trials==-2);
        puts("mutation rejected permanently");
        return 0;
    }
    for (int i=1;i<PATH_TRIALS;++i) check(setup(i%3));
    REQUIRE(path_trials==PATH_TRIALS && !hits);
    check_damaged_links();
    REQUIRE(path_trials==PATH_TRIALS && !hits);
    CPU trace=setup(2);
    uint64_t e=trace.rbp+0x3f8;
    wr64(e,HOT_VA(0x1805FF727ull,0x180619AE7ull));
    wr64(e+0xf0,HOT_VA(0x180631FDEull,0x18064D68Eull));
    wr64(e+0x18,P(job)+0x220); wr64(e+0x20,P(job)+0x188);
    wr32(P(job)+0x9c,123);
    path_trace=1;
    check(trace);
    path_trace=0;
    REQUIRE(hits==1);
    for (unsigned n=0;n<150;++n) {
        tree(n);
        check(setup(n%3));
        check(setup(3));
        for (unsigned i=0;i<n;++i) wrss(order[i]+0xe0,FLT_MAX);
        check(setup(1));
        if (!n) continue;
        for (unsigned i=0;i<n;++i) wrss(order[i]+0xe0,i%2 ? -0.0f : 0.0f);
        check(setup(2));
        REQUIRE(before_insert.r9==order[0]+0x40);
        REQUIRE(before_insert.xmm[9].u32[0]==(n%2 ? 0u : 0x80000000u));
        wrss(order[n/2]+0xe0,NAN);
        check(setup(1));
        wrss(order[n/2]+0xe0,-INFINITY);
        check(setup(1));
        CPU c=setup(0);
        c.xmm[9].f32[0]=NAN;
        check(c);
    }
    for (int i=0;i<200;++i) grid(i%2);
    for (int i=0;i<80;++i) {
        unsigned n=10001+rng()%30000;
        tree(n); check(setup(2));
        /* Persisted job, unchanged tree structure but changed costs. */
        wrss(order[rng()%n]+0xe0,-100);
        check(setup(2));
        wrss(order[rng()%n]+0xe0,NAN);
        check(setup(2));
    }
    /* A diagnostic count mismatch must replay once before any writes. */
    tree(10001);
    unsigned prev=hits;
    wr64(P(work)+0x58,10000);
    check(setup(2));
    REQUIRE(hits==prev);
    tree(MAX_N); check(setup(2));
    printf("cases=%u fast=%u\n",cases,hits);
    /* Timing loops are opt-in; retain the maximum-size check above. */
    if (getenv("PREY_NATIVE_BENCH")) {
        bench(128); bench(1024); bench(10001); bench(32768); bench(MAX_N);
    }
    return 0;
}
