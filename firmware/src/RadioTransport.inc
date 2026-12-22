// Included by NetworkIo.cpp to use its socket owner, TLS verification and worker lock.
using RadioError=radio::Error;
constexpr char RadioCa[]="/sd/MNEMORIX/RADIO/radio_ca.pem";

void radioWorkerStats(const char* at) {
    Serial.printf("MNX_RADIO %s heap=%u min=%u largest=%u stack_free=%u\n",at,
        unsigned(ESP.getFreeHeap()),unsigned(ESP.getMinFreeHeap()),unsigned(ESP.getMaxAllocHeap()),
        unsigned(uxTaskGetStackHighWaterMark(nullptr)));
}

struct RadioResponse {
    Socket sock{socket(AF_INET,SOCK_STREAM,IPPROTO_TCP)};
    std::unique_ptr<Tls> tls;
    radio::Job& job;
    uint8_t input[1024];
    char location[radio::UrlSize]={}, type[72]={};
    unsigned at=0, size=0, status=0, metaint=0, chunk=0;
    int64_t left=-1;
    bool chunked=false, expectCrLf=false;
    RadioError error=RadioError::None;

    explicit RadioResponse(radio::Job& request) : job(request) {}
    bool live(uint32_t end) {
        if (job.cancel.load()) { cancelled=true; error=RadioError::Cancelled; }
        return before(end);
    }

