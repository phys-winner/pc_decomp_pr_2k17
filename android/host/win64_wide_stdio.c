/* shortcut: Only Frostpunk's eleven original UTF16 path/color/UI formats are supported.
 * Extend from an actual caller and native UCRT oracle, never host wchar_t/va_list. */
#include "win64_wide_stdio.h"
#include "win64.h"
#include "win64_stdio.h"
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static _Noreturn void stop_wide(const char *reason) {
    fprintf(stderr,"STOP Win64 wide stdio %s\n",reason);fflush(stderr);_Exit(73);
}
static _Noreturn void invalid_wide(int error,const char *reason) {
    win64_stdio_set_errno(error);stop_wide(reason);
}
static uint16_t unit(uint64_t address,size_t index) {
    uint16_t value;
    if(index>(UINT64_MAX-address)/2)stop_wide("UTF16 address overflow");
    memcpy(&value,win64_pointer(address+index*2,2,0),2);return value;
}
static _Noreturn void unsupported_format(CPU *c,const char *name,uint64_t address) {
    uint64_t caller;memcpy(&caller,win64_pointer(c->rsp,8,0),8);
    fprintf(stderr,"STOP Win64 wide stdio unsupported UTF16 format api=%s guest_return=0x%" PRIx64 " format=0x%" PRIx64 " units=",name,caller,address);fflush(stderr);
    for(size_t i=0;i<128;++i){
        uint16_t value=unit(address,i);fprintf(stderr,"%s%04x",i?" ":"",(unsigned)value);fflush(stderr);
        if(!value){fputc('\n',stderr);fflush(stderr);_Exit(73);}
    }
    fprintf(stderr," [max128]\n");fflush(stderr);_Exit(73);
}
static int path_format_find(uint64_t address) {
    static const char *const formats[]={"%s/%s","%s/11bitstudios/%s","%s/%s.dat","_%.3d%s","%s/custom_localizations","%s.alt","|#color=%02x%02x%02x|","%s.%s","%s - %s","Saved game %3d","%.*s...","%ls%ls%0*d","%d%ls","%ls%03d%ls","-%ls","%.*f"};
    enum { format_count=sizeof(formats)/sizeof(formats[0]) };
    _Static_assert(format_count<32,"wide format candidate mask exhausted");
    uint32_t candidates=(UINT32_C(1)<<format_count)-1;
    for(size_t i=0;candidates;++i){
        uint16_t value=unit(address,i);
        for(unsigned j=0;j<format_count;++j)if(candidates&(1u<<j)){
            unsigned expected=(unsigned char)formats[j][i];
            if(value!=expected)candidates&=~(1u<<j);
            else if(!value)return(int)j;
        }
    }
    return -1;
}
static int path_format(CPU *c,const char *name,uint64_t address) {
    int kind=path_format_find(address);
    if(kind<0)unsupported_format(c,name,address);
    return kind;
}
typedef struct {uint64_t guest;const uint16_t *literal;size_t length;} piece;
static piece argument_string(uint64_t address) {
    static const uint16_t null_text[]={'(','n','u','l','l',')',0};
    piece result={address,NULL,0};
    if(!address){result.literal=null_text;result.length=6;return result;}
    while(unit(address,result.length)){
        if(result.length==INT_MAX)stop_wide("path string exceeds signed32 result contract");
        ++result.length;
    }
    return result;
}
static size_t decimal3(uint64_t bits,uint16_t output[12]) {
    uint32_t value=(uint32_t)bits;int negative=(value&UINT32_C(0x80000000))!=0;
    uint32_t magnitude=negative?UINT32_C(0)-value:value;uint16_t reverse[10];size_t digits=0,used=0;
    do{reverse[digits++]=(uint16_t)('0'+magnitude%10);magnitude/=10;}while(magnitude);
    if(negative)output[used++]='-';
    for(size_t pad=digits;pad<3;++pad)output[used++]='0';
    while(digits)output[used++]=reverse[--digits];return used;
}
static size_t hex2(uint64_t bits,uint16_t output[8]) {
    static const char digits[]="0123456789abcdef";
    uint32_t value=(uint32_t)bits;uint16_t reverse[8];size_t used=0,length=0;
    do{reverse[used++]=(uint16_t)digits[value&15];value>>=4;}while(value);
    if(used<2)output[length++]='0';
    while(used)output[length++]=reverse[--used];return length;
}
static piece precision_string(uint64_t address,int32_t precision) {
    if(precision<0)return argument_string(address);
    if(!address){piece result=argument_string(0);if(result.length>(uint32_t)precision)result.length=(uint32_t)precision;return result;}
    piece result={address,NULL,0};
    while(result.length<(uint32_t)precision&&unit(address,result.length))++result.length;
    return result;
}
/* UTF-16 parts for %0*d. A nonempty part with no guest address repeats
 * its first literal unit by using a tagged guest value of UINT64_MAX. */
