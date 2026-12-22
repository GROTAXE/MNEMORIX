#include "Notes.h"
#include "Storage.h"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef MNX_SD_MOUNT
#define MNX_SD_MOUNT "/sd"
#endif
#define NOTES_DIR MNX_SD_MOUNT "/MNEMORIX/Notes"
#define JOURNAL NOTES_DIR "/.recovery"

namespace mnx { namespace notes {
namespace {
constexpr char Temp[]=JOURNAL "/mnx.tmp", Old[]=JOURNAL "/mnx.bak", Log[]=JOURNAL "/mnx.txn";
constexpr char Invalid[]="INVALID FILE NAME", Duplicate[]="FILE ALREADY EXISTS",
    Failed[]="SAVE FAILED", Busy[]="RECOVERY AVAILABLE", Missing[]="FILE NOT FOUND",
    ReadError[]="READ FAILED", Conflict[]="FILE CHANGED - SAVE AS";
struct Ticket { uint32_t magic,hash,bytes; char name[Name]; uint32_t check; };
struct Path {
    char value[sizeof(NOTES_DIR)+Name+1];
    explicit Path(const char* name) { snprintf(value,sizeof(value),NOTES_DIR "/%s",name); }
};
int info(const char* path,struct stat& st) {
#ifdef MNX_HOST
    return lstat(path,&st);
#else
    return stat(path,&st);
#endif
}
bool directory(const char* path) {
    struct stat st{};
    if (!info(path,st)) return S_ISDIR(st.st_mode);
    return errno==ENOENT && !mkdir(path,0775);
}
bool absent(const char* path) {
    struct stat st{};
    if (info(path,st)) return errno==ENOENT;
    errno=EEXIST;
    return false;
}
uint32_t crc(const void* ptr,size_t len,uint32_t h=0) {
    auto p=static_cast<const uint8_t*>(ptr);
    h=~h;
    while (len--) {
        h^=*p++;
        for (int i=0;i<8;++i) h=(h>>1)^((h&1)?0xedb88320u:0);
    }
    return ~h;
}
bool verify(const char* path,uint32_t sum,int expected=-1) {
    struct stat st{};
    if (info(path,st) || !S_ISREG(st.st_mode) || st.st_size>Limit ||
        (expected>=0 && st.st_size!=expected)) return false;
    auto f=fopen(path,"rb");
    if (!f) return false;
    char buffer[384];
    uint32_t h=0;
    int total=0;
    while (total<st.st_size) {
        size_t n=fread(buffer,1,sizeof(buffer),f);
        if (!n) break;
        h=crc(buffer,n,h);
        total+=int(n);
    }
    bool ok=!ferror(f) && total==st.st_size && h==sum;
    return closeChecked(f) && ok;
}
const char* writeNew(const char* path,const void* bytes,int n) {
    int fd=open(path,O_WRONLY|O_CREAT|O_EXCL,0664);
    if (fd<0) return errno==ENOSPC ? "NOT ENOUGH STORAGE" : Failed;
    bool ok=writeAll(fd,bytes,n) && fsync(fd)==0;
    int err=ok ? 0 : errno;
    if (close(fd) || !ok || !verify(path,crc(bytes,n),n)) {
        unlink(path);
        return err==ENOSPC ? "NOT ENOUGH STORAGE" : Failed;
    }
    return nullptr;
}
bool extension(const char* s) {
    const char* dot=strrchr(s,'.');
    return dot && dot!=s && (!strcasecmp(dot,".txt") || !strcasecmp(dot,".md"));
}
}
bool markdown(const char* name) {
    auto ext=strrchr(name,'.');
    return ext && !strcasecmp(ext,".md");
}
bool validName(const char* name) {
    int n=strlen(name);
    if (!n || n>=Name || name[0]=='.' || name[0]==' ' || !extension(name) ||
        strpbrk(name,"/\\:*?\"<>|") || !validText(name,n)) return false;
    for (int i=0;i<n;++i) if ((unsigned char)name[i]<32 || name[i]==127) return false;
    auto dot=strrchr(name,'.');
    return dot[-1]!=' ' && dot[-1]!='.';
}
const char* available(const char* name) {
    if (!validName(name)) return Invalid;
    return absent(Path(name).value) ? nullptr : Duplicate;
}
const char* prepare() {
    return directory(NOTES_DIR) && directory(JOURNAL) ? nullptr : "SD CARD NOT AVAILABLE";
}
bool pending() { return !absent(Log) || !absent(Temp) || !absent(Old); }
const char* read(Document& d,const char* name) {
    if (!validName(name)) return Invalid;
    Path file(name);
    struct stat st{};
    if (info(file.value,st)) return errno==ENOENT ? Missing : ReadError;
    if (!S_ISREG(st.st_mode)) return ReadError;
    if (st.st_size>Limit) return "FILE TOO LARGE";
    auto f=fopen(file.value,"rb");
    if (!f) return ReadError;
    int n=fread(d.text,1,Limit+1,f);
    bool ok=!ferror(f) && n==st.st_size;
    if (!closeChecked(f) || !ok || n>Limit) return ReadError;
    if (!validText(d.text,n)) return "INVALID UTF-8";
    d.text[n]=0; d.size=n; d.pos=d.top=d.left=0;
    d.original=crc(d.text,n); d.changed=false; d.existing=true;
    return nullptr;
}
const char* generate(char* name,const char* stem,bool md) {
    // At most one bounded search, even on a card full of sequential notes.
    for (int i=stem ? 0 : 1;i<10000;++i) {
        const char* ext=md ? "md" : "txt";
        if (!i) snprintf(name,Name,"%s.%s",stem,ext);
        else snprintf(name,Name,"note_%04d.%s",i,ext);
        if (absent(Path(name).value)) return nullptr;
        if (errno!=0 && errno!=EEXIST && errno!=ENOENT) return ReadError;
    }
    return "USE MANUAL NAME";
}
const char* renameNote(const char* name,const char* to,const Document* d) {
    if (!validName(name) || !validName(to) || markdown(name)!=markdown(to)) return Invalid;
    Path a(name),b(to);
    struct stat st{};
    if (info(a.value,st) || !S_ISREG(st.st_mode)) return Missing;
    if (!absent(b.value)) return Duplicate;
    if (d && !verify(a.value,d->original)) return Conflict;
    return rename(a.value,b.value) ? "RENAME FAILED" : nullptr;
}
const char* removeNote(const char* name) {
    if (!validName(name)) return Invalid;
    Path file(name);
    struct stat st{};
    if (info(file.value,st) || !S_ISREG(st.st_mode)) return Missing;
    return unlink(file.value) ? "DELETE FAILED" : nullptr;
}
const char* save(Document& d,const char* name) {
    if (!validName(name)) return Invalid;
    if (pending()) return Busy;
    Path file(name);
    if (d.existing) {
        if (!verify(file.value,d.original)) return Conflict;
    } else if (!absent(file.value)) return Duplicate;
    Ticket ticket{};
    ticket.magic=0x4d4e5801; ticket.hash=crc(d.text,d.size); ticket.bytes=d.size;
    strcpy(ticket.name,name);
    ticket.check=crc(&ticket,offsetof(Ticket,check));
    if (auto error=writeNew(Log,&ticket,sizeof(ticket))) return error;
    if (auto error=writeNew(Temp,d.text,d.size)) {
        if (absent(Temp)) unlink(Log);
        return error;
    }
    if (d.existing && rename(file.value,Old)) return Failed;
#ifdef MNX_NOTES_FAULT_TEST
    extern bool stopAfterBackup;
    if (stopAfterBackup) return Failed;
#endif
    if (!absent(file.value) || rename(Temp,file.value)) {
        if (d.existing && absent(file.value)) rename(Old,file.value);
        return Failed;
    }
    if (!verify(file.value,ticket.hash,d.size)) return Failed;
    d.original=ticket.hash; d.existing=true; d.changed=false;
    if ((absent(Old) || !unlink(Old))) unlink(Log);
    return nullptr;
}
// Never replace a visible file during recovery. A complete staged draft is
// recovered under a fresh name. The old file gets its original name first.
const char* recovery(bool restore,char* recovered) {
    Ticket t{};
    {
        struct stat st{};
        if (info(Log,st) || !S_ISREG(st.st_mode) || st.st_size!=sizeof(t)) return "CHECK .recovery ON PC";
        auto f=fopen(Log,"rb");
        if (!f) return ReadError;
        bool ok=fread(&t,1,sizeof(t),f)==sizeof(t) && !ferror(f);
        if (!closeChecked(f) || !ok) return ReadError;
    }
    if (t.magic!=0x4d4e5801 || t.check!=crc(&t,offsetof(Ticket,check)) ||
        t.name[Name-1] || !validName(t.name) || t.bytes>Limit) return "CHECK .recovery ON PC";
    Path file(t.name);
    if (!absent(Old)) {
        if (absent(file.value)) {
            if (rename(Old,file.value)) return Failed;
        } else {
            // Even if replacement finished, retain both versions on restore.
            char backup[Name];
            if (auto e=generate(backup,nullptr,markdown(t.name))) return e;
            if (rename(Old,Path(backup).value)) return Failed;
        }
    }
    *recovered=0;
    if (!absent(Temp)) {
        if (restore) {
            if (!verify(Temp,t.hash,t.bytes)) return "INCOMPLETE DRAFT";
            if (absent(file.value)) strcpy(recovered,t.name);
            else if (auto e=generate(recovered,nullptr,markdown(t.name))) return e;
            if (rename(Temp,Path(recovered).value)) return Failed;
        } else if (unlink(Temp)) return Failed;
    } else if (restore && !absent(file.value)) strcpy(recovered,t.name);
    return unlink(Log) ? Failed : nullptr;
}
} }

