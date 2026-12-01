/* MSVC/UCRT's unsigned 32-bit LCG, with one independent guest state per thread.
 * Bionic's rand/srand use a different algorithm and are never substituted. */
#include "win64_utility.h"
#include "win64.h"
#include "win64_stdio.h"
#include "win64_jump.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <locale.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <xmmintrin.h>
#else
#include <pthread.h>
#include <sys/random.h>
#endif
static _Thread_local uint32_t random_state=1;
static _Noreturn void utility_stop(const char *reason){fprintf(stderr,"STOP Win64 utility %s\n",reason);fflush(stderr);_Exit(73);}
static unsigned decimal_byte(uint64_t address){return *(const unsigned char*)win64_pointer(address,1,0);}
static unsigned decimal_next(uint64_t *address){if(*address==UINT64_MAX)utility_stop("atoi address overflow");return decimal_byte(++*address);}
static uint32_t windows_atoi(uint64_t address){
    if(!address){win64_stdio_set_errno(22);utility_stop("atoi invalid-parameter callback required for NULL");}
    unsigned c=decimal_byte(address);
    /* These are exactly the whitespace bytes in both supported C/UTF8 locales. */
    while(c==' '||(c>=9&&c<=13))c=decimal_next(&address);
    int negative=c=='-';if(c=='-'||c=='+')c=decimal_next(&address);
    uint32_t value=0,limit=negative?UINT32_C(2147483648):UINT32_C(2147483647);int overflow=0;
    while(c>='0'&&c<='9'){unsigned digit=c-'0';
        if(value>limit/10||(value==limit/10&&digit>limit%10))overflow=1;
        else if(!overflow)value=value*10+digit;
        c=decimal_next(&address);
    }
    if(overflow){win64_stdio_set_errno(34);value=limit;}
    return negative?UINT32_C(0)-value:value;
}
static void numeric_end(uint64_t output,uint64_t address){if(output)memcpy(win64_pointer(output,8,1),&address,8);}
static unsigned numeric_digit(unsigned c){
    if(c>='0'&&c<='9')return c-'0';
    if(c>='A'&&c<='Z')return c-'A'+10;
    if(c>='a'&&c<='z')return c-'a'+10;
    return 36;
}
/* Win64 long/unsigned long stay32bit on the AArch64 LP64 host. The shared
 * integer parser uses the supported C/UTF8 locale's ASCII whitespace/digits;
 * native UCRT accepts0x without digits as no conversion (endptr=input).
 * Invalid input/base retains the existing explicit callback STOP policy. */
