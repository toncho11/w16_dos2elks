/* CP/M FCB semantics over the host files. Reuse W16's case-folded,
 * no-symlink path resolver, without exposing DOS handles to the guest. */
#include "cpm.h"
#include "../files.c"
#include <stdio.h>
#define ACTIVE0 0x43
#define ACTIVE1 0x50
static DIR *search_dir;
static u8 search_pattern[CPM_FCB],search_name[11];
static u32 search_records;
static unsigned search_extent,search_limit;
static int search_readonly;
static u8 upc(u8 c){return c>='a'&&c<='z'?c-32:c;}
static int drive_ok(u8 d){return d<=1;}
static int valid_char(u8 c,int wildcard)
{
    return c>32&&c<127&&!strchr("/\\:;,+[]=<>|\".*",(char)c)&&(wildcard||c!='?');
}
static int fcb_name(const u8 *f,char *name,int wildcard)
{
    unsigned i,j=0;int blank=0;u8 c;
    if(!drive_ok(f[0]))return -1;
    for(i=1;i<12;i++){
        if(i==9){if(!j)return -1;blank=0;if((f[i]&127)!=' ')name[j++]='.';}
        c=f[i]&127;
        if(c==' '){blank=1;continue;}
        if(blank||!valid_char(c,wildcard))return -1;
        name[j++]=(char)upc(c);
    }
    name[j]=0;return j?0:-1;
}
static int disk_name(const char *n,u8 *out)
{
    unsigned i=0,max=8;u8 c;int ext=0;
    memset(out,' ',11);
    while((c=(u8)*n++)){
        if(c=='.'){if(ext||!i)return -1;ext=1;i=8;max=11;continue;}
        if(i==max||!valid_char(c,0))return -1;
        out[i++]=upc(c);
    }
    return i?0:-1;
}
static int match_name(const u8 *f,const u8 *n)
{
    unsigned i;
    for(i=0;i<11;i++)if((f[i+1]&127)!='?'&&upc(f[i+1]&127)!=n[i])return 0;
    return 1;
}
static int regular(const char *name,struct stat *st)
{return !lstat(name,st)&&S_ISREG(st->st_mode)&&st->st_size>=0&&st->st_size<=8388608L;}
static u32 records(const struct stat *st){return ((u32)st->st_size+127)/128;}
/* No native allocation blocks are exposed. These two bytes are opaque
 * activation metadata, preserved when a program copies an opened FCB. */
