#include "win64_string.h"
#include "win64.h"
#include "win64_stdio.h"
#include "win64_locale.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static _Noreturn void string_stop(const char *detail) {
    fprintf(stderr,"STOP Win64 string %s; guest invalid-parameter callbacks are not implemented\n",detail);
    exit(73);
}

static unsigned element(uint64_t pointer,size_t index,unsigned width) {
    if (index>(UINT64_MAX-pointer)/width) string_stop("source overflow");
    const unsigned char *p=win64_pointer(pointer+index*width,width,0);
    unsigned value=p[0]; if (width==2) value|=(unsigned)p[1]<<8;
    return value;
}

static size_t bounded_length(uint64_t pointer,size_t limit,unsigned width) {
    size_t n=0;
    while (n<limit && element(pointer,n,width)) ++n;
    return n;
}

static int compare(uint64_t first,uint64_t second,size_t count,unsigned width,int fold) {
    for(size_t i=0;i<count;++i) {
        unsigned a=element(first,i,width),b=element(second,i,width);
        /* The supported C/en-US UTF-8 LC_CTYPE folds individual ASCII bytes.
         * It does not decode multibyte UTF-8 in _stricmp/_strnicmp. */
        if(fold){if(a>='A'&&a<='Z')a+='a'-'A';if(b>='A'&&b<='Z')b+='a'-'A';}
        if(a!=b)return fold?(int)a-(int)b:a<b?-1:1;
        if(!a)return 0;
    }
    return 0;
}

static void character_set(uint64_t source,unsigned char set[256]) {
    memset(set,0,256);
    for(size_t i=0;;++i){unsigned value=element(source,i,1);if(!value)break;set[value]=1;}
}

static int encode_unit(int utf8,uint32_t cp,unsigned char out[4]) {
    if (!utf8) {
        if (cp>255) return -1;
        out[0]=(unsigned char)cp; return 1;
    }
    if (cp<0x80) { out[0]=(unsigned char)cp; return 1; }
    if (cp<0x800) { out[0]=(unsigned char)(0xc0|(cp>>6)); out[1]=(unsigned char)(0x80|(cp&63)); return 2; }
    if (cp<0x10000) {
        out[0]=(unsigned char)(0xe0|(cp>>12)); out[1]=(unsigned char)(0x80|((cp>>6)&63)); out[2]=(unsigned char)(0x80|(cp&63)); return 3;
    }
    out[0]=(unsigned char)(0xf0|(cp>>18)); out[1]=(unsigned char)(0x80|((cp>>12)&63));
    out[2]=(unsigned char)(0x80|((cp>>6)&63)); out[3]=(unsigned char)(0x80|(cp&63)); return 4;
}
static void store_size(uint64_t pointer,size_t value) {
    if (pointer) memcpy(win64_pointer(pointer,8,1),&value,8);
}
/* UCRT wcstombs_s. rcx is the size_t*, rdx the bytes, r8 the byte capacity,
 * r9 the wchar source, and the fifth argument is the wchar count (_TRUNCATE
 * is SIZE_MAX). The caller at 0x180D83DB6 converts the country half of
 * "en-US" into 16 bytes. ASCII is identical in the C locale and in UTF-8. */
static int convert_locale_utf8(void) {
    CPU locale={0};
    if (!win64_locale_call(&locale,"___lc_codepage_func")) string_stop("missing convert locale");
    if (locale.rax==65001) return 1;
    if (!locale.rax) return 0;
    string_stop("unsupported convert codepage");
}
static int convert_fail(CPU *c,uint64_t ret_ptr,uint64_t dest,size_t wipe,uint32_t err) {
    if (dest && wipe) memset(win64_pointer(dest,wipe,1),0,wipe);
    store_size(ret_ptr,SIZE_MAX); win64_stdio_set_errno((int)err); c->rax=err; return 1;
}
static int utf8_take(uint64_t src,size_t at,uint32_t *cp,size_t *step) {
    unsigned b0=element(src,at,1);
    if (b0<0x80) { *cp=b0; *step=1; return 0; }
    unsigned need=b0<=0xdf?2:b0<=0xef?3:b0<=0xf4?4:0;
    if (need<2 || (need==2 && b0<0xc2)) return -1;
    uint32_t value=b0&(need==2?31u:need==3?15u:7u);
    for (unsigned i=1;i<need;++i) {
        unsigned next=element(src,at+i,1);
        if ((next&0xc0)!=0x80) return -1;
        value=(value<<6)|(next&63u);
    }
    if ((need==3 && value<0x800) || (need==4 && value<0x10000) || value>0x10ffff || (value>=0xd800 && value<=0xdfff)) return -1;
    *cp=value; *step=need; return 0;
}
/* The CRT wrapper at 0x181B3C070 is mbstowcs-shaped: dest NULL and a zero
 * word count is the length query, and a zero errno_t makes it return
 * (*pReturnValue - 1). *mbstr is the char* slot. count is the max wchar
 * units; SIZE_MAX is _TRUNCATE. mbstate NULL stays stateless. */
