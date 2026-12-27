/* PREY_STALL-only, best-effort snapshots. No guest calls, writes or guest locks.
 * process_vm_readv makes corrupt/stale/unmapped pointers return an error.
 * Samples race the running guest; consistency=best_effort is intentional. */
#include <sys/uio.h>

static int stall_grid_read(uint64_t address, void *out, size_t bytes) {
    if (address < 4096 || address > INT64_MAX - bytes) return 0;
    struct iovec local={out,bytes},remote={(void *)(uintptr_t)address,bytes};
    ssize_t got;
    do { got = process_vm_readv(getpid(),&local,1,&remote,1,0); } while (got < 0 && errno == EINTR);
    return got == (ssize_t)bytes;
}
static uint64_t stall_grid_u64(const unsigned char *p) { uint64_t v; memcpy(&v,p,8); return v; }
static uint32_t stall_grid_u32(const unsigned char *p) { uint32_t v; memcpy(&v,p,4); return v; }
static void stall_grid_blob(const char *tag, int tid, const char *kind,
                            uint64_t address, unsigned bytes) {
    unsigned char data[1024];
    if (bytes > sizeof data) bytes = sizeof data;
    if (!stall_grid_read(address,data,bytes)) {
        fprintf(stderr,"PREY_GRID %s tid=%d %s=0x%" PRIx64 " unreadable\n",tag,tid,kind,address);
        return;
    }
    for (unsigned off=0; off<bytes; off+=32) {
        char line[256]; int n=snprintf(line,sizeof line,
            "PREY_GRID %s tid=%d %s=0x%" PRIx64 "+%x:",tag,tid,kind,address,off);
        for (unsigned j=off; j<off+32 && j+4<=bytes; j+=4)
            n+=snprintf(line+n,sizeof line-(size_t)n," %08" PRIx32,stall_grid_u32(data+j));
        fprintf(stderr,"%s\n",line);
    }
}
static void stall_grid_entity(const char *tag,int tid,const char *kind,uint64_t p) {
    unsigned char b[0x60];
    if (!stall_grid_read(p,b,sizeof b)) {
        fprintf(stderr,"PREY_GRID %s tid=%d %s=0x%" PRIx64 " unreadable\n",tag,tid,kind,p); return;
    }
    fprintf(stderr,"PREY_GRID %s tid=%d %s=0x%" PRIx64
        " vtbl=%" PRIx64 " buddy=%" PRIx64 " qflags=%08" PRIx32
        " id=%08" PRIx32 " lock48=%08" PRIx32 " flags58=%08" PRIx32 "\n",
        tag,tid,kind,p,stall_grid_u64(b),stall_grid_u64(b+0x38),stall_grid_u32(b+0x40),
        stall_grid_u32(b+0x44),stall_grid_u32(b+0x48),stall_grid_u32(b+0x58));
}
static void stall_grid_chain(const char *tag,int tid,const char *kind,
                             uint64_t pool,uint32_t capacity,uint32_t index) {
    uint32_t seen[64]; unsigned n=0;
    for (; index && n<64; ++n) {
        for (unsigned j=0;j<n;++j) if (seen[j]==index) {
            fprintf(stderr,"PREY_GRID %s tid=%d %s cycle index=%u first=%u steps=%u consistency=best_effort\n",
                tag,tid,kind,index,j,n); return;
        }
        if (index >= capacity || index > 0xfffff || pool > INT64_MAX-24ull*index) {
            fprintf(stderr,"PREY_GRID %s tid=%d %s invalid index=%u capacity=%u\n",tag,tid,kind,index,capacity); return;
        }
        unsigned char node[24]; uint64_t address=pool+24ull*index;
        if (!stall_grid_read(address,node,sizeof node)) {
            fprintf(stderr,"PREY_GRID %s tid=%d %s unreadable index=%u address=%" PRIx64 "\n",
                tag,tid,kind,index,address); return;
        }
        uint64_t bits=stall_grid_u64(node),entity=stall_grid_u64(node+12);
        fprintf(stderr,"PREY_GRID %s tid=%d %s node=%u raw=%016" PRIx64 ":%08" PRIx32
            ":%016" PRIx64 ":%08" PRIx32 " next=%u prev=%u link40=%u class=%u\n",
            tag,tid,kind,index,bits,stall_grid_u32(node+8),entity,stall_grid_u32(node+20),
            (uint32_t)(bits&0xfffff),(uint32_t)((bits>>20)&0xfffff),
            (uint32_t)((bits>>40)&0xfffff),(unsigned)((bits>>60)&7));
        if (n<2 && entity) stall_grid_entity(tag,tid,"node_entity",entity);
        seen[n]=index; index=(uint32_t)(bits&0xfffff);
    }
    fprintf(stderr,"PREY_GRID %s tid=%d %s %s steps=%u next=%u\n",tag,tid,kind,index?"limit":"end",n,index);
}
static void stall_grid_dump(const char *tag,int tid,const CPU *live) {
    /* The caller owns this CPU copy, captured while its thread was pinned. */
    CPU c = *live;
    fprintf(stderr,"PREY_REG %s tid=%d rip=%" PRIx64 " rsp=%" PRIx64 " rbp=%" PRIx64
        " rax=%" PRIx64 " rbx=%" PRIx64 " rcx=%" PRIx64 " rdx=%" PRIx64
        " rsi=%" PRIx64 " rdi=%" PRIx64 " r8=%" PRIx64 " r9=%" PRIx64
        " r10=%" PRIx64 " r11=%" PRIx64 " r12=%" PRIx64 " r13=%" PRIx64
        " r14=%" PRIx64 " r15=%" PRIx64 " consistency=best_effort\n",
        tag,tid,c.rip,c.rsp,c.rbp,c.rax,c.rbx,c.rcx,c.rdx,c.rsi,c.rdi,c.r8,c.r9,
        c.r10,c.r11,c.r12,c.r13,c.r14,c.r15);
    const int base=prey_edition_is_base();
    const uint64_t query=base?UINT64_C(0x180B9D583):UINT64_C(0x180BBB713);
    const uint64_t wait=base?UINT64_C(0x180BA8560):UINT64_C(0x180BC6670);
    const uint64_t physics=base?UINT64_C(0x180BB9AAC):UINT64_C(0x180BD7C1C);
    int in_query=c.rip==query || (c.rip>=(base?UINT64_C(0x180BA6830):UINT64_C(0x180BC4940)) && c.rip<wait);
    /* The render object job (0x180EE4B10) spins on an object's lock at +0x268 (seen once, its writer byte was garbage):
     * the object, the view's list, the job's frame and the list entry it took the object from. */
    if (base && c.rip==UINT64_C(0x180EE9190) && c.rdi==c.r13+0x268) {
        unsigned char list[0x38]; uint32_t index;
        stall_grid_blob(tag,tid,"object",c.r13,0x270);
        stall_grid_blob(tag,tid,"object_list",c.r12+0x1110,sizeof list);
        stall_grid_blob(tag,tid,"object_frame",c.rsp,0x158);
        if (!stall_grid_read(c.r12+0x1110,list,sizeof list) || !stall_grid_read(c.rsp+0x40,&index,4) || index>0x100000) return;
        for (unsigned at=0;at+8<=sizeof list;at+=8) {
            uint64_t entries=stall_grid_u64(list+at),object;   /* the pointer's place in the list is not known for sure */
            if (entries<0x10000 || !stall_grid_read(entries+24ull*index,&object,8)) continue;
            fprintf(stderr,"PREY_GRID %s tid=%d object_entry list+0x%x index=%u\n",tag,tid,at,index);
            stall_grid_blob(tag,tid,"object_entry",entries+24ull*index,24);
            if (object!=c.r13) stall_grid_blob(tag,tid,"object_first",object,0x270);
        }
        return;
    }
    if (!in_query && c.rip!=wait && c.rip!=physics) return;
    stall_grid_blob(tag,tid,"stack",c.rsp,1024);
    /* The constructor publishes the address of the query lock in this global.
     * Dump both it and the candidate register value; a stale RIP proves neither. */
    uint64_t alias=0,world=0; unsigned bias=base?8:0;
    uint64_t slot=GVA(base?UINT64_C(0x182889DD0):UINT64_C(0x182A03360));
    if (stall_grid_read(slot,&alias,8) && alias>=0x578c-bias) world=alias-(0x578c-bias);
    uint64_t candidate=c.rip==wait?c.rbx:c.rip==physics?c.r12:c.r14;
    fprintf(stderr,"PREY_GRID %s tid=%d edition=%s global_lock=%" PRIx64
        " world=%" PRIx64 " candidate=%" PRIx64 "\n",tag,tid,base?"base":"whiplash",alias,world,candidate);
    if (candidate && candidate!=world) {
        stall_grid_blob(tag,tid,"candidate_locks",candidate+0x5758-bias,112);
        stall_grid_blob(tag,tid,"candidate_grid",candidate+0x368-bias,192);
        unsigned char check[16];
        if (in_query && stall_grid_read(candidate+0x3c8-bias,check,sizeof check) &&
            stall_grid_u32(check+8)>0 && stall_grid_u32(check+8)<=0x100000) {
            world=candidate;
            fprintf(stderr,"PREY_GRID %s tid=%d using_register_world=%" PRIx64 " consistency=best_effort\n",tag,tid,world);
        }
    }
    if (!world) return;
    stall_grid_blob(tag,tid,"locks",world+0x5758-bias,112);
    stall_grid_blob(tag,tid,"grid",world+0x368-bias,192);
    stall_grid_blob(tag,tid,"callback_tid",world+0x10f0-bias,4);
    stall_grid_blob(tag,tid,"query_state",world+0x43c-bias,32);
    stall_grid_blob(tag,tid,"query_cache4",world+0x5650-bias,32);
    if (!in_query) return;
    stall_grid_entity(tag,tid,"rbx_entity",c.rbx);
    stall_grid_entity(tag,tid,"r10_entity",c.r10);
    unsigned char fields[0x80];
    if (!stall_grid_read(world+0x368-bias,fields,sizeof fields)) return;
    uint64_t pool=stall_grid_u64(fields+0x60),grid=stall_grid_u64(fields+0x58);
    uint32_t capacity=stall_grid_u32(fields+0x68);
    if (!capacity || capacity>0x100000) return;
    stall_grid_chain(tag,tid,"esi_chain",pool,capacity,(uint32_t)c.rsi);
    uint32_t x=0,y=(uint32_t)c.r12,head=0;
    if (!stall_grid_read(c.rsp+0x68,&x,4)) return;
    uint32_t nx=stall_grid_u32(fields+0x1c),ny=stall_grid_u32(fields+0x20);
    uint32_t sx=stall_grid_u32(fields+0x24),sy=stall_grid_u32(fields+0x28);
    uint32_t wrap=stall_grid_u32(fields+0x2c),shift=stall_grid_u32(fields+0x48)&31;
    uint32_t mask=stall_grid_u32(fields+0x4c),banks=stall_grid_u32(fields+0x50);
    uint8_t mode=0;
    if (!stall_grid_read(world+0xf0,&mode,1)) return;
    uint32_t flat=x*sx+y*sy;
    if (mode&2) {
        flat=(x&(nx-1))*sx+(y&(ny-1))*sy;
        if (!(wrap || (x<nx && y<ny))) flat=nx*ny;
    }
    int64_t region=(((int64_t)(int32_t)flat>>6)&((int64_t)(int32_t)~banks>>6))|
                    ((int64_t)(int32_t)(flat&mask)>>3);
    unsigned cell=(flat&mask&7)+(((flat>>shift)&7)*8);
    uint64_t block=0;
    if (grid>INT64_MAX || region<0 || (uint64_t)region>(INT64_MAX-grid)/8) return;
    if (!stall_grid_read(grid+8*(uint64_t)region,&block,8)) return;
    if (block && !stall_grid_read(block+4*cell,&head,4)) return;
    fprintf(stderr,"PREY_GRID %s tid=%d cell x=%d y=%d flat=%u region=%" PRId64
        " slot=%u block=%" PRIx64 " head=%u\n",tag,tid,(int32_t)x,(int32_t)y,flat,region,cell,block,head);
    stall_grid_chain(tag,tid,"head_chain",pool,capacity,head);
}