namespace mnx { namespace notes {
static bool matches(const char* name,const char* query) {
    auto lower=[](char c){ return c>='A' && c<='Z' ? c+32 : int(c); };
    if (!*query) return true;
    for (;*name;++name) {
        int i=0;
        while (query[i] && lower(name[i])==lower(query[i])) ++i;
        if (!query[i]) return true;
    }
    return false;
}
static int compare(const Entry& a,const Entry& b,const Prefs& p) {
    int result=0;
    if (p[Sort]==1 && a.modified!=b.modified) result=a.modified<b.modified ? -1 : 1;
    else if (p[Sort]==2 && a.bytes!=b.bytes) result=a.bytes<b.bytes ? -1 : 1;
    else {
        result=strcasecmp(a.name,b.name);
        if (!result) result=strcmp(a.name,b.name);
    }
    return p[Desc] ? -result : result;
}
void Browser::close() {
    if (dir) closedir(dir);
    dir=nullptr;
}
const char* Browser::scan(int step,bool boundary) {
    close();
    direction=step; edge=boundary && count;
    if (edge) pivot=items[index];
    count=total=base=index=0;
    skipped=false;
    dir=opendir(NOTES_DIR);
    return dir ? nullptr : "SD CARD NOT AVAILABLE";
}
// Seek by the edge entry, keeping just the nearest page on either side.
const char* Browser::tick(const Prefs& p) {
    for (int batch=0;dir && batch<8;++batch) {
        errno=0;
        auto file=readdir(dir);
        if (!file) {
            bool error=errno!=0;
            close();
            if (error) return ReadError;
            if (edge && !count && total) return scan(direction,false);
            if (direction<0) {
                for (int i=0;i<count/2;++i) std::swap(items[i],items[count-i-1]);
                base=total-base-count; index=count ? count-1 : 0;
            }
            return nullptr;
        }
        const char* name=file->d_name;
        if (*name=='.' || !extension(name) || !matches(name,filter)) continue;
        if (!validName(name)) { skipped=true; continue; }
        Entry item;
        struct stat st{};
        if (info(Path(name).value,st)) { close(); return ReadError; }
        if (!S_ISREG(st.st_mode)) continue;
        strcpy(item.name,name); item.bytes=st.st_size;
        item.modified=st.st_mtime>=946684800 ? st.st_mtime : 0;
        ++total;
        if (edge && direction*compare(item,pivot,p)<=0) { ++base; continue; }
        int i=count;
        while (i && direction*compare(item,items[i-1],p)<0) {
            if (i<Page) items[i]=items[i-1];
            --i;
        }
        if (i<Page) items[i]=item;
        if (count<Page) ++count;
    }
    return nullptr;
}
} }