static int mbsrtowcs_secure(CPU *c) {
    uint64_t ret_ptr=c->rcx,dest=c->rdx,slot=c->r9,state=win64_argument(c,5);
    size_t size_words=(size_t)c->r8,count=(size_t)win64_argument(c,4);
    if (!slot || ((dest==0)!=(size_words==0))) return convert_fail(c,ret_ptr,0,0,22);
    uint64_t src; memcpy(&src,win64_pointer(slot,8,0),8);
    if (!src) return convert_fail(c,ret_ptr,dest,size_words?2:0,22);
    int utf8=convert_locale_utf8(),unlimited=count==SIZE_MAX;
    uint16_t *out=NULL;
    if (dest) {
        if (size_words>SIZE_MAX/2) string_stop("mbsrtowcs size overflow");
        out=win64_pointer(dest,size_words*2,1);
    }
    size_t produced=0,consumed=0; int saw_nul=0,bad=0,cut=0;
    while (unlimited || produced<count) {
        unsigned lead=element(src,consumed,1);
        if (!lead) { saw_nul=1; ++consumed; break; }
        uint32_t cp; size_t step;
        if (!utf8) { cp=lead; step=1; }
        else if (utf8_take(src,consumed,&cp,&step)) { bad=1; break; }
        unsigned units=cp>=0x10000?2u:1u;
        if (!unlimited && units>count-produced) break;
        if (out && produced+units>=size_words) { if (unlimited) { cut=1; break; } return convert_fail(c,ret_ptr,dest,2,34); }
        if (out) {
            if (units==1) out[produced]=(uint16_t)cp;
            else { uint32_t v=cp-0x10000u; out[produced]=(uint16_t)(0xd800+(v>>10)); out[produced+1]=(uint16_t)(0xdc00+(v&1023u)); }
        }
        produced+=units; consumed+=step;
    }
    if (bad) return convert_fail(c,ret_ptr,dest,out?2:0,42);
    if (!out) { store_size(ret_ptr,produced+1); win64_stdio_set_errno(0); c->rax=0; return 1; }
    out[produced]=0; store_size(ret_ptr,produced+1);
    uint64_t next=saw_nul?0:src+consumed; memcpy(win64_pointer(slot,8,1),&next,8);
    if (state) memset(win64_pointer(state,8,1),0,8);
    win64_stdio_set_errno(0); c->rax=cut?80:0;
    static int logged;
    if (!c->rax && logged<8) {
        char preview[17]; size_t n=0; while (n<16) { unsigned b=element(src,n,1); preview[n++]=(char)b; if (!b) break; }
        fprintf(stderr,"PREY_MBSRTOWCS words=%zu text=%.*s\n",produced+1,(int)(n&&preview[n-1]==0?n-1:n),preview); ++logged;
    }
    return 1;
}
/* Mirror wrapper at 0x181B3C320. count is the max source wchar units. */
static int wcsrtombs_secure(CPU *c) {
    uint64_t ret_ptr=c->rcx,dest=c->rdx,slot=c->r9,state=win64_argument(c,5);
    size_t size_bytes=(size_t)c->r8,count=(size_t)win64_argument(c,4);
    if (!slot || ((dest==0)!=(size_bytes==0))) return convert_fail(c,ret_ptr,0,0,22);
    uint64_t src; memcpy(&src,win64_pointer(slot,8,0),8);
    if (!src) return convert_fail(c,ret_ptr,dest,size_bytes?1:0,22);
    int utf8=convert_locale_utf8(),unlimited=count==SIZE_MAX;
    unsigned char *out=dest?win64_pointer(dest,size_bytes,1):NULL;
    size_t produced=0,consumed=0; int saw_nul=0,bad=0,cut=0;
    while (unlimited || consumed<count) {
        unsigned cu=element(src,consumed,2);
        if (!cu) { saw_nul=1; ++consumed; break; }
        uint32_t cp=cu; size_t step=1;
        if (utf8 && cu>=0xd800 && cu<=0xdbff) {
            if (!unlimited && consumed+1>=count) break;
            unsigned low=element(src,consumed+1,2);
            if (low<0xdc00 || low>0xdfff) { bad=1; break; }
            cp=0x10000u+(((cu-0xd800u)<<10)|(low-0xdc00u)); step=2;
        } else if (cu>=0xdc00 && cu<=0xdfff) { bad=1; break; }
        unsigned char bytes[4]; int n=encode_unit(utf8,cp,bytes);
        if (n<0) { bad=1; break; }
        if (!unlimited && step>count-consumed) break;
        if (out && (size_t)n>=size_bytes-produced) { if (unlimited) { cut=1; break; } return convert_fail(c,ret_ptr,dest,1,34); }
        if (out) memcpy(out+produced,bytes,(size_t)n);
        produced+=(size_t)n; consumed+=step;
    }
    if (bad) return convert_fail(c,ret_ptr,dest,out?1:0,42);
    if (!out) { store_size(ret_ptr,produced+1); win64_stdio_set_errno(0); c->rax=0; return 1; }
    out[produced]=0; store_size(ret_ptr,produced+1);
    uint64_t next=saw_nul?0:src+consumed*2; memcpy(win64_pointer(slot,8,1),&next,8);
    if (state) memset(win64_pointer(state,8,1),0,8);
    win64_stdio_set_errno(0); c->rax=cut?80:0; return 1;
}
static int wcstombs_secure(CPU *c) {
    uint64_t ret_ptr=c->rcx,dest=c->rdx,src=c->r9;
    size_t dest_count=(size_t)c->r8,count=(size_t)win64_argument(c,4);
    int truncate=count==SIZE_MAX;
    if (!src || ((dest==0)!=(dest_count==0))) {
        if (dest && dest_count) *(unsigned char *)win64_pointer(dest,1,1)=0;
        store_size(ret_ptr,SIZE_MAX); win64_stdio_set_errno(22); c->rax=22; return 1;
    }
    CPU locale={0};
    if (!win64_locale_call(&locale,"___lc_codepage_func")) string_stop("missing wcstombs locale");
    int utf8=locale.rax==65001;
    if (!utf8 && locale.rax) string_stop("unsupported wcstombs codepage");
    unsigned char *out=dest?win64_pointer(dest,dest_count,1):NULL;
    size_t used=0,wi=0,limit=truncate?SIZE_MAX:count;
    int bad=0,cut=0;
    while (wi<limit) {
        unsigned cu=element(src,wi,2);
        if (!cu) break;
        uint32_t cp=cu; size_t step=1;
        if (utf8 && cu>=0xd800 && cu<=0xdbff) {
            if (wi==SIZE_MAX || wi+1>=limit) { bad=1; break; }
            unsigned low=element(src,wi+1,2);
            if (low<0xdc00 || low>0xdfff) { bad=1; break; }
            cp=0x10000u+(((cu-0xd800u)<<10)|(low-0xdc00u)); step=2;
        } else if (cu>=0xdc00 && cu<=0xdfff) { bad=1; break; }
        unsigned char bytes[4]; int n=encode_unit(utf8,cp,bytes);
        if (n<0) { bad=1; break; }
        if (dest && (size_t)n>=dest_count-used) { cut=1; break; }
        if (out) memcpy(out+used,bytes,(size_t)n);
        used+=(size_t)n;
        if (wi>SIZE_MAX-step) string_stop("wcstombs source overflow");
        wi+=step;
    }
    if (bad) {
        if (out && dest_count) out[0]=0;
        store_size(ret_ptr,SIZE_MAX); win64_stdio_set_errno(42); c->rax=42; return 1;
    }
    if (cut && !truncate) {
        if (out && dest_count) out[0]=0;
        store_size(ret_ptr,SIZE_MAX); win64_stdio_set_errno(34); c->rax=34; return 1;
    }
    if (cut) {
        if (!out || !dest_count) string_stop("wcstombs truncate without destination");
        out[used]=0; store_size(ret_ptr,used+1); win64_stdio_set_errno(0); c->rax=80; return 1;
    }
    if (!dest) {
        if (used==SIZE_MAX) string_stop("wcstombs length overflow");
        store_size(ret_ptr,used+1); win64_stdio_set_errno(0); c->rax=0; return 1;
    }
    if (used>=dest_count) { out[0]=0; store_size(ret_ptr,SIZE_MAX); win64_stdio_set_errno(34); c->rax=34; return 1; }
    out[used]=0; store_size(ret_ptr,used+1); win64_stdio_set_errno(0); c->rax=0;
    static int logged;
    if (logged<8) { fprintf(stderr,"PREY_WCSTOMBS bytes=%zu text=%.*s\n",used+1,(int)(used>64?64:used),(char *)out); ++logged; }
    return 1;
}
/* UCRT size_t wcstombs(char *dest, const wchar_t *src, size_t max).
 * Decode guest UTF-16 first; never write a partial UTF-8 sequence. A NULL
 * destination queries bytes excluding NUL and ignores max. */