    int get(uint32_t end) {
        if (at<size) return input[at++];
        while (live(end)) {
            const int n=tls ? readSecure() : recv(sock.fd,input,sizeof(input),0);
            if (n>0) { at=1; size=n; return input[0]; }
            if (!n || n==MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return -1;
            const bool ready=tls ? waitTls(n,sock.fd,end)
                : (errno==EAGAIN || errno==EWOULDBLOCK || errno==EINTR) && waitFor(sock.fd,true,end);
            if (!ready) break;
        }
        if (error==RadioError::None) error=RadioError::Timeout;
        return -1;
    }

    int readSecure() { return mbedtls_ssl_read(&tls->session,input,sizeof(input)); }

    bool line(char* out,unsigned limit,uint32_t end,unsigned& budget) {
        unsigned used=0;
        while (budget && live(end)) {
            --budget;
            const int c=get(end);
            if (c<0 || c==0) return false;
            if (c=='\n') { if (used && out[used-1]=='\r') --used; out[used]=0; return true; }
            if (used+1>=limit) return false;
            out[used++]=c;
        }
        return false;
    }

    bool sendRequest(const radio::Url& url,bool stream,uint32_t end) {
        char request[530];
        const int length=snprintf(request,sizeof(request),
            "GET %s HTTP/1.1\r\nHost: %s:%u\r\nUser-Agent: MNEMORIX-Radio/%s\r\n"
            "Accept-Encoding: identity\r\nConnection: close\r\n%s\r\n",
            url.path,url.host,url.port,Version,stream?"Icy-MetaData: 1\r\n":"Accept: application/json\r\n");
        if (length<0 || length>=int(sizeof(request))) return false;
        int offset=0;
        while (offset<length && live(end)) {
            const int n=tls ? mbedtls_ssl_write(&tls->session,
                reinterpret_cast<const unsigned char*>(request+offset),length-offset)
                : send(sock.fd,request+offset,length-offset,0);
            if (n>0) offset+=n;
            else if (!(tls ? waitTls(n,sock.fd,end) :
                n<0 && (errno==EAGAIN || errno==EWOULDBLOCK || errno==EINTR) && waitFor(sock.fd,false,end))) return false;
        }
        return offset==length;
    }

    bool headers(uint32_t end) {
        char buffer[400];
        unsigned budget=8192;
        if (!line(buffer,sizeof(buffer),end,budget)) return false;
        const char* code=!strncmp(buffer,"HTTP/1.1 ",9) || !strncmp(buffer,"HTTP/1.0 ",9) ? buffer+9
            : !strncmp(buffer,"ICY ",4) ? buffer+4 : "";
        if (strlen(code)<3 || code[0]<'1' || code[0]>'5' || code[1]<'0' || code[1]>'9'
            || code[2]<'0' || code[2]>'9' || (code[3] && code[3]!=' ')) return false;
        status=strtoul(code,nullptr,10);
        while (line(buffer,sizeof(buffer),end,budget)) {
            if (!*buffer) return true;
            auto* val=strchr(buffer,':');
            if (!val) return false;
            *val++=0;
            while (*val==' ' || *val=='\t') ++val;
            for (size_t n=strlen(val);n && (val[n-1]==' ' || val[n-1]=='\t');) val[--n]=0;
            if (!strcasecmp(buffer,"Location")) {
                if (strlen(val)>=sizeof(location)) return false;
                strcpy(location,val);
            } else if (!strcasecmp(buffer,"Content-Type")) {
                auto* param=strchr(val,';');
                if (param) *param=0;
                if (strlen(val)>=sizeof(type)) return false;
                strcpy(type,val);
            } else if (!strcasecmp(buffer,"Transfer-Encoding")) {
                if (strcasecmp(val,"chunked") || chunked) return false;
                chunked=true;
            } else if (!strcasecmp(buffer,"Content-Length") || !strcasecmp(buffer,"icy-metaint")) {
                if (*val<'0' || *val>'9') return false;
                char* stop;
                const auto n=strtoul(val,&stop,10);
                if (*stop || n>0x7fffffffu) return false;
                if (!strcasecmp(buffer,"Content-Length")) {
                    if (left>=0 && left!=n) return false;
                    left=n;
                } else metaint=n;
            } else if (!strcasecmp(buffer,"Content-Encoding") && strcasecmp(val,"identity")) return false;
        }
        return false;
    }

    RadioError open(const char* raw,uint32_t end) {
        radio::Url url;
        if (!radio::parseUrl(raw,url) || (!url.tls && !job.allowHttp)) return RadioError::Address;
        if (url.tls && !job.reference) return RadioError::Clock;
        sockaddr_in address{};
        Endpoint endpoint;
        strcpy(endpoint.host,url.host); endpoint.port=url.port;
        if (!resolve(endpoint,address)) return RadioError::Dns;
        // Connect to the checked address, never resolve again after verification.
        if (!radio::publicAddress(ntohl(address.sin_addr.s_addr))) return RadioError::Address;
        if (!live(end) || !connectTcp(sock,address,end)) return RadioError::Tcp;
        if (url.tls) {
            tls.reset(new(std::nothrow) Tls);
            if (!tls) return RadioError::LowMemory;
            if (!tls->connect(sock,endpoint,true,end,job.reference,RadioCa)) return RadioError::Tls;
            radioWorkerStats("tls");
        }
        if (!sendRequest(url,job.kind==radio::JobKind::Stream,end) || !headers(end))
            return error==RadioError::None?RadioError::Http:error;
        job.secure=url.tls;
        return RadioError::None;
    }

    int body(uint32_t end) {
        if (!chunked) {
            if (left==0) return -1;
            if (left>0) --left;
            return get(end);
        }
        if (!chunk) {
            if (expectCrLf && (get(end)!='\r' || get(end)!='\n')) {
                error=RadioError::Http;
                return -1;
            }
            char header[64];
            unsigned budget=sizeof(header);
            if (!line(header,sizeof(header),end,budget) || !radio::chunkSize(header,chunk)) {
                error=RadioError::Http;
                return -1;
            }
            if (!chunk) return -1;
            expectCrLf=true;
        }
        --chunk;
        return get(end);
    }
};

bool hasType(const char* type,const char* expected) { return !strcasecmp(type,expected); }

// Parse one object at a time, retaining only this page and enforcing a page byte budget.
RadioError parseDirectory(RadioResponse& source,uint32_t end) {
    auto& job=source.job;
    char record[2304];
    unsigned used=0, depth=0, bytes=0;
    bool quoted=false, escaped=false, array=false, separator=false;
    for (int c;bytes++<24576 && (c=source.body(end))>=0;) {
        if (depth) {
            if (used<sizeof(record)-1) record[used++]=c;
            else used=sizeof(record);
            if (quoted) {
                if (escaped) escaped=false;
                else if (c=='\\') escaped=true;
                else if (c=='"') quoted=false;
            } else if (c=='"') quoted=true;
            else if (c=='{') { if (++depth>4) return RadioError::Http; }
            else if (c=='}' && !--depth) {
                if (++job.scanned>radio::PageSize) return RadioError::Http;
                if (used<sizeof(record)) {
                    record[used]=0;
                    if (radio::directoryRecord(record,job.results[job.count],job.allowHttp)) ++job.count;
                }
                separator=true;
            }
            continue;
        }
        if (c==' ' || c=='\r' || c=='\n' || c=='\t') continue;
        if (!array && c=='[') array=true;
        else if (array && c==']' && (separator || !job.scanned)) return RadioError::None;
        else if (array && separator && c==',') separator=false;
        else if (array && !separator && c=='{') { used=1; record[0]='{'; depth=1; }
        else return RadioError::Http;
    }
    return RadioError::Http;
}

RadioError readRadioAudio(RadioResponse& source) {
    const auto* type=source.type;
    if (*type && !hasType(type,"audio/mpeg") && !hasType(type,"audio/mp3")
        && !hasType(type,"audio/x-mp3") && !hasType(type,"audio/x-mpeg") && !hasType(type,"application/octet-stream"))
        return RadioError::Format;
    auto& job=source.job;
    radio::Icy icy;
    icy.begin(source.metaint);
    char title[radio::TitleSize]={};
    job.opened=true;
    uint8_t block[256];
    while (!job.cancel.load()) {
        auto& ring=*job.ring;
        if (ring.size()>radio::Ring::Capacity-sizeof(block)) { vTaskDelay(pdMS_TO_TICKS(5)); continue; }
        const uint32_t end=millis()+5000;
        size_t used=0;
        while (used<sizeof(block)) {
            const auto c=source.body(end);
            if (c<0) break;
            block[used++]=c;
        }
        if (!used) return source.error==RadioError::None?RadioError::Timeout:source.error;
        const uint8_t* at=block;
        while (used) {
            const uint8_t* audio=nullptr;
            const size_t count=icy.consume(at,used,audio,title);
            if (count) ring.write(audio,count);
        }
        job.putTitle(title);
    }
    return RadioError::Cancelled;
}

RadioError stream(radio::Job& job) {
    char current[radio::UrlSize], next[radio::UrlSize], previous[radio::UrlSize]={};
    strcpy(current,job.url);
    unsigned lists=0;
    for (int hop=0;hop<=5;++hop) {
        RadioResponse response(job);
        const uint32_t end=millis()+7000;
        const auto error=response.open(current,end);
        if (error!=RadioError::None) return error;
        if (response.status==301 || response.status==302 || response.status==303
            || response.status==307 || response.status==308) {
            if (!radio::redirect(current,response.location,next,job.allowHttp)) return RadioError::Address;
        } else if (response.status==200) {
            radio::Url url;
            radio::parseUrl(current,url);
            const auto len=strcspn(url.path,"?");
            const auto* ext=len>=4 ? url.path+len-4 : "";
            if (len>=5 && !strncasecmp(url.path+len-5,".m3u8",5)) return RadioError::Format;
            const bool list=hasType(response.type,"audio/x-mpegurl") || hasType(response.type,"audio/mpegurl")
                || hasType(response.type,"application/vnd.apple.mpegurl")
                || hasType(response.type,"audio/x-scpls") || hasType(response.type,"application/pls+xml")
                || !strncasecmp(ext,".m3u",4) || !strncasecmp(ext,".pls",4);
            if (!list) return readRadioAudio(response);
            if (++lists>2) return RadioError::Format;
            constexpr unsigned maxPlaylist=3072;
            std::unique_ptr<char[]> body(new(std::nothrow) char[maxPlaylist+1]);
            if (!body) return RadioError::LowMemory;
            unsigned used=0;
            int c;
            while ((c=response.body(end))>=0) {
                if (!c || used>=maxPlaylist) return RadioError::Format;
                body[used++]=c;
            }
            if (response.error!=RadioError::None) return response.error;
            body[used]=0;
            if (!radio::playlist(body.get(),current,next,job.allowHttp)) return RadioError::Format;
        } else return response.status==401 || response.status==403 || response.status==404
            ? RadioError::Format : RadioError::Http;
        if (!strcmp(current,next) || !strcmp(previous,next)) return RadioError::Http;
        strcpy(previous,current);
        strcpy(current,next);
    }
    return RadioError::Http;
}

constexpr char Bootstrap[]="de1.api.radio-browser.info";
constexpr char Fallback[]="nl1.api.radio-browser.info";
constexpr char Discovery[]="all.api.radio-browser.info";

bool mirrorName(const char* name) {
    constexpr char suffix[]=".api.radio-browser.info";
    const auto length=strlen(name);
    if (length<=sizeof(suffix)-1 || length>=48 || strcmp(name+length+1-sizeof(suffix),suffix)) return false;
    for (const char* c=name;c<name+length+1-sizeof(suffix);++c)
        if (!((*c>='a'&&*c<='z') || (*c>='0'&&*c<='9') || *c=='-')) return false;
    return strcmp(name,Discovery)!=0;
}

// lwIP exposes forward DNS but no PTR lookup here. The documented servers
// endpoint supplies the canonical HTTPS names as a bounded discovery fallback.
void discoverMirrors(radio::Job& job,char (&names)[2][48]) {
    const uint32_t end=millis()+3200;
    RadioResponse response(job);
    if (response.open("https://de1.api.radio-browser.info/json/servers",end)!=RadioError::None
        || response.status!=200) return;
    constexpr unsigned maxDiscovery=2047;
    std::unique_ptr<char[]> data(new(std::nothrow) char[maxDiscovery+1]);
    if (!data) return;
    unsigned bytes=0;
    for (int c;(c=response.body(end))>=0;) {
        if (!c || bytes==maxDiscovery) return;
        data[bytes++]=c;
    }
    if (response.error!=RadioError::None) return;
    data[bytes]=0;
    JsonDocument json;
    if (deserializeJson(json,data.get(),DeserializationOption::NestingLimit(3))) return;
    unsigned count=0;
    for (auto server:json.as<JsonArrayConst>()) {
        const auto* name=server["name"]|"";
        if (!mirrorName(name) || (count && !strcmp(names[0],name))) continue;
        strcpy(names[count++],name);
        if (count==2) break;
    }
}

RadioError directory(radio::Job& job) {
    static char discovered[2][48]={};
    static uint32_t discoveryAt=0;
    if (job.kind==radio::JobKind::Directory && (!discoveryAt || millis()-discoveryAt>3600000)) {
        discoverMirrors(job,discovered);
        discoveryAt=millis();
    }
    const char* hosts[]={Discovery,discovered[0],discovered[1],Bootstrap,Fallback};
    RadioError result=RadioError::Dns;
    for (unsigned i=0;i<sizeof(hosts)/sizeof(*hosts);++i) {
        const auto* host=hosts[i];
        if (!*host || (job.kind==radio::JobKind::Click && i<3)) continue;
        bool duplicate=false;
        if (job.kind!=radio::JobKind::Click)
            for (unsigned j=0;j<i;++j) duplicate|=!strcmp(host,hosts[j]);
        if (duplicate) continue;
        if (job.cancel.load()) return RadioError::Cancelled;
        char url[radio::UrlSize];
        if (job.kind==radio::JobKind::Click) {
            if (!radio::uuid(job.query)) return RadioError::Http;
            snprintf(url,sizeof(url),"https://%s/json/url/%s",host,job.query);
        } else if (!radio::searchUrl(host,job.filter,job.query,job.offset,url)) return RadioError::Http;
        RadioResponse response(job);
        const uint32_t end=millis()+(job.kind==radio::JobKind::Click?1800:4500);
        result=response.open(url,end);
        if (job.kind==radio::JobKind::Click)
            return result==RadioError::None && response.status!=200?RadioError::Http:result;
        if (result==RadioError::Clock || result==RadioError::LowMemory) break;
        if (result!=RadioError::None) continue;
        if (response.status!=200) {
            result=RadioError::Http;
            continue;
        }
        job.count=job.scanned=0;
        result=parseDirectory(response,end);
        if (result==RadioError::None) break;
    }
    return result;
}

void radioWorker(void* arg) {
    auto& job=*static_cast<radio::Job*>(arg);
    activeRadio=&job;
    job.error=job.kind==radio::JobKind::Stream?stream(job):directory(job);
    radioWorkerStats("task_done");
    if (job.cancel.load()) job.error=RadioError::Cancelled;
    activeRadio=nullptr;
    running=false;
    job.done=true;
    vTaskDelete(nullptr);
}
