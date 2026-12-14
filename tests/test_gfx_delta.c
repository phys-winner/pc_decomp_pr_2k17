#define _POSIX_C_SOURCE 200809L
#include "prey_gfx_delta.h"
#include "prey_gfx_mods.inc"
#include "prey_whiplash_gfx_mods.inc"
#include <assert.h>
#include <stdio.h>
#include <time.h>

static double now(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec+t.tv_nsec/1e9;
}
static uint8_t *load(const char *dir, const char *name, size_t *n) {
    char path[2048]; snprintf(path,sizeof path,"%s/%s",dir,name);
    FILE *f=fopen(path,"rb"); assert(f);
    assert(!fseek(f,0,SEEK_END)); long length=ftell(f); assert(length>=0);
    *n=(size_t)length; rewind(f);
    uint8_t *p=malloc(*n+1); assert(p);
    assert(fread(p,1,*n,f)==*n); fclose(f); return p;
}
static void fuzz_stream(const uint8_t *original, size_t length, const uint8_t *stream,
                        size_t size, size_t output_size, int exhaustive) {
    uint8_t *out=malloc(output_size), *copy=malloc(size); assert(out&&copy);
    size_t stride=exhaustive ? 1 : size/32+1;
    for (size_t i=0;i<size;i+=stride) {
        (void)gfx_delta_decode(original,length,stream,i,out,output_size);
        for (unsigned bit=0;bit<8;++bit) {
            memcpy(copy,stream,size); copy[i]^=1u<<bit;
            (void)gfx_delta_decode(original,length,copy,size,out,output_size);
        }
    }
    free(copy); free(out);
}
static void unit(void) {
    const uint8_t original[]="abcdefghijklmnop";
    /* copy(0,4), insert(2), prefix-copy(0,4), xor(4,2) */
    const uint8_t stream[]={17,0,8,'X','Y',18,0,11,4,1,2};
    uint8_t out[12];
    const uint8_t expected[]={'a','b','c','d','X','Y','a','b','c','d','d','d'};
    assert(gfx_delta_decode(original,16,stream,sizeof stream,out,sizeof out));
    assert(!memcmp(out,expected,sizeof out));
    fuzz_stream(original,16,stream,sizeof stream,sizeof out,1);
    const uint8_t overflow[]={0xff,0xff,0xff,0xff,0xff};
    const uint8_t zero[]={0};
    const uint8_t overlap[]={18,0};
    assert(!gfx_delta_decode(original,16,overflow,sizeof overflow,out,sizeof out));
    assert(!gfx_delta_decode(original,16,zero,sizeof zero,out,sizeof out));
    assert(!gfx_delta_decode(original,16,overlap,sizeof overlap,out,sizeof out));
    /* Pack corruption exercises allocation, base64, inflate and final hash checks. */
    GfxPack pack={gfx_delta_encoded,sizeof(gfx_delta_encoded)-1,gfx_delta_dictionary_size,gfx_delta_dictionary_compressed_size,NULL,PTHREAD_MUTEX_INITIALIZER};
    GfxMod mod={"fixture",16,0,12,0,NULL}; GfxDelta delta={0,12,12};
    mod.hash=gfx_hash(original,16); mod.new_hash=gfx_hash(expected,12); mod.delta=&delta;
    char *bad=malloc(pack.encoded_size); assert(bad); memcpy(bad,pack.encoded,pack.encoded_size);
    pack.encoded=bad;
    for (size_t i=0;i<pack.encoded_size;i+=pack.encoded_size/32+1) {
        char save=bad[i]; bad[i]='!'; assert(!gfx_restore(&mod,&pack,original,16)); bad[i]=save;
        free(pack.decoded); pack.decoded=NULL;
    }
    for (size_t n=0;n<64;++n) { pack.encoded_size=n; assert(!gfx_restore(&mod,&pack,original,16)); }
    free(bad); pthread_mutex_destroy(&pack.lock);
    puts("GFX_DELTA_UNIT_OK");
}
static void movies(const GfxMod *mods, size_t count, GfxPack *pack, const char *dump, const char *work) {
    double sum=0, maximum=0;
    for (size_t i=0;i<count;++i) {
        const GfxMod *mod=&mods[i]; size_t length, expected_size;
        uint8_t *original=load(dump,mod->name,&length), *expected=load(work,mod->name,&expected_size);
        double start=now(); uint8_t *out=gfx_restore(mod,pack,original,length); double cold=now()-start;
        assert(out && expected_size==mod->new_len && !memcmp(out,expected,expected_size)); free(out);
        sum+=cold; if (cold>maximum) maximum=cold;
        start=now();
        for (int repeat=0;repeat<20;++repeat) { out=gfx_restore(mod,pack,original,length); assert(out); free(out); }
        double warm=(now()-start)/20;
        printf("GFX_TIMING %s cold_ms=%.3f warm_ms=%.3f\n",mod->name,cold*1000,warm*1000);
        original[length/2]^=1; assert(!gfx_restore(mod,pack,original,length)); original[length/2]^=1;
        assert(!gfx_restore(mod,pack,original,length-1));
        GfxMod wrong=*mod; wrong.new_hash^=1; assert(!gfx_restore(&wrong,pack,original,length));
        GfxDelta bad=*mod->delta; bad.offset=UINT32_MAX; wrong=*mod; wrong.delta=&bad;
        assert(!gfx_restore(&wrong,pack,original,length));
        uint8_t *stream=gfx_inflate_frame(pack,mod->delta->offset,mod->delta->compressed_size,mod->delta->size,pack->decoded,pack->dictionary_size);
        assert(stream); fuzz_stream(original,length,stream,mod->delta->size,mod->new_len,0); free(stream);
        if (i==0) {
            char *encoded=malloc(pack->encoded_size); assert(encoded);
            memcpy(encoded,pack->encoded,pack->encoded_size);
            for (size_t sample=0;sample<32;++sample) {
                size_t at=((size_t)mod->delta->offset+sample*(mod->delta->compressed_size/32))*4/3;
                char save=encoded[at]; encoded[at]^=1;
                GfxPack trial={encoded,pack->encoded_size,pack->dictionary_size,pack->dictionary_compressed_size,NULL,PTHREAD_MUTEX_INITIALIZER};
                out=gfx_restore(mod,&trial,original,length);
                if (out) { assert(!memcmp(out,expected,expected_size)); free(out); }
                free(trial.decoded); pthread_mutex_destroy(&trial.lock); encoded[at]=save;
            }
            for (size_t cut=0;cut<mod->delta->compressed_size;cut+=mod->delta->compressed_size/32+1) {
                GfxDelta shortened=*mod->delta; shortened.compressed_size=(uint32_t)cut;
                GfxMod truncated=*mod; truncated.delta=&shortened;
                assert(!gfx_restore(&truncated,pack,original,length));
            }
            free(encoded);
        }
        free(original); free(expected);
    }
    printf("GFX_DELTA_MOVIES_OK count=%zu cold_total_ms=%.3f cold_max_ms=%.3f\n",count,sum*1000,maximum*1000);
}
int main(int argc, char **argv) {
    unit();
    if (argc==5) {
        GfxPack pack={gfx_delta_encoded,sizeof(gfx_delta_encoded)-1,gfx_delta_dictionary_size,gfx_delta_dictionary_compressed_size,NULL,PTHREAD_MUTEX_INITIALIZER};
        movies(gfx_mods,sizeof gfx_mods/sizeof *gfx_mods,&pack,argv[1],argv[2]);
        free(pack.decoded); pack.decoded=NULL; /* Each edition includes its cold dictionary cost. */
        movies(whiplash_gfx_mods,sizeof whiplash_gfx_mods/sizeof *whiplash_gfx_mods,&pack,argv[3],argv[4]);
        free(pack.decoded); pthread_mutex_destroy(&pack.lock);
    }
    return 0;
}