static int wcstombs_plain(CPU *c) {
    uint64_t dest=c->rcx,src=c->rdx;
    size_t max=(size_t)c->r8,used=0,wi=0;
    if (!src) { win64_stdio_set_errno(22); c->rax=SIZE_MAX; return 1; }
    if (dest && !max) { c->rax=0; return 1; }
    int utf8=convert_locale_utf8();
    unsigned char *out=dest?win64_pointer(dest,max,1):NULL;
    while (!dest || used<max) {
        uint32_t cp=element(src,wi,2);
        if (!cp) { if(out)out[used]=0; break; }
        size_t step=1;
        if (utf8 && cp>=0xd800 && cp<=0xdbff) {
            unsigned low=element(src,wi+1,2);
            if (low<0xdc00 || low>0xdfff) goto bad;
            cp=0x10000u+(((cp-0xd800u)<<10)|(low-0xdc00u));step=2;
        } else if (cp>=0xdc00 && cp<=0xdfff) goto bad;
        unsigned char bytes[4];int n=encode_unit(utf8,cp,bytes);
        if (n<0) goto bad;
        if (out && (size_t)n>max-used) break;
        if (used>SIZE_MAX-(size_t)n || wi>SIZE_MAX-step) string_stop("wcstombs length overflow");
        if (out) memcpy(out+used,bytes,(size_t)n);
        used+=(size_t)n;wi+=step;
    }
    c->rax=used;return 1;
bad:
    win64_stdio_set_errno(42);c->rax=SIZE_MAX;return 1;
}
/* size_t mbstowcs(wchar_t *dest, const char *src, size_t max).
 * rcx dest, rdx narrow source, r8 max wchar units. A NULL dest returns the
 * length excluding NUL. Filling max stores no extra NUL: 0x1802F6D33 already
 * planted one past the CryString length. An invalid sequence is errno 42 and
 * (size_t)-1, with a NUL at the failure point when a slot remains so the
 * 0x18166F41D scan stops. */
static int mbstowcs_plain(CPU *c) {
    uint64_t dest=c->rcx,src=c->rdx;
    size_t max=(size_t)c->r8;
    if (!src) string_stop("NULL mbstowcs source");
    int utf8=convert_locale_utf8();
    if (dest && max>SIZE_MAX/2) string_stop("mbstowcs size overflow");
    uint16_t *out=dest && max?win64_pointer(dest,max*2,1):NULL;
    size_t produced=0,consumed=0; int bad=0;
    while (!dest || produced<max) {
        unsigned lead=element(src,consumed,1);
        if (!lead) { if (out) out[produced]=0; break; }
        uint32_t cp; size_t step;
        if (!utf8) { cp=lead; step=1; }
        else if (utf8_take(src,consumed,&cp,&step)) { bad=1; break; }
        unsigned units=cp>=0x10000u?2u:1u;
        if (dest && units>max-produced) break;
        if (out) {
            if (units==1) out[produced]=(uint16_t)cp;
            else {
                uint32_t v=cp-0x10000u;
                out[produced]=(uint16_t)(0xd800u+(v>>10));
                out[produced+1]=(uint16_t)(0xdc00u+(v&1023u));
            }
        }
        if (produced>SIZE_MAX-units) string_stop("mbstowcs length overflow");
        produced+=units;
        if (consumed>SIZE_MAX-step) string_stop("mbstowcs source overflow");
        consumed+=step;
    }
    if (bad) {
        if (out && produced<max) out[produced]=0;
        win64_stdio_set_errno(42); c->rax=(uint64_t)-1;
    } else {
        win64_stdio_set_errno(0); c->rax=produced;
    }
    static int logged;
    uint64_t retpc=c->rsp>0x10000ull?rd64(c->rsp):0;
    if (logged<8 && retpc>=0x180000000ull && retpc<0x183000000ull) {
        char preview[17]; size_t n=0;
        while (n<16) {
            unsigned b=element(src,n,1);
            preview[n++]=(b>=32 && b<127)?(char)b:(b?'.':0);
            if (!b) break;
        }
        size_t shown=n && preview[n-1]==0?n-1:n;
        fprintf(stderr,"PREY_MBSTOWCS ret=0x%" PRIx64 " words=%" PRId64 " text=%.*s\n",
            retpc,(int64_t)c->rax,(int)shown,preview);
        ++logged;
    }
    return 1;
}
static uint64_t duplicate(uint64_t source,unsigned width) {
    if(!source)return 0;
    size_t n=bounded_length(source,SIZE_MAX,width);
    if(n>SIZE_MAX/width-1)string_stop("duplicate size overflow");size_t bytes=(n+1)*width;
    uint64_t result=win64_alloc(bytes,0);if(!result){win64_stdio_set_errno(ENOMEM);return 0;}
    memcpy(win64_pointer(result,bytes,1),win64_pointer(source,bytes,0),bytes);return result;
}