static void decimal_dynamic(uint64_t width_bits,uint64_t bits,uint16_t digits[10],piece out[3]) {
    static const uint16_t minus[]={'-'},zero[]={'0'},space[]={' '};
    int32_t width=(int32_t)(uint32_t)width_bits;
    uint32_t value=(uint32_t)bits;
    int negative=(value&UINT32_C(0x80000000))!=0;
    uint32_t magnitude=negative?UINT32_C(0)-value:value;
    size_t used=0;
    do{digits[9-used++]=(uint16_t)('0'+magnitude%10);magnitude/=10;}while(magnitude);
    uint64_t field=width<0?(uint64_t)-(int64_t)width:(uint64_t)width;
    size_t padding=field>used+(unsigned)negative?(size_t)(field-used-(unsigned)negative):0;
    out[0]=(piece){0,minus,(size_t)negative};
    if(width<0){out[1]=(piece){0,digits+10-used,used};out[2]=(piece){UINT64_MAX,space,padding};}
    else{out[1]=(piece){UINT64_MAX,zero,padding};out[2]=(piece){0,digits+10-used,used};}
}
static size_t decimal_width3(uint64_t bits,uint16_t output[12]) {
    uint32_t value=(uint32_t)bits;int negative=(value&UINT32_C(0x80000000))!=0;
    uint32_t magnitude=negative?UINT32_C(0)-value:value;uint16_t reverse[10];size_t digits=0,used=0;
    do{reverse[digits++]=(uint16_t)('0'+magnitude%10);magnitude/=10;}while(magnitude);
    for(size_t width=digits+(unsigned)negative;width<3;++width)output[used++]=' ';
    if(negative)output[used++]='-';
    while(digits)output[used++]=reverse[--digits];return used;
}
static int format_path(CPU *c,const char *name,int secure,uint64_t options,uint64_t buffer,uint64_t capacity,
                       uint64_t count,uint64_t format,uint64_t locale,uint64_t va) {
    if(options!=(secure?UINT64_C(4):UINT64_C(6))){
        /* Name the caller and the format, so the next STOP is a lookup instead of a hunt. */
        char text[96];size_t n=0;
        for(;format&&n+1<sizeof text;++n){uint16_t u=unit(format,n);if(!u)break;text[n]=u<128?(char)u:'?';}
        text[n]=0;
        fprintf(stderr,"WIDE_PRINTF_OPTIONS name=%s secure=%d options=0x%llx format=\"%s\" ret=0x%llx\n",name,secure,
                (unsigned long long)options,text,(unsigned long long)rd64(c->rsp));
        stop_wide("unsupported printf options");
    }
    if(locale)stop_wide("non-NULL locale unsupported");
    if(!format)invalid_wide(EINVAL,"NULL format invalid-parameter callback unsupported");
    int kind=path_format(c,name,format);
    if(!secure){
        if(!buffer&&capacity)invalid_wide(EINVAL,"NULL nonzero-capacity buffer invalid-parameter callback unsupported");
        if(buffer||capacity)stop_wide("non-query vswprintf call unsupported");
    }else{
        if(!count&&!buffer&&!capacity)return 0;
        if(!buffer||!capacity)invalid_wide(EINVAL,"secure destination invalid-parameter callback unsupported");
    }
    uint64_t arguments[4]={0,0,0,0};size_t argument_bytes=kind==11?32:(kind==6||kind==13)?24:(kind==4||kind==5||kind==9||kind==14)?8:16;
    memcpy(arguments,win64_pointer(va,argument_bytes,0),argument_bytes);
    static const uint16_t slash[]={'/'};
    static const uint16_t studio[]={'/','1','1','b','i','t','s','t','u','d','i','o','s','/'};
    static const uint16_t dat[]={'.','d','a','t'};
    static const uint16_t custom[]={'/','c','u','s','t','o','m','_','l','o','c','a','l','i','z','a','t','i','o','n','s'};
    static const uint16_t alt[]={'.','a','l','t'};
    static const uint16_t underscore[]={'_'};uint16_t number[12],color[33];piece parts[5]={{0}};
    uint16_t fixed[448];
    if(kind==11){
        parts[0]=argument_string(arguments[0]);parts[1]=argument_string(arguments[1]);
        decimal_dynamic(arguments[2],arguments[3],number,parts+2);
    }else if(kind==12){
        decimal_dynamic(0,arguments[0],number,parts);
        parts[3]=argument_string(arguments[1]);
    }else if(kind==13){
        parts[0]=argument_string(arguments[0]);
        decimal_dynamic(3,arguments[1],number,parts+1);
        parts[4]=argument_string(arguments[2]);
    }else if(kind==14){
        static const uint16_t minus[]={'-'};
        parts[0]=(piece){0,minus,1};parts[1]=argument_string(arguments[0]);
    }else if(kind==15){
        /* The UI passes its locale separators separately. Only the invariant
         * fixed-point number goes through this format. */
        int precision=(int32_t)(uint32_t)arguments[0];
        if(precision>128)stop_wide("fixed-point precision exceeds UI contract");
        double value;memcpy(&value,&arguments[1],sizeof value);
        char text[sizeof(fixed)/sizeof(*fixed)];
        int n=snprintf(text,sizeof text,"%.*f",precision,value);
        if(n<0||(size_t)n>=sizeof text)stop_wide("fixed-point output length");
        for(int i=0;i<n;++i)fixed[i]=(unsigned char)text[i];
        parts[0]=(piece){0,fixed,(size_t)n};
    }else if(kind>=7){
        static const uint16_t dot[]={'.'},dash[]={' ','-',' '},saved[]={'S','a','v','e','d',' ','g','a','m','e',' '},ellipsis[]={'.','.','.'};
        if(kind==9){parts[0]=(piece){0,saved,11};parts[1]=(piece){0,number,decimal_width3(arguments[0],number)};parts[2]=parts[3]=(piece){0,NULL,0};}
        else if(kind==10){parts[0]=precision_string(arguments[1],(int32_t)(uint32_t)arguments[0]);parts[1]=(piece){0,ellipsis,3};parts[2]=parts[3]=(piece){0,NULL,0};}
        else{parts[0]=argument_string(arguments[0]);parts[1]=kind==7?(piece){0,dot,1}:(piece){0,dash,3};parts[2]=argument_string(arguments[1]);parts[3]=(piece){0,NULL,0};}
    }
    else if(kind==6){
        static const uint16_t prefix[]={'|','#','c','o','l','o','r','='};size_t used=sizeof(prefix)/sizeof(prefix[0]);
        memcpy(color,prefix,sizeof(prefix));
        for(unsigned i=0;i<3;++i)used+=hex2(arguments[i],color+used);
        color[used++]='|';parts[0]=(piece){0,color,used};parts[1]=parts[2]=parts[3]=(piece){0,NULL,0};
    }
    else if(kind==3){parts[0]=(piece){0,underscore,1};parts[1]=(piece){0,number,decimal3(arguments[0],number)};parts[2]=argument_string(arguments[1]);parts[3]=(piece){0,NULL,0};}
    else if(kind>=4){parts[0]=argument_string(arguments[0]);parts[1]=kind==4?(piece){0,custom,sizeof(custom)/sizeof(custom[0])}:(piece){0,alt,sizeof(alt)/sizeof(alt[0])};parts[2]=parts[3]=(piece){0,NULL,0};}
    else{parts[0]=argument_string(arguments[0]);parts[1]=(piece){0,kind==1?studio:slash,kind==1?14u:1u};parts[2]=argument_string(arguments[1]);parts[3]=(piece){0,dat,kind==2?4u:0u};}
    size_t length=0;
    for(unsigned i=0;i<sizeof(parts)/sizeof(parts[0]);++i)length+=parts[i].length;
    if(length>INT_MAX)stop_wide("formatted path exceeds signed32 result contract");
    if(!secure)return(int)length;
    if(capacity>SIZE_MAX/2)stop_wide("UTF16 buffer size overflow");
    unsigned char *destination=win64_pointer(buffer,(size_t)capacity*2,1);
    size_t allowed=capacity-1;
    if(count<allowed)allowed=(size_t)count;
    if(length>allowed&&count>=capacity&&count!=UINT64_MAX){
        uint16_t zero=0;memcpy(destination,&zero,2);
        invalid_wide(ERANGE,"secure range invalid-parameter callback unsupported");
    }
    size_t written=0;
    for(unsigned i=0;i<sizeof(parts)/sizeof(parts[0])&&written<allowed;++i){
        size_t n=parts[i].length;if(n>allowed-written)n=allowed-written;
        if(n&&parts[i].guest==UINT64_MAX){
            for(size_t k=0;k<n;++k)memcpy(destination+(written+k)*2,parts[i].literal,2);
        }else if(n){
            const void *source=parts[i].literal?(const void *)parts[i].literal:win64_pointer(parts[i].guest,n*2,0);
            memmove(destination+written*2,source,n*2);
        }
        written+=n;
    }
    uint16_t zero=0;memcpy(destination+written*2,&zero,2);
    /* Native secure formatting also terminates the final slot in this branch. */
    if(count>=capacity)memcpy(destination+((size_t)capacity-1)*2,&zero,2);
    return length>allowed?-1:(int)length;
}
/* wprintf %S is one narrow C string. The key-name call passes the ANSI
 * DirectInput object name and an options qword that is not 4 or 6. */
