#include "Radio.h"

#include <ArduinoJson.h>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <strings.h>

namespace mnx { namespace radio {
namespace {
bool digit(char c) { return c>='0' && c<='9'; }
bool alnum(char c) {
    return digit(c) || (c>='a'&&c<='z') || (c>='A'&&c<='Z');
}
bool hex(char c) {
    return digit(c) || (c>='a'&&c<='f') || (c>='A'&&c<='F');
}
}

bool parseUrl(const char* text,Url& u) {
    const size_t size=strnlen(text,UrlSize);
    if (!size || size>=UrlSize) return false;
    bool tls=!strncasecmp(text,"https://",8);
    if (!tls && strncasecmp(text,"http://",7)) return false;
    for (const char* c=text;*c;++c)
        if (uint8_t(*c)<=32 || uint8_t(*c)>=127 || *c=='\\' || *c=='#') return false;
    const char* host=text+(tls?8:7);
    const char* end=host+strcspn(host,"/?");
    const char* port=static_cast<const char*>(memchr(host,':',end-host));
    const auto len=(port?port:end)-host;
    if (len<=0 || len>=int(sizeof(u.host)) || !alnum(*host) || !alnum(host[len-1])) return false;
    bool dot=false;
    for (int i=0;i<len;++i) {
        const auto c=host[i];
        if (!alnum(c) && c!='-' && c!='.') return false;
        if (c=='.') {
            if (!i || !alnum(host[i-1]) || !alnum(host[i+1])) return false;
            dot=true;
        }
    }
    if (!dot) return false;
    unsigned number=tls?443:80;
    if (port) {
        number=0;
        for (auto c=port+1;c<end;++c) {
            if (!digit(*c)) return false;
            number=number*10+(*c-'0');
            if (number>65535) return false;
        }
        if (!number) return false;
    }
    memcpy(u.host,host,len);
    u.host[len]=0;
    u.port=number;
    u.tls=tls;
    if (*end!='/') {
        u.path[0]='/';
        strcpy(u.path+1,end);
    } else strcpy(u.path,end);
    return true;
}

bool publicAddress(uint32_t ip) {
    const unsigned a=ip>>24,b=ip>>16&255,c=ip>>8&255;
    return a!=0 && a!=10 && a!=127 && a<224
        && !(a==100 && b>=64 && b<=127) && !(a==169 && b==254)
        && !(a==172 && b>=16 && b<=31) && !(a==192 && (b==0 || b==168 || (b==88 && c==99)))
        && !(a==198 && (b==18 || b==19 || (b==51 && c==100)))
        && !(a==203 && b==0 && c==113);
}

bool chunkSize(const char* line,unsigned& size) {
    if (!hex(*line)) return false;
    char* end;
    const auto value=strtoul(line,&end,16);
    if ((*end && *end!=';') || value>0x100000u) return false;
    size=value;
    return true;
}

bool redirect(const char* from,const char* link,char (&out)[UrlSize],bool allowHttp) {
    Url base, next;
    if (!parseUrl(from,base) || !*link) return false;
    int n;
    if (strstr(link,"://")) n=snprintf(out,sizeof(out),"%s",link);
    else if (!strncmp(link,"//",2)) n=snprintf(out,sizeof(out),"%s:%s",base.tls?"https":"http",link);
    else {
        const char* path=base.path;
        const char* end=strchr(path,'?');
        if (!end) end=path+strlen(path);
        if (*link!='/') {
            if (*link!='?') while (end>path && end[-1]!='/') --end;
        } else end=path;
        n=snprintf(out,sizeof(out),"%s://%s:%u%.*s%s",base.tls?"https":"http",base.host,
            base.port,int(end-path),path,link);
    }
    return n>0 && n<int(sizeof(out)) && parseUrl(out,next) && (next.tls || (allowHttp && !base.tls));
}

bool uuid(const char* id) {
    if (strlen(id)!=36) return false;
    for (int i=0;i<36;++i) if ((i==8||i==13||i==18||i==23) ? id[i]!='-' : !hex(id[i])) return false;
    return true;
}

void label(char* out,size_t capacity,const char* in) {
    if (!capacity) return;
    for (;*in && capacity>1;++in) {
        const uint8_t c=*in;
        if (c<32 || (c&0xc0)==0x80) continue;
        *out++=c<127 ? c : '?';
        --capacity;
    }
    *out=0;
}

bool playlist(char* input,const char* url,char (&out)[UrlSize],bool allowHttp) {
    if (strstr(input,"#EXT-X-")) return false;
    char* state=nullptr;
    for (auto* line=strtok_r(input,"\r\n",&state);line;line=strtok_r(nullptr,"\r\n",&state)) {
        while (*line==' ' || *line=='\t') ++line;
        auto len=strlen(line);
        while (len && (line[len-1]==' ' || line[len-1]=='\t')) line[--len]=0;
        if (!len || *line=='#' || *line=='[') continue;
        if (!strncasecmp(line,"File",4) && digit(line[4])) {
            auto* value=strchr(line,'=');
            if (!value) continue;
            line=value+1;
        } else if (strchr(line,'=') && !strchr(line,'/')) continue;
        if (redirect(url,line,out,allowHttp)) return true;
    }
    return false;
}

bool searchUrl(const char* host,unsigned filter,const char* term,unsigned offset,char (&out)[UrlSize]) {
    const int used=snprintf(out,sizeof(out),
        "https://%s/json/stations/search?codec=MP3&hidebroken=true&order=clickcount&reverse=true&limit=%u&offset=%u",
        host,unsigned(PageSize),offset);
    if (used<0 || used>=int(sizeof(out)) || filter>3) return false;
    if (!filter) return true;
    static const char* keys[]={"&name=","&country=","&tag="};
    const char* field=keys[filter-1];
    size_t pos=used+strlen(field);
    if (pos>=sizeof(out)) return false;
    strcpy(out+used,field);
    for (;*term;++term) {
        const uint8_t c=*term;
        if (pos+3>=sizeof(out)) return false;
        if (alnum(c) || c=='-' || c=='_' || c=='.' || c=='~') out[pos++]=c;
        else {
            constexpr char digits[]="0123456789ABCDEF";
            out[pos++]='%'; out[pos++]=digits[c>>4]; out[pos++]=digits[c&15];
        }
    }
    out[pos]=0;
    return true;
}

bool directoryRecord(const char* json,Station& station,bool allowHttp) {
    JsonDocument doc;
    if (deserializeJson(doc,json,DeserializationOption::NestingLimit(4))) return false;
    if (!(doc["lastcheckok"]|0) || (doc["hls"]|0) || strcasecmp(doc["codec"]|"","MP3")) return false;
    const char* id=doc["stationuuid"]|"";
    if (!uuid(id)) return false;
    const char* url=doc["url_resolved"]|"", *original=doc["url"]|"";
    Url parsed, source;
    const bool httpsOrigin=parseUrl(original,source) && source.tls;
    if (!parseUrl(url,parsed) || (!parsed.tls && (!allowHttp || httpsOrigin))) url=original;
    if (!parseUrl(url,parsed) || (!parsed.tls && !allowHttp)) return false;
    station={};
    strcpy(station.id,id);
    strcpy(station.url,url);
    label(station.name,sizeof(station.name),doc["name"]|"");
    label(station.country,sizeof(station.country),doc["country"]|"");
    if (!*station.country) label(station.country,sizeof(station.country),doc["countrycode"]|"");
    label(station.genre,sizeof(station.genre),doc["tags"]|"");
    station.bitrate=doc["bitrate"].is<uint16_t>() ? doc["bitrate"].as<uint16_t>() : 0;
    return *station.name;
}

size_t Icy::consume(const uint8_t*& at,size_t& remaining,const uint8_t*& audio,char (&title)[TitleSize]) {
    audio=at;
    const auto take=[&](size_t n) { at+=n; remaining-=n; return n; };
    if (!interval) return take(remaining);
    if (audioLeft) {
        const auto n=remaining<audioLeft ? remaining : audioLeft;
        audioLeft-=n;
        return take(n);
    }
    if (!metadataLeft) {
        metadataLeft=unsigned(*at)*16;
        stored=0;
        take(1);
        if (!metadataLeft) audioLeft=interval;
        return 0;
    }
    const auto n=remaining<metadataLeft ? remaining : metadataLeft;
    const size_t space=sizeof(data)-1-stored;
    const auto copy=n<space?n:space;
    memcpy(data+stored,at,copy);
    stored+=copy;
    take(n);
    metadataLeft-=n;
    if (!metadataLeft) {
        audioLeft=interval;
        data[stored]=0;
        const auto* start=strstr(data,"StreamTitle='");
        if (start) {
            start+=13;
            char* end=strstr(data+(start-data),"';");
            if (end) {
                *end=0;
                label(title,sizeof(title),start);
            }
        }
    }
    return 0;
}

void Job::putTitle(const char* next) {
    if (titleLock.test_and_set(std::memory_order_acquire)) return;
    strcpy(title,next);
    titleLock.clear(std::memory_order_release);
}

bool Job::readTitle(char (&out)[TitleSize]) {
    if (titleLock.test_and_set(std::memory_order_acquire)) return false;
    const bool changed=strcmp(out,title)!=0;
    if (changed) strcpy(out,title);
    titleLock.clear(std::memory_order_release);
    return changed;
}

const char* errorName(Error error) {
    static const char* const text[]={"","NETWORK BUSY","LOW MEMORY","CONNECT WI-FI","SET TRUSTED TIME",
        "DNS FAILED","PUBLIC HOST REQUIRED","CONNECT FAILED","CHECK TLS TIME / CA","STREAM UNAVAILABLE",
        "UNSUPPORTED STREAM","STREAM TIMEOUT","STOPPED"};
    return text[unsigned(error)];
}

const Station* Session::items(unsigned& count) const {
    switch (page==Page::Now ? list : page) {
    case Page::Presets: count=store.presetCount; return store.presets;
    case Page::Favorites: count=store.favoriteCount; return store.favorites;
    case Page::Custom: count=store.customCount; return store.custom;
    case Page::Directory: count=directoryCount; return directory;
    default: count=0; return nullptr;
    }
}
} }