/* _stricmp as win64_string_call runs it (chain step 26): ASCII folding, sign of the first difference. */
int win64_string_fast_stricmp(CPU *c) {
    c->rax=(uint32_t)compare(c->rcx,c->rdx,SIZE_MAX,1,1);return 1;
}
/* strstr of chain step 26.  An empty needle gives the haystack, as there. */
static int fast_strstr(CPU *c) {
    c->rax=(uint64_t)(uintptr_t)strstr(win64_string_a(c->rcx),win64_string_a(c->rdx));return 1;
}
static int fast_strchr(CPU *c) {
    c->rax=(uint64_t)(uintptr_t)strchr(win64_string_a(c->rcx),(int)(c->rdx&255));return 1;
}
static int fast_strrchr(CPU *c) {
    c->rax=(uint64_t)(uintptr_t)strrchr(win64_string_a(c->rcx),(int)(c->rdx&255));return 1;
}
int (*win64_string_fast_import(const char *name))(CPU *) {
    if(!strcmp(name,"strstr"))return fast_strstr;
    if(!strcmp(name,"strchr"))return fast_strchr;
    if(!strcmp(name,"strrchr"))return fast_strrchr;
    return NULL;
}
int win64_string_call(CPU *c,const char *name) {
    if(!strcmp(name,"_stricmp")||!strcmp(name,"_strnicmp")||!strcmp(name,"strncmp")||!strcmp(name,"wcscmp")||
       !strcmp(name,"_wcsicmp")||!strcmp(name,"_wcsnicmp")) {
        int wide=!strcmp(name,"wcscmp")||!strcmp(name,"_wcsicmp")||!strcmp(name,"_wcsnicmp");
        int counted=!strcmp(name,"_strnicmp")||!strcmp(name,"strncmp")||!strcmp(name,"_wcsnicmp");
        int value=compare(c->rcx,c->rdx,counted?(size_t)c->r8:SIZE_MAX,wide?2:1,name[0]=='_');
        c->rax=(uint32_t)value;return 1;
    }
    /* int _memicmp(const void *, const void *, size_t). Count bytes, including
     * interior NULs. ASCII A-Z folds; the sign of the first difference is the result. */
    if(!strcmp(name,"_memicmp")){
        size_t count=(size_t)c->r8;int result=0;
        for(size_t i=0;i<count;++i){
            unsigned a=element(c->rcx,i,1),b=element(c->rdx,i,1);
            if(a>='A'&&a<='Z')a+='a'-'A';
            if(b>='A'&&b<='Z')b+='a'-'A';
            if(a!=b){result=(int)a-(int)b;break;}
        }
        c->rax=(uint32_t)result;
        static unsigned logged;
        if(logged<16){fprintf(stderr,"PREY_MEMICMP n=%zu eax=%d\n",count,result);++logged;}
        return 1;
    }
    if(!strcmp(name,"wcsnlen")||!strcmp(name,"__strncnt")) {
        c->rax=bounded_length(c->rcx,(size_t)c->rdx,!strcmp(name,"wcsnlen")?2:1);return 1;
    }
    if(!strcmp(name,"_strdup")||!strcmp(name,"_wcsdup")){c->rax=duplicate(c->rcx,!strcmp(name,"_wcsdup")?2:1);return 1;}
    if(!strcmp(name,"strchr")||!strcmp(name,"strrchr")) {
        unsigned wanted=(unsigned)c->rdx&255;uint64_t found=0;int last=!strcmp(name,"strrchr");
        for(size_t i=0;;++i){unsigned value=element(c->rcx,i,1);if(value==wanted){found=c->rcx+i;if(!last)break;}if(!value)break;}
        c->rax=found;return 1;
    }
    if(!strcmp(name,"strpbrk")||!strcmp(name,"strcspn")||!strcmp(name,"strspn")) {
        unsigned char set[256];character_set(c->rdx,set);size_t n=0;int span=!strcmp(name,"strspn");
        for(;;++n){unsigned value=element(c->rcx,n,1);if(!value||(span?set[value]==0:set[value]))break;}
        c->rax=!strcmp(name,"strcspn")||span?n:element(c->rcx,n,1)?c->rcx+n:0;return 1;
    }
    if(!strcmp(name,"strstr")) {
        size_t needle=bounded_length(c->rdx,SIZE_MAX,1);if(!needle){c->rax=c->rcx;return 1;}
        size_t haystack=bounded_length(c->rcx,SIZE_MAX,1);const char *first=win64_pointer(c->rcx,haystack+1,0),*second=win64_pointer(c->rdx,needle+1,0);
        const char *found=strstr(first,second);c->rax=found?c->rcx+(size_t)(found-first):0;return 1;
    }
    if(!strcmp(name,"strncpy")||!strcmp(name,"strncat")||!strcmp(name,"wcsncpy")) {
        unsigned width=!strcmp(name,"wcsncpy")?2u:1u;
        size_t count=(size_t)c->r8;int append=!strcmp(name,"strncat");size_t prefix=append?bounded_length(c->rcx,SIZE_MAX,width):0;
        if(prefix>(UINT64_MAX-c->rcx)/width)string_stop("append pointer overflow");
        if(!count&&!append){c->rax=c->rcx;return 1;}
        size_t length=bounded_length(c->rdx,count,width);if(append&&length==SIZE_MAX)string_stop("append size overflow");
        size_t units=append?length+1:count;
        unsigned char *out=win64_pointer(c->rcx+prefix*width,units*width,1);
        if(length)memcpy(out,win64_pointer(c->rdx,length*width,0),length*width);
        if(append)memset(out+length*width,0,width);else if(length<count)memset(out+length*width,0,(count-length)*width);
        c->rax=c->rcx;return 1;
    }
    if(!strcmp(name,"wcsstr")) {
        if(!c->rcx||!c->rdx){c->rax=0;return 1;}
        size_t needle=bounded_length(c->rdx,SIZE_MAX,2);
        if(!needle){c->rax=c->rcx;return 1;}
        size_t haystack=bounded_length(c->rcx,SIZE_MAX,2);
        for(size_t i=0;i+needle<=haystack;++i) if(!compare(c->rcx+i*2,c->rdx,needle,2,0)){c->rax=c->rcx+i*2;return 1;}
        c->rax=0;return 1;
    }
    if(!strcmp(name,"strtok_s")) {
        unsigned char set[256];character_set(c->rdx,set);void *context=win64_pointer(c->r8,8,1);uint64_t previous;memcpy(&previous,context,8);uint64_t cursor=c->rcx?c->rcx:previous;
        if(!cursor)string_stop("NULL strtok_s source/context");
        unsigned value;while((value=element(cursor,0,1))&&set[value])++cursor;
        if(!value){memcpy(context,&cursor,8);c->rax=0;return 1;}
        uint64_t token=cursor;while((value=element(cursor,0,1))&&!set[value])++cursor;
        if(value){*(unsigned char*)win64_pointer(cursor,1,1)=0;++cursor;}memcpy(context,&cursor,8);c->rax=token;return 1;
    }
    /* UCRT strtok keeps its continuation pointer in CRT TLS. One guest thread
     * owns a scan; a non-NULL first argument starts a new one. */
    if(!strcmp(name,"strtok")) {
        static _Thread_local uint64_t saved;
        static unsigned logged;
        unsigned char set[256];character_set(c->rdx,set);
        uint64_t cursor=c->rcx?c->rcx:saved;
        if(!cursor){c->rax=0;return 1;}
        unsigned value;while((value=element(cursor,0,1))&&set[value])++cursor;
        if(!value){saved=cursor;c->rax=0;return 1;}
        uint64_t token=cursor;while((value=element(cursor,0,1))&&!set[value])++cursor;
        if(value){*(unsigned char*)win64_pointer(cursor,1,1)=0;++cursor;}
        saved=cursor;c->rax=token;
        if(logged<8){
            const char *text=win64_pointer(token,48,0);
            fprintf(stderr,"PREY_STRTOK token=%.48s\n",text);++logged;
        }
        return 1;
    }
    if(!strcmp(name,"_strlwr_s")) {
        size_t capacity=(size_t)c->rdx;if(!c->rcx||!capacity)string_stop("invalid lowercase destination/size");
        unsigned char *out=win64_pointer(c->rcx,capacity,1);size_t length=bounded_length(c->rcx,capacity,1);
        if(length==capacity){out[0]=0;string_stop("unterminated lowercase destination");}
        CPU locale={0};if(!win64_locale_call(&locale,"___lc_codepage_func"))string_stop("missing lowercase locale");
        if(locale.rax!=0&&locale.rax!=65001)string_stop("unsupported lowercase codepage");
        /* C preserves high bytes. UTF-8 Unicode lowercasing requires a full
         * Unicode mapping and buffer-size check, so fail before mutation. */
        if(locale.rax==65001)for(size_t i=0;i<length;++i)if(out[i]>=128){fprintf(stderr,"STOP Win64 string unsupported non-ASCII UTF-8 _strlwr_s\n");exit(73);}
        for(size_t i=0;i<length;++i)if(out[i]>='A'&&out[i]<='Z')out[i]+='a'-'A';c->rax=0;return 1;
    }
    if(!strcmp(name,"_strlwr")) {
        if(!c->rcx)string_stop("NULL _strlwr");
        size_t length=bounded_length(c->rcx,SIZE_MAX,1);
        unsigned char *out=win64_pointer(c->rcx,length+1,1);
        CPU locale={0};if(!win64_locale_call(&locale,"___lc_codepage_func"))string_stop("missing lowercase locale");
        if(locale.rax!=0&&locale.rax!=65001)string_stop("unsupported lowercase codepage");
        if(locale.rax==65001)for(size_t i=0;i<length;++i)if(out[i]>=128){fprintf(stderr,"STOP Win64 string unsupported non-ASCII UTF-8 _strlwr\n");exit(73);}
        for(size_t i=0;i<length;++i)if(out[i]>='A'&&out[i]<='Z')out[i]+='a'-'A';
        c->rax=c->rcx;return 1;
    }
    /* UCRT wctomb. rcx is the byte buffer (NULL asks whether the encoding is
     * state-dependent). rdx is one UTF-16 unit. UTF-8 is stateless, so a NULL
     * buffer returns 0. A lone surrogate is EILSEQ and eax is -1. */
    if (!strcmp(name,"wctomb")) {
        uint64_t dest=c->rcx;
        unsigned cu=(unsigned)c->rdx & 0xffffu;
        if (!dest) { win64_stdio_set_errno(0); c->rax=0; return 1; }
        int utf8=convert_locale_utf8();
        unsigned char bytes[4];
        int n=(cu>=0xd800 && cu<=0xdfff) ? -1 : encode_unit(utf8, cu, bytes);
        if (n<0) { win64_stdio_set_errno(42); c->rax=(uint32_t)-1; return 1; }
        memcpy(win64_pointer(dest,(size_t)n,1), bytes, (size_t)n);
        win64_stdio_set_errno(0); c->rax=(uint32_t)n;
        static unsigned logged;
        if (logged<8) { fprintf(stderr,"PREY_WCTOMB cu=0x%x n=%d b0=0x%02x\n", cu, n, bytes[0]); ++logged; }
        return 1;
    }
    if (!strcmp(name,"wcstombs_s")) return wcstombs_secure(c);
    if (!strcmp(name,"wcstombs")) return wcstombs_plain(c);
    if (!strcmp(name,"mbstowcs")) return mbstowcs_plain(c);
    if (!strcmp(name,"mbsrtowcs_s")) return mbsrtowcs_secure(c);
    if (!strcmp(name,"wcsrtombs_s")) return wcsrtombs_secure(c);
    int wide=!strcmp(name,"wcscpy_s") || !strcmp(name,"wcsncpy_s") || !strcmp(name,"wcscat_s") || !strcmp(name,"wcsncat_s");
    int counted=!strcmp(name,"strncpy_s") || !strcmp(name,"strncat_s") || !strcmp(name,"wcsncpy_s") || !strcmp(name,"wcsncat_s");
    int append=!strcmp(name,"strcat_s") || !strcmp(name,"strncat_s") || !strcmp(name,"wcscat_s") || !strcmp(name,"wcsncat_s");
    if (!wide && !append && !counted && strcmp(name,"strcpy_s")) return 0;
    uint64_t destination=c->rcx,source=c->r8; size_t capacity=(size_t)c->rdx,count=(size_t)c->r9;
    unsigned width=wide?2:1;
    if (!destination || !capacity || capacity>SIZE_MAX/width) string_stop("invalid destination/size");
    size_t prefix=append?bounded_length(destination,capacity,width):0;
    if (prefix==capacity) string_stop("unterminated destination");
    unsigned char *out=win64_pointer(destination,capacity*width,1);
    if (counted && !count) { memset(out+prefix*width,0,width); c->rax=0; return 1; }
    if (!source) string_stop("NULL source");
    size_t available=capacity-prefix;
    int truncate=counted && count==SIZE_MAX;
    size_t limit=counted && !truncate && count<available?count:available;
    size_t length=bounded_length(source,limit,width);
    if (length>=available) {
        if (!truncate) { memset(out,0,width); string_stop("destination too small"); }
        length=available-1;
    }
    if (length) memcpy(out+prefix*width,win64_pointer(source,length*width,0),length*width);
    memset(out+(prefix+length)*width,0,width);
    c->rax=truncate && element(source,length,width)?80:0;
    return 1;
}

