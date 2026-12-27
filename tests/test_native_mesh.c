/* Compiled by test_native_mesh.py alongside the unmodified restricted bodies. */
#include "cpu64.h"
#include <stdio.h>
#include <time.h>

typedef void (*PreyGuestFn)(CPU *);
void oracle_init(void);
PreyGuestFn hot_raw(uint64_t);
#define HOT_VA(base, moon) (MOON ? (moon) : (base))
static int enabled = 1, native_testing;
#define native_use(k) enabled
#include "same_exit.inc"
#include "read_counter.inc"
#include "prey_native_mesh.inc"

#define PTR(x) ((uint64_t)(uintptr_t)(x))
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr,"FAIL line %d case %u: %s\n",__LINE__,iteration,#x); exit(1); } } while (0)
static unsigned iteration, seed = 97531;
static uint32_t random32(void) {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

enum { N=1031, T=8, OUT=T*N+4, SIDE=32<<15 };
static _Alignas(16) uint8_t stack[8192], grid[192], tiles[T][80], tree[T+1][40];
static _Alignas(16) uint8_t triangles[N][20], nodes[7][14];
static uint16_t vertices[65536][3];
static float areas[5][2] = {{0,-1},{0,0},{0,1},{0,INFINITY},{0,NAN}};
static uint32_t box[6], point[3], span[3], result[OUT], expected[OUT];
static uint64_t e;
static void init(void);
static CPU frame(int, uint64_t, float, unsigned);
static uint64_t watched_tree, watched_tiles;
static unsigned reads;
void mesh_observe_read(uint64_t a) {
    if ((watched_tree && a-watched_tree < 4097ull*40) ||
        (watched_tiles && a-watched_tiles < 4096ull*80)) ++reads;
}

static unsigned large_root(uint8_t tree[][40], unsigned lo, unsigned hi) {
    if (lo==hi) return 4096;
    unsigned mid=(lo+hi)/2;
    wr64(PTR(tree[mid]),PTR(tree[large_root(tree,lo,mid)]));
    wr64(PTR(tree[mid])+16,PTR(tree[large_root(tree,mid+1,hi)]));
    return mid;
}

static void check_query_cost(void) {
    static _Alignas(16) uint8_t many_tree[4097][40], many_tiles[4096][80];
    ++iteration;
    for (unsigned i=0;i<4096;++i) {
        wr32(PTR(many_tree[i])+0x1c,i);
        wr32(PTR(many_tree[i])+0x20,i+1);
        memcpy(many_tiles[i],tiles[0],80);
        wr16(PTR(many_tiles[i])+40,1);
        wr16(PTR(many_tiles[i])+44,0);
    }
    many_tree[4096][0x19]=1;
    wr64(PTR(many_tree[4096])+8,PTR(many_tree[large_root(many_tree,0,4096)]));
    wr64(PTR(grid),PTR(many_tiles));
    wr64(PTR(grid)+8,4096);
    wr64(PTR(grid)+0x38,PTR(many_tree[4096]));
    for (int k=0;k<3;++k) { box[k]=0; box[k+3]=SIDE-1; }
    memset(triangles[0],0,6); memset(vertices[0],0,sizeof vertices[0]);
    CPU a=frame(0,1,0,0);
    watched_tree=PTR(many_tree); watched_tiles=PTR(many_tiles); reads=0;
    hot_raw(MESH_IDS)(&a);
    unsigned lifted=reads;
    uint32_t id=result[1];
    CPU b=frame(0,1,0,0);
    reads=0;
    mesh_entry(&b,0);
    unsigned native=reads;
    watched_tree=watched_tiles=0;
    REQUIRE(a.rax==1 && a.rax==b.rax && id==result[1] && id==0x400);
    REQUIRE(lifted && native<=2*lifted+16);
    REQUIRE(!mesh_failed && mesh_trials[0]==MESH_TRIALS);
    printf("moon=%d cost_guard tiles=4096 lift_reads=%u kernel_reads=%u\n",MOON,lifted,native);
    init();
}
static unsigned root(int lo, int hi) {
    if (lo == hi) return T;
    unsigned mid = (lo+hi)/2;
    wr64(PTR(tree[mid]), PTR(tree[root(lo,mid)]));
    wr64(PTR(tree[mid])+16, PTR(tree[root(mid+1,hi)]));
    return mid;
}

static void init(void) {
    oracle_init();
    e = PTR(stack)+sizeof stack-104;
    wr64(PTR(grid), PTR(tiles));
    wr64(PTR(grid)+8,T);
    wr64(PTR(grid)+0x38,PTR(tree[T]));
    wr64(PTR(grid)+0x48,PTR(areas));
    wr64(PTR(grid)+0x50,PTR(areas)+sizeof areas);
    for (int k=0;k<3;++k) {
        wr32(PTR(grid)+0x9c+4*k,32);
        box[k+3]=SIDE-1;
        point[k]=SIDE/2;
        span[k]=SIDE/2-1;
    }
    tree[T][0x19]=1;
    wr64(PTR(tree[T])+8,PTR(tree[root(0,T)]));
    for (int i=0;i<T;++i) {
        uint32_t key=(i&1) | ((i&2)<<10) | ((i&4)<<20);
        wr32(PTR(tree[i])+0x1c,key);
        wr32(PTR(tree[i])+0x20,i+1);
        wr32(PTR(tiles[i]),key);
        wr64(PTR(tiles[i])+8,PTR(triangles));
        wr64(PTR(tiles[i])+16,PTR(vertices));
        wr64(PTR(tiles[i])+24,PTR(nodes));
        wr16(PTR(tiles[i])+40,17);
        wr16(PTR(tiles[i])+42,1); /* Intentionally smaller than the indices. */
    }
    for (int i=0;i<65536;++i)
        for (int k=0;k<3;++k) vertices[i][k]=random32();
    for (int i=0;i<N;++i) {
        for (int j=0;j<3;++j) wr16(PTR(triangles[i])+2*j,random32()%512);
        wr32(PTR(triangles[i])+12,i%7);
    }
    wr16(PTR(triangles[7])+4,65535);
    for (int i=0;i<7;++i) {
        wr16(PTR(nodes[i]),i==0 ? 14 : i==1 || i==4 ? 6 : (2*i+1));
        for (int k=0;k<3;++k) {
            wr16(PTR(nodes[i])+2+2*k,i>=4 ? 42000 : 0);
            wr16(PTR(nodes[i])+8+2*k,i>=4 || !i ? 65535 : 40000);
        }
    }
}

static CPU frame(int closest, uint64_t limit, float area, unsigned mode) {
    memset(stack,0x55,sizeof stack);
    memset(result,0x39,sizeof result);
    CPU c={0};
    c.rbx=0x1234; c.r14=0x9876; c.rbp=123;
    c.rcx=PTR(grid); c.rsp=e;
    if (closest) {
        c.rdx=PTR(point); c.r8=PTR(span); c.r9=PTR(span+1);
        wr64(e+40,PTR(span+2));
        wr64(e+48,mode&1 ? 0 : PTR(result+1));
        wr64(e+56,mode&2 ? 0 : PTR(result+2));
        if (mode&4) wr64(e+56,PTR(result+1));
        if (mode&8) wr64(e+56,PTR(result));
        memcpy((void *)(uintptr_t)(e+64),&area,4);
    } else {
        c.rdx=PTR(box); c.r8=PTR(result+1); c.r9=limit;
        memcpy((void *)(uintptr_t)(e+40),&area,4);
    }
    return c;
}

static void check(int closest, uint64_t limit, float area, unsigned mode) {
    ++iteration;
    CPU a=frame(closest,limit,area,mode);
    hot_raw(closest ? MESH_CLOSEST : MESH_IDS)(&a);
    memcpy(expected,result,sizeof result);
    CPU b=frame(closest,limit,area,mode);
    mesh_entry(&b,closest);
    REQUIRE(a.rax==b.rax && test_same_exit(&a,&b) && b.rsp==e+8);
    REQUIRE(!memcmp(result,expected,sizeof result));
    if (!MUTATE) REQUIRE(!mesh_failed);
}

static void check_alias(int home) {
    uint32_t saved[6], want[6];
    uint8_t homes[32];
    ++iteration;
    memcpy(saved,box,sizeof saved);
    CPU a=frame(0,home ? 1 : 2,0,0);
    a.r8=home ? e+8 : PTR(box)+12;
    hot_raw(MESH_IDS)(&a);
    memcpy(want,box,sizeof want);
    memcpy(homes,(void *)(uintptr_t)(e+8),sizeof homes);
    memcpy(box,saved,sizeof saved);
    CPU b=frame(0,home ? 1 : 2,0,0);
    b.r8=home ? e+8 : PTR(box)+12;
    int trials=mesh_trials[0];
    mesh_entry(&b,0);
    REQUIRE(a.rax==b.rax && test_same_exit(&a,&b) && b.rsp==e+8);
    REQUIRE(!memcmp(box,want,sizeof want));
    REQUIRE(!memcmp(homes,(void *)(uintptr_t)(e+8),sizeof homes));
    REQUIRE(mesh_trials[0]==trials && !mesh_failed);
    REQUIRE(a.rax==1);
    if (home) REQUIRE(rd32(e+8)==0x400);
    memcpy(box,saved,sizeof saved);
}

static uint32_t restoring(uint64_t sum) {
    uint64_t rem=0, root=0, v=sum*2;
    for (int i=0;i<40;++i) {
        rem=rem*4+(v>>62); v<<=2;
        root*=2;
        if (rem>=root*2+1) { rem-=root*2+1; ++root; }
    }
    return root>>1;
}

static void bench(int closest) {
    /* Clock CPU time on Unix, elapsed time on Windows CRT. */
    init();
    wr16(PTR(tiles)+40,1024);
    wr16(PTR(tiles)+44,0);
    for (int k=0;k<3;++k) {
        point[k]=SIDE/2;
        span[k]=160;
        box[k]=point[k]-160;
        box[k+3]=point[k]+160;
    }
    CPU original=frame(closest,1024,0,0);
    const int repeats=closest ? 500 : 6000;
    uint64_t reference=0;
    for (int fast=0;fast<2;++fast) {
        uint64_t count=0;
        clock_t start=clock();
        for (int i=0;i<repeats;++i) {
            CPU c=original;
            if (fast) mesh_entry(&c,closest); else hot_raw(closest ? MESH_CLOSEST : MESH_IDS)(&c);
            count+=c.rax;
        }
        if (fast) REQUIRE(count==reference);
        else reference=count;
        printf("moon=%d %s %s %.2f ns/triangle checksum=%llu\n",MOON,closest?"closest":"ids",fast?"host":"lift",
            1e9*(clock()-start)/CLOCKS_PER_SEC/(1024.0*repeats),(unsigned long long)count);
    }
}

int main(void) {
    if (getenv("PREY_NATIVE_BENCH_ONLY")) {
        mesh_trials[0]=mesh_trials[1]=MESH_TRIALS;
        bench(0); bench(1);
        return 0;
    }
    init();
    enabled=0; check(0,12,0,0);
    enabled=1; native_testing=1; check(1,0,0,0);
    native_testing=0;
    REQUIRE(!mesh_trials[0] && !mesh_trials[1]);
    if (MUTATE!=1) {
        check(1,0,0,4); check(1,0,0,8);
        REQUIRE(!mesh_trials[1] && !mesh_failed);
    }
    check(0,10,0,0);
    if (MUTATE==1) {
        REQUIRE(mesh_failed);
        check(0,10,0,0);
        check(1,0,0,0);
        REQUIRE(!mesh_trials[1]);
        puts("mutation rejected and disabled");
        return 0;
    }
    if (MUTATE==2) {
        check(1,0,0,0);
        REQUIRE(mesh_failed && mesh_trials[1]==1);
        check(1,0,0,0); check(0,10,0,0);
        REQUIRE(mesh_trials[1]==1 && mesh_failed);
        puts("final store mutation rejected permanently");
        return 0;
    }
    for (int i=0;i<MESH_TRIALS;++i) {
        check(0,20,0,0); check(1,0,0,i%4);
    }
    REQUIRE(mesh_trials[0]==MESH_TRIALS && mesh_trials[1]==MESH_TRIALS);
    check(1,0,0,4); check(1,0,0,8);
    REQUIRE(mesh_trials[1]==MESH_TRIALS);
    /* Two X tiles match initially. Writing ID 0x400 over query.max.x
     * must exclude the second tile; a home-slot output must retain the ID. */
    memset(triangles[0],0,6);
    memset(vertices[0],0,sizeof vertices[0]);
    for (int i=0;i<T;++i) wr16(PTR(tiles[i])+40,1);
    for (int k=0;k<3;++k) { box[k]=0; box[k+3]=SIDE-1; }
    box[3]=2*SIDE-1;
    check_alias(1); check_alias(0);
    mesh_trials[0]=0;
    check_alias(1); check_alias(0);
    mesh_trials[0]=MESH_TRIALS;
    check_query_cost();
    init();
    for (unsigned i=0;i<100000;++i) {
        uint64_t s=mesh_square(random32())+mesh_square(random32())+mesh_square(random32());
        REQUIRE((uint32_t)mesh_distance(s)==restoring(s));
    }
    REQUIRE((uint32_t)mesh_distance(3ull<<47)==restoring(3ull<<47));
    for (unsigned n=0;n<26;++n) {
        wr16(PTR(tiles)+40,n);
        for (unsigned limit=0;limit<28;++limit) check(0,limit,0,0);
    }
    wr16(PTR(tiles)+40,N);
    check(0,0,0,0);
    check(0,UINT64_MAX,0,0);
    check(1,0,0,0);
    for (int k=0;k<3;++k) box[k+3]=2*SIDE-1;
    check(0,0,0,0); /* Y, X, Z order, including 10-bit triangle wrap */
    check(0,N+2,0,0);
    wr16(PTR(tiles)+44,7);
    wr16(PTR(tiles)+40,1);
    check(1,0,0,0); /* All BV leaves outside decoder count */
    wr16(PTR(tiles)+44,0);
    wr16(PTR(tiles)+40,2);
    memcpy(triangles[1],triangles[0],6);
    check(1,0,0,0);
    REQUIRE(expected[0]==0x39393939 && expected[5]==0x39393939);
    wr16(PTR(tiles)+40,0);
    check(1,0,0,0);
    for (int j=0;j<2500;++j) {
        static const float filters[]={0,-1,1,1.1f,NAN,INFINITY};
        float area=filters[j%6];
        for (int i=0;i<T;++i) {
            wr16(PTR(tiles[i])+40,8+random32()%80);
            wr16(PTR(tiles[i])+44,random32()%4 ? 0 : 7);
            wr32(PTR(tree[i])+0x20,random32()%9 ? i+1 : 0);
        }
        for (int k=0;k<3;++k) {
            point[k]=random32()%(2*SIDE);
            span[k]=random32()%(SIDE/2);
            box[k]=point[k]-span[k];
            box[k+3]=point[k]+span[k];
            if (j%10==0) box[k+3]=point[k]-span[k]-1;
            if (j%17==0) box[k+3]=box[k]=(uint32_t)vertices[0][k]*16;
        }
        for (int i=0;i<48;++i) {
            wr16(PTR(triangles[i])+2*(j%3),random32());
            wr32(PTR(triangles[i])+12,random32()%8);
        }
        check(0,random32()%200,area,j);
        check(1,0,area,j%4);
    }
    printf("passed %u cases\n",iteration);
    /* Timing loops are opt-in; all differential cases above always run. */
    if (getenv("PREY_NATIVE_BENCH")) { bench(0); bench(1); }
    return 0;
}