static uint32_t windows_integer(uint64_t input,uint64_t output,int base,int is_signed){
    numeric_end(output,input);
    if(!input||base<0||base==1||base>36){win64_stdio_set_errno(22);utility_stop(is_signed?"strtol invalid-parameter callback required":"strtoul invalid-parameter callback required");}
    uint64_t address=input;unsigned c=decimal_byte(address);
    while(c==' '||(c>=9&&c<=13))c=decimal_next(&address);
    int negative=c=='-';if(c=='-'||c=='+')c=decimal_next(&address);
    if((base==0||base==16)&&c=='0'){
        uint64_t next=address;unsigned look=decimal_next(&next);
        if(look=='x'||look=='X'){base=16;address=next;c=decimal_next(&address);}
        else if(!base)base=8;
    }
    if(!base)base=10;
    uint32_t value=0,limit=is_signed?(negative?UINT32_C(2147483648):UINT32_C(2147483647)):UINT32_MAX;
    int any=0,overflow=0;unsigned digit;
    while((digit=numeric_digit(c))<(unsigned)base){
        any=1;
        if(value>limit/(unsigned)base||(value==limit/(unsigned)base&&digit>limit%(unsigned)base))overflow=1;
        else if(!overflow)value=value*(unsigned)base+digit;
        c=decimal_next(&address);
    }
    if(any)numeric_end(output,address);
    if(overflow){win64_stdio_set_errno(34);return limit;}
    return negative?UINT32_C(0)-value:value;
}
static uint64_t windows_integer64(uint64_t input,uint64_t output,int base,int is_signed){
    numeric_end(output,input);
    if(!input||base<0||base==1||base>36){win64_stdio_set_errno(22);utility_stop(is_signed?"_strtoi64 invalid-parameter callback required":"_strtoui64 invalid-parameter callback required");}
    uint64_t address=input;unsigned c=decimal_byte(address);
    while(c==' '||(c>=9&&c<=13))c=decimal_next(&address);
    int negative=c=='-';if(c=='-'||c=='+')c=decimal_next(&address);
    if((base==0||base==16)&&c=='0'){
        uint64_t next=address;unsigned look=decimal_next(&next);
        if(look=='x'||look=='X'){base=16;address=next;c=decimal_next(&address);}
        else if(!base)base=8;
    }
    if(!base)base=10;
    uint64_t value=0,limit=is_signed?(negative?UINT64_C(0x8000000000000000):UINT64_C(0x7fffffffffffffff)):UINT64_MAX;
    int any=0,overflow=0;unsigned digit;
    while((digit=numeric_digit(c))<(unsigned)base){
        any=1;
        if(value>limit/(uint64_t)base||(value==limit/(uint64_t)base&&digit>limit%(uint64_t)base))overflow=1;
        else if(!overflow)value=value*(uint64_t)base+digit;
        c=decimal_next(&address);
    }
    if(any)numeric_end(output,address);
    if(overflow){win64_stdio_set_errno(34);return limit;}
    return negative?UINT64_C(0)-value:value;
}
#ifdef _WIN32
static INIT_ONCE numeric_once=INIT_ONCE_STATIC_INIT;
static _locale_t numeric_locale;
static BOOL CALLBACK numeric_init(PINIT_ONCE once,PVOID argument,PVOID *context){
    (void)once;(void)argument;(void)context;numeric_locale=_create_locale(LC_NUMERIC,"C");return TRUE;
}
#else
static pthread_once_t numeric_once=PTHREAD_ONCE_INIT;
static locale_t numeric_locale;
static void numeric_init(void){numeric_locale=newlocale(LC_NUMERIC_MASK,"C",(locale_t)0);}
#endif
static uint64_t numeric_convert(const char *text,char **end){
    uint64_t bits;int saved_errno=errno;
#if defined(__aarch64__)
    uint64_t control,status;__asm__ volatile("mrs %0,fpcr\n\tmrs %1,fpsr":"=r"(control),"=r"(status));
    uint64_t desired=control&~((UINT64_C(3)<<22)|(UINT64_C(1)<<24)|(UINT64_C(31)<<8)|(UINT64_C(1)<<15));
    __asm__ volatile("msr fpcr,%0\n\tmsr fpsr,xzr"::"r"(desired):"memory");
#else
    unsigned control=_mm_getcsr();_mm_setcsr(0x1f80u);
#endif
#ifdef _WIN32
    if(!InitOnceExecuteOnce(&numeric_once,numeric_init,NULL,NULL)||!numeric_locale)utility_stop("C numeric locale allocation");
    double value=_strtod_l(text,end,numeric_locale);
#else
    if(pthread_once(&numeric_once,numeric_init)||!numeric_locale)utility_stop("C numeric locale allocation");
    double value=strtod_l(text,end,numeric_locale);
#endif
    memcpy(&bits,&value,8);
#if defined(__aarch64__)
    __asm__ volatile("msr fpcr,%0\n\tmsr fpsr,%1"::"r"(control),"r"(status):"memory");
#else
    _mm_setcsr(control);
#endif
    errno=saved_errno;return bits;
}
static unsigned numeric_lower(unsigned c){return c>='A'&&c<='Z'?c+('a'-'A'):c;}
static int numeric_word(const char *text,const char *word){
    while(*word)if(numeric_lower((unsigned char)*text++)!=(unsigned char)*word++)return 0;
    return 1;
}
static uint64_t windows_strtod(uint64_t input,uint64_t output,unsigned rounding){
    numeric_end(output,input);
    if(!input){win64_stdio_set_errno(22);utility_stop("strtod invalid-parameter callback required for NULL");}
    /* Both supported guest locales have NUMERIC C. The core validates a NUL
     * string (at most 32767 bytes); no host locale or unchecked guest pointer. */
    const char *text=win64_string_a(input),*token=text;char *end;
    while(*token==' '||(*token>=9&&*token<=13))++token;
    int negative=*token=='-';if(*token=='+'||*token=='-')++token;
    uint64_t sign=negative?UINT64_C(0x8000000000000000):0;
    uint64_t bits;
    if(numeric_word(token,"nan")){
        end=(char*)token+3;
        if(token[3]=='('){
            const char *p=token+4;
            while(numeric_digit((unsigned char)*p)<36||*p=='_')++p;
            if(*p==')')end=(char*)p+1;
        }
        bits=sign|UINT64_C(0x7fffffffffffffff);
        if(numeric_word(token+3,"(snan)"))bits=sign|UINT64_C(0x7ff0000000000001);
        else if(numeric_word(token+3,"(ind)"))bits=UINT64_C(0xfff8000000000000);
    }else if(numeric_word(token,"inf")){
        bits=sign|UINT64_C(0x7ff0000000000000);end=(char*)token+(numeric_word(token,"infinity")?8:3);
    }else{
        bits=numeric_convert(text,&end);uint64_t magnitude=bits&UINT64_C(0x7fffffffffffffff);
        int hex=token[0]=='0'&&(token[1]=='x'||token[1]=='X'),nonzero=0;unsigned significant_digits=0;
        const char *mantissa=token+(hex?2:0);
        for(const char *p=mantissa;p<end;++p){
            unsigned c=(unsigned char)*p;
            if((!hex&&(c=='e'||c=='E'))||(hex&&(c=='p'||c=='P')))break;
            if(numeric_digit(c)<(hex?16u:10u)){
                if(c!='0')nonzero=1;
                if(nonzero&&++significant_digits>768)utility_stop("strtod mantissa exceeds 768 significant digits");
            }
        }
        /* shortcut: nonzero numeric literals require RNE. UCRT's directed
         * decimal rounding and range clamps differ from Bionic. RNE supports
         * the full range through 768 significant mantissa digits. Longer input
         * requires UCRT's truncation algorithm and is explicitly unsupported;
         * all RCs support exact zero, no conversion and specials. */
        if(rounding&&nonzero)utility_stop("strtod directed-rounding nonzero literal");
        if(nonzero&&(magnitude==0||magnitude==UINT64_C(0x7ff0000000000000)))win64_stdio_set_errno(34);
    }
    numeric_end(output,input+(uint64_t)(end-text));return bits;
}
static uint64_t windows_bsearch(CPU *cpu){
    int saved_errno=errno;
    uint64_t key=cpu->rcx,base=cpu->rdx,count=cpu->r8,width=cpu->r9,function=win64_argument(cpu,4);
    if((!base&&count)||!width||!function){
        win64_stdio_set_errno(22);utility_stop("bsearch invalid-parameter callback required");
    }
    if(!count){errno=saved_errno;return 0;}
    if(width>UINT64_MAX/count||base>UINT64_MAX-count*width)utility_stop("bsearch array geometry overflow");
    win64_pointer(base,(size_t)(count*width),0);
    if(cpu->rsp<64)utility_stop("bsearch comparator stack underflow");
    uint64_t frame=(cpu->rsp-48)&~UINT64_C(15),sentinel=UINT64_C(0xe5ef00d0);
    win64_pointer(frame-8,40,1);
    while(count){
        /* UCRT selects the lower median for even counts. The key is opaque:
         * NULL and pointer-valued keys are passed untouched to the comparator. */
        uint64_t middle=(count-1)/2,element=base+middle*width;
        win64_pointer(element,(size_t)width,0);
        CPU call=*cpu;call.rcx=key;call.rdx=element;call.rsp=frame;
        errno=saved_errno;push64(&call,sentinel);dispatch(&call,function);saved_errno=errno;
        uint64_t returned;memcpy(&returned,win64_pointer(frame-8,8,0),8);
        if(call.rsp!=frame||returned!=sentinel)utility_stop("bsearch comparator shadow/return stack imbalance");
        int32_t result=(int32_t)(uint32_t)call.rax;
        if(!result){errno=saved_errno;return element;}
        if(result<0)count=middle;
        else{base=element+width;count-=middle+1;}
    }
    errno=saved_errno;return 0;
}
/* The function behind an ordinary main-image target or NULL (android/host/bootstrap.c); absent in
 * the host test builds, where every comparison goes through dispatch(). */