void win64_string_self_test(void) {
    unsigned char buffer[64]; char source[]="Frostpunk"; uint16_t wide[]={0x41,0x20ac,0xd83d,0xde00,0};
    win64_region_add((uintptr_t)buffer,sizeof(buffer),1);
    win64_region_add((uintptr_t)source,sizeof(source),0);
    win64_region_add((uintptr_t)wide,sizeof(wide),0);
    const char *names[]={"strcpy_s","strcat_s","strncpy_s","strncat_s","wcscpy_s"};
    for (unsigned i=0;i<5;++i) {
        memset(buffer,0xa5,sizeof(buffer)); buffer[0]=0;
        if (i==1 || i==3) memcpy(buffer,"Ice ",5);
        CPU c={0}; c.rsp=0x12345678; c.rcx=(uintptr_t)buffer; c.rdx=32; c.r8=(uintptr_t)(i==4?(void*)wide:(void*)source); c.r9=5;
        if (!win64_string_call(&c,names[i]) || c.rax || c.rsp!=0x12345678) abort();
        if (i==4) { if (memcmp(buffer,wide,sizeof(wide)) || buffer[sizeof(wide)]!=0xa5) abort(); }
        else if (strcmp((char*)buffer,i==0?"Frostpunk":i==1?"Ice Frostpunk":i==2?"Frost":"Ice Frost")) abort();
    }
    for (size_t cap=1;cap<12;++cap) {
        memset(buffer,0xa5,sizeof(buffer)); CPU c={0}; c.rcx=(uintptr_t)buffer; c.rdx=cap; c.r8=(uintptr_t)source; c.r9=SIZE_MAX;
        win64_string_call(&c,"strncpy_s"); size_t length=cap-1<9?cap-1:9;
        if (c.rax!=(cap<=9?80u:0u) || memcmp(buffer,source,length) || buffer[length] || buffer[cap]!=0xa5) abort();
    }
    CPU c={0}; c.rcx=(uintptr_t)buffer; c.rdx=1; c.r8=0; c.r9=0;
    win64_string_call(&c,"strncpy_s"); if (c.rax || buffer[0]) abort();
    memset(buffer,0xa5,sizeof(buffer));
    c=(CPU){0}; c.rsp=0x12345678; c.rcx=(uintptr_t)buffer; c.rdx=4; c.r8=(uintptr_t)wide; c.r9=3;
    if (!win64_string_call(&c,"wcsncpy_s") || c.rax || c.rsp!=0x12345678) abort();
    if (memcmp(buffer,wide,6) || buffer[6] || buffer[7] || buffer[8]!=0xa5) abort();
    memset(buffer,0xa5,sizeof(buffer));
    c.rdx=2; c.r9=SIZE_MAX;
    win64_string_call(&c,"wcsncpy_s");
    if (c.rax!=80 || memcmp(buffer,wide,2) || buffer[2] || buffer[3] || buffer[4]!=0xa5) abort();
    memset(buffer,0xa5,sizeof(buffer));
    c.rdx=8; c.r8=0; c.r9=0;
    win64_string_call(&c,"wcsncpy_s");
    if (c.rax || buffer[0] || buffer[1] || buffer[2]!=0xa5) abort();
    const char first[]="FROSTPUNK",second[]="frostpunk",utf8_upper[]={0xc3,0x84,0},utf8_lower[]={0xc3,0xa4,0};
    win64_region_add((uintptr_t)first,sizeof(first),0);win64_region_add((uintptr_t)second,sizeof(second),0);win64_region_add((uintptr_t)utf8_upper,sizeof(utf8_upper),0);win64_region_add((uintptr_t)utf8_lower,sizeof(utf8_lower),0);
    c=(CPU){0};c.rsp=0x12345678;c.rcx=(uintptr_t)first;c.rdx=(uintptr_t)second;
    win64_string_call(&c,"_stricmp");if(c.rax||c.rsp!=0x12345678)abort();
    c.r8=0;c.rcx=UINT64_MAX;c.rdx=0;win64_string_call(&c,"_strnicmp");if(c.rax)abort();
    win64_string_call(&c,"strncmp");if(c.rax)abort();
    c.rcx=(uintptr_t)utf8_upper;c.rdx=(uintptr_t)utf8_lower;win64_string_call(&c,"_stricmp");if((int32_t)c.rax!=-32)abort();
    {
        char left[]={'a',0,'C'}; char right[]={'A',0,'c'}; char less[]={'a',0,'b'};
        win64_region_add((uintptr_t)left,3,0);win64_region_add((uintptr_t)right,3,0);win64_region_add((uintptr_t)less,3,0);
        c=(CPU){0};c.rsp=0x12345678;c.rcx=(uintptr_t)left;c.rdx=(uintptr_t)right;c.r8=3;
        if(!win64_string_call(&c,"_memicmp")||(int32_t)c.rax||c.rsp!=0x12345678)abort();
        c.r8=0;if(!win64_string_call(&c,"_memicmp")||c.rax)abort();
        c.rdx=(uintptr_t)less;c.r8=3;if(!win64_string_call(&c,"_memicmp")||(int32_t)c.rax<=0)abort();
        c.rcx=(uintptr_t)less;c.rdx=(uintptr_t)left;if(!win64_string_call(&c,"_memicmp")||(int32_t)c.rax>=0)abort();
        win64_region_remove((uintptr_t)left);win64_region_remove((uintptr_t)right);win64_region_remove((uintptr_t)less);
    }
    c.rcx=(uintptr_t)wide;c.rdx=9;win64_string_call(&c,"wcsnlen");if(c.rax!=4)abort();
    c.rcx=(uintptr_t)first;c.rdx=5;win64_string_call(&c,"__strncnt");if(c.rax!=5)abort();
    c.rcx=(uintptr_t)source;c.rdx='p';win64_string_call(&c,"strchr");if(c.rax!=(uintptr_t)source+5)abort();
    c.rdx=0;win64_string_call(&c,"strrchr");if(c.rax!=(uintptr_t)source+9)abort();
    c.rcx=(uintptr_t)source;c.rdx=(uintptr_t)source+5;win64_string_call(&c,"strstr");if(c.rax!=(uintptr_t)source+5)abort();
    c.rdx=(uintptr_t)source+5;win64_string_call(&c,"strcspn");if(c.rax!=5)abort();
    win64_string_call(&c,"strpbrk");if(c.rax!=(uintptr_t)source+5)abort();
    c.rcx=(uintptr_t)source;c.rdx=(uintptr_t)source;win64_string_call(&c,"strspn");if(c.rax!=9)abort();
    c.rdx=(uintptr_t)source+5;win64_string_call(&c,"strspn");if(c.rax)abort();
    c.rcx=(uintptr_t)source+5;c.rdx=(uintptr_t)source;win64_string_call(&c,"strspn");if(c.rax!=4)abort();
    c.rcx=(uintptr_t)source;win64_string_call(&c,"_strdup");uint64_t copy=c.rax;if(!copy||copy==(uintptr_t)source||memcmp(win64_pointer(copy,10,0),source,10))abort();win64_free(copy);
    c.rcx=(uintptr_t)wide;win64_string_call(&c,"_wcsdup");copy=c.rax;if(!copy||memcmp(win64_pointer(copy,sizeof(wide),0),wide,sizeof(wide)))abort();win64_free(copy);
    memset(buffer,0xa5,sizeof(buffer));c.rcx=(uintptr_t)buffer;c.rdx=(uintptr_t)source;c.r8=12;win64_string_call(&c,"strncpy");if(c.rax!=(uintptr_t)buffer||memcmp(buffer,source,9)||buffer[9]||buffer[10]||buffer[11]||buffer[12]!=0xa5)abort();
    c.r8=5;win64_string_call(&c,"strncat");if(c.rax!=(uintptr_t)buffer||strcmp((char*)buffer,"FrostpunkFrost"))abort();
    uint64_t context=0;win64_region_add((uintptr_t)&context,sizeof(context),1);
    memcpy(buffer,"a,,b,",6);c.rcx=(uintptr_t)buffer;c.rdx=(uintptr_t)buffer+1;c.r8=(uintptr_t)&context;
    /* Separate immutable delimiter: source modification must not change it. */
    const char delimiter[]=",";win64_region_add((uintptr_t)delimiter,sizeof(delimiter),0);c.rdx=(uintptr_t)delimiter;
    win64_string_call(&c,"strtok_s");if(c.rax!=(uintptr_t)buffer||context!=(uintptr_t)buffer+2||buffer[1])abort();
    c.rcx=0;win64_string_call(&c,"strtok_s");if(c.rax!=(uintptr_t)buffer+3||context!=(uintptr_t)buffer+5)abort();
    win64_string_call(&c,"strtok_s");if(c.rax||context!=(uintptr_t)buffer+5)abort();
    memcpy(buffer,"a,,b,",6);c.rcx=(uintptr_t)buffer;c.rdx=(uintptr_t)delimiter;c.rsp=0x12345678;
    win64_string_call(&c,"strtok");if(c.rax!=(uintptr_t)buffer||c.rsp!=0x12345678||buffer[1])abort();
    c.rcx=0;win64_string_call(&c,"strtok");if(c.rax!=(uintptr_t)buffer+3||buffer[4])abort();
    c.rcx=0;win64_string_call(&c,"strtok");if(c.rax)abort();
    memcpy(buffer,"z:w",4);c.rcx=(uintptr_t)buffer;c.rdx=(uintptr_t)":";
    { const char colon[]=":"; win64_region_add((uintptr_t)colon,sizeof(colon),0); c.rdx=(uintptr_t)colon;
      win64_string_call(&c,"strtok");if(c.rax!=(uintptr_t)buffer||strcmp((char*)buffer,"z"))abort();
      c.rcx=0;win64_string_call(&c,"strtok");if(c.rax!=(uintptr_t)buffer+2||strcmp((char*)c.rax,"w"))abort();
      c.rcx=0;win64_string_call(&c,"strtok");if(c.rax)abort();
      win64_region_remove((uintptr_t)colon); }
    c.rcx=0;c.rdx=(uintptr_t)delimiter;win64_string_call(&c,"strtok");if(c.rax)abort();
    win64_region_remove((uintptr_t)delimiter);win64_region_remove((uintptr_t)&context);
    memcpy(buffer,"ICE FROST",10);c.rcx=(uintptr_t)buffer;c.rdx=sizeof(buffer);win64_string_call(&c,"_strlwr_s");if(c.rax||strcmp((char*)buffer,"ice frost"))abort();
    memcpy(buffer,"ICE FROST",10);c=(CPU){0};c.rsp=0x12345678;c.rcx=(uintptr_t)buffer;win64_string_call(&c,"_strlwr");if(c.rax!=(uintptr_t)buffer||c.rsp!=0x12345678||strcmp((char*)buffer,"ice frost"))abort();
    win64_region_remove((uintptr_t)utf8_lower);win64_region_remove((uintptr_t)utf8_upper);win64_region_remove((uintptr_t)second);win64_region_remove((uintptr_t)first);
    win64_region_remove((uintptr_t)wide);win64_region_remove((uintptr_t)source);win64_region_remove((uintptr_t)buffer);
    fprintf(stderr,"WIN64_STRING_SELF_TEST secure_copy_append=5 truncate_capacities=11 UTF16_surrogates=1 zero_count_NULL_source=1 wcsncpy_s=3 comparison_and_length=6 UTF8_individual_byte_casefold=1 memicmp=1 search=5 strspn=3 duplicate=2 copy_append=2 tokenizer=3 lowercase=2 passed\n");
}

