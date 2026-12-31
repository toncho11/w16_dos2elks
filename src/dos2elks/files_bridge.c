/* Compile the upstream filesystem implementation in this translation unit.
 * Its private path and handle helpers are the only intentional source-level
 * coupling. The parent files.c is not separately linked into dos2elks. 
 */
#include "dos.h"
#include "../files.c"
#include <time.h>
#ifdef W16_HOST
#include <sys/statvfs.h>
/* Convert to 1 KiB blocks, saturating before multiplying. */
static u32 blocks_1k(uint64_t n,uint64_t size)
{
    const u32 limit=65535UL*32;
    if(!size)return 0;
    if(n>(uint64_t)limit*1024/size)return limit;
    return (u32)(n*size/1024);
}
#else
#include <sys/mount.h>
#endif

/* DOS uses 16-bit cluster counts. Present conservative synthetic geometry
 * (512-byte sectors, 1..32 KiB clusters) for the filesystem behind C:. */
int dos_disk_space(u8 drive,u16 *sectors,u16 *available,u16 *bytes,u16 *total)
{
    u32 blocks,free_blocks;u16 spc=2;
    if(drive!=0&&drive!=3)return -1;
#ifdef W16_HOST
    {
        struct statvfs v;
        if(statvfs(".",&v))return -1;
        blocks=blocks_1k(v.f_blocks,v.f_frsize?v.f_frsize:v.f_bsize);
        free_blocks=(v.f_flag&ST_RDONLY)?0:blocks_1k(v.f_bavail,v.f_frsize?v.f_frsize:v.f_bsize);
    }
#else
    {
        struct stat st;struct statfs v;
        /* ELKS reports counts in 1 KiB blocks, even when f_bsize is 512. */
        if(stat(".",&st)||ustatfs(st.st_dev,&v,0)||v.f_blocks<=0)return -1;
        blocks=(u32)v.f_blocks;
        free_blocks=(v.f_flags&MS_RDONLY)||v.f_bavail<0?0:(u32)v.f_bavail;
    }
#endif
    if(!blocks)return -1;
    if(free_blocks>blocks)free_blocks=blocks;
    while(blocks>65535UL&&spc<64){blocks>>=1;free_blocks>>=1;spc<<=1;}
    if(blocks>65535UL)blocks=65535UL;
    if(free_blocks>blocks)free_blocks=blocks;
    *sectors=spc;*bytes=512;*total=(u16)blocks;*available=(u16)free_blocks;
    return 0;
}


/* Stock ELKS has O_TRUNC but no exported ftruncate syscall. Track the
 * normalized launch-root-relative pathname only for DOS file handles.
 * Dup aliases keep their own pathname copy, while the actual underlying
 * descriptors still share their kernel file position. No W16 changes. */
#if !defined(W16_HOST) || defined(DOS2ELKS_TEST_REOPEN_TRUNCATE)
static char dos_open_path[FILES][PATHLEN];

static int same_inode(const struct stat *a,const struct stat *b)
{
    return a->st_dev==b->st_dev && a->st_ino==b->st_ino;
}

/* This is intentionally only the zero-position case. Do not copy/replace
 * an existing file to simulate arbitrary truncation (not atomic, changes
 * inode and breaks shared descriptors). The working tree must not be
 * concurrently mutated, as with the existing ELKS path resolver.
 * Detect stale names, symlinks, changed inode and read-only files before
 * the destructive open. ELKS lacks an atomic path+inode O_TRUNC primitive. */
static u16 truncate_zero(int i,const struct stat *opened)
{
    char rooted[PATHLEN+3],resolved[PATHLEN];
    struct stat current,after;
    int fd,flags=O_WRONLY|O_TRUNC;u16 failure;
    if(!dos_open_path[i][0])return 5;
    strcpy(rooted,"C:\\");strcat(rooted,dos_open_path[i]);
    if(local_path(rooted,resolved,0)||strcmp(resolved,dos_open_path[i]))return 5;
    if(lstat(resolved,&current)||!S_ISREG(current.st_mode)||
       !same_inode(opened,&current)||!(current.st_mode&0222))return 5;
#ifdef O_NOFOLLOW
    flags|=O_NOFOLLOW;
#endif
    /* Do not replace/close the existing descriptor: duplicates and
     * independent open handles see the existing inode's new length. */
    fd=open(resolved,flags,0);
    if(fd<0){
        failure=dos_error();
        /* ELKS open_namei truncates before allocating the new fd. If that
         * allocation failed, the original descriptor may already be zero. */
        if(fstat(files[i].fd,&after)||after.st_size!=0)return failure;
    }else{
        if(fstat(fd,&after)||!same_inode(opened,&after)||after.st_size!=0){
            close(fd);return 5;
        }
        files[i].dirty=1;files[i].used|=4;
        if(close(fd)<0)return dos_error();
    }
    files[i].dirty=1;files[i].used|=4;
    return 0;
}
#endif

