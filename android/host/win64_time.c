/* Windows time ABI over private Android timezone objects; no host TZ mutation. */
#include "win64_time.h"
#include "win64.h"
#include "win64_environment.h"
#include "win64_stdio.h"
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {int32_t sec,min,hour,mday,mon,year,wday,yday,isdst;} win_tm;
_Static_assert(sizeof(win_tm)==36,"Win64 tm ABI");
_Static_assert(sizeof(time_t)==8,"64-bit Android time_t");
typedef timezone_t (*allocate_zone_fn)(const char *);
typedef struct tm *(*local_zone_fn)(timezone_t,const time_t *,struct tm *);
typedef time_t (*mktime_zone_fn)(timezone_t,struct tm *);
typedef void (*free_zone_fn)(timezone_t);
static pthread_mutex_t time_mutex=PTHREAD_MUTEX_INITIALIZER;
static uint64_t period_one_requests;
static allocate_zone_fn allocate_zone;
static local_zone_fn local_zone;
static mktime_zone_fn mktime_zone;
static free_zone_fn free_zone;
static timezone_t current_zone;
static int32_t seconds_west;
static int query_registered;
static int zone_initialized, explicit_zone, symbols_checked;
extern int frostpunk_android_timezone_offset(int64_t seconds,int32_t *offset,int32_t *is_dst) __attribute__((weak));
static const char tz_query[]="TZ";
static const char *const formats[]={"%d-%m-%Y %H-%M-%S.png","%F %T","%d/%m/%Y %H:%M","%d-%m-%Y_%H-%M-%S",""};
static const char *const short_months[]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
static const char *const short_days[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
static __thread win_tm local_tm;
static __thread win_tm gmt_tm;

static _Noreturn void time_stop(const char *reason) {
    fprintf(stderr,"STOP Win64 time %s\n",reason);fflush(stderr);_Exit(73);
}
static _Noreturn void parameter_stop(const char *reason) {
    win64_stdio_set_errno(22);time_stop(reason);
}
static int letter(unsigned c){return(c>='A'&&c<='Z')||(c>='a'&&c<='z');}
/* shortcut: only measured Windows fixed-offset TZ syntax, not DST/rule strings. */
static int fixed_offset(const char *text,int32_t *out) {
    for(unsigned i=0;i<3;++i)if(!text[i]||!letter((unsigned char)text[i]))return 0;
    text+=3;int sign=1;if(*text=='-'||*text=='+'){if(*text=='-')sign=-1;++text;}
    if(*text<'0'||*text>'9')return 0;
    unsigned fields[3]={0},count=0;
    for(;;){unsigned digits=0;
        while(*text>='0'&&*text<='9'){if(++digits>2)return 0;fields[count]=fields[count]*10+(unsigned)(*text++-'0');}
        if(!digits)return 0;
        if(!*text)break;
        if(*text++!=':'||++count==3)return 0;
    }
    if(fields[0]>23||fields[1]>59||fields[2]>59)return 0;
    *out=sign*(int32_t)(fields[0]*3600+fields[1]*60+fields[2]);return 1;
}
static void symbols(void) {
    if(symbols_checked)return;
    symbols_checked=1;
    allocate_zone=(allocate_zone_fn)dlsym(RTLD_DEFAULT,"tzalloc");
    local_zone=(local_zone_fn)dlsym(RTLD_DEFAULT,"localtime_rz");
    mktime_zone=(mktime_zone_fn)dlsym(RTLD_DEFAULT,"mktime_z");
    free_zone=(free_zone_fn)dlsym(RTLD_DEFAULT,"tzfree");
    if(!allocate_zone||!local_zone||!free_zone){allocate_zone=NULL;local_zone=NULL;free_zone=NULL;mktime_zone=NULL;}
}
/* Caller holds time_mutex; environment values become immutable at first query. */
static void refresh_zone(CPU *cpu) {
    int saved_errno=errno;symbols();
    if(!query_registered){win64_region_add((uintptr_t)tz_query,sizeof(tz_query),0);query_registered=1;}
    CPU query=*cpu;query.rcx=(uintptr_t)tz_query;
    if(!win64_environment_call(&query,"getenv"))time_stop("guest environment provider unavailable");
    const char *tz=query.rax?win64_string_a(query.rax):NULL;
    int32_t offset=0;
    if(tz&&*tz&&!fixed_offset(tz,&offset))time_stop("unsupported explicit guest TZ (fixed offsets only)");
    explicit_zone=tz&&*tz;
    if(allocate_zone){
        /* tzalloc(NULL) reads the system zone without changing the process TZ. */
        timezone_t next=allocate_zone(explicit_zone?"UTC":NULL);
        if(!next)time_stop("cannot allocate actual platform timezone");
        if(current_zone)free_zone(current_zone);
        current_zone=next;
    }
    seconds_west=offset;zone_initialized=1;errno=saved_errno;
}
/* Caller holds time_mutex and has already initialized the zone. */
static int convert_unlocked(int64_t seconds,win_tm *out) {
    struct tm native, *converted;time_t adjusted=(time_t)(seconds-seconds_west);
    if(local_zone)converted=local_zone(current_zone,&adjusted,&native);
    else if(explicit_zone)converted=gmtime_r(&adjusted,&native);
    else {
        int32_t offset,is_dst;
        if(frostpunk_android_timezone_offset&&frostpunk_android_timezone_offset(seconds,&offset,&is_dst)){
            adjusted=(time_t)(seconds+offset);converted=gmtime_r(&adjusted,&native);
            if(converted)native.tm_isdst=is_dst;
        }else{
            time_t utc=(time_t)seconds;converted=localtime_r(&utc,&native);
        }
    }
    if(!converted)return 0;
    *out=(win_tm){native.tm_sec,native.tm_min,native.tm_hour,native.tm_mday,native.tm_mon,native.tm_year,native.tm_wday,native.tm_yday,native.tm_isdst};return 1;
}
static int convert_time(CPU *cpu,int64_t seconds,win_tm *out) {
    int saved_errno=errno,ok;
    pthread_mutex_lock(&time_mutex);
    if(!zone_initialized)refresh_zone(cpu);
    ok=convert_unlocked(seconds,out);
    pthread_mutex_unlock(&time_mutex);errno=saved_errno;return ok;
}
static int64_t div_floor(int64_t a,int64_t b){int64_t q=a/b;if(a%b<0)--q;return q;}
static int64_t mod_floor(int64_t a,int64_t b){int64_t r=a%b;if(r<0)r+=b;return r;}
/* Howard Hinnant civil calendar. Month is 1-based. */
static int64_t days_from_civil(int64_t y,unsigned m,unsigned d) {
    y-=m<=2;
    const int64_t era=(y>=0?y:y-399)/400;
    const unsigned yoe=(unsigned)(y-era*400);
    const unsigned doy=(153*(m+(m>2?-3:9))+2)/5+d-1;
    const unsigned doe=yoe*365+yoe/4-yoe/100+doy;
    return era*146097+(int64_t)doe-719468;
}
static void civil_from_days(int64_t z,int32_t *year,int32_t *month,int32_t *day) {
    z+=719468;
    const int64_t era=(z>=0?z:z-146096)/146097;
    const unsigned doe=(unsigned)(z-era*146097);
    const unsigned yoe=(doe-doe/1460+doe/36524-doe/146096)/365;
    int64_t y=(int64_t)yoe+era*400;
    const unsigned doy=doe-(365*yoe+yoe/4-yoe/100);
    const unsigned mp=(5*doy+2)/153;
    const unsigned d=doy-(153*mp+2)/5+1;
    const unsigned m=mp<10?mp+3:mp-9;
    y+=m<=2;
    *year=(int32_t)y;*month=(int32_t)m;*day=(int32_t)d;
}
static int64_t civil_utc(const win_tm *tm) {
    int64_t z=days_from_civil((int64_t)tm->year+1900,(unsigned)tm->mon+1,(unsigned)tm->mday);
    return z*86400+(int64_t)tm->hour*3600+(int64_t)tm->min*60+tm->sec;
}
static int same_civil(const win_tm *a,const win_tm *b) {
    return a->sec==b->sec&&a->min==b->min&&a->hour==b->hour&&a->mday==b->mday&&a->mon==b->mon&&a->year==b->year;
}
static int plausible_tm(const win_tm *tm) {
    if(tm->sec<-1000000||tm->sec>1000000||tm->min<-1000000||tm->min>1000000||tm->hour<-1000000||tm->hour>1000000)return 0;
    if(tm->mday<-100000||tm->mday>100000||tm->mon<-10000||tm->mon>10000)return 0;
    return tm->year>=-1900&&tm->year<=8099;
}
/* Carry out-of-range fields the way UCRT mktime does, then keep a civil date. */
static int normalize_tm(win_tm *tm) {
    int64_t sec=tm->sec,min=tm->min,hour=tm->hour,day=tm->mday,mon=tm->mon,year=(int64_t)tm->year+1900;
    min+=div_floor(sec,60);sec=mod_floor(sec,60);
    hour+=div_floor(min,60);min=mod_floor(min,60);
    day+=div_floor(hour,24);hour=mod_floor(hour,24);
    year+=div_floor(mon,12);mon=mod_floor(mon,12);
    if(year<1||year>9999||day<-1000000||day>1000000)return 0;
    int64_t z=days_from_civil(year,(unsigned)mon+1,1)+(day-1);
    int32_t y,m,d;civil_from_days(z,&y,&m,&d);
    if(y<1||y>9999)return 0;
    tm->sec=(int32_t)sec;tm->min=(int32_t)min;tm->hour=(int32_t)hour;tm->mday=d;tm->mon=m-1;tm->year=y-1900;return 1;
}
static void tm_to_native(const win_tm *tm,struct tm *native) {
    memset(native,0,sizeof(*native));
    native->tm_sec=tm->sec;native->tm_min=tm->min;native->tm_hour=tm->hour;native->tm_mday=tm->mday;
    native->tm_mon=tm->mon;native->tm_year=tm->year;native->tm_isdst=tm->isdst;
}
/* Inverse of convert_unlocked. Caller holds time_mutex. */
static int local_to_utc(const win_tm *want,int64_t *utc) {
    if(explicit_zone){*utc=civil_utc(want)+(int64_t)seconds_west;return 1;}
    if(local_zone&&mktime_zone){
        struct tm native;tm_to_native(want,&native);errno=0;
        time_t converted=mktime_zone(current_zone,&native);
        if(converted!=(time_t)-1){*utc=(int64_t)converted;return 1;}
    }
    if(!local_zone&&!(frostpunk_android_timezone_offset)){
        struct tm native;tm_to_native(want,&native);errno=0;
        time_t converted=mktime(&native);
        if(converted==(time_t)-1)return 0;
        *utc=(int64_t)converted;return 1;
    }
    int64_t guess=civil_utc(want);
    for(int i=0;i<6;++i){
        win_tm got;if(!convert_unlocked(guess,&got))return 0;
        int64_t delta=civil_utc(want)-civil_utc(&got);
        if(!delta){*utc=guess;return same_civil(want,&got);}
        if((delta>0&&guess>INT64_MAX-delta)||(delta<0&&guess<INT64_MIN-delta))return 0;
        guess+=delta;
    }
    return 0;
}
/* Save metadata calls this through a virtual slot: rcx is the owner object and rdx is the tm.
 * A direct CRT call passes the tm in rcx. Prefer a plausible rcx, otherwise the rdx tm. */
static int mktime64_call(CPU *cpu) {
    if(!cpu->rcx){win64_stdio_set_errno(22);cpu->rax=(uint64_t)(int64_t)-1;return 1;}
    win_tm primary,alternate,want;
    memcpy(&primary,win64_pointer(cpu->rcx,sizeof(primary),0),sizeof(primary));
    uint64_t dest=cpu->rcx;const char *via="rcx";
    if(!plausible_tm(&primary)){
        if(!cpu->rdx){win64_stdio_set_errno(22);cpu->rax=(uint64_t)(int64_t)-1;return 1;}
        memcpy(&alternate,win64_pointer(cpu->rdx,sizeof(alternate),0),sizeof(alternate));
        if(!plausible_tm(&alternate)){win64_stdio_set_errno(22);cpu->rax=(uint64_t)(int64_t)-1;return 1;}
        want=alternate;dest=cpu->rdx;via="rdx";
    }else want=primary;
    if(!normalize_tm(&want)){win64_stdio_set_errno(22);cpu->rax=(uint64_t)(int64_t)-1;return 1;}
    int saved_errno=errno;int64_t utc=0;win_tm back;int ok;
    pthread_mutex_lock(&time_mutex);
    if(!zone_initialized)refresh_zone(cpu);
    ok=local_to_utc(&want,&utc);
    if(ok&&(utc<0||utc>INT64_C(0x793582aff)||!convert_unlocked(utc,&back)))ok=0;
    pthread_mutex_unlock(&time_mutex);errno=saved_errno;
    if(!ok){win64_stdio_set_errno(22);cpu->rax=(uint64_t)(int64_t)-1;return 1;}
    memcpy(win64_pointer(dest,sizeof(back),1),&back,sizeof(back));
    static int logged;
    if(logged<12){
        fprintf(stderr,"PREY_MKTIME via=%s y=%d m=%d d=%d %02d:%02d:%02d isdst=%d utc=%lld\n",
            via,back.year+1900,back.mon+1,back.mday,back.hour,back.min,back.sec,back.isdst,(long long)utc);
        ++logged;
    }
    cpu->rax=(uint64_t)utc;return 1;
}

static pthread_mutex_t game_clock_mutex=PTHREAD_MUTEX_INITIALIZER;
static _Atomic unsigned game_clock_epoch,game_paused;
static _Atomic uint64_t pause_start[2],pause_total[2];
static uint64_t raw_clock_ns(clockid_t clock) {
    struct timespec now;if(clock_gettime(clock,&now))time_stop("game clock unavailable");
    return (uint64_t)now.tv_sec*UINT64_C(1000000000)+(uint64_t)now.tv_nsec;
}
uint64_t win64_game_clock_ns(clockid_t clock) {
    unsigned index=clock==CLOCK_BOOTTIME;
    for(;;){
        unsigned epoch=atomic_load_explicit(&game_clock_epoch,memory_order_acquire);
        if(epoch&1){sched_yield();continue;}
        uint64_t now=raw_clock_ns(clock),total=atomic_load_explicit(&pause_total[index],memory_order_relaxed);
        unsigned paused=atomic_load_explicit(&game_paused,memory_order_relaxed);
        uint64_t start=atomic_load_explicit(&pause_start[index],memory_order_relaxed);
        atomic_thread_fence(memory_order_acquire);
        if(epoch==atomic_load_explicit(&game_clock_epoch,memory_order_relaxed))return (paused?start:now)-total;
    }
}
void win64_time_pause(int paused) {
    pthread_mutex_lock(&game_clock_mutex);
    if(!!paused!=atomic_load_explicit(&game_paused,memory_order_relaxed)){
        atomic_fetch_add_explicit(&game_clock_epoch,1,memory_order_acq_rel);
        const clockid_t clocks[]={CLOCK_MONOTONIC,CLOCK_BOOTTIME};
        for(unsigned i=0;i<2;++i){
            uint64_t now=raw_clock_ns(clocks[i]);
            if(paused)atomic_store_explicit(&pause_start[i],now,memory_order_relaxed);
            else atomic_fetch_add_explicit(&pause_total[i],now-atomic_load_explicit(&pause_start[i],memory_order_relaxed),memory_order_relaxed);
        }
        atomic_store_explicit(&game_paused,!!paused,memory_order_relaxed);
        atomic_fetch_add_explicit(&game_clock_epoch,1,memory_order_release);
    }
    pthread_mutex_unlock(&game_clock_mutex);
}
typedef struct {char text[64];size_t used,left;} output;
static void emit(output *out,char c){if(out->left){if(out->used==sizeof(out->text))time_stop("numeric format buffer overflow");out->text[out->used++]=c;--out->left;}}
static _Thread_local int strip_zeros;
/* A zero-padded decimal of exactly width digits; the UCRT '#' flag drops the leading zeros. */
static int number(output *out,int64_t value,int64_t low,int64_t high,unsigned width) {
    if(value<low||value>high||value<0)return 0;
    char digits[8];unsigned n=0;
    uint64_t v=(uint64_t)value;
    do{digits[n++]=(char)('0'+v%10);v/=10;}while(v&&n<sizeof(digits));
    while(n<width && !strip_zeros)digits[n++]='0';
    while(n)emit(out,digits[--n]);
    return 1;
}
static int text_out(output *out,const char *text){while(*text)emit(out,*text++);return 1;}
static const char *const long_months[]={"January","February","March","April","May","June","July","August","September","October","November","December"};
static const char *const long_days[]={"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
static int leap_year(int64_t year){return (year%4==0&&year%100!=0)||year%400==0;}
/* ISO 8601 week-based year and week (UCRT %G/%g/%V). */
static int iso_week(const win_tm *tm,int64_t *iso_year) {
    int64_t year=(int64_t)tm->year+1900;int wday=(tm->wday+6)%7; /* Monday 0 */
    int week=(tm->yday-wday+10)/7;
    if(week<1){
        --year;int days=leap_year(year)?366:365;
        week=(tm->yday+days-wday+10)/7;
    }else{
        int days=leap_year(year)?366:365;
        if(week==53 && tm->yday-wday+3>=days){week=1;++year;}
    }
    *iso_year=year;return week;
}
static int expand(output *out,char code,const win_tm *tm) {
    switch(code){
    case 'd':return number(out,tm->mday,1,31,2);
    case 'm':return number(out,(int64_t)tm->mon+1,1,12,2);
    case 'Y':return number(out,(int64_t)tm->year+1900,0,9999,4);
    case 'y':return number(out,((int64_t)tm->year+1900)%100,0,99,2);
    case 'C':return number(out,((int64_t)tm->year+1900)/100,0,99,2);
    case 'H':return number(out,tm->hour,0,23,2);
    case 'I':return tm->hour<0||tm->hour>23?0:number(out,tm->hour%12?tm->hour%12:12,1,12,2);
    case 'M':return number(out,tm->min,0,59,2);
    case 'S':return number(out,tm->sec,0,60,2);
    case 'j':return number(out,(int64_t)tm->yday+1,1,366,3);
    case 'p':return tm->hour<0||tm->hour>23?0:text_out(out,tm->hour<12?"AM":"PM");
    case 'u':return tm->wday<0||tm->wday>6?0:number(out,tm->wday?tm->wday:7,1,7,1);
    case 'w':return number(out,tm->wday,0,6,1);
    case 'U':return tm->wday<0||tm->wday>6||tm->yday<0||tm->yday>365?0:number(out,(tm->yday+7-tm->wday)/7,0,53,2);
    case 'W':return tm->wday<0||tm->wday>6||tm->yday<0||tm->yday>365?0:number(out,(tm->yday+7-(tm->wday+6)%7)/7,0,53,2);
    case 'V':case 'G':case 'g':{
        if(tm->wday<0||tm->wday>6||tm->yday<0||tm->yday>365)return 0;
        int64_t iso;int week=iso_week(tm,&iso);
        if(code=='V')return number(out,week,1,53,2);
        if(code=='G')return number(out,iso,0,9999,4);
        return number(out,iso%100,0,99,2);
    }
    case 'e':
        if(tm->mday<1||tm->mday>31)return 0;
        if(tm->mday<10){if(!strip_zeros)emit(out,' ');emit(out,(char)('0'+tm->mday));return 1;}
        return number(out,tm->mday,1,31,2);
    case 'b':case 'h':return tm->mon<0||tm->mon>11?0:text_out(out,short_months[tm->mon]);
    case 'B':return tm->mon<0||tm->mon>11?0:text_out(out,long_months[tm->mon]);
    case 'a':return tm->wday<0||tm->wday>6?0:text_out(out,short_days[tm->wday]);
    case 'A':return tm->wday<0||tm->wday>6?0:text_out(out,long_days[tm->wday]);
    case '%':emit(out,'%');return 1;
    case 'n':emit(out,'\n');return 1;
    case 't':emit(out,'\t');return 1;
    case 'z':case 'Z':{
        /* The guest's zone is the host's: tm_gmtoff of the current local time. */
        time_t now=time(NULL);struct tm local;long offset=0;const char *zone="";
        if(localtime_r(&now,&local)){offset=local.tm_gmtoff;zone=local.tm_zone?local.tm_zone:"";}
        if(code=='Z')return text_out(out,zone);
        emit(out,offset<0?'-':'+');if(offset<0)offset=-offset;
        int saved=strip_zeros;strip_zeros=0;
        number(out,offset/3600,0,99,2);number(out,offset/60%60,0,59,2);strip_zeros=saved;return 1;
    }
    case 'D':case 'x':
        if(code=='x'&&strip_zeros){
            /* %#x: the C locale's long date, "Tuesday, March 14, 1995". */
            strip_zeros=0;
            if(!expand(out,'A',tm))return 0;text_out(out,", ");
            if(!expand(out,'B',tm))return 0;emit(out,' ');
            strip_zeros=1;if(!expand(out,'d',tm))return 0;text_out(out,", ");
            return expand(out,'Y',tm);
        }
        if(!expand(out,'m',tm))return 0;emit(out,'/');
        if(!expand(out,'d',tm))return 0;emit(out,'/');return expand(out,'y',tm);
    case 'F':
        if(!expand(out,'Y',tm))return 0;emit(out,'-');
        if(!expand(out,'m',tm))return 0;emit(out,'-');return expand(out,'d',tm);
    case 'R':
        if(!expand(out,'H',tm))return 0;emit(out,':');return expand(out,'M',tm);
    case 'T':case 'X':
        if(!expand(out,'H',tm))return 0;emit(out,':');
        if(!expand(out,'M',tm))return 0;emit(out,':');return expand(out,'S',tm);
    case 'r':
        if(!expand(out,'I',tm))return 0;emit(out,':');
        if(!expand(out,'M',tm))return 0;emit(out,':');
        if(!expand(out,'S',tm))return 0;emit(out,' ');return expand(out,'p',tm);
    case 'c':
        if(strip_zeros){
            if(!expand(out,'x',tm))return 0;emit(out,' ');return expand(out,'X',tm);
        }
        if(!expand(out,'a',tm))return 0;emit(out,' ');
        if(!expand(out,'b',tm))return 0;emit(out,' ');
        if(!expand(out,'e',tm))return 0;emit(out,' ');
        if(!expand(out,'H',tm))return 0;emit(out,':');
        if(!expand(out,'M',tm))return 0;emit(out,':');
        if(!expand(out,'S',tm))return 0;emit(out,' ');
        return expand(out,'Y',tm);
    default:
        /* UCRT sends an unknown conversion to the invalid-parameter handler. Log it and
         * render nothing for it instead of ending the session. */
        {static int logged;if(logged<8){++logged;fprintf(stderr,"PREY_STRFTIME unsupported directive %%%c\n",code?code:'?');}}
        return code?1:-1;
    }
}
/* Returns -1 for an invalid-parameter callback, 0 for ERANGE, 1 for success. */
static int render(output *out,const char *format,const win_tm *tm,size_t capacity) {
    memset(out,0,sizeof(*out));out->left=capacity;
    while(*format&&out->left){
        if(*format=='%'){
            ++format;strip_zeros=0;
            if(*format=='#'){strip_zeros=1;++format;}
            int ok=expand(out,*format,tm);strip_zeros=0;
            if(*format)++format;
            if(!ok)return -1;
        }
        else emit(out,*format++);
    }
    return *format||!out->left?0:1;
}
/* UCRT _strtime / _strdate: 9-byte "HH:MM:SS" or "MM/DD/YY". The caller at
 * 0x180E0FFAA ignores eax and scans the buffer for NUL. */
static int two_digits(char *out,int value) {
    if(value<0||value>99)return 0;
    out[0]=(char)('0'+value/10);out[1]=(char)('0'+value%10);return 1;
}
static int fill_stamp(CPU *cpu,char text[9],int date) {
    time_t now=time(NULL);win_tm tm;
    if(now<0||(uint64_t)now>UINT64_C(0x793582aff)||!convert_time(cpu,(int64_t)now,&tm))return 0;
    if(date){
        int year=(tm.year+1900)%100;if(year<0)year+=100;
        if(tm.mon<0||tm.mon>11||tm.mday<1||tm.mday>31)return 0;
        if(!two_digits(text,tm.mon+1)||!two_digits(text+3,tm.mday)||!two_digits(text+6,year))return 0;
        text[2]='/';text[5]='/';
    }else{
        if(tm.hour<0||tm.hour>23||tm.min<0||tm.min>59||tm.sec<0||tm.sec>60)return 0;
        if(!two_digits(text,tm.hour)||!two_digits(text+3,tm.min)||!two_digits(text+6,tm.sec))return 0;
        text[2]=':';text[5]=':';
    }
    text[8]=0;return 1;
}
static int stamp_call(CPU *cpu,const char *name) {
    int date,secure;
    if(!strcmp(name,"_strtime")){date=0;secure=0;}
    else if(!strcmp(name,"_strtime_s")){date=0;secure=1;}
    else if(!strcmp(name,"_strdate")){date=1;secure=0;}
    else if(!strcmp(name,"_strdate_s")){date=1;secure=1;}
    else return 0;
    size_t capacity=secure?(size_t)cpu->rdx:9;
    if(!cpu->rcx||(secure&&capacity<9)){
        if(secure&&cpu->rcx&&capacity){char *out=win64_pointer(cpu->rcx,1,1);*out=0;}
        win64_stdio_set_errno(22);cpu->rax=secure?22:0;return 1;
    }
    char text[9];
    if(!fill_stamp(cpu,text,date)){win64_stdio_set_errno(22);cpu->rax=secure?22:0;return 1;}
    memcpy(win64_pointer(cpu->rcx,9,1),text,9);
    static int logged;
    if(logged<4){fprintf(stderr,"CRT_STAMP name=%s text=%s\n",name,text);++logged;}
    cpu->rax=secure?0:cpu->rcx;return 1;
}
/* Localized menu dates arrive as UTF-16. The English string is "%m - %d - %Y". */
static int load_wcs_format(uint64_t address,char *out,size_t cap) {
    uint16_t first;memcpy(&first,win64_pointer(address,2,0),2);
    if(first>=0x80){
        const char *text=win64_string_a(address);size_t n=strlen(text);
        if(n>=cap)return 0;memcpy(out,text,n+1);return 1;
    }
    size_t n=0;
    for(;;){
        uint16_t unit;memcpy(&unit,win64_pointer(address+n*2,2,0),2);
        if(!unit){if(n>=cap)return 0;out[n]=0;return 1;}
        if(unit>=0x80||n+1>=cap)return 0;
        out[n++]=(char)unit;
    }
}
static int wcsftime_call(CPU *cpu) {
    if(!cpu->rcx||!cpu->rdx||!cpu->r8||!cpu->r9){win64_stdio_set_errno(22);cpu->rax=0;return 1;}
    char format[96];
    if(!load_wcs_format(cpu->r8,format,sizeof(format)))time_stop("wcsftime format is not a short ASCII string");
    win_tm tm;memcpy(&tm,win64_pointer(cpu->r9,sizeof(tm),0),sizeof(tm));
    size_t capacity=(size_t)cpu->rdx;output out;
    int result=render(&out,format,&tm,capacity>sizeof(out.text)?sizeof(out.text):capacity);
    if(result<0)parameter_stop("invalid-parameter callback required for wcsftime tm field");
    if(!result){win64_stdio_set_errno(34);cpu->rax=0;return 1;}
    uint16_t *dest=win64_pointer(cpu->rcx,(out.used+1)*2,1);
    for(size_t i=0;i<out.used;++i)dest[i]=(uint16_t)(unsigned char)out.text[i];
    dest[out.used]=0;
    static int logged;
    if(logged<6){fprintf(stderr,"PREY_WCSFTIME format=%s out=%s n=%zu\n",format,out.text,out.used);++logged;}
    cpu->rax=out.used;return 1;
}
int win64_time_call(CPU *cpu,const char *name) {
    if(stamp_call(cpu,name))return 1;
    if(!strcmp(name,"_mktime64"))return mktime64_call(cpu);
    if(!strcmp(name,"wcsftime"))return wcsftime_call(cpu);
    /* double _difftime64(__time64_t end, __time64_t start): the difference in seconds, in xmm0
     * (reached by "+map" level loads, 0x1813E7137). */
    if(!strcmp(name,"_difftime64")||!strcmp(name,"_difftime32")){
        int wide=name[9]=='6';
        int64_t end=wide?(int64_t)cpu->rcx:(int64_t)(int32_t)cpu->rcx,start=wide?(int64_t)cpu->rdx:(int64_t)(int32_t)cpu->rdx;
        sse_load_sd(&cpu->xmm[0],(double)end-(double)start);return 1;
    }
    if(!strcmp(name,"_tzset")){
        pthread_mutex_lock(&time_mutex);refresh_zone(cpu);pthread_mutex_unlock(&time_mutex);return 1;
    }
    /* void _ftime64(struct __timeb64 *) / errno_t _ftime64_s(...): {time64 time; u16 millitm;
     * i16 timezone (minutes west of UTC); i16 dstflag}, 16 bytes. Scaleform's ActionScript
     * Date object reaches it (hacking movie heartbeat, 0x181964AC2). */
    if(!strcmp(name,"_ftime64")||!strcmp(name,"_ftime64_s")){
        int secure=name[8]=='_';
        if(!cpu->rcx){
            if(secure){cpu->rax=22;return 1;}
            parameter_stop("invalid-parameter callback required for NULL _ftime64 buffer");
        }
        struct timespec now;clock_gettime(CLOCK_REALTIME,&now);
        time_t secs=now.tv_sec;struct tm local;localtime_r(&secs,&local);
        uint8_t *out=win64_pointer(cpu->rcx,16,1);memset(out,0,16);
        int64_t t=(int64_t)now.tv_sec;uint16_t ms=(uint16_t)(now.tv_nsec/1000000);
        int16_t dst=local.tm_isdst>0;
        int16_t zone=(int16_t)(-(local.tm_gmtoff/60)+(dst?60:0));
        memcpy(out,&t,8);memcpy(out+8,&ms,2);memcpy(out+10,&zone,2);memcpy(out+12,&dst,2);
        if(secure)cpu->rax=0;
        return 1;
    }
    if(!strcmp(name,"_localtime64_s")){
        if(!cpu->rcx)parameter_stop("invalid-parameter callback required for NULL tm");
        win_tm *out=win64_pointer(cpu->rcx,sizeof(*out),1);memset(out,0xff,sizeof(*out));
        if(!cpu->rdx)parameter_stop("invalid-parameter callback required for NULL time64");
        int64_t value;memcpy(&value,win64_pointer(cpu->rdx,sizeof(value),0),sizeof(value));
        /* Actual pinned Windows UCRT, also its SDK traits, uses this inclusive maximum. */
        if(value<0||value>INT64_C(0x793582aff)||!convert_time(cpu,value,out)){
            win64_stdio_set_errno(22);cpu->rax=22;return 1;
        }
        cpu->rax=0;return 1;
    }
    if(!strcmp(name,"_localtime64")){
        if(!cpu->rcx){win64_stdio_set_errno(22);cpu->rax=0;return 1;}
        int64_t value;memcpy(&value,win64_pointer(cpu->rcx,sizeof(value),0),sizeof(value));
        if(value<0||value>INT64_C(0x793582aff)||!convert_time(cpu,value,&local_tm)){
            win64_stdio_set_errno(22);cpu->rax=0;return 1;
        }
        cpu->rax=(uint64_t)(uintptr_t)&local_tm;return 1;
    }
    if(!strcmp(name,"_gmtime64")){
        if(!cpu->rcx){win64_stdio_set_errno(22);cpu->rax=0;return 1;}
        int64_t value;memcpy(&value,win64_pointer(cpu->rcx,sizeof(value),0),sizeof(value));
        struct tm native;
        time_t utc=(time_t)value;
        if(value<0||value>INT64_C(0x793582aff)||!gmtime_r(&utc,&native)){
            win64_stdio_set_errno(22);cpu->rax=0;return 1;
        }
        gmt_tm=(win_tm){native.tm_sec,native.tm_min,native.tm_hour,native.tm_mday,native.tm_mon,native.tm_year,native.tm_wday,native.tm_yday,native.tm_isdst};
        static unsigned logs;
        if(logs<4){
            ++logs;
            fprintf(stderr,"PREY_GMTIME value=%lld y=%d mon=%d mday=%d h=%d min=%d s=%d\n",
                (long long)value,gmt_tm.year+1900,gmt_tm.mon+1,gmt_tm.mday,gmt_tm.hour,gmt_tm.min,gmt_tm.sec);
        }
        cpu->rax=(uint64_t)(uintptr_t)&gmt_tm;return 1;
    }
    if(!strcmp(name,"strftime")){
        if(!cpu->rcx||!cpu->rdx)parameter_stop("invalid-parameter callback required for strftime destination/capacity");
        char *destination=win64_pointer(cpu->rcx,1,1);*destination=0;
        if(!cpu->r8||!cpu->r9)parameter_stop("invalid-parameter callback required for strftime format/tm");
        const char *format=win64_string_a(cpu->r8);
        win_tm tm;memcpy(&tm,win64_pointer(cpu->r9,sizeof(tm),0),sizeof(tm));output out;
        int result=render(&out,format,&tm,(size_t)cpu->rdx);
        if(result<0)parameter_stop("invalid-parameter callback required for strftime tm field");
        if(!result){win64_stdio_set_errno(34);cpu->rax=0;return 1;}
        memcpy(win64_pointer(cpu->rcx,out.used+1,1),out.text,out.used);destination[out.used]=0;cpu->rax=out.used;return 1;
    }
    return 0;
}
void win64_time_self_test(void) {
    int32_t offset;output out;win_tm tm={59,58,23,31,11,124,2,365,0};
    if(!fixed_offset("UTC0",&offset)||offset||!fixed_offset("ABC-5:30:17",&offset)||offset!=-19817||fixed_offset("UTC0DST",&offset)||fixed_offset("UTC24",&offset))time_stop("offset parser self-test");
    if(render(&out,formats[1],&tm,20)!=1||out.used!=19||memcmp(out.text,"2024-12-31 23:58:59",19)||render(&out,formats[1],&tm,19)!=0||render(&out,formats[4],&tm,1)!=1)time_stop("numeric formatter self-test");
    tm.mon=12;if(render(&out,formats[1],&tm,20)!=-1)time_stop("invalid tm self-test");
    win_tm prey={59,58,23,31,0,70,6,30,0};
    const char *log_format="%d %b %y (%H %M %S)",*c_format="%c";
    if(render(&out,log_format,&prey,64)!=1||out.used!=20||memcmp(out.text,"31 Jan 70 (23 58 59)",20))time_stop("prey log strftime");
    if(render(&out,c_format,&prey,64)!=1||out.used!=24||memcmp(out.text,"Sat Jan 31 23:58:59 1970",24))time_stop("c locale strftime");
    if(render(&out,"%I:%M %p|%#I|%j|%A %B|%D|%r",&prey,64)!=1||out.used!=53||
       memcmp(out.text,"11:58 PM|11|031|Saturday January|01/31/70|11:58:59 PM",53))time_stop("12-hour strftime");
    {win_tm noon=prey;noon.hour=0;if(render(&out,"%I %p",&noon,64)!=1||out.used!=5||memcmp(out.text,"12 AM",5))time_stop("midnight strftime");}
    char dest[64],format[]="%d %b %y (%H %M %S)";int64_t stamp=INT64_C(1700000000);CPU clock={0};
    win64_region_add((uintptr_t)dest,sizeof(dest),1);win64_region_add((uintptr_t)format,sizeof(format),0);
    win64_region_add((uintptr_t)&prey,sizeof(prey),0);win64_region_add((uintptr_t)&stamp,sizeof(stamp),0);
    clock.rcx=(uintptr_t)dest;clock.rdx=sizeof(dest);clock.r8=(uintptr_t)format;clock.r9=(uintptr_t)&prey;
    if(!win64_time_call(&clock,"strftime")||clock.rax!=20||memcmp(dest,"31 Jan 70 (23 58 59)",20))time_stop("strftime import self-test");
    clock=(CPU){0};clock.rcx=(uintptr_t)&stamp;
    if(!win64_time_call(&clock,"_localtime64")||!clock.rax)time_stop("_localtime64 import self-test");
    win_tm *converted=(win_tm *)(uintptr_t)clock.rax;
    if(converted->year+1900!=2023||converted->mon!=10||converted->mday<13||converted->mday>15||converted->hour>23||converted->min>59||converted->sec>60)time_stop("_localtime64 fields");
    uint64_t stable=clock.rax;stamp+=3600;clock.rcx=(uintptr_t)&stamp;
    if(!win64_time_call(&clock,"_localtime64")||clock.rax!=stable)time_stop("_localtime64 thread storage");
    clock=(CPU){0};
    if(!win64_time_call(&clock,"_localtime64")||clock.rax)time_stop("_localtime64 NULL");
    char stamp_text[16];uint64_t stack[8];memset(stamp_text,0xa5,sizeof(stamp_text));memset(stack,0,sizeof(stack));
    win64_region_add((uintptr_t)stamp_text,sizeof(stamp_text),1);win64_region_add((uintptr_t)stack,sizeof(stack),1);
    time_t wall=time(NULL);int64_t wall_stamp=(int64_t)wall;
    clock=(CPU){0};clock.rsp=(uintptr_t)&stack[4];clock.rcx=(uintptr_t)&wall_stamp;
    if(wall<0||!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_localtime64")||!clock.rax)time_stop("_strtime oracle");
    win_tm oracle=*(win_tm *)(uintptr_t)clock.rax;
    clock=(CPU){0};clock.rsp=(uintptr_t)&stack[4];clock.rcx=(uintptr_t)stamp_text;
    if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_strtime")||clock.rax!=(uintptr_t)stamp_text||clock.rsp!=(uintptr_t)&stack[5])time_stop("_strtime import");
    int hour=(stamp_text[0]-'0')*10+(stamp_text[1]-'0'),minute=(stamp_text[3]-'0')*10+(stamp_text[4]-'0'),second=(stamp_text[6]-'0')*10+(stamp_text[7]-'0');
    int next_second=oracle.sec+1,next_minute=oracle.min,next_hour=oracle.hour;
    if(next_second>=60){next_second=0;if(++next_minute>=60){next_minute=0;if(++next_hour>=24)next_hour=0;}}
    int time_match=(hour==oracle.hour&&minute==oracle.min&&second==oracle.sec)||(hour==next_hour&&minute==next_minute&&second==next_second);
    if(stamp_text[2]!=':'||stamp_text[5]!=':'||stamp_text[8]||(unsigned char)stamp_text[9]!=0xa5||hour>23||minute>59||second>60||!time_match)time_stop("_strtime value");
    clock=(CPU){0};clock.rsp=(uintptr_t)&stack[4];
    if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_strtime")||clock.rax)time_stop("_strtime null");
    memset(stamp_text,0xa5,sizeof(stamp_text));
    clock=(CPU){0};clock.rsp=(uintptr_t)&stack[4];clock.rcx=(uintptr_t)stamp_text;clock.rdx=8;
    if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_strtime_s")||clock.rax!=22||stamp_text[0]||(unsigned char)stamp_text[1]!=0xa5)time_stop("_strtime_s short");
    memset(stamp_text,0xa5,sizeof(stamp_text));
    clock=(CPU){0};clock.rsp=(uintptr_t)&stack[4];clock.rcx=(uintptr_t)stamp_text;
    if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_strdate")||clock.rax!=(uintptr_t)stamp_text||clock.rsp!=(uintptr_t)&stack[5])time_stop("_strdate import");
    int month=(stamp_text[0]-'0')*10+(stamp_text[1]-'0'),day=(stamp_text[3]-'0')*10+(stamp_text[4]-'0'),year=(stamp_text[6]-'0')*10+(stamp_text[7]-'0');
    int date_match=month==oracle.mon+1&&day==oracle.mday&&year==((oracle.year+1900)%100);
    if(stamp_text[2]!='/'||stamp_text[5]!='/'||stamp_text[8]||(unsigned char)stamp_text[9]!=0xa5||month<1||month>12||day<1||day>31||!date_match)time_stop("_strdate value");
    win64_region_remove((uintptr_t)stamp_text);win64_region_remove((uintptr_t)stack);
    win64_region_remove((uintptr_t)dest);win64_region_remove((uintptr_t)format);win64_region_remove((uintptr_t)&prey);win64_region_remove((uintptr_t)&stamp);
    {
        int64_t epoch=INT64_C(1700000000),check=0;win_tm saved,probe,bad,lobby={57,55,2,1,0,121,0,0,-1};uint64_t mk_stack[8];
        memset(mk_stack,0,sizeof(mk_stack));memset(&bad,0,sizeof(bad));bad.sec=2000000000;bad.year=999999;
        win64_region_add((uintptr_t)&epoch,sizeof(epoch),1);win64_region_add((uintptr_t)&check,sizeof(check),1);
        win64_region_add((uintptr_t)&saved,sizeof(saved),1);win64_region_add((uintptr_t)&probe,sizeof(probe),1);
        win64_region_add((uintptr_t)&bad,sizeof(bad),1);win64_region_add((uintptr_t)&lobby,sizeof(lobby),1);
        win64_region_add((uintptr_t)mk_stack,sizeof(mk_stack),1);
        clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];clock.rcx=(uintptr_t)&epoch;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_localtime64")||!clock.rax)time_stop("_mktime64 oracle");
        saved=*(win_tm *)(uintptr_t)clock.rax;
        clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];clock.rcx=(uintptr_t)&saved;clock.rdx=0;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_mktime64")||clock.rax!=(uint64_t)epoch||clock.rsp!=(uintptr_t)&mk_stack[5])time_stop("_mktime64 round trip");
        check=(int64_t)clock.rax;clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];clock.rcx=(uintptr_t)&check;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_localtime64")||!clock.rax)time_stop("_mktime64 localtime");
        if(memcmp(&saved,(win_tm *)(uintptr_t)clock.rax,sizeof(saved)))time_stop("_mktime64 fields");
        probe=saved;probe.isdst=-1;clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];clock.rcx=(uintptr_t)&probe;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_mktime64")||clock.rax!=(uint64_t)epoch||!same_civil(&probe,&saved))time_stop("_mktime64 isdst");
        probe=saved;probe.sec+=90;clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];clock.rcx=(uintptr_t)&probe;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_mktime64")||clock.rax!=(uint64_t)(epoch+90))time_stop("_mktime64 carry");
        check=(int64_t)clock.rax;clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];clock.rcx=(uintptr_t)&check;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_localtime64")||!clock.rax||memcmp(&probe,(win_tm *)(uintptr_t)clock.rax,sizeof(probe)))time_stop("_mktime64 carry fields");
        probe=saved;clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];clock.rcx=(uintptr_t)&bad;clock.rdx=(uintptr_t)&probe;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_mktime64")||clock.rax!=(uint64_t)epoch||bad.sec!=2000000000||memcmp(&probe,&saved,sizeof(saved)))time_stop("_mktime64 rdx tm");
        clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];clock.rcx=(uintptr_t)&lobby;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_mktime64")||clock.rax==(uint64_t)(int64_t)-1)time_stop("_mktime64 lobby");
        uint64_t lobby_utc=clock.rax;
        if(lobby.year!=121||lobby.mon||lobby.mday!=1||lobby.hour!=2||lobby.min!=55||lobby.sec!=57||lobby.wday!=5||lobby.yday)time_stop("_mktime64 lobby fields");
        clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];clock.rcx=(uintptr_t)&lobby;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_mktime64")||clock.rax!=lobby_utc)time_stop("_mktime64 lobby stable");
        win64_stdio_set_errno(0);clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_mktime64")||clock.rax!=(uint64_t)(int64_t)-1||clock.rsp!=(uintptr_t)&mk_stack[5])time_stop("_mktime64 null");
        clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_errno")||!clock.rax||*(int *)(uintptr_t)clock.rax!=22)time_stop("_mktime64 errno");
        uint16_t date_fmt[]={'%','m',' ','-',' ','%','d',' ','-',' ','%','Y',0};
        uint16_t hour_fmt[]={'%','H',':','%','M',0};
        uint16_t wide_out[20];uint16_t expect_date[]={'0','1',' ','-',' ','0','1',' ','-',' ','2','0','2','1',0};
        uint16_t expect_hour[]={'0','2',':','5','5',0};
        win_tm menu_tm={57,55,2,1,0,121,5,0,0};
        memset(wide_out,0xa5,sizeof(wide_out));
        win64_region_add((uintptr_t)date_fmt,sizeof(date_fmt),0);win64_region_add((uintptr_t)hour_fmt,sizeof(hour_fmt),0);
        win64_region_add((uintptr_t)wide_out,sizeof(wide_out),1);win64_region_add((uintptr_t)&menu_tm,sizeof(menu_tm),0);
        clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];clock.rcx=(uintptr_t)wide_out;clock.rdx=20;clock.r8=(uintptr_t)date_fmt;clock.r9=(uintptr_t)&menu_tm;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","wcsftime")||clock.rax!=14||clock.rsp!=(uintptr_t)&mk_stack[5]||memcmp(wide_out,expect_date,sizeof(expect_date))||wide_out[15]!=0xa5a5)time_stop("wcsftime menu date");
        memset(wide_out,0xa5,sizeof(wide_out));
        clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];clock.rcx=(uintptr_t)wide_out;clock.rdx=8;clock.r8=(uintptr_t)hour_fmt;clock.r9=(uintptr_t)&menu_tm;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","wcsftime")||clock.rax!=5||memcmp(wide_out,expect_hour,sizeof(expect_hour)))time_stop("wcsftime hour");
        memset(wide_out,0xa5,sizeof(wide_out));
        clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];clock.rcx=(uintptr_t)wide_out;clock.rdx=4;clock.r8=(uintptr_t)date_fmt;clock.r9=(uintptr_t)&menu_tm;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","wcsftime")||clock.rax||wide_out[0]!=0xa5a5)time_stop("wcsftime truncate");
        clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_errno")||*(int *)(uintptr_t)clock.rax!=34)time_stop("wcsftime erange");
        win64_stdio_set_errno(0);clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];clock.rdx=20;clock.r8=(uintptr_t)date_fmt;clock.r9=(uintptr_t)&menu_tm;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","wcsftime")||clock.rax||clock.rsp!=(uintptr_t)&mk_stack[5])time_stop("wcsftime null");
        clock=(CPU){0};clock.rsp=(uintptr_t)&mk_stack[4];
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_errno")||*(int *)(uintptr_t)clock.rax!=22)time_stop("wcsftime errno");
        win64_region_remove((uintptr_t)date_fmt);win64_region_remove((uintptr_t)hour_fmt);win64_region_remove((uintptr_t)wide_out);win64_region_remove((uintptr_t)&menu_tm);
        win64_region_remove((uintptr_t)&epoch);win64_region_remove((uintptr_t)&check);win64_region_remove((uintptr_t)&saved);
        win64_region_remove((uintptr_t)&probe);win64_region_remove((uintptr_t)&bad);win64_region_remove((uintptr_t)&lobby);win64_region_remove((uintptr_t)mk_stack);
    }
    {
        int64_t epoch=0,labs=INT64_C(1609642769),negative=INT64_C(-1);
        uint64_t gm_stack[8];
        win_tm expect_epoch={0,0,0,1,0,70,4,0,0};
        win_tm expect_labs={29,59,2,3,0,121,0,2,0};
        memset(gm_stack,0,sizeof(gm_stack));
        win64_region_add((uintptr_t)&epoch,sizeof(epoch),0);
        win64_region_add((uintptr_t)&labs,sizeof(labs),0);
        win64_region_add((uintptr_t)&negative,sizeof(negative),0);
        win64_region_add((uintptr_t)gm_stack,sizeof(gm_stack),1);
        clock=(CPU){0};clock.rsp=(uintptr_t)&gm_stack[4];clock.rcx=(uintptr_t)&epoch;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_gmtime64")||!clock.rax||clock.rsp!=(uintptr_t)&gm_stack[5])time_stop("_gmtime64 epoch dispatch");
        if(memcmp(&expect_epoch,(win_tm *)(uintptr_t)clock.rax,sizeof(expect_epoch)))time_stop("_gmtime64 epoch fields");
        uint64_t stable=clock.rax;
        clock=(CPU){0};clock.rsp=(uintptr_t)&gm_stack[4];clock.rcx=(uintptr_t)&labs;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_gmtime64")||clock.rax!=stable)time_stop("_gmtime64 storage");
        if(memcmp(&expect_labs,(win_tm *)(uintptr_t)clock.rax,sizeof(expect_labs)))time_stop("_gmtime64 labs fields");
        win64_stdio_set_errno(0);
        clock=(CPU){0};clock.rsp=(uintptr_t)&gm_stack[4];
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_gmtime64")||clock.rax||clock.rsp!=(uintptr_t)&gm_stack[5])time_stop("_gmtime64 null");
        clock=(CPU){0};clock.rsp=(uintptr_t)&gm_stack[4];
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_errno")||!clock.rax||*(int *)(uintptr_t)clock.rax!=22)time_stop("_gmtime64 errno");
        clock=(CPU){0};clock.rsp=(uintptr_t)&gm_stack[4];clock.rcx=(uintptr_t)&negative;
        if(!win64_dispatch_import(&clock,"api-ms-win-crt-time-l1-1-0.dll","_gmtime64")||clock.rax)time_stop("_gmtime64 negative");
        win64_region_remove((uintptr_t)&epoch);win64_region_remove((uintptr_t)&labs);
        win64_region_remove((uintptr_t)&negative);win64_region_remove((uintptr_t)gm_stack);
    }
    fputs("PREY_TIME_SELF_TEST localtime=1 prey_log_format=1 c_locale=1 strtime=1 strdate=1 mktime=1 wcsftime=1 gmtime=1 passed\n",stderr);
    uint64_t filetime=0,ft_stack[8];memset(ft_stack,0,sizeof(ft_stack));
    win64_region_add((uintptr_t)&filetime,sizeof(filetime),1);win64_region_add((uintptr_t)ft_stack,sizeof(ft_stack),1);
    clock=(CPU){0};clock.rsp=(uintptr_t)&ft_stack[4];clock.rcx=(uintptr_t)&filetime;
    if(!win64_dispatch_import(&clock,"KERNEL32.dll","GetSystemTimePreciseAsFileTime")||clock.rsp!=(uintptr_t)&ft_stack[5]||!filetime)
        time_stop("precise filetime dispatch");
    uint64_t unix_sec=(filetime/10000000ull)-UINT64_C(11644473600);
    time_t precise_wall=time(NULL);
    if(precise_wall<0||unix_sec+5<(uint64_t)precise_wall||unix_sec>(uint64_t)precise_wall+5)time_stop("precise filetime range");
    win64_region_remove((uintptr_t)&filetime);win64_region_remove((uintptr_t)ft_stack);
    fputs("PREY_FILETIME_PRECISE_SELF_TEST range=1 passed\n",stderr);
}

