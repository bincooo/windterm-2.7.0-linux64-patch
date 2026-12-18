#define _GNU_SOURCE
#include "def.h"

#include <dlfcn.h>
#include <errno.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

/* WindTerm 2.7.0 SGR mouse compatibility shim.
 * 1) Its drag reports can set motion bit 32 but end in lowercase m; normalize
 *    those motion reports to uppercase M.
 * 2) It reports every button release as Cb=3. Claude Code's parser, like xterm,
 *    expects the released button number with lowercase m (e.g. left: Cb=0m).
 *    Remember the pressed button per output stream and restore it on release.
 */
WT_IDENTITY_DECL(mousefix);

static volatile int g_enabled;
static int is_windterm(void)
{
    char path[4096];
    ssize_t n=readlink("/proc/self/exe",path,sizeof(path)-1);
    if(n<=0)return 0;
    path[n]='\0';
    const char *b=strrchr(path,'/');
    return strcmp(b?b+1:path,"WindTerm")==0;
}
__attribute__((constructor)) static void mouse_fix_init(void)
{
    const char *v=getenv("WINDTERM_MOUSE_FIX");
    g_enabled=(!v||strcmp(v,"0")!=0)&&is_windterm();
}

#define NS 64
struct mouse_state { uintptr_t key; unsigned kind; int button; };
static struct mouse_state states[NS];
static atomic_flag state_lock=ATOMIC_FLAG_INIT;
static void lock_states(void){while(atomic_flag_test_and_set_explicit(&state_lock,memory_order_acquire)){} }
static void unlock_states(void){atomic_flag_clear_explicit(&state_lock,memory_order_release);}
static void set_button(uintptr_t key,unsigned kind,int button)
{
    lock_states(); unsigned free_i=NS-1;
    for(unsigned i=0;i<NS;i++){
        if(states[i].key==key&&states[i].kind==kind){states[i].button=button;unlock_states();return;}
        if(states[i].key==0){free_i=i;break;}
    }
    states[free_i]=(struct mouse_state){key,kind,button};unlock_states();
}
static int take_button(uintptr_t key,unsigned kind)
{
    int b=-1; lock_states();
    for(unsigned i=0;i<NS;i++) if(states[i].key==key&&states[i].kind==kind){b=states[i].button;states[i].key=0;states[i].button=-1;break;}
    unlock_states();return b;
}
static int has_intro(const unsigned char *p,size_t n)
{ for(size_t i=0;i+2<n;i++)if(p[i]==0x1b&&p[i+1]=='['&&p[i+2]=='<')return 1;return 0; }

/* Parse complete SGR reports in a buffer. Length is unchanged by these fixes. */
static size_t fix_sgr(unsigned char *p,size_t n,uintptr_t key,unsigned kind)
{
    size_t fixed=0;
    for(size_t i=0;i+5<n;i++){
        if(p[i]!=0x1b||p[i+1]!='['||p[i+2]!='<')continue;
        size_t start=i+3,j=start; unsigned long cb=0; size_t nd=0;
        while(j<n&&p[j]>='0'&&p[j]<='9'){
            if(cb<10000000UL)cb=cb*10+(unsigned)(p[j]-'0');
            ++j;++nd;
        }
        size_t end=j;
        if(!nd||j>=n||p[j++]!=';')continue;
        size_t d=0;while(j<n&&p[j]>='0'&&p[j]<='9'){++j;++d;}
        if(!d||j>=n||p[j++]!=';')continue;
        d=0;while(j<n&&p[j]>='0'&&p[j]<='9'){++j;++d;}
        if(!d||j>=n)continue;
        unsigned long base=cb&3UL;
        if(p[j]=='M' && !(cb&32UL) && base<3UL){
            set_button(key,kind,(int)base);
        } else if(p[j]=='m') {
            if(base==3UL){
                int released=take_button(key,kind);
                if(released>=0){
                    unsigned long corrected=(cb&~3UL)|(unsigned long)released;
                    char digits[24];int m=snprintf(digits,sizeof(digits),"%lu",corrected);
                    if(m>0&&(size_t)m==end-start){memcpy(p+start,digits,(size_t)m);++fixed;}
                }
            } else if(base<3UL) {
                /* Already xterm-style SGR release; clear remembered press. */
                (void)take_button(key,kind);
            }
        }
        if(p[j]=='m'&&(cb&32UL)){p[j]='M';++fixed;}
        i=j;
    }
    return fixed;
}

WT_API ssize_t write(int fd,const void *buf,size_t count)
{
    if(count&&buf&&g_enabled&&has_intro((const unsigned char*)buf,count)){
        unsigned char *copy=malloc(count);
        if(copy){memcpy(copy,buf,count);if(fix_sgr(copy,count,(uintptr_t)(unsigned)fd+1,1)){
            ssize_t r=(ssize_t)syscall(SYS_write,fd,copy,count);int e=errno;free(copy);errno=e;return r;}free(copy);}
    }
    return (ssize_t)syscall(SYS_write,fd,buf,count);
}

typedef int (*ssh_channel_write_fn)(void *,const void *,uint32_t);
static ssh_channel_write_fn g_real_ssh_channel_write;
WT_API int ssh_channel_write(void *channel,const void *data,uint32_t len)
{
    if(!g_real_ssh_channel_write)g_real_ssh_channel_write=(ssh_channel_write_fn)dlsym(RTLD_NEXT,"ssh_channel_write");
    if(!g_real_ssh_channel_write){errno=ENOSYS;return -1;}
    if(g_enabled&&data&&len&&has_intro((const unsigned char*)data,len)){
        unsigned char *copy=malloc(len);
        if(copy){memcpy(copy,data,len);if(fix_sgr(copy,len,(uintptr_t)channel,2)){
            int r=g_real_ssh_channel_write(channel,copy,len);int e=errno;free(copy);errno=e;return r;}free(copy);}
    }
    return g_real_ssh_channel_write(channel,data,len);
}

WT_API ssize_t writev(int fd,const struct iovec *iov,int iovcnt)
{
    if(iovcnt>0&&iov&&g_enabled){
        size_t total=0;int candidate=0,valid=1;
        for(int i=0;i<iovcnt;i++){
            if(iov[i].iov_len>(size_t)-1-total){valid=0;break;}
            total+=iov[i].iov_len;
            if(has_intro((const unsigned char*)iov[i].iov_base,iov[i].iov_len))candidate=1;
        }
        if(valid&&candidate&&total){
            unsigned char *flat=malloc(total);
            if(flat){size_t at=0;for(int i=0;i<iovcnt;i++){memcpy(flat+at,iov[i].iov_base,iov[i].iov_len);at+=iov[i].iov_len;}
                if(fix_sgr(flat,total,(uintptr_t)(unsigned)fd+1,1)){
                    ssize_t r=(ssize_t)syscall(SYS_write,fd,flat,total);int e=errno;free(flat);errno=e;return r;}free(flat);}
        }
    }
    return (ssize_t)syscall(SYS_writev,fd,iov,iovcnt);
}