u16 dos_file_transfer(u16 handle,u16 seg,u16 off,u16 count,int writing,u16 *done)
{
    int i=file_index(handle);
    if(!count&&writing&&i>=0&&(files[i].used&2)){
        struct stat st;long pos;
        *done=0;
        pos=lseek(files[i].fd,0L,SEEK_CUR);
        if(pos<0||fstat(files[i].fd,&st))return dos_error();
        if(S_ISREG(st.st_mode)&&pos<(long)st.st_size){
#if defined(W16_HOST) && !defined(DOS2ELKS_TEST_REOPEN_TRUNCATE)
            if(ftruncate(files[i].fd,pos))return dos_error();
            files[i].dirty=1;files[i].used|=4;return 0;
#else
            /* The common DOS CRT open-for-write operation first truncates
             * at position zero (e.g. FreeDOS EDIT). Other shrink lengths
             * remain explicitly unsupported on stock ELKS. */
            if(pos!=0)return 5;
            return truncate_zero(i,&st);
#endif
        }
    }
    /* Leave ordinary writes, reads, EOF no-op and zero-fill extension
     * on the existing W16 code path. */
    return files_transfer(handle,seg,off,count,writing,done);
}

u16 dos_file_open(u16 s,u16 o,u16 mode,u16 create,u16 *out)
{
    char name[PATHLEN],path[PATHLEN];int flags,h;
    if(dos_guest_string(name,s,o,sizeof(name)))return 87;
    if(create){
        if(mode&~0x20u)return 5; /* unsupported DOS attributes */
        flags=O_RDWR|O_CREAT|(create==2?O_EXCL:O_TRUNC);
    }else{
        /* DOS bit 7 is the no-inherit flag; EXEC is not implemented. */
        flags=access_mode(mode&0x7f);if(flags<0)return 12;
    }
    if(local_path(name,path,create?1:0))return dos_error();
    h=new_handle(path,flags);if(h<0)return dos_error();
#if !defined(W16_HOST) || defined(DOS2ELKS_TEST_REOPEN_TRUNCATE)
    strcpy(dos_open_path[h-FILE_BASE],path);
#endif
    *out=(u16)h;return 0;
}
u16 dos_file_dir(u16 s,u16 o,int make)
{
    char name[PATHLEN],path[PATHLEN];
    if(dos_guest_string(name,s,o,sizeof(name)))return 87;
    if(make){
        if(local_path(name,path,1)||mkdir(path,0777))return dos_error();
    }else{
        if(files_directory(name,path,0)||!strcmp(path,".")||!strcmp(path,dos_cwd))return 5;
        if(rmdir(path))return dos_error();
    }
    return 0;
}
u16 dos_file_dup(u16 from,u16 to,int force,u16 *out)
{
    int i=file_index(from),j,fd,src;u8 mode;
    if(i<0){if(from>2)return 6;src=from;mode=from?3:9;}
    else {src=files[i].fd;mode=files[i].used;}
    if(force){
        if(to<FILE_BASE||to>=FILE_BASE+FILES)return 6; /* redirection of standard handles deferred */
        j=to-FILE_BASE;
        if(from==to){*out=to;return 0;}
    }else{
        for(j=0;j<FILES&&files[j].used;j++);
        if(j==FILES)return 4;
    }
    fd=dup(src);if(fd<0)return dos_error();
    if(files[j].used)files_close(j+FILE_BASE);
    files[j].fd=fd;files[j].used=mode;files[j].dirty=0;
#if !defined(W16_HOST) || defined(DOS2ELKS_TEST_REOPEN_TRUNCATE)
    if(i>=0)memmove(dos_open_path[j],dos_open_path[i],PATHLEN);
    else dos_open_path[j][0]=0;
#endif
    *out=(u16)(j+FILE_BASE);
    return 0;
}
static void packed_time(time_t t,u16 *date,u16 *timeword)
{
    struct tm *tm=localtime(&t);int year;
    *date=*timeword=0;
    if(!tm)return;
    year=tm->tm_year+1900;if(year<1980)year=1980;if(year>2107)year=2107;
    *date=(u16)(((u16)(year-1980)<<9)|((tm->tm_mon+1)<<5)|tm->tm_mday);
    *timeword=(u16)((tm->tm_hour<<11)|(tm->tm_min<<5)|(tm->tm_sec/2));
}
u16 dos_file_stamp(u16 handle,u16 *date,u16 *timeword)
{
    struct stat st;int i=file_index(handle);
    if(i<0)return 6;
    if(fstat(files[i].fd,&st))return dos_error();
    packed_time(st.st_mtime,date,timeword);return 0;
}

/* FindFirst/FindNext return an ordinary DOS 43-byte DTA, not a Win16 dialog
 * list. Four independent search slots, token stored in DTA private bytes.
 * Only actual 8.3 names are exposed; no guessed long-name aliases. */