void win64_string_span_self_test(void) {
    char text[]="  \t\r\nabc", only[]="\r\n\t ", empty[]="", letters[]="aaa";
    uint64_t stack[8];
    uint32_t saved=win64_get_error();
    win64_region_add((uintptr_t)text,sizeof(text),0);win64_region_add((uintptr_t)only,sizeof(only),0);
    win64_region_add((uintptr_t)empty,sizeof(empty),0);win64_region_add((uintptr_t)letters,sizeof(letters),0);
    win64_region_add((uintptr_t)stack,sizeof(stack),1);
    struct {const char *api;char *str;char *set;uint64_t expect;} cases[]={
        {"strspn",text,only,5},
        {"strspn",text+5,only,0},
        {"strspn",only,only,4},
        {"strspn",empty,only,0},
        {"strspn",letters,empty,0},
        {"strspn",letters,letters,3},
        {"strcspn",text+5,only,3},
    };
    for(unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);++i){
        CPU c={0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)cases[i].str;c.rdx=(uintptr_t)cases[i].set;
        if(!win64_dispatch_import(&c,"api-ms-win-crt-string-l1-1-0.dll",cases[i].api)||c.rsp!=(uintptr_t)&stack[5]||c.rax!=cases[i].expect){
            fprintf(stderr,"STRSPN case=%u api=%s rax=0x%" PRIx64 "\n",i,cases[i].api,c.rax);
            string_stop("strspn value");
        }
    }
    win64_region_remove((uintptr_t)text);win64_region_remove((uintptr_t)only);
    win64_region_remove((uintptr_t)empty);win64_region_remove((uintptr_t)letters);win64_region_remove((uintptr_t)stack);
    win64_set_error(saved);
    fputs("PREY_STRSPN_SELF_TEST whitespace=1 interior=1 all=1 empty=1 empty_set=1 letters=1 complement=1 passed\n",stderr);
}