/* Prey swprintf_s uses %u, %u.bnk and %u.wem. The options qword is the
 * zeroed __local_stdio_printf_options slot, not Frostpunk's 4 or 6. */
static int format_bank_u(uint64_t options,uint64_t buffer,uint64_t capacity,uint64_t format,uint64_t locale,uint64_t va) {
    const char *suffix=NULL;
    if(unit(format,0)=='%'&&unit(format,1)=='u'){
        if(unit(format,2)==0)suffix="";
        else if(unit(format,2)=='.'&&unit(format,3)=='b'&&unit(format,4)=='n'&&unit(format,5)=='k'&&unit(format,6)==0)suffix=".bnk";
        else if(unit(format,2)=='.'&&unit(format,3)=='w'&&unit(format,4)=='e'&&unit(format,5)=='m'&&unit(format,6)==0)suffix=".wem";
    }
    if(!suffix)return -2;
    if(options!=0&&options!=4)stop_wide("unsupported %u options");
    if(locale)stop_wide("non-NULL locale unsupported");
    if(!va)stop_wide("NULL %u va");
    if(!buffer||!capacity)invalid_wide(EINVAL,"secure %u destination");
    uint64_t bits=0;memcpy(&bits,win64_pointer(va,8,0),8);
    uint32_t value=(uint32_t)bits;uint16_t rev[10],text[16];size_t digits=0,used=0;
    do{rev[digits++]=(uint16_t)('0'+value%10);value/=10;}while(value);
    while(digits)text[used++]=rev[--digits];
    for(const char *s=suffix;*s;++s)text[used++]=(uint16_t)(unsigned char)*s;
    if(used>=capacity){
        uint16_t zero=0;memcpy(win64_pointer(buffer,2,1),&zero,2);
        invalid_wide(ERANGE,"secure %u range");
    }
    if(capacity>SIZE_MAX/2)stop_wide("UTF16 buffer size overflow");
    unsigned char *destination=win64_pointer(buffer,(size_t)capacity*2,1);
    memcpy(destination,text,used*2);
    uint16_t zero=0;memcpy(destination+used*2,&zero,2);
    return (int)used;
}
static int format_percent_s(uint64_t buffer,uint64_t capacity,uint64_t locale,uint64_t va) {
    if(locale)stop_wide("non-NULL locale unsupported");
    if(!va)stop_wide("NULL %S va");
    uint64_t text=0;memcpy(&text,win64_pointer(va,8,0),8);
    size_t length=0;
    if(text){
        for(;;){
            uint8_t byte=0;memcpy(&byte,win64_pointer(text+length,1,0),1);
            if(!byte)break;
            if(length==INT_MAX)stop_wide("%S exceeds signed32");
            ++length;
        }
    }
    if(!buffer&&!capacity)return(int)length;
    if(!buffer||!capacity)invalid_wide(EINVAL,"NULL %S buffer");
    if(capacity>SIZE_MAX/2)stop_wide("UTF16 buffer size overflow");
    unsigned char *destination=win64_pointer(buffer,(size_t)capacity*2,1);
    size_t allowed=capacity-1,written=length<allowed?length:allowed;
    for(size_t i=0;i<written;++i){
        uint8_t byte=0;memcpy(&byte,win64_pointer(text+i,1,0),1);
        uint16_t value=byte;memcpy(destination+i*2,&value,2);
    }
    uint16_t zero=0;memcpy(destination+written*2,&zero,2);
    return length>allowed?-1:(int)length;
}
/* Loading log and HUD subtitle strings use a sizing pass followed by a
 * legacy exact-length write into a guest string that owns its terminator. */