static int active(const u8 *f){return f[16]==ACTIVE0&&f[17]==ACTIVE1;}
static void activate(u8 *f){memset(f+16,0,16);f[16]=ACTIVE0;f[17]=ACTIVE1;}
static u32 seq_record(const u8 *f)
{return (((u32)(f[14]&0x3f)*32+(f[12]&31))*128)+f[32];}
static void set_seq(u8 *f,u32 rec)
{
    f[12]=(u8)((rec/128)&31);f[14]=(u8)((rec/4096)&63);f[32]=(u8)(rec%128);
}
static void set_count(u8 *f,u32 total)
{
    u32 start=(seq_record(f)/128)*128;
    f[15]=total<=start?0:total-start>=128?128:(u8)(total-start);
}
static void set_file_attr(u8 *f,const struct stat *st)
{
    f[9]&=127;if(!(st->st_mode&0222))f[9]|=128;
}
static int first_matching(const u8 *f,char *path,u8 *n)
{
    DIR *d=opendir(".");struct dirent *e;struct stat st;int rc=-1;
    if(!d)return -1;
    while((e=readdir(d))!=0)if(!disk_name(e->d_name,n)&&match_name(f,n)&&regular(e->d_name,&st)){
        if(strlen(e->d_name)<PATHLEN){strcpy(path,e->d_name);rc=0;break;}
    }
    closedir(d);return rc;
}
static int path_for(u8 *f,char *path,int create,int wildcard)
{
    char name[13];u8 n[11];
    if(fcb_name(f,name,wildcard))return -1;
    if(strchr(name,'?')){
        if(!wildcard||first_matching(f,path,n))return -1;
        memcpy(f+1,n,11);return 0;
    }
    return local_path(name,path,create);
}
void cpm_files_reset(void)
{
    if(search_dir)closedir(search_dir);
    search_dir=0;search_extent=search_limit=0;
}
static int search_next(void)
{
    struct dirent *e;struct stat st;u8 b[128];unsigned ex;u32 r;
    if(!search_dir)return CPM_ERR;
    if(!cpm_range(cpm_dma_seg,cpm_dma_off,128)){cpm_files_reset();return CPM_ERR;}
    while(search_extent>=search_limit){
        do{
            e=readdir(search_dir);if(!e){cpm_files_reset();return CPM_ERR;}
        }while(disk_name(e->d_name,search_name)||!match_name(search_pattern,search_name)||!regular(e->d_name,&st));
        search_records=records(&st);search_readonly=!(st.st_mode&0222);
        search_limit=(unsigned)((search_records+127)/128);if(!search_limit)search_limit=1;
        if(search_pattern[12]=='?')search_extent=0;
        else{
            unsigned wanted=(unsigned)(search_pattern[12]&31)+32u*(search_pattern[14]&63);
            if(wanted>=search_limit){search_extent=search_limit;continue;}
            search_extent=wanted;search_limit=wanted+1;
        }
    }
    ex=search_extent++;memset(b,0xe5,sizeof(b));memset(b,0,32);b[0]=(u8)cpm_user;
    memcpy(b+1,search_name,11);if(search_readonly)b[9]|=128;
    b[12]=(u8)(ex&31);b[14]=(u8)(ex/32);r=(u32)ex*128;
    b[15]=search_records<=r?0:search_records-r>=128?128:(u8)(search_records-r);
    return cpm_write(cpm_dma_seg,cpm_dma_off,b,128)?CPM_ERR:0;
}
static int erase(const u8 *f)
{
    char name[13];DIR *d;struct dirent *e;struct stat st;u8 n[11];int found=0,failed=0;
    if(cpm_ro||fcb_name(f,name,1))return CPM_ERR;
    d=opendir(".");if(!d)return CPM_ERR;
    while((e=readdir(d))!=0)if(!disk_name(e->d_name,n)&&match_name(f,n)&&regular(e->d_name,&st)){
        if(!(st.st_mode&0222)||unlink(e->d_name))failed=1;else found=1;
    }
    closedir(d);return found&&!failed?0:CPM_ERR;
}
static int write_all(int fd,const u8 *b,unsigned n)
{
    int k;while(n){k=write(fd,b,n);if(k<0&&errno==EINTR)continue;if(k<=0)return -1;b+=k;n-=k;}return 0;
}
static int cpm_transfer(u8 fn,u8 *f,const char *path,struct stat *st)
{
    u8 b[128];u32 rec,off,total=records(st);int rand=fn==33||fn==34||fn==40;
    int writing=fn==21||fn==34||fn==40,fd,rc=0,k;unsigned got=0;
    if(!active(f))return rand?3:CPM_ERR;
    if(rand){if(f[35])return 6;rec=cpm_le16(f+33);}
    else {rec=seq_record(f);if(f[32]>127||rec>65535UL)return 1;}
    if(!cpm_range(cpm_dma_seg,cpm_dma_off,128))return CPM_ERR;
    if(!writing&&rec>=total){
        if(rand){set_seq(f,rec);set_count(f,total);return rec/128>=((total+127)/128)?4:1;}
        return 1;
    }
    if(writing&&(cpm_ro||!(st->st_mode&0222)))return CPM_ERR;
    fd=open(path,writing?O_WRONLY:O_RDONLY);if(fd<0)return CPM_ERR;
    off=rec*128;
    /* ELKS filesystems need not support sparse writes: fill gaps explicitly.
     * Function 34 uses the same deterministic zero fill as function 40. */
    if(writing&&off>(u32)st->st_size){
        u32 remain=off-(u32)st->st_size;
        memset(b,0,sizeof(b));
        if(lseek(fd,0,SEEK_END)!=(long)st->st_size)rc=2;
        while(!rc&&remain){unsigned z=remain>128?128:(unsigned)remain;if(write_all(fd,b,z))rc=2;remain-=z;}
    }
    if(!rc&&lseek(fd,(long)off,SEEK_SET)!=(long)off)rc=writing?2:1;
    if(!rc&&writing){
        if(cpm_read(b,cpm_dma_seg,cpm_dma_off,128)||write_all(fd,b,128))rc=2;
        else if(rec>=total)total=rec+1;
    }else if(!rc){
        memset(b,0x1a,sizeof(b));
        while(got<128){
            k=read(fd,b+got,128-got);if(k<0&&errno==EINTR)continue;
            if(k<0){rc=1;break;}if(!k)break;got+=k;
        }
        if(!rc&&(!got||cpm_write(cpm_dma_seg,cpm_dma_off,b,128)))rc=1;
    }
    if(close(fd)&&writing&&!rc)rc=2;
    if(!rc){set_seq(f,rand?rec:rec+1);set_count(f,total);}
    return rc;
}
int cpm_file_call(u8 fn,u16 ds,u16 dx)
{
    u8 f[CPM_FCB];char path[PATHLEN],dst[PATHLEN];struct stat st;
    u16 bytes=(fn>=33&&fn<=36)||fn==40?36:33;int rc=CPM_ERR,fd;u32 n;
    if(fn==18)return search_next();
    memset(f,0,sizeof(f));
    if(cpm_read(f,ds,dx,bytes))return CPM_ERR;
    if(fn==17){
        char dummy[13];cpm_files_reset();
        if(fcb_name(f,dummy,1))return CPM_ERR;
        memcpy(search_pattern,f,sizeof(f));search_dir=opendir(".");
        return search_next();
    }
    if(fn==19)return erase(f);
    if(fn==36){
        n=seq_record(f);cpm_put16(f+33,(u16)n);f[35]=(u8)(n>>16);
        return cpm_write(ds,dx,f,36)?CPM_ERR:0;
    }
    if(path_for(f,path,fn==22,fn==15))return CPM_ERR;
    if(fn==22){
        if(cpm_ro)return CPM_ERR;
        fd=open(path,O_WRONLY|O_CREAT|O_EXCL,0666);if(fd<0)return CPM_ERR;
        if(close(fd))return CPM_ERR;
        f[12]=f[13]=f[14]=f[15]=f[32]=0;activate(f);rc=0;
    }else{
        if(!regular(path,&st))return CPM_ERR;
        n=records(&st);
        switch(fn){
        case 15:
            if((seq_record(f)/128)*128>=n&&((f[12]&31)||(f[14]&63)))break;
            activate(f);set_count(f,n);set_file_attr(f,&st);rc=0;break;
        case 16:
            if(active(f)){memset(f+16,0,16);rc=0;}break;
        case 20:case 21:case 33:case 34:case 40:
            rc=cpm_transfer(fn,f,path,&st);break;
        case 23:
            if(!cpm_ro&&(st.st_mode&0222)&&!path_for(f+16,dst,1,0)){
                struct stat d;
                if(lstat(dst,&d)<0&&errno==ENOENT&&!rename(path,dst))return 0;
            }
            return CPM_ERR;
        case 30:
            if(cpm_ro)return CPM_ERR;
            return chmod(path,(f[9]&128)?(st.st_mode&~0222):(st.st_mode|0200))?CPM_ERR:0;
        case 35:
            cpm_put16(f+33,(u16)n);f[35]=(u8)(n>>16);rc=0;break;
        default:break;
        }
    }
    if(cpm_write(ds,dx,f,bytes))return CPM_ERR;
    return rc;
}