int win64_time_winmm_call(CPU *cpu,const char *name) {
    if(!strcmp(name,"timeGetTime")){int saved_errno=errno;cpu->rax=(uint32_t)(win64_game_clock_ns(CLOCK_BOOTTIME)/1000000);errno=saved_errno;return 1;}
    int begin=!strcmp(name,"timeBeginPeriod");
    if(!begin&&strcmp(name,"timeEndPeriod"))return 0;
    int saved_errno=errno;uint32_t period=(uint32_t)cpu->rcx,result=97;
    if(!period){cpu->rax=97;errno=saved_errno;return 1;}
    /* shortcut: only SDL's proven 1ms request is implemented. Android's
     * existing nanosleep/monotonic-condition backend already uses ns deadlines;
     * acknowledge it only with an actual <=1ms monotonic clock resolution.
     * This is neither a scheduler latency guarantee nor an OS-wide timer change. */
    if(period!=1)time_stop("WinMM period other than 1ms is unsupported");
    pthread_mutex_lock(&time_mutex);
    if(begin){
        struct timespec resolution;
        if(!clock_getres(CLOCK_MONOTONIC,&resolution)&&resolution.tv_sec==0&&resolution.tv_nsec>0&&resolution.tv_nsec<=1000000L){
            if(period_one_requests==UINT64_MAX){pthread_mutex_unlock(&time_mutex);time_stop("WinMM period request counter overflow");}
            ++period_one_requests;result=0;
        }
    }else if(period_one_requests){--period_one_requests;result=0;}
    pthread_mutex_unlock(&time_mutex);cpu->rax=result;errno=saved_errno;return 1;
}