static const char *wide_text_format(uint64_t format) {
    static const char *const allowed[]={"%ls %ls\n", "<font color='#FFDF80'>%ls%ls</font> %ls"};
    if (!format) return NULL;
    for (unsigned j=0;j<sizeof allowed/sizeof *allowed;++j) {
        const char *s=allowed[j];
        size_t i=0;
        while(unit(format,i)==(uint8_t)s[i]) { if(!s[i])return s; ++i; }
    }
    return NULL;
}
static int format_wide_text(CPU *c, uint64_t locale, uint64_t va, const char *fmt) {
    if(locale || !va)stop_wide("wide text locale or va unsupported");
    piece args[3];
    size_t length=0;
    unsigned argc=0;
    for(const char *p=fmt;*p;) {
        if(*p=='%') {
            args[argc]=argument_string(rd64(va+8*argc));
            length+=args[argc++].length;
            p+=3; /* allowlisted %ls */
        } else { ++length; ++p; }
    }
    if(length>INT_MAX)stop_wide("wide text length overflow");
    if(!c->rdx && !c->r8 && (c->rcx==2 || c->rcx==6))return (int)length;
    if(!c->rdx || (c->rcx!=1 && c->rcx!=5))stop_wide("wide text options unsupported");
    if(c->r8<length)return -1;
    uint16_t *out=win64_pointer(c->rdx,(length+(c->r8>length))*2,1);
    argc=0;
    size_t n=0;
    for(const char *p=fmt;*p;) {
        if(*p!='%') { out[n++]=(uint8_t)*p++; continue; }
        piece a=args[argc++];
        if(a.length)memmove(out+n,a.literal?(const void*)a.literal:win64_pointer(a.guest,a.length*2,0),a.length*2);
        n+=a.length;
        p+=3;
    }
    if(c->r8>length)out[length]=0;
    return (int)length;
}
/* CryStringT<wchar_t>::Format (0x1802FA5E0) and the other two-pass callers: a sizing pass
 * (options|2, NULL, 0) followed by a legacy exact-length write (options|1, buffer, length) into a
 * string that owns its terminator.  Formats outside the allowlists above go through this small
 * UCRT-compatible formatter: literal units, %%, %c, %s/%ls/%S/%hs, %d/%i/%u/%x/%X/%o with flags,
 * width, precision and h/l/ll/I64/z length, and %f/%e/%g (host snprintf on the double: UCRT and
 * bionic both round correctly; only NaN spellings differ).  Anything else still stops. */