#if defined(__GNUC__)
void (*frostpunk_static_target(uint64_t target))(CPU *) __attribute__((weak));
#define SORT_STATIC_TARGET(target) (frostpunk_static_target?frostpunk_static_target(target):NULL)
#else
#define SORT_STATIC_TARGET(target) NULL
#endif
/* The render thread sorts its draw queue with qsort every frame; looking the comparator up in the
 * dispatcher for every comparison was about 4 % of that thread.  The comparator is resolved once
 * per sort; every comparison still starts from a full copy of the caller's CPU state and checks
 * both elements and the frame, as before. */
typedef struct {CPU *parent;uint64_t base,count,width,function,frame;void (*direct)(CPU *);int host_errno;} guest_sort;
static int sort_compare(guest_sort *sort,uint64_t left,uint64_t right){
    uint64_t a=sort->base+left*sort->width,b=sort->base+right*sort->width;
    win64_pointer(a,(size_t)sort->width,0);win64_pointer(b,(size_t)sort->width,0);
    win64_pointer(sort->frame-8,40,1);
    CPU call=*sort->parent;call.rcx=a;call.rdx=b;call.rsp=sort->frame;
    const uint64_t sentinel=UINT64_C(0xe5ef00d8);
    errno=sort->host_errno;push64(&call,sentinel);
    if(sort->direct){call.rip=sort->function;sort->direct(&call);}else dispatch(&call,sort->function);
    sort->host_errno=errno;
    uint64_t returned;memcpy(&returned,win64_pointer(sort->frame-8,8,0),8);
    if(call.rsp!=sort->frame||returned!=sentinel)utility_stop("qsort comparator shadow/return stack imbalance");
    return (int32_t)(uint32_t)call.rax;
}
static void sort_swap(guest_sort *sort,uint64_t left,uint64_t right){
    if(left==right)return;
    size_t remaining=(size_t)sort->width;
    unsigned char *a=win64_pointer(sort->base+left*sort->width,remaining,1);
    unsigned char *b=win64_pointer(sort->base+right*sort->width,remaining,1);
    while(remaining>=16){
        unsigned char value[16];memcpy(value,a,16);memcpy(a,b,16);memcpy(b,value,16);
        a+=16;b+=16;remaining-=16;
    }
    while(remaining--){unsigned char value=*a;*a++=*b;*b++=value;}
}
static void sort_sift(guest_sort *sort,uint64_t root,uint64_t count){
    while(root<count/2){
        uint64_t child=root*2+1;
        if(child+1<count&&sort_compare(sort,child,child+1)<0)++child;
        if(sort_compare(sort,root,child)>=0)return;
        sort_swap(sort,root,child);root=child;
    }
}
static void windows_qsort(CPU *cpu){
    guest_sort sort={cpu,cpu->rcx,cpu->rdx,cpu->r8,cpu->r9,0,NULL,errno};
    if((!sort.base&&sort.count)||!sort.width||!sort.function){
        win64_stdio_set_errno(22);utility_stop("qsort invalid-parameter callback required");
    }
    if(!sort.count)return;
    if(sort.width>SIZE_MAX/sort.count||sort.base>UINT64_MAX-sort.count*sort.width)
        utility_stop("qsort array geometry overflow");
    size_t bytes=(size_t)(sort.count*sort.width);win64_pointer(sort.base,bytes,1);
    if(sort.count<2){errno=sort.host_errno;return;}
    if(cpu->rsp<64)utility_stop("qsort comparator stack underflow");
    sort.frame=(cpu->rsp-48)&~UINT64_C(15);win64_pointer(sort.frame-8,40,1);
    sort.direct=SORT_STATIC_TARGET(sort.function);
    if(sort.base<sort.frame+32&&sort.frame-8<sort.base+bytes)utility_stop("qsort array overlaps comparator stack");
    /* Bionic API30 has no contextual qsort_r. An in-place heap gives bounded
     * O(n log n) comparisons, no native callback cast and no shared context. */
    for(uint64_t parent=sort.count/2;parent;){--parent;sort_sift(&sort,parent,sort.count);}
    for(uint64_t count=sort.count;count>1;){--count;sort_swap(&sort,0,count);sort_sift(&sort,0,count);}
    win64_pointer(sort.base,bytes,1);errno=sort.host_errno;
}
/* UCRT's abstract control/status word is not MXCSR bit order. Measured on x64:
 * flag/mask index {invalid, denormal, zerodivide, overflow, underflow, inexact}
 * maps MXCSR flags 0x01,0x02,0x04,0x08,0x10,0x20 and masks 0x80..0x1000 onto
 * abstract bits 0x10, 0x80000, 0x08, 0x04, 0x02, 0x01. Rounding bits 8-9 match
 * the existing fesetround shift. Denormal 1/2/3 is FTZ|DAZ, DAZ, FTZ.
 * x64 ignores precision and infinity control. */