void win64_convert_self_test(void) {
    uint16_t name[]={'e','n','-','U','S',0};
    unsigned char dest[16];
    uint64_t ret=0,stack[12];
    win64_region_add((uintptr_t)name,sizeof(name),0);
    win64_region_add((uintptr_t)dest,sizeof(dest),1);
    win64_region_add((uintptr_t)&ret,sizeof(ret),1);
    win64_region_add((uintptr_t)stack,sizeof(stack),1);
    memset(dest,0xa5,sizeof(dest));
    CPU c={0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)&ret; c.rdx=(uintptr_t)dest; c.r8=16; c.r9=(uintptr_t)(name+3); stack[9]=16;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","wcstombs_s") || c.rsp!=(uintptr_t)&stack[5]
        || c.rax || ret!=3 || memcmp(dest,"US",3) || dest[3]!=0xa5) {
        fprintf(stderr,"WCSTOMBS country rax=0x%" PRIx64 " ret=%" PRIu64 " bytes=%02x %02x %02x %02x\n",c.rax,ret,dest[0],dest[1],dest[2],dest[3]);
        string_stop("wcstombs country");
    }
    memset(dest,0xa5,sizeof(dest)); ret=7;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)&ret; c.rdx=(uintptr_t)dest; c.r8=16; c.r9=0; stack[9]=16;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","wcstombs_s") || c.rsp!=(uintptr_t)&stack[5]
        || c.rax!=22 || ret!=SIZE_MAX || dest[0] || dest[1]!=0xa5) string_stop("wcstombs null");
    memset(dest,0xa5,sizeof(dest)); ret=7;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)&ret; c.rdx=(uintptr_t)dest; c.r8=2; c.r9=(uintptr_t)(name+3); stack[9]=16;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","wcstombs_s") || c.rax!=34 || ret!=SIZE_MAX || dest[0] || dest[1]!=0xa5)
        string_stop("wcstombs range");
    ret=7;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)&ret; c.rdx=0; c.r8=0; c.r9=(uintptr_t)(name+3); stack[9]=16;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","wcstombs_s") || c.rax || ret!=3) string_stop("wcstombs query");
    memset(dest,0xa5,sizeof(dest)); ret=7;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)&ret; c.rdx=(uintptr_t)dest; c.r8=2; c.r9=(uintptr_t)(name+3); stack[9]=SIZE_MAX;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","wcstombs_s") || c.rax!=80 || ret!=2 || dest[0]!='U' || dest[1] || dest[2]!=0xa5)
        string_stop("wcstombs truncate");
    memset(dest,0xa5,sizeof(dest));
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)dest;c.rdx=(uintptr_t)(name+3);c.r8=2;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","wcstombs") || c.rsp!=(uintptr_t)&stack[5]
        || c.rax!=2 || memcmp(dest,"US",2) || dest[2]!=0xa5) string_stop("plain wcstombs exact limit");
    c.rsp=(uintptr_t)&stack[4]; c.r8=16;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","wcstombs") || c.rax!=2
        || memcmp(dest,"US",3) || dest[3]!=0xa5) string_stop("plain wcstombs terminator");
    c.rsp=(uintptr_t)&stack[4]; c.rcx=0;c.r8=0;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","wcstombs") || c.rax!=2)
        string_stop("plain wcstombs length query");
    char text[]="US";
    uint64_t slot=(uintptr_t)text; uint16_t wide[8];
    win64_region_add((uintptr_t)text,sizeof(text),0);
    win64_region_add((uintptr_t)&slot,sizeof(slot),1);
    win64_region_add((uintptr_t)wide,sizeof(wide),1);
    memset(wide,0xa5,sizeof(wide)); ret=7; slot=(uintptr_t)text;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)&ret; c.rdx=0; c.r8=0; c.r9=(uintptr_t)&slot; stack[9]=16; stack[10]=0;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","mbsrtowcs_s") || c.rsp!=(uintptr_t)&stack[5]
        || c.rax || ret!=3 || slot!=(uintptr_t)text) string_stop("mbsrtowcs query");
    memset(wide,0xa5,sizeof(wide)); ret=7; slot=(uintptr_t)text;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)&ret; c.rdx=(uintptr_t)wide; c.r8=8; c.r9=(uintptr_t)&slot; stack[9]=16; stack[10]=0;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","mbsrtowcs_s") || c.rax || ret!=3
        || wide[0]!='U' || wide[1]!='S' || wide[2] || wide[3]!=0xa5a5 || slot) string_stop("mbsrtowcs write");
    memset(wide,0xa5,sizeof(wide)); ret=7; slot=(uintptr_t)text;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)&ret; c.rdx=(uintptr_t)wide; c.r8=2; c.r9=(uintptr_t)&slot; stack[9]=16; stack[10]=0;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","mbsrtowcs_s") || c.rax!=34 || ret!=SIZE_MAX || wide[0] || wide[1]!=0xa5a5)
        string_stop("mbsrtowcs range");
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)&ret; c.rdx=0; c.r8=0; c.r9=0; stack[9]=16; stack[10]=0;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","mbsrtowcs_s") || c.rax!=22) string_stop("mbsrtowcs null");
    slot=(uintptr_t)wide; memset(dest,0xa5,sizeof(dest)); ret=7;
    wide[0]='U'; wide[1]='S'; wide[2]=0;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)&ret; c.rdx=(uintptr_t)dest; c.r8=16; c.r9=(uintptr_t)&slot; stack[9]=16; stack[10]=0;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","wcsrtombs_s") || c.rax || ret!=3
        || memcmp(dest,"US",3) || dest[3]!=0xa5 || slot) string_stop("wcsrtombs write");
    memset(dest,0xa5,sizeof(dest));
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)dest; c.rdx='A';
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","wctomb") || c.rsp!=(uintptr_t)&stack[5]
        || c.rax!=1 || dest[0]!='A' || dest[1]!=0xa5) string_stop("wctomb ascii");
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=0; c.rdx='A';
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","wctomb") || c.rax || c.rsp!=(uintptr_t)&stack[5])
        string_stop("wctomb null");
    dest[0]=0xa5; dest[1]=0xa5; dest[2]=0xa5;
    CPU locale={0};
    if (!win64_locale_call(&locale,"___lc_codepage_func")) string_stop("wctomb locale");
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)dest; c.rdx=0x20ac;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","wctomb") || c.rsp!=(uintptr_t)&stack[5])
        string_stop("wctomb euro call");
    int euro_ok=locale.rax==65001 ? (c.rax==3 && dest[0]==0xe2 && dest[1]==0x82 && dest[2]==0xac)
        : (locale.rax==0 && c.rax==(uint32_t)-1 && dest[0]==0xa5);
    if (!euro_ok) {
        fprintf(stderr,"WCTOMB euro cp=%" PRIu64 " rax=0x%" PRIx64 " b=%02x %02x %02x\n",locale.rax,c.rax,dest[0],dest[1],dest[2]);
        string_stop("wctomb euro");
    }
    dest[0]=0xa5;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)dest; c.rdx=0xd800;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","wctomb") || c.rax!=(uint32_t)-1 || dest[0]!=0xa5)
        string_stop("wctomb surrogate");
    char ascii[]="US";
    unsigned char euro[]={0xe2,0x82,0xac,'A',0}, face[]={0xf0,0x9f,0x98,0x80,0}, badmb[]={0x80,0};
    char utf8_locale[]="en-US.UTF8";
    win64_region_add((uintptr_t)ascii,sizeof(ascii),0);
    win64_region_add((uintptr_t)euro,sizeof(euro),0);
    win64_region_add((uintptr_t)face,sizeof(face),0);
    win64_region_add((uintptr_t)badmb,sizeof(badmb),0);
    win64_region_add((uintptr_t)utf8_locale,sizeof(utf8_locale),0);
    stack[4]=0;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4];
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","_errno") || c.rsp!=(uintptr_t)&stack[5] || !c.rax)
        string_stop("mbstowcs errno");
    int *errslot=(int *)(uintptr_t)c.rax;
    memset(wide,0xa5,sizeof(wide)); win64_stdio_set_errno(99); stack[4]=0;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)wide; c.rdx=(uintptr_t)ascii; c.r8=4;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","mbstowcs") || c.rsp!=(uintptr_t)&stack[5]
        || c.rax!=2 || wide[0]!='U' || wide[1]!='S' || wide[2] || wide[3]!=0xa5a5 || *errslot) {
        fprintf(stderr,"MBSTOWCS ascii rax=0x%" PRIx64 " u=%x %x %x %x errno=%d\n",c.rax,wide[0],wide[1],wide[2],wide[3],*errslot);
        string_stop("mbstowcs ascii");
    }
    memset(wide,0xa5,sizeof(wide)); stack[4]=0;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)wide; c.rdx=(uintptr_t)ascii; c.r8=2;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","mbstowcs") || c.rax!=2
        || wide[0]!='U' || wide[1]!='S' || wide[2]!=0xa5a5)
        string_stop("mbstowcs exact");
    memset(wide,0xa5,sizeof(wide)); stack[4]=0;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)wide; c.rdx=(uintptr_t)ascii; c.r8=0;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","mbstowcs") || c.rax || wide[0]!=0xa5a5)
        string_stop("mbstowcs zero");
    stack[4]=0;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=0; c.rdx=(uintptr_t)ascii; c.r8=0;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","mbstowcs") || c.rsp!=(uintptr_t)&stack[5] || c.rax!=2)
        string_stop("mbstowcs query");
    CPU before={0};
    if (!win64_locale_call(&before,"___lc_codepage_func")) string_stop("mbstowcs codepage");
    uint64_t original_cp=before.rax;
    stack[4]=0;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=2; c.rdx=0;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-locale-l1-1-0.dll","setlocale") || !c.rax)
        string_stop("mbstowcs locale query");
    uint64_t saved_locale=c.rax;
    stack[4]=0;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=2; c.rdx=(uintptr_t)utf8_locale;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-locale-l1-1-0.dll","setlocale") || !c.rax)
        string_stop("mbstowcs locale utf8");
    before=(CPU){0};
    if (!win64_locale_call(&before,"___lc_codepage_func") || before.rax!=65001) string_stop("mbstowcs utf8 codepage");
    memset(wide,0xa5,sizeof(wide)); stack[4]=0;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)wide; c.rdx=(uintptr_t)euro; c.r8=4;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","mbstowcs") || c.rax!=2
        || wide[0]!=0x20ac || wide[1]!='A' || wide[2] || wide[3]!=0xa5a5) {
        fprintf(stderr,"MBSTOWCS euro rax=0x%" PRIx64 " u=%x %x %x %x\n",c.rax,wide[0],wide[1],wide[2],wide[3]);
        string_stop("mbstowcs euro");
    }
    memset(wide,0xa5,sizeof(wide)); stack[4]=0;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)wide; c.rdx=(uintptr_t)face; c.r8=4;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","mbstowcs") || c.rax!=2
        || wide[0]!=0xd83d || wide[1]!=0xde00 || wide[2] || wide[3]!=0xa5a5)
        string_stop("mbstowcs surrogate");
    memset(wide,0xa5,sizeof(wide)); win64_stdio_set_errno(0); stack[4]=0;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=(uintptr_t)wide; c.rdx=(uintptr_t)badmb; c.r8=4;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","mbstowcs") || c.rax!=(uint64_t)-1
        || wide[0] || wide[1]!=0xa5a5 || *errslot!=42)
        string_stop("mbstowcs eilseq");
    stack[4]=0;
    c=(CPU){0}; c.rsp=(uintptr_t)&stack[4]; c.rcx=2; c.rdx=saved_locale;
    if (!win64_dispatch_import(&c,"api-ms-win-crt-locale-l1-1-0.dll","setlocale") || !c.rax)
        string_stop("mbstowcs locale restore");
    before=(CPU){0};
    if (!win64_locale_call(&before,"___lc_codepage_func") || before.rax!=original_cp)
        string_stop("mbstowcs codepage restored");
    win64_region_remove((uintptr_t)utf8_locale); win64_region_remove((uintptr_t)badmb);
    win64_region_remove((uintptr_t)face); win64_region_remove((uintptr_t)euro);
    win64_region_remove((uintptr_t)ascii);
    win64_region_remove((uintptr_t)wide);
    win64_region_remove((uintptr_t)text); win64_region_remove((uintptr_t)&slot);
    win64_region_remove((uintptr_t)name); win64_region_remove((uintptr_t)dest);
    win64_region_remove((uintptr_t)&ret); win64_region_remove((uintptr_t)stack);
    fputs("PREY_WCSTOMBS_SELF_TEST country=1 null=1 range=1 query=1 truncate=1 passed\n",stderr);
    fputs("PREY_MBSRTOWCS_SELF_TEST query=1 write=1 range=1 null=1 wcsrtombs=1 passed\n",stderr);
    fputs("PREY_WCTOMB_SELF_TEST ascii=1 null=1 euro=1 surrogate=1 passed\n",stderr);
    fputs("PREY_MBSTOWCS_SELF_TEST ascii=1 exact=1 zero=1 query=1 euro=1 surrogate=1 eilseq=1 passed\n",stderr);
}