#define SEARCHES 4
struct search { DIR *dir;char path[PATHLEN];u8 pattern[11];u16 attr,token; };
static struct search searches[SEARCHES];
static u16 sequence;
static void stop_search(unsigned i)
{
    if(searches[i].dir)closedir(searches[i].dir);
    searches[i].dir=0;
}
void dos_find_close(void){unsigned i;for(i=0;i<SEARCHES;i++)stop_search(i);}
static u8 upper(u8 c){return c>='a'&&c<='z'?c-32:c;}
static int name83(const char *s,u8 out[11],int wildcard)
{
    unsigned i=0,limit=8,ext=0,n=0;u8 c;
    memset(out,' ',11);
    while((c=(u8)*s++)){
        if(c=='.'){
            if(ext||!i)return -1;
            i=8;limit=11;ext=1;continue;
        }
        if(wildcard&&c=='*'){
            while(i<limit)out[i++]='?';
            while(*s&&*s!='.')s++;
            n++;continue;
        }
        if(i==limit||c<=32||c>=127||strchr("\\/:;,+[]=<>|\"",(char)c)||(!wildcard&&c=='?'))return -1;
        out[i++]=upper(c);n++;
    }
    return n?0:-1;
}
static int match83(const u8 *p,const u8 *n)
{
    unsigned i;for(i=0;i<11;i++)if(p[i]!='?'&&p[i]!=n[i])return 0;return 1;
}
static void put16(u8 *p,u16 x){p[0]=(u8)x;p[1]=(u8)(x>>8);}
static void put32(u8 *p,u32 x){put16(p,(u16)x);put16(p+2,(u16)(x>>16));}
u16 dos_find(u16 s,u16 o,u16 attrs,u16 ds,u16 dta,int first)
{
    u8 out[43],shortname[11];unsigned i,j,k;u16 token,date,timeword,attr;
    char pattern[PATHLEN],prefix[PATHLEN],path[2*PATHLEN],*leaf,*p;
    struct search *q;struct dirent *entry;struct stat st;
    if(!dos_guest_range(ds,dta,sizeof(out)))return 87;
    if(first){
        if(dos_guest_string(pattern,s,o,sizeof(pattern)))return 87;
        /* Recycle an earlier search associated with this DTA. */
        fcopy_in(out,ds,dta,4);
        i=out[0];
        if(out[1]==0xda&&i<SEARCHES&&searches[i].token==(u16)(out[2]|(u16)out[3]<<8))stop_search(i);
        for(i=0;i<SEARCHES&&searches[i].dir;i++);
        if(i==SEARCHES)return 4;
        leaf=pattern;for(p=pattern;*p;p++)if(*p=='/'||*p=='\\'||*p==':')leaf=p+1;
        if(leaf==pattern)strcpy(prefix,".");
        else {k=leaf-pattern;memcpy(prefix,pattern,k);prefix[k]=0;}
        q=searches+i;
        if(!strcmp(leaf,"*"))leaf="*.*";
        if(name83(leaf,q->pattern,1))return 2;
        if(files_directory(prefix,q->path,0))return 3;
        q->dir=opendir(q->path);if(!q->dir)return dos_error();
        q->attr=attrs;if(++sequence==0)++sequence;q->token=sequence;
    }else{
        fcopy_in(out,ds,dta,4);i=out[0];token=(u16)(out[2]|(u16)out[3]<<8);
        if(out[1]!=0xda||i>=SEARCHES||!searches[i].dir||searches[i].token!=token)return 18;
        q=searches+i;
    }
    while((entry=readdir(q->dir))!=0){
        if(entry->d_name[0]=='.'||name83(entry->d_name,shortname,0)||!match83(q->pattern,shortname))continue;
        if(strlen(q->path)+strlen(entry->d_name)+2>=sizeof(path))continue;
        strcpy(path,q->path);strcat(path,"/");strcat(path,entry->d_name);
        if(lstat(path,&st)||(!S_ISREG(st.st_mode)&&!S_ISDIR(st.st_mode)))continue;
        attr=S_ISDIR(st.st_mode)?0x10:0x20;if(!(st.st_mode&0222))attr|=1;
        if((attr&0x10)&&!(q->attr&0x10))continue;
        if((q->attr&8)&&!(q->attr&~8u))continue; /* volume label not available */
        memset(out,0,sizeof(out));out[0]=(u8)i;out[1]=0xda;put16(out+2,q->token);
        packed_time(st.st_mtime,&date,&timeword);out[21]=(u8)attr;
        put16(out+22,timeword);put16(out+24,date);put32(out+26,(u32)st.st_size);
        j=0;for(k=0;k<8&&shortname[k]!=' ';k++)out[30+j++]=shortname[k];
        if(shortname[8]!=' '){out[30+j++]='.';for(k=8;k<11&&shortname[k]!=' ';k++)out[30+j++]=shortname[k];}
        fcopy_out(ds,dta,out,sizeof(out));return 0;
    }
    stop_search(i);return first?2:18;
}