static const uint32_t fp_abstract[6]={0x10u,0x80000u,0x08u,0x04u,0x02u,0x01u};
static const uint32_t fp_mx_flag[6]={0x01u,0x02u,0x04u,0x08u,0x10u,0x20u};
static const uint32_t fp_mx_mask[6]={0x0080u,0x0100u,0x0200u,0x0400u,0x0800u,0x1000u};
enum { FP_CW_EM=0x0008001fu, FP_CW_RC=0x00000300u, FP_CW_PC=0x00030000u, FP_CW_IC=0x00040000u,
    FP_CW_DN=0x03000000u, FP_CW_AMBIGUOUS=0x80000000u,
    FP_CW_SUPPORTED=FP_CW_EM|FP_CW_RC|FP_CW_PC|FP_CW_IC|FP_CW_DN|FP_CW_AMBIGUOUS };
static int fp_log_mute;
static uint32_t fp_status_word(uint32_t mxcsr){
    uint32_t status=0;
    for(unsigned i=0;i<6;++i) if(mxcsr&fp_mx_flag[i]) status|=fp_abstract[i];
    return status;
}
static unsigned fp_dn_code(uint32_t mxcsr){
    int daz=(mxcsr&64u)!=0,ftz=(mxcsr&32768u)!=0;
    if(daz&&ftz)return 1; if(daz)return 2; if(ftz)return 3; return 0;
}
static uint32_t fp_control_word(uint32_t mxcsr){
    uint32_t word=((mxcsr>>13)&3u)<<8;
    for(unsigned i=0;i<6;++i) if(mxcsr&fp_mx_mask[i]) word|=fp_abstract[i];
    word|=fp_dn_code(mxcsr)<<24;
    return word;
}
static void fp_apply_word(uint32_t *mxcsr,uint32_t word,uint32_t mask){
    if(mask&FP_CW_EM){
        for(unsigned i=0;i<6;++i){
            if(word&fp_abstract[i]) *mxcsr|=fp_mx_mask[i];
            else *mxcsr&=~fp_mx_mask[i];
        }
    }
    if(mask&FP_CW_RC){
        unsigned rounding=(word>>8)&3u;
        *mxcsr=(*mxcsr&~0x6000u)|(rounding<<13);
        win64_jump_set_round(rounding);
    }
    if(mask&FP_CW_DN){
        *mxcsr&=~(64u|32768u);
        unsigned denormal=(word>>24)&3u;
        if(denormal==1) *mxcsr|=64u|32768u;
        else if(denormal==2) *mxcsr|=64u;
        else if(denormal==3) *mxcsr|=32768u;
    }
}
static void fp_log(const char *api,uint32_t neu,uint32_t mask,uint32_t word,uint32_t mxcsr,unsigned err){
    if(fp_log_mute)return;
    static int logged; if(logged>=8)return; ++logged;
    fprintf(stderr,"FP_CONTROL %s new=0x%x mask=0x%x word=0x%x mxcsr=0x%x err=%u\n",api,neu,mask,word,mxcsr,err);
}
static int fp_clear(CPU *cpu){
    uint32_t status=fp_status_word(cpu->mxcsr);
    cpu->mxcsr&=~0x3fu;
    cpu->rax=status;
    fp_log("_clearfp",0,0,status,cpu->mxcsr,0);
    return 1;
}
static int fp_control(CPU *cpu){
    uint64_t current=cpu->rcx; uint32_t neu=(uint32_t)cpu->rdx, mask=(uint32_t)cpu->r8;
    if(mask&~FP_CW_SUPPORTED){
        win64_stdio_set_errno(22); cpu->rax=22;
        fp_log("_controlfp_s",neu,mask,fp_control_word(cpu->mxcsr),cpu->mxcsr,22);
        return 1;
    }
    uint32_t mx=cpu->mxcsr, old=fp_control_word(mx), merged=(old&~mask)|(neu&mask);
    fp_apply_word(&mx,merged,mask);
    cpu->mxcsr=mx;
    uint32_t word=fp_control_word(mx);
    if(current) memcpy(win64_pointer(current,4,1),&word,4);
    cpu->rax=0;
    fp_log("_controlfp_s",neu,mask,word,mx,0);
    return 1;
}
int win64_utility_call(CPU *cpu,const char *name) {
    if(!strcmp(name,"qsort")){windows_qsort(cpu);return 1;}
    if(!strcmp(name,"bsearch")){cpu->rax=windows_bsearch(cpu);return 1;}
    if(!strcmp(name,"strtod")||!strcmp(name,"strtoul")||!strcmp(name,"strtol")){
        int saved_errno=errno;
        if(!strcmp(name,"strtod"))cpu->xmm[0].u64[0]=windows_strtod(cpu->rcx,cpu->rdx,(cpu->mxcsr>>13)&3u);
        else cpu->rax=windows_integer(cpu->rcx,cpu->rdx,(int32_t)cpu->r8,!strcmp(name,"strtol"));
        errno=saved_errno;return 1;
    }
    if(!strcmp(name,"_strtoi64")||!strcmp(name,"_strtoui64")){
        int saved_errno=errno;
        cpu->rax=windows_integer64(cpu->rcx,cpu->rdx,(int32_t)cpu->r8,name[6]=='i');
        errno=saved_errno;return 1;
    }
    if(!strcmp(name,"atof")){
        int saved_errno=errno;
        cpu->xmm[0].u64[0]=windows_strtod(cpu->rcx,0,(cpu->mxcsr>>13)&3u);
        errno=saved_errno;return 1;
    }
    /* float strtof(const char *, char **). Same parser as strtod, then one
     * RNE conversion into the low 32 bits of xmm0. */
    if(!strcmp(name,"strtof")){
        int saved_errno=errno;
        uint64_t bits=windows_strtod(cpu->rcx,cpu->rdx,(cpu->mxcsr>>13)&3u);
        double value; memcpy(&value,&bits,8);
        float narrow=(float)value; uint32_t narrow_bits;
        memcpy(&narrow_bits,&narrow,4);
        cpu->xmm[0].u64[0]=0; cpu->xmm[0].u64[1]=0; cpu->xmm[0].f32[0]=narrow;
        errno=saved_errno;
        static unsigned logged;
        if(logged<8){fprintf(stderr,"PREY_STRTOF bits=0x%08x\n",narrow_bits);++logged;}
        return 1;
    }
    if(!strcmp(name,"atoi")){cpu->rax=windows_atoi(cpu->rcx);return 1;}
    if(!strcmp(name,"_atoi64")){
        /* __int64 _atoi64(const char *). Base 10, no end pointer. */
        int saved_errno=errno;
        cpu->rax=windows_integer64(cpu->rcx,0,10,1);
        errno=saved_errno;
        static unsigned logged;if(logged<4){fprintf(stderr,"PREY_ATOI64 rax=0x%" PRIx64 "\n",cpu->rax);++logged;}
        return 1;
    }
    if(!strcmp(name,"_itoa")||!strcmp(name,"_ltoa")||!strcmp(name,"_ultoa")||!strcmp(name,"_ui64toa")){
        /* Win64 long is 32-bit. Radix 10 keeps a minus; every other radix prints
         * the unsigned bit pattern. _ui64toa is the only 64-bit form. */
        int radix=(int)cpu->r8;int negative=0;uint64_t value;
        if(!cpu->rdx||radix<2||radix>36){win64_stdio_set_errno(22);utility_stop("itoa invalid-parameter callback required");}
        if(!strcmp(name,"_ui64toa"))value=cpu->rcx;
        else if(!strcmp(name,"_ultoa"))value=(uint32_t)cpu->rcx;
        else {int32_t s=(int32_t)cpu->rcx;if(radix==10&&s<0){negative=1;value=(uint32_t)0-(uint32_t)s;}else value=(uint32_t)s;}
        char text[68];char rev[65];int n=0,r=0;
        if(negative)text[n++]='-';
        do{unsigned digit=(unsigned)(value%(uint64_t)radix);rev[r++]=(char)(digit<10?'0'+digit:'a'+digit-10);value/=(uint64_t)radix;}while(value);
        while(r)text[n++]=rev[--r];text[n]=0;
        memcpy(win64_pointer(cpu->rdx,(size_t)n+1,1),text,(size_t)n+1);
        cpu->rax=cpu->rdx;
        static unsigned logged;if(logged<4){fprintf(stderr,"PREY_ITOA name=%s radix=%d\n",name,radix);++logged;}
        return 1;
    }
    if(!strcmp(name,"rand_s")){
        /* errno_t rand_s(unsigned int *). MSVCP treats a nonzero return as a throw. */
        if(!cpu->rcx){win64_stdio_set_errno(22);utility_stop("rand_s invalid-parameter callback required");}
        unsigned int value=0;
#ifndef _WIN32
        unsigned char *out=(unsigned char *)&value;uint32_t got=0;
        while(got<4){
            ssize_t n=getrandom(out+got,4-got,0);
            if(n<0){if(errno==EINTR)continue;utility_stop("rand_s getrandom");}
            if(!n)utility_stop("rand_s getrandom");
            got+=(uint32_t)n;
        }
#else
        if(rand_s(&value))utility_stop("rand_s");
#endif
        memcpy(win64_pointer(cpu->rcx,4,1),&value,4);
        cpu->rax=0;
        static unsigned logged;if(logged<4){fprintf(stderr,"PREY_RAND_S value=0x%x\n",value);++logged;}
        return 1;
    }
    if(!strcmp(name,"_clearfp")||!strcmp(name,"_controlfp_s")){
        int saved_errno=errno;
        int handled=!strcmp(name,"_clearfp")?fp_clear(cpu):fp_control(cpu);
        errno=saved_errno;return handled;
    }
    if(!strcmp(name,"srand")){random_state=(uint32_t)win64_argument(cpu,0);cpu->rax=0;return 1;}
    if(!strcmp(name,"rand")){
        random_state=random_state*UINT32_C(214013)+UINT32_C(2531011);
        cpu->rax=(random_state>>16)&UINT32_C(32767);return 1;
    }
    return 0;
}
void win64_utility_self_test(void) {
    uint32_t saved=random_state;CPU cpu={0};cpu.rsp=UINT64_C(0x12345678);cpu.rbx=UINT64_C(0xabcdef);cpu.cf=1;
    static const uint16_t seed1[]={41,18467,6334,26500,19169,15724,11478,29358};
    cpu.rcx=1;int valid=win64_utility_call(&cpu,"srand");
    for(unsigned i=0;i<sizeof(seed1)/sizeof(seed1[0]);++i)
        valid=win64_utility_call(&cpu,"rand") && cpu.rax==seed1[i] && valid;
    valid=valid && cpu.rsp==UINT64_C(0x12345678) && cpu.rbx==UINT64_C(0xabcdef) && cpu.cf && !win64_utility_call(&cpu,"unknown_utility_function");
    random_state=saved;
    if(!valid)utility_stop("random state/protocol self-test");
    fputs("WIN64_UTILITY_SELF_TEST RAND_MAX=32767 LCG32=1 thread_local=1 state_preserved=1 no_rsp_pop=1 passed\n",stderr);
}
void win64_utility_integer_self_test(void) {
    char maxs[]="9223372036854775807",mins[]="-9223372036854775808",umax[]="18446744073709551615";
    char mix[]="  -42abc",hex[]="0x10",over[]="9223372036854775808";
    uint64_t end=0,stack[8];
    win64_region_add((uintptr_t)maxs,sizeof(maxs),0);win64_region_add((uintptr_t)mins,sizeof(mins),0);
    win64_region_add((uintptr_t)umax,sizeof(umax),0);win64_region_add((uintptr_t)mix,sizeof(mix),0);
    win64_region_add((uintptr_t)hex,sizeof(hex),0);win64_region_add((uintptr_t)over,sizeof(over),0);
    win64_region_add((uintptr_t)&end,sizeof(end),1);win64_region_add((uintptr_t)stack,sizeof(stack),1);
    CPU c={0};c.rsp=(uintptr_t)&stack[4];
    if(!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","_errno")||!c.rax)utility_stop("_errno");
    int *crt=(int *)(uintptr_t)c.rax;int saved=*crt;
    struct {const char *api;char *text;int base;uint64_t expect;uint64_t end_at;int err;} cases[]={
        {"_strtoi64",maxs,10,UINT64_C(0x7fffffffffffffff),0,0},
        {"_strtoi64",mins,10,UINT64_C(0x8000000000000000),0,0},
        {"_strtoui64",umax,10,UINT64_MAX,0,0},
        {"_strtoi64",mix,10,(uint64_t)(int64_t)-42,(uintptr_t)(mix+5),0},
        {"_strtoi64",hex,0,16,0,0},
        {"_strtoi64",over,10,UINT64_C(0x7fffffffffffffff),0,34},
    };
    for(unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);++i){
        *crt=0;end=0;c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)cases[i].text;c.rdx=(uintptr_t)&end;c.r8=(uint32_t)cases[i].base;
        if(!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll",cases[i].api)||c.rsp!=(uintptr_t)&stack[5]||c.rax!=cases[i].expect||*crt!=cases[i].err){
            fprintf(stderr,"STRTOI64 case=%u rax=0x%llx errno=%d\n",i,(unsigned long long)c.rax,*crt);
            utility_stop("_strtoi64 value");
        }
        if(cases[i].end_at&&end!=cases[i].end_at)utility_stop("_strtoi64 end");
    }
    char apos[]="  +99";
    win64_region_add((uintptr_t)apos,sizeof(apos),0);
    struct {char *text;uint64_t expect;int err;} atoi64[]={
        {apos,99,0},
        {mins,UINT64_C(0x8000000000000000),0},
        {over,UINT64_C(0x7fffffffffffffff),34},
    };
    for(unsigned i=0;i<sizeof(atoi64)/sizeof(atoi64[0]);++i){
        *crt=0;c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)atoi64[i].text;
        if(!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","_atoi64")||c.rsp!=(uintptr_t)&stack[5]||c.rax!=atoi64[i].expect||*crt!=atoi64[i].err){
            fprintf(stderr,"ATOI64 case=%u rax=0x%llx errno=%d\n",i,(unsigned long long)c.rax,*crt);
            utility_stop("_atoi64");
        }
    }
    win64_region_remove((uintptr_t)apos);
    *crt=saved;
    char one[]="1.5",negf[]=" -2",bad[]="abc";
    win64_region_add((uintptr_t)one,sizeof(one),0);win64_region_add((uintptr_t)negf,sizeof(negf),0);win64_region_add((uintptr_t)bad,sizeof(bad),0);
    struct {char *text;uint64_t bits;} floats[]={{one,UINT64_C(0x3ff8000000000000)},{negf,UINT64_C(0xc000000000000000)},{bad,0}};
    for(unsigned i=0;i<3;++i){
        c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)floats[i].text;
        if(!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","atof")||c.rsp!=(uintptr_t)&stack[5]||c.xmm[0].u64[0]!=floats[i].bits)utility_stop("atof");
    }
    char endbuf[8]; uint64_t endptr=0;
    win64_region_add((uintptr_t)endbuf,sizeof endbuf,1);
    win64_region_add((uintptr_t)&endptr,sizeof endptr,1);
    struct {char *text;uint32_t bits;int end_off;} narrow[]={
        {one,0x3fc00000u,-1},{negf,0xc0000000u,-1},{bad,0u,-1}
    };
    char mixed[]="1.25xyz";
    win64_region_add((uintptr_t)mixed,sizeof mixed,0);
    for(unsigned i=0;i<3;++i){
        uint32_t got;
        c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)narrow[i].text;
        if(!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","strtof")||c.rsp!=(uintptr_t)&stack[5])utility_stop("strtof");
        memcpy(&got,&c.xmm[0].f32[0],4);
        if(got!=narrow[i].bits||c.xmm[0].u64[1])utility_stop("strtof bits");
    }
    c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)mixed;c.rdx=(uintptr_t)&endptr;
    if(!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll","strtof")||endptr!=(uintptr_t)mixed+4)utility_stop("strtof end");
    { uint32_t got; memcpy(&got,&c.xmm[0].f32[0],4); if(got!=0x3fa00000u)utility_stop("strtof 1.25"); }
    win64_region_remove((uintptr_t)mixed);
    win64_region_remove((uintptr_t)&endptr);
    win64_region_remove((uintptr_t)endbuf);
    win64_region_remove((uintptr_t)one);win64_region_remove((uintptr_t)negf);win64_region_remove((uintptr_t)bad);
    char buf[68];
    win64_region_add((uintptr_t)buf,sizeof buf,1);
    struct {const char *api;uint64_t value;int radix;const char *expect;} itoa[]={
        {"_itoa",0,10,"0"},
        {"_itoa",42,10,"42"},
        {"_itoa",(uint64_t)(int32_t)-42,10,"-42"},
        {"_itoa",UINT64_C(0xffffffff80000000),10,"-2147483648"},
        {"_itoa",UINT64_C(0xffffffff),16,"ffffffff"},
        {"_itoa",255,16,"ff"},
        {"_ltoa",UINT64_C(0xffffffff),10,"-1"},
        {"_ultoa",UINT64_C(0x80000000),10,"2147483648"},
        {"_ui64toa",UINT64_MAX,10,"18446744073709551615"},
        {"_ui64toa",0,2,"0"},
    };
    for(unsigned i=0;i<sizeof(itoa)/sizeof(itoa[0]);++i){
        memset(buf,0x5a,sizeof buf);
        c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=itoa[i].value;c.rdx=(uintptr_t)buf;c.r8=(uint32_t)itoa[i].radix;
        size_t expect_n=strlen(itoa[i].expect);
        if(!win64_dispatch_import(&c,"api-ms-win-crt-convert-l1-1-0.dll",itoa[i].api)||c.rsp!=(uintptr_t)&stack[5]||c.rax!=(uintptr_t)buf||strcmp(buf,itoa[i].expect)||(unsigned char)buf[expect_n+1]!=0x5a){
            fprintf(stderr,"ITOA case=%u api=%s text=%s\n",i,itoa[i].api,buf);
            utility_stop("itoa");
        }
    }
    win64_region_remove((uintptr_t)buf);
    unsigned char random_bytes[8];uint32_t random_values[2];
    win64_region_add((uintptr_t)random_bytes,sizeof random_bytes,1);
    for(unsigned n=0;n<2;++n){
        int wrote=0;
        for(unsigned attempt=0;attempt<2 && !wrote;++attempt){
            memset(random_bytes,0xa5,sizeof random_bytes);
            c=(CPU){0};c.rsp=(uintptr_t)&stack[4];c.rcx=(uintptr_t)random_bytes;
            if(!win64_dispatch_import(&c,"api-ms-win-crt-utility-l1-1-0.dll","rand_s")||c.rsp!=(uintptr_t)&stack[5]||c.rax||memcmp(random_bytes+4,"\xa5\xa5\xa5\xa5",4))utility_stop("rand_s");
            memcpy(&random_values[n],random_bytes,4);
            wrote=random_values[n]!=0xa5a5a5a5u;
        }
        if(!wrote)utility_stop("rand_s canary");
    }
    win64_region_remove((uintptr_t)random_bytes);
    win64_region_remove((uintptr_t)maxs);win64_region_remove((uintptr_t)mins);win64_region_remove((uintptr_t)umax);
    win64_region_remove((uintptr_t)mix);win64_region_remove((uintptr_t)hex);win64_region_remove((uintptr_t)over);
    win64_region_remove((uintptr_t)&end);win64_region_remove((uintptr_t)stack);
    fputs("PREY_STRTOI64_SELF_TEST max=1 min=1 umax=1 end=1 hex=1 overflow=1 atof=1 strtof=1 passed\n",stderr);
    fputs("PREY_ATOI64_SELF_TEST plus=1 min=1 overflow=1 passed\n",stderr);
    fputs("PREY_ITOA_SELF_TEST zero=1 neg=1 min=1 hex=1 ultoa=1 ui64=1 passed\n",stderr);
    fputs("PREY_RAND_S_SELF_TEST zero=1 bounded=1 passed\n",stderr);
}
static uint32_t fp_load(const unsigned char *raw){uint32_t word;memcpy(&word,raw+1,4);return word;}
static void fp_store_canary(unsigned char *raw){memset(raw,0xa5,8);}
static void fp_require(int ok,const char *why,const CPU *cpu,uint32_t word){
    if(ok)return;
    fprintf(stderr,"FP_SELF %s rax=0x%x mxcsr=0x%x word=0x%x\n",why,(unsigned)cpu->rax,cpu->mxcsr,word);
    utility_stop(why);
}
void win64_utility_fp_self_test(void){
    static const char *dll="api-ms-win-crt-runtime-l1-1-0.dll";
    uint64_t stack[8];unsigned char raw[8];
    fp_log_mute=1;
    win64_region_add((uintptr_t)stack,sizeof(stack),1);
    win64_region_add((uintptr_t)raw,sizeof(raw),1);
    CPU c={0};c.rsp=(uintptr_t)&stack[2];
    if(!win64_dispatch_import(&c,dll,"_errno")||!c.rax||c.rsp!=(uintptr_t)&stack[3])utility_stop("_errno");
    int *crt=(int *)(uintptr_t)c.rax;int saved=*crt;
    uint64_t rsp=(uintptr_t)&stack[2];uint64_t out=(uintptr_t)(raw+1);
    c=(CPU){0};c.rsp=rsp;c.mxcsr=0x1f80u|0x3fu;
    fp_require(win64_dispatch_import(&c,dll,"_clearfp")&&c.rsp==rsp+8&&(uint32_t)c.rax==0x8001fu&&c.mxcsr==0x1f80u,"_clearfp sticky",&c,0);
    c=(CPU){0};c.rsp=rsp;c.mxcsr=0x9fc0u|0x20u;
    fp_require(win64_dispatch_import(&c,dll,"_clearfp")&&(uint32_t)c.rax==0x1u&&c.mxcsr==0x9fc0u,"_clearfp denormal-preserve",&c,0);
    c=(CPU){0};c.rsp=rsp;c.mxcsr=0x1f80u;
    fp_require(win64_dispatch_import(&c,dll,"_clearfp")&&(uint32_t)c.rax==0&&c.mxcsr==0x1f80u,"_clearfp clean",&c,0);
    *crt=7;fp_store_canary(raw);
    c=(CPU){0};c.rsp=rsp;c.mxcsr=0x1f80u;c.rcx=out;
    fp_require(win64_dispatch_import(&c,dll,"_controlfp_s")&&c.rax==0&&c.rsp==rsp+8&&c.mxcsr==0x1f80u&&fp_load(raw)==0x8001fu&&raw[0]==0xa5&&raw[5]==0xa5&&*crt==7,"_controlfp_s query",&c,fp_load(raw));
    uint32_t queried=fp_load(raw);
    fp_store_canary(raw);
    c=(CPU){0};c.rsp=rsp;c.mxcsr=0x1f80u;c.rcx=out;c.rdx=0x80017u;c.r8=0x8001fu;
    fp_require(win64_dispatch_import(&c,dll,"_controlfp_s")&&c.rax==0&&c.mxcsr==0x1d80u&&fp_load(raw)==0x80017u,"_controlfp_s zerodivide",&c,fp_load(raw));
    fp_store_canary(raw);
    c=(CPU){0};c.rsp=rsp;c.mxcsr=0x1d80u;c.rcx=out;c.rdx=queried;c.r8=0x8001fu;
    fp_require(win64_dispatch_import(&c,dll,"_controlfp_s")&&c.rax==0&&c.mxcsr==0x1f80u&&fp_load(raw)==0x8001fu,"_controlfp_s restore",&c,fp_load(raw));
    static const uint32_t rounding[]={0,0x100u,0x200u,0x300u};
    static const uint32_t rounded_mx[]={0x1f80u,0x3f80u,0x5f80u,0x7f80u};
    for(unsigned i=0;i<4;++i){
        fp_store_canary(raw);
        c=(CPU){0};c.rsp=rsp;c.mxcsr=0x1fa0u;c.rcx=out;c.rdx=rounding[i];c.r8=0x300u;
        uint32_t expect_mx=rounded_mx[i]|0x20u;
        fp_require(win64_dispatch_import(&c,dll,"_controlfp_s")&&c.rax==0&&c.mxcsr==expect_mx&&fp_load(raw)==(0x8001fu|rounding[i]),"_controlfp_s round",&c,fp_load(raw));
        c.rsp=rsp;
        fp_require(win64_dispatch_import(&c,dll,"fegetround")&&(uint32_t)c.rax==rounding[i]&&c.mxcsr==expect_mx,"fegetround",&c,rounding[i]);
    }
    static const uint32_t denormal_new[]={0x01000000u,0x02000000u,0x03000000u,0};
    static const uint32_t denormal_mx[]={0x9fc0u,0x1fc0u,0x9f80u,0x1f80u};
    static const uint32_t denormal_cw[]={0x0108001fu,0x0208001fu,0x0308001fu,0x8001fu};
    for(unsigned i=0;i<4;++i){
        fp_store_canary(raw);
        c=(CPU){0};c.rsp=rsp;c.mxcsr=0x1f80u;c.rcx=out;c.rdx=denormal_new[i];c.r8=0x03000000u;
        fp_require(win64_dispatch_import(&c,dll,"_controlfp_s")&&c.rax==0&&c.mxcsr==denormal_mx[i]&&fp_load(raw)==denormal_cw[i],"_controlfp_s denormal",&c,fp_load(raw));
    }
    fp_store_canary(raw);uint32_t before=fp_load(raw);
    c=(CPU){0};c.rsp=rsp;c.mxcsr=0x1f80u;c.rdx=0xffffffffu;c.r8=0;
    fp_require(win64_dispatch_import(&c,dll,"_controlfp_s")&&c.rax==0&&c.mxcsr==0x1f80u&&fp_load(raw)==before,"_controlfp_s null query",&c,fp_load(raw));
    c=(CPU){0};c.rsp=rsp;c.mxcsr=0x1f80u;c.rdx=0x200u;c.r8=0x300u;
    fp_require(win64_dispatch_import(&c,dll,"_controlfp_s")&&c.rax==0&&c.mxcsr==0x5f80u,"_controlfp_s null round",&c,0);
    *crt=7;fp_store_canary(raw);
    c=(CPU){0};c.rsp=rsp;c.mxcsr=0x5f80u;c.rcx=out;c.rdx=0x40u;c.r8=0x40u;
    fp_require(win64_dispatch_import(&c,dll,"_controlfp_s")&&c.rax==22&&c.mxcsr==0x5f80u&&fp_load(raw)==before&&*crt==22,"_controlfp_s invalid mask",&c,fp_load(raw));
    *crt=7;fp_store_canary(raw);
    c=(CPU){0};c.rsp=rsp;c.mxcsr=0x5f80u;c.rcx=out;c.rdx=0x20000u;c.r8=0x30000u;
    fp_require(win64_dispatch_import(&c,dll,"_controlfp_s")&&c.rax==0&&c.mxcsr==0x5f80u&&fp_load(raw)==0x8021fu&&*crt==7,"_controlfp_s precision ignored",&c,fp_load(raw));
    fp_store_canary(raw);
    c=(CPU){0};c.rsp=rsp;c.mxcsr=0x5f80u;c.rcx=out;c.rdx=0x8001fu;c.r8=0x8001fu|0x300u|0x03000000u;
    fp_require(win64_dispatch_import(&c,dll,"_controlfp_s")&&c.rax==0&&c.mxcsr==0x1f80u&&fp_load(raw)==0x8001fu,"_controlfp_s reset",&c,fp_load(raw));
    *crt=saved;fp_log_mute=0;
    win64_region_remove((uintptr_t)raw);win64_region_remove((uintptr_t)stack);
    fputs("PREY_FP_CONTROL_SELF_TEST clear=1 query=1 zerodivide=1 round=1 denormal=1 null=1 invalid=22 passed\n",stderr);
}