typedef struct { uint16_t *out; size_t cap, n; } wide_sink;
static void sink_unit(wide_sink *s,uint16_t u){ if(s->out&&s->n<s->cap)s->out[s->n]=u; ++s->n; }
static void sink_ascii(wide_sink *s,const char *t,size_t n){ for(size_t i=0;i<n;++i)sink_unit(s,(unsigned char)t[i]); }
static void sink_pad(wide_sink *s,size_t n,uint16_t u){ while(n--)sink_unit(s,u); }
static int generic_wide_format(uint64_t format,uint64_t options,uint64_t va,wide_sink *s) {
    size_t arg=0;
    for(size_t i=0;;){
        uint16_t u=unit(format,i++);
        if(!u)return 1;
        if(u!='%'){sink_unit(s,u);continue;}
        if(unit(format,i)=='%'){sink_unit(s,'%');++i;continue;}
        char flags[8];size_t nf=0;
        for(;;){uint16_t f=unit(format,i);if((f=='-'||f=='+'||f==' '||f=='#'||f=='0')&&nf<6){flags[nf++]=(char)f;++i;}else break;}
        flags[nf]=0;
        long width=-1,precision=-1;
        if(unit(format,i)=='*'){width=(int32_t)(uint32_t)rd64(va+8*arg++);++i;if(width<0){width=-width;if(nf<6){flags[nf++]='-';flags[nf]=0;}}}
        else if(unit(format,i)>='0'&&unit(format,i)<='9'){width=0;while(unit(format,i)>='0'&&unit(format,i)<='9'){width=width*10+(unit(format,i)-'0');++i;if(width>4096)return 0;}}
        if(unit(format,i)=='.'){
            ++i;precision=0;
            if(unit(format,i)=='*'){precision=(int32_t)(uint32_t)rd64(va+8*arg++);++i;if(precision<0)precision=-1;}
            else while(unit(format,i)>='0'&&unit(format,i)<='9'){precision=precision*10+(unit(format,i)-'0');++i;if(precision>4096)return 0;}
        }
        int size=0; /* 0 int, 1 long(32 on Win64), 2 64-bit, -1 short, -2 char */
        int wide_text=-1; /* for s/c: 1 wide, 0 narrow, -1 default */
        uint16_t m=unit(format,i);
        if(m=='h'){++i;if(unit(format,i)=='h'){++i;size=-2;}else size=-1;wide_text=0;}
        else if(m=='l'){++i;if(unit(format,i)=='l'){++i;size=2;}else size=1;wide_text=1;}
        else if(m=='w'){++i;wide_text=1;}
        else if(m=='I'&&unit(format,i+1)=='6'&&unit(format,i+2)=='4'){i+=3;size=2;}
        else if(m=='I'&&unit(format,i+1)=='3'&&unit(format,i+2)=='2'){i+=3;size=0;}
        else if(m=='z'||m=='I'||m=='j'||m=='t'){++i;size=2;}
        uint16_t conv=unit(format,i++);
        char spec[32];
        if(conv=='d'||conv=='i'||conv=='u'||conv=='x'||conv=='X'||conv=='o'){
            uint64_t bits=rd64(va+8*arg++);
            int is_signed=conv=='d'||conv=='i';
            long long sv;unsigned long long uv;
            if(size==2){sv=(long long)bits;uv=bits;}
            else if(size==-1){sv=(int16_t)bits;uv=(uint16_t)bits;}
            else if(size==-2){sv=(int8_t)bits;uv=(uint8_t)bits;}
            else{sv=(int32_t)(uint32_t)bits;uv=(uint32_t)bits;}
            char cc=(char)conv;
            int n=precision>=0?snprintf(spec,sizeof spec,"%%%s%s%ld.%ldll%c",flags,"",width>=0?width:0,precision,cc)
                              :snprintf(spec,sizeof spec,"%%%s%ldll%c",flags,width>=0?width:0,cc);
            if(n<0||(size_t)n>=sizeof spec)return 0;
            char text[4200];
            n=is_signed?snprintf(text,sizeof text,spec,sv):snprintf(text,sizeof text,spec,uv);
            if(n<0||(size_t)n>=sizeof text)return 0;
            sink_ascii(s,text,(size_t)n);
        }else if(conv=='f'||conv=='F'||conv=='e'||conv=='E'||conv=='g'||conv=='G'){
            uint64_t bits=rd64(va+8*arg++);double value;memcpy(&value,&bits,8);
            char cc=(char)conv;
            int n=precision>=0?snprintf(spec,sizeof spec,"%%%s%ld.%ld%c",flags,width>=0?width:0,precision,cc)
                              :snprintf(spec,sizeof spec,"%%%s%ld%c",flags,width>=0?width:0,cc);
            if(n<0||(size_t)n>=sizeof spec)return 0;
            char text[4200];
            n=snprintf(text,sizeof text,spec,value);
            if(n<0||(size_t)n>=sizeof text)return 0;
            sink_ascii(s,text,(size_t)n);
        }else if(conv=='s'||conv=='S'||conv=='c'||conv=='C'){
            /* In a wide printf with legacy wide specifiers (option bit 4) %s/%c are wide and %S/%C
             * narrow; with ISO specifiers %s/%c are narrow.  h forces narrow, l/w force wide. */
            int legacy=(options&4)!=0;
            int wide=wide_text>=0?wide_text:(conv=='s'||conv=='c')?legacy:!legacy;
            uint64_t bits=rd64(va+8*arg++);
            int left=strchr(flags,'-')!=NULL;
            if(conv=='c'||conv=='C'){
                uint16_t ch=wide?(uint16_t)bits:(uint16_t)(uint8_t)bits;
                if(!left&&width>1)sink_pad(s,(size_t)width-1,' ');
                sink_unit(s,ch);
                if(left&&width>1)sink_pad(s,(size_t)width-1,' ');
                continue;
            }
            size_t len=0;
            static const char null_text[]="(null)";
            if(!bits)len=6;
            else if(wide){while((precision<0||len<(size_t)precision)&&unit(bits,len)){if(len==INT_MAX)return 0;++len;}}
            else{for(;;){uint8_t b;if(precision>=0&&len>=(size_t)precision)break;memcpy(&b,win64_pointer(bits+len,1,0),1);if(!b)break;if(len==INT_MAX)return 0;++len;}}
            if(!bits&&precision>=0&&len>(size_t)precision)len=(size_t)precision;
            size_t pad=width>0&&(size_t)width>len?(size_t)width-len:0;
            if(!left)sink_pad(s,pad,' ');
            for(size_t k=0;k<len;++k){
                uint16_t ch;
                if(!bits)ch=(unsigned char)null_text[k];
                else if(wide)ch=unit(bits,k);
                else{uint8_t b;memcpy(&b,win64_pointer(bits+k,1,0),1);ch=b;}
                sink_unit(s,ch);
            }
            if(left)sink_pad(s,pad,' ');
        }else return 0;
    }
}
static int format_generic_two_pass(CPU *c,const char *name,uint64_t format,uint64_t locale,uint64_t va) {
    static int logged;
    if(locale||!va)return -2;
    uint64_t options=c->rcx;
    if(!c->rdx&&!c->r8&&(options&3)==2){
        wide_sink s={NULL,0,0};
        if(!generic_wide_format(format,options,va,&s))return -2;
        if(s.n>INT_MAX)stop_wide("wide text length overflow");
        if(logged<16){
            char text[96];size_t n=0;
            for(;n+1<sizeof text;++n){uint16_t u=unit(format,n);if(!u)break;text[n]=u<128?(char)u:'?';}
            text[n]=0;++logged;
            fprintf(stderr,"PREY_WIDE_FORMAT_GENERIC api=%s format=\"%s\" length=%zu ret=0x%llx\n",name,text,s.n,(unsigned long long)rd64(c->rsp));
        }
        return (int)s.n;
    }
    if(c->rdx&&(options&3)==1){
        if(c->r8>SIZE_MAX/2)stop_wide("UTF16 buffer size overflow");
        wide_sink probe={NULL,0,0};
        if(!generic_wide_format(format,options,va,&probe))return -2;
        uint16_t *out=win64_pointer(c->rdx,(size_t)c->r8*2,1);
        wide_sink s={out,(size_t)c->r8,0};
        generic_wide_format(format,options,va,&s);
        /* Legacy _vsnwprintf: exact fit is not terminated; a longer result stores count units and
         * returns -1. */
        if(s.n<c->r8){out[s.n]=0;return (int)s.n;}
        return s.n==c->r8?(int)s.n:-1;
    }
    return -2;
}
int win64_wide_stdio_call(CPU *c,const char *name) {
    if(!strcmp(name,"__stdio_common_vswprintf_s")){
        int result=format_bank_u(c->rcx,c->rdx,c->r8,c->r9,win64_argument(c,4),win64_argument(c,5));
        if(result==-2)unsupported_format(c,name,c->r9);
        c->rax=(uint32_t)result;return 1;
    }
    int secure=!strcmp(name,"__stdio_common_vsnwprintf_s");
    if(!secure&&strcmp(name,"__stdio_common_vswprintf"))return 0;
    uint64_t format=secure?win64_argument(c,4):c->r9;
    if(!secure&&format&&unit(format,0)=='%'&&unit(format,1)=='S'&&unit(format,2)==0){
        c->rax=(uint32_t)format_percent_s(c->rdx,c->r8,win64_argument(c,4),win64_argument(c,5));
        return 1;
    }
    uint64_t locale=win64_argument(c,secure?5:4);
    uint64_t arguments=win64_argument(c,secure?6:5);
    const char *wide_text=secure?NULL:wide_text_format(format);
    if(wide_text){
        c->rax=(uint32_t)format_wide_text(c,locale,arguments,wide_text);return 1;
    }
    if(!secure&&format&&path_format_find(format)<0){
        int result=format_generic_two_pass(c,name,format,locale,arguments);
        if(result==-2)unsupported_format(c,name,format);
        c->rax=(uint32_t)result;return 1;
    }
    int result=format_path(c,name,secure,c->rcx,c->rdx,c->r8,secure?c->r9:UINT64_MAX,format,locale,arguments);
    c->rax=(uint32_t)result;return 1;
}

