/* Original-dependent GFx differences. No guest state; also tested on the host. */
#ifndef PREY_GFX_DELTA_H
#define PREY_GFX_DELTA_H
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <zlib.h>

typedef struct { uint32_t offset, compressed_size, size; } GfxDelta;
typedef struct {
    const char *name;
    uint32_t len;
    uint64_t hash;
    uint32_t new_len;
    uint64_t new_hash;
    const GfxDelta *delta;
} GfxMod;
typedef struct {
    const char *encoded;
    size_t encoded_size, dictionary_size, dictionary_compressed_size;
    uint8_t *decoded;
    pthread_mutex_t lock;
} GfxPack;

static uint64_t gfx_hash(const uint8_t *p, size_t n) {
    uint64_t h=UINT64_C(14695981039346656037);
    for (size_t i=0;i<n;++i) h=(h^p[i])*UINT64_C(1099511628211);
    return h;
}

static int gfx_uint(const uint8_t **p, const uint8_t *end, uint32_t *value) {
    uint32_t v=0;
    for (unsigned shift=0;shift<35;shift+=7) {
        if (*p==end) return 0;
        unsigned b=*(*p)++;
        if (shift==28 && b>15) return 0;
        v|=(uint32_t)(b&127)<<shift;
        if (!(b&128)) { *value=v; return 1; }
    }
    return 0;
}

static int gfx_delta_decode(const uint8_t *original, size_t length,
                            const uint8_t *stream, size_t stream_size,
                            uint8_t *out, size_t capacity) {
    const uint8_t *p=stream, *end=stream+stream_size;
    size_t to=0;
    while (p<end) {
        uint32_t word, offset=0;
        if (!gfx_uint(&p,end,&word)) return 0;
        unsigned op=word&3;
        size_t n=word>>2;
        if (!n || n>capacity-to) return 0;
        if (op && !gfx_uint(&p,end,&offset)) return 0;
        if ((op==1 || op==3) && (offset>length || n>length-offset)) return 0;
        /* Prefix copies must be wholly restored, and cannot overlap the destination. */
        if (op==2 && (offset>to || n>to-offset)) return 0;
        if ((op==0 || op==3) && n>(size_t)(end-p)) return 0;
        if (op==0) { memcpy(out+to,p,n); p+=n; }
        else if (op==1) memcpy(out+to,original+offset,n);
        else if (op==2) memcpy(out+to,out+offset,n);
        else { for (size_t i=0;i<n;++i) out[to+i]=original[offset+i]^*p++; }
        to+=n;
    }
    return to==capacity;
}

static int gfx_base64_value(unsigned char c) {
    if (c>='A' && c<='Z') return c-'A';
    if (c>='a' && c<='z') return c-'a'+26;
    if (c>='0' && c<='9') return c-'0'+52;
    return c=='+' ? 62 : c=='/' ? 63 : -1;
}

/* Decode only this movie's byte range of the combined base64 stream. */
static int gfx_unpack(const char *encoded, size_t encoded_size, size_t offset, uint8_t *out, size_t size) {
    if (!encoded_size || encoded_size%4) return 0;
    size_t total=encoded_size/4*3;
    if (encoded[encoded_size-1]=='=') --total;
    if (encoded[encoded_size-2]=='=') --total;
    if (offset>total || size>total-offset) return 0;
    for (size_t i=0;i<size;++i) {
        size_t at=offset+i, group=at/3*4;
        unsigned lane=at%3;
        int a=gfx_base64_value((unsigned char)encoded[group+lane]);
        int b=gfx_base64_value((unsigned char)encoded[group+lane+1]);
        if (a<0 || b<0) return 0;
        out[i]=(uint8_t)((a<<(2+2*lane)) | ((unsigned)b>>(4-2*lane)));
    }
    return 1;
}

static uint8_t *gfx_inflate_frame(const GfxPack *pack, size_t offset, size_t compressed_size,
                                 size_t size, const uint8_t *dictionary, size_t dictionary_size) {
    const size_t limit=64u*1024*1024;
    if (!size || size>limit || !compressed_size || compressed_size>limit ||
        pack->encoded_size>limit || dictionary_size>32768) return NULL;
    uint8_t *compressed=malloc(compressed_size), *out=malloc(size);
    int ok=0;
    if (compressed && out && gfx_unpack(pack->encoded,pack->encoded_size,offset,compressed,compressed_size)) {
        z_stream z={0};
        z.next_in=compressed; z.avail_in=(uInt)compressed_size;
        z.next_out=out; z.avail_out=(uInt)size;
        if (inflateInit(&z)==Z_OK) {
            int status=inflate(&z,Z_FINISH);
            if (status==Z_NEED_DICT && dictionary &&
                inflateSetDictionary(&z,dictionary,(uInt)dictionary_size)==Z_OK) status=inflate(&z,Z_FINISH);
            ok=status==Z_STREAM_END && !z.avail_in && z.total_out==size;
            inflateEnd(&z);
        }
    }
    free(compressed);
    if (!ok) { free(out); out=NULL; }
    return out;
}

/* A failed decode never returns a partially restored movie. Metadata is bounded
 * before allocation as well as each instruction before reading/writing. */
static uint8_t *gfx_restore(const GfxMod *mod, GfxPack *pack, const uint8_t *original, size_t length) {
    const size_t limit=64u*1024*1024;
    if (length!=mod->len || length>limit || gfx_hash(original,length)!=mod->hash ||
        !mod->new_len || mod->new_len>limit || !pack->dictionary_size || pack->dictionary_size>32768 ||
        !pack->encoded_size || pack->encoded_size>limit || pack->encoded_size%4 ||
        !mod->delta->size || mod->delta->size>limit) return NULL;
    pthread_mutex_lock(&pack->lock);
    if (!pack->decoded) {
        pack->decoded=gfx_inflate_frame(pack,0,pack->dictionary_compressed_size,pack->dictionary_size,NULL,0);
    }
    const uint8_t *dictionary=pack->decoded;
    pthread_mutex_unlock(&pack->lock);
    if (!dictionary) return NULL;
    uint8_t *stream=gfx_inflate_frame(pack,mod->delta->offset,mod->delta->compressed_size,
                                    mod->delta->size,dictionary,pack->dictionary_size);
    if (!stream) return NULL;
    uint8_t *out=malloc(mod->new_len);
    if (!out) { free(stream); return NULL; }
    int ok=gfx_delta_decode(original,length,stream,mod->delta->size,out,mod->new_len) &&
           gfx_hash(out,mod->new_len)==mod->new_hash;
    free(stream);
    if (!ok) { free(out); out=NULL; }
    return out;
}
#endif