static void check(int condition,const char *message){if(!condition)stop_wide(message);}
void win64_wide_stdio_self_test(void) {
    uint16_t format[64],left[]={'A',0xD83D,0xDE00,0},right[]={0xD800,'B',0},output[64];
    uint64_t arguments[4]={(uintptr_t)left,(uintptr_t)right,0,0},stack[9];CPU c,expected;
    uint16_t wanted[]={'A',0xD83D,0xDE00,'/',0xD800,'B',0};
    const char *fmt="%s/%s";for(size_t i=0;i<=strlen(fmt);++i)format[i]=(unsigned char)fmt[i];
    win64_region_add((uintptr_t)format,sizeof(format),0);win64_region_add((uintptr_t)left,sizeof(left),0);
    win64_region_add((uintptr_t)right,sizeof(right),0);win64_region_add((uintptr_t)arguments,sizeof(arguments),0);
    win64_region_add((uintptr_t)stack,sizeof(stack),1);win64_region_add((uintptr_t)output,sizeof(output),1);
    for(unsigned secure=0;secure<2;++secure){
        memset(&c,0xA5,sizeof(c));memset(stack,0xC7,sizeof(stack));memset(output,0x5A,sizeof(output));
        c.rsp=(uintptr_t)stack;c.rcx=secure?4:6;c.rdx=secure?(uintptr_t)output:0;c.r8=secure?7:0;
        c.r9=secure?6:(uintptr_t)format;stack[5]=secure?(uintptr_t)format:0;stack[6]=secure?0:(uintptr_t)arguments;stack[7]=(uintptr_t)arguments;
        expected=c;expected.rax=6;uint64_t stack_before[9],args_before[4];memcpy(stack_before,stack,sizeof(stack));memcpy(args_before,arguments,sizeof(arguments));
        check(win64_wide_stdio_call(&c,secure?"__stdio_common_vsnwprintf_s":"__stdio_common_vswprintf"),"self-test dispatch");
        check(!memcmp(&c,&expected,sizeof(c))&&!memcmp(stack,stack_before,sizeof(stack))&&!memcmp(arguments,args_before,sizeof(arguments)),"self-test full CPU/stack/va preservation");
        if(secure)check(!memcmp(output,wanted,sizeof(wanted))&&output[7]==0x5A5A,"self-test UTF16 units/canary");
    }
    memset(&c,0,sizeof(c));c.rsp=(uintptr_t)stack;c.rcx=4;c.rdx=(uintptr_t)output;c.r8=3;c.r9=2;
    stack[5]=(uintptr_t)format;stack[6]=0;stack[7]=(uintptr_t)arguments;
    check(win64_wide_stdio_call(&c,"__stdio_common_vsnwprintf_s")&&c.rax==UINT32_MAX&&output[0]=='A'&&output[1]==0xD83D&&output[2]==0,"self-test UTF16 unit truncation");
    fmt="%ls%ls%0*d";for(size_t i=0;i<=strlen(fmt);++i)format[i]=(unsigned char)fmt[i];
    const uint16_t wanted_dynamic[]={'A',0xD83D,0xDE00,0xD800,'B','-','0','0','1','7',0};
    const uint16_t wanted_left[]={'A',0xD83D,0xDE00,0xD800,'B','-','1','7',' ',' ',0};
    c.r8=11;c.r9=10;arguments[2]=5;arguments[3]=UINT64_C(0xDEADBEEFFFFFFFEF);
    check(win64_wide_stdio_call(&c,"__stdio_common_vsnwprintf_s")&&c.rax==10&&
        !memcmp(output,wanted_dynamic,sizeof wanted_dynamic),"self-test signed dynamic zero padding");
    arguments[2]=(uint32_t)-5;
    check(win64_wide_stdio_call(&c,"__stdio_common_vsnwprintf_s")&&c.rax==10&&
        !memcmp(output,wanted_left,sizeof wanted_left),"self-test negative dynamic width");
    fmt="%ls %ls\n";for(size_t i=0;i<=strlen(fmt);++i)format[i]=(unsigned char)fmt[i];
    c.rcx=6;c.rdx=0;c.r8=0;c.r9=(uintptr_t)format;stack[5]=0;stack[6]=(uintptr_t)arguments;
    check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==7,"self-test load log query");
    memset(output,0x5A,sizeof output);
    c.rcx=5;c.rdx=(uintptr_t)output;c.r8=7;
    const uint16_t wanted_pair[]={'A',0xD83D,0xDE00,' ',0xD800,'B','\n'};
    check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==7&&
        !memcmp(output,wanted_pair,sizeof wanted_pair)&&output[7]==0x5A5A,"self-test load log exact write");
    fmt="<font color='#FFDF80'>%ls%ls</font> %ls";
    for(size_t i=0;i<=strlen(fmt);++i)format[i]=(unsigned char)fmt[i];
    arguments[2]=(uintptr_t)left;
    size_t subtitle_length=strlen(fmt)-9+3+2+3;
    c.rcx=6;c.rdx=0;c.r8=0;
    check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==subtitle_length,"self-test subtitle query");
    c.rcx=5;c.rdx=(uintptr_t)output;c.r8=subtitle_length+1;
    check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==subtitle_length&&
        output[0]=='<'&&output[22]=='A'&&output[25]==0xD800&&output[subtitle_length-1]==0xDE00&&
        output[subtitle_length]==0,"self-test subtitle UTF16 write");
    arguments[2]=0;
    fmt="%s/11bitstudios/%s";for(size_t i=0;i<=strlen(fmt);++i)format[i]=(unsigned char)fmt[i];
    c.rcx=6;c.rdx=0;c.r8=0;c.r9=(uintptr_t)format;stack[5]=0;stack[6]=(uintptr_t)arguments;
    check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==19,"self-test actual project literal");
    fmt="%s/%s.dat";for(size_t i=0;i<=strlen(fmt);++i)format[i]=(unsigned char)fmt[i];
    check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==10,"self-test actual archive literal query");
    c.rcx=4;c.rdx=(uintptr_t)output;c.r8=11;c.r9=10;stack[5]=(uintptr_t)format;stack[6]=0;stack[7]=(uintptr_t)arguments;memset(output,0x5A,sizeof(output));
    const uint16_t wanted_dat[]={'A',0xD83D,0xDE00,'/',0xD800,'B','.','d','a','t',0};
    check(win64_wide_stdio_call(&c,"__stdio_common_vsnwprintf_s")&&c.rax==10&&!memcmp(output,wanted_dat,sizeof(wanted_dat))&&output[11]==0x5A5A,"self-test actual archive literal write/canary");
    fmt="_%.3d%s";for(size_t i=0;i<=strlen(fmt);++i)format[i]=(unsigned char)fmt[i];arguments[0]=UINT64_C(0xA5A5A5A5FFFFFFF9);
    c.rcx=6;c.rdx=0;c.r8=0;c.r9=(uintptr_t)format;stack[5]=0;stack[6]=(uintptr_t)arguments;
    check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==7,"self-test archive index signed32 precision query");
    c.rcx=4;c.rdx=(uintptr_t)output;c.r8=8;c.r9=7;stack[5]=(uintptr_t)format;stack[6]=0;stack[7]=(uintptr_t)arguments;memset(output,0x5A,sizeof(output));
    const uint16_t wanted_index[]={'_','-','0','0','7',0xD800,'B',0};
    check(win64_wide_stdio_call(&c,"__stdio_common_vsnwprintf_s")&&c.rax==7&&!memcmp(output,wanted_index,sizeof(wanted_index))&&output[8]==0x5A5A&&arguments[0]==UINT64_C(0xA5A5A5A5FFFFFFF9),"self-test archive index write/high32/va/canary");
    fmt="%s/custom_localizations";for(size_t i=0;i<=strlen(fmt);++i)format[i]=(unsigned char)fmt[i];
    arguments[0]=(uintptr_t)left;arguments[1]=UINT64_MAX;
    win64_region_remove((uintptr_t)arguments);win64_region_add((uintptr_t)arguments,8,0);
    c.rcx=6;c.rdx=0;c.r8=0;c.r9=(uintptr_t)format;stack[5]=0;stack[6]=(uintptr_t)arguments;
    check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==24&&arguments[1]==UINT64_MAX,"self-test custom localization single-QWORD query");
    c.rcx=4;c.rdx=(uintptr_t)output;c.r8=25;c.r9=24;stack[5]=(uintptr_t)format;stack[6]=0;stack[7]=(uintptr_t)arguments;memset(output,0x5A,sizeof(output));
    const uint16_t wanted_custom[]={'A',0xD83D,0xDE00,'/','c','u','s','t','o','m','_','l','o','c','a','l','i','z','a','t','i','o','n','s',0};
    check(win64_wide_stdio_call(&c,"__stdio_common_vsnwprintf_s")&&c.rax==24&&!memcmp(output,wanted_custom,sizeof(wanted_custom))&&output[25]==0x5A5A&&arguments[1]==UINT64_MAX,"self-test custom localization one-slot write/unused-second-slot/canary");
    fmt="%s.alt";for(size_t i=0;i<=strlen(fmt);++i)format[i]=(unsigned char)fmt[i];
    c.rcx=6;c.rdx=0;c.r8=0;c.r9=(uintptr_t)format;stack[5]=0;stack[6]=(uintptr_t)arguments;
    check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==7,"self-test alternate path single-QWORD query");
    c.rcx=4;c.rdx=(uintptr_t)output;c.r8=8;c.r9=7;stack[5]=(uintptr_t)format;stack[6]=0;stack[7]=(uintptr_t)arguments;memset(output,0x5A,sizeof(output));
    const uint16_t wanted_alt[]={'A',0xD83D,0xDE00,'.','a','l','t',0};
    check(win64_wide_stdio_call(&c,"__stdio_common_vsnwprintf_s")&&c.rax==7&&!memcmp(output,wanted_alt,sizeof(wanted_alt))&&output[8]==0x5A5A&&arguments[1]==UINT64_MAX,"self-test alternate path one-slot write/canary");
    fmt="|#color=%02x%02x%02x|";for(size_t i=0;i<=strlen(fmt);++i)format[i]=(unsigned char)fmt[i];
    arguments[0]=UINT64_C(0xA5A5A5A500000000);arguments[1]=UINT64_C(0xB6B6B6B6000000FF);arguments[2]=UINT64_C(0xC7C7C7C700000123);
    win64_region_remove((uintptr_t)arguments);win64_region_add((uintptr_t)arguments,sizeof(arguments),0);
    c.rcx=6;c.rdx=0;c.r8=0;c.r9=(uintptr_t)format;stack[5]=0;stack[6]=(uintptr_t)arguments;
    check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==16,"self-test color three-U32 query");
    c.rcx=4;c.rdx=(uintptr_t)output;c.r8=17;c.r9=16;stack[5]=(uintptr_t)format;stack[6]=0;stack[7]=(uintptr_t)arguments;memset(output,0x5A,sizeof(output));
    const uint16_t wanted_color[]={'|','#','c','o','l','o','r','=','0','0','f','f','1','2','3','|',0};
    expected=c;expected.rax=16;
    check(win64_wide_stdio_call(&c,"__stdio_common_vsnwprintf_s")&&!memcmp(&c,&expected,sizeof(c))&&!memcmp(output,wanted_color,sizeof(wanted_color))&&output[17]==0x5A5A,"self-test color lowerhex/minwidth/high32/three-slots/fullCPU/canary");
    {
        static const char ansi[]="Left Shift";
        uint16_t narrow_fmt[4]={'%','S',0,0xABCD};
        uint64_t slot=(uintptr_t)ansi;
        const uint16_t wanted_narrow[]={'L','e','f','t',' ','S','h','i','f','t',0};
        win64_region_add((uintptr_t)ansi,sizeof(ansi),0);
        win64_region_add((uintptr_t)narrow_fmt,sizeof(narrow_fmt),0);
        win64_region_add((uintptr_t)&slot,sizeof(slot),0);
        memset(output,0x5A,sizeof(output));memset(&c,0xA5,sizeof(c));
        c.rsp=(uintptr_t)stack;c.rcx=UINT64_C(0x181C7CE7B);c.rdx=(uintptr_t)output;c.r8=16;c.r9=(uintptr_t)narrow_fmt;
        stack[5]=0;stack[6]=(uintptr_t)&slot;
        expected=c;expected.rax=10;
        check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&!memcmp(&c,&expected,sizeof(c))&&!memcmp(output,wanted_narrow,sizeof(wanted_narrow))&&output[11]==0x5A5A,"self-test %S widen/options/canary");
        c.r8=4;memset(output,0x5A,sizeof(output));expected.r8=4;expected.rax=UINT32_MAX;
        check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&!memcmp(&c,&expected,sizeof(c))&&output[0]=='L'&&output[1]=='e'&&output[2]=='f'&&output[3]==0&&output[4]==0x5A5A,"self-test %S truncation");
        win64_region_remove((uintptr_t)&slot);win64_region_remove((uintptr_t)narrow_fmt);win64_region_remove((uintptr_t)ansi);
    }
    {
        uint16_t ufmt[8],bank[8],wem[8];
        const char *specs[]={"%u","%u.bnk","%u.wem"};
        uint16_t *fmts[]={ufmt,bank,wem};
        uint32_t values[]={UINT32_C(0xA5A5A5A5),12u,7u};
        const uint16_t wanted_u[]={'2','7','7','9','0','9','6','4','8','5',0};
        const uint16_t wanted_bnk[]={'1','2','.','b','n','k',0};
        const uint16_t wanted_wem[]={'7','.','w','e','m',0};
        const uint16_t *wanted[]={wanted_u,wanted_bnk,wanted_wem};
        size_t lens[]={10,6,5};
        uint64_t slot;
        win64_region_add((uintptr_t)ufmt,sizeof(ufmt),1);
        win64_region_add((uintptr_t)bank,sizeof(bank),1);
        win64_region_add((uintptr_t)wem,sizeof(wem),1);
        win64_region_add((uintptr_t)&slot,sizeof(slot),1);
        for(int i=0;i<3;++i){
            for(size_t n=0;specs[i][n];++n)fmts[i][n]=(unsigned char)specs[i][n];
            fmts[i][strlen(specs[i])]=0;
            slot=values[i]|UINT64_C(0x1122334400000000);
            memset(output,0x5A,sizeof(output));memset(&c,0xA5,sizeof(c));
            c.rsp=(uintptr_t)stack;c.rcx=0;c.rdx=(uintptr_t)output;c.r8=i==0?11:15;c.r9=(uintptr_t)fmts[i];
            stack[5]=0;stack[6]=(uintptr_t)&slot;
            expected=c;expected.rax=lens[i];
            check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf_s")&&!memcmp(&c,&expected,sizeof(c))&&!memcmp(output,wanted[i],(lens[i]+1)*2)&&output[lens[i]+1]==0x5A5A,"self-test %u bank/wem low32/canary");
        }
        win64_region_remove((uintptr_t)&slot);win64_region_remove((uintptr_t)wem);win64_region_remove((uintptr_t)bank);win64_region_remove((uintptr_t)ufmt);
    }
    {
        /* CryStringT<wchar_t>::Format("%.0f") (guest 0x1802FA5E0): sizing pass, then the legacy
         * exact-length write into a string that owns its terminator. */
        uint16_t ffmt[16];uint64_t slots[3];double v=12.5000001;
        win64_region_add((uintptr_t)ffmt,sizeof(ffmt),0);win64_region_add((uintptr_t)slots,sizeof(slots),0);
        const char *spec="%.0f";for(size_t n=0;n<=strlen(spec);++n)ffmt[n]=(unsigned char)spec[n];
        memcpy(&slots[0],&v,8);
        memset(&c,0xA5,sizeof(c));c.rsp=(uintptr_t)stack;c.rcx=6;c.rdx=0;c.r8=0;c.r9=(uintptr_t)ffmt;stack[5]=0;stack[6]=(uintptr_t)slots;
        check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==2,"self-test generic %.0f query");
        memset(output,0x5A,sizeof(output));c.rcx=5;c.rdx=(uintptr_t)output;c.r8=2;
        check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==2&&output[0]=='1'&&output[1]=='3'&&output[2]==0x5A5A,"self-test generic %.0f exact write");
        spec="%3d%% %-4ls|%05.1f";for(size_t n=0;n<=strlen(spec);++n)ffmt[n]=(unsigned char)spec[n];
        v=-2.25;slots[0]=UINT64_C(0xDEADBEEF00000007);slots[1]=(uintptr_t)right;memcpy(&slots[2],&v,8);
        c.rcx=6;c.rdx=0;c.r8=0;
        check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==15,"self-test generic mixed query");
        memset(output,0x5A,sizeof(output));c.rcx=5;c.rdx=(uintptr_t)output;c.r8=16;
        const uint16_t wanted_mixed[]={' ',' ','7','%',' ',0xD800,'B',' ',' ','|','-','0','2','.','2',0};
        check(win64_wide_stdio_call(&c,"__stdio_common_vswprintf")&&c.rax==15&&!memcmp(output,wanted_mixed,sizeof wanted_mixed),"self-test generic mixed write");
        win64_region_remove((uintptr_t)slots);win64_region_remove((uintptr_t)ffmt);
    }
    win64_region_remove((uintptr_t)output);win64_region_remove((uintptr_t)stack);win64_region_remove((uintptr_t)arguments);
    win64_region_remove((uintptr_t)right);win64_region_remove((uintptr_t)left);win64_region_remove((uintptr_t)format);
    fprintf(stderr,"WIDE_STDIO_SELF_TEST passed generic_two_pass=1 formats=7 percent_S=1 color_three_U32_va_slots=1 archive_dat_suffix=1 signed32_precision3=1 custom_localizations_single_va_slot=1 alt_single_va_slot=1 query_options6=1 secure_options4=1 UTF16_units_lone_surrogates=1 truncation=1 full_CPU_RSP_canaries_va=1 no_native_va_list=1 bank_u=1\n");
}
