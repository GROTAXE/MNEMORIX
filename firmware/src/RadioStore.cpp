#include "Radio.h"
#include "Storage.h"
#include "JsonFile.h"

#include <ArduinoJson.h>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

#ifndef MNX_SD_MOUNT
#define MNX_SD_MOUNT "/sd"
#endif
#define RADIO_DIR MNX_SD_MOUNT "/MNEMORIX/RADIO"

namespace mnx { namespace radio {
namespace {
constexpr char Catalog[]=RADIO_DIR "/stations.json", Save[]=RADIO_DIR "/user.json";
constexpr char Pending[]=RADIO_DIR "/user.new", Backup[]=RADIO_DIR "/user.bak";

bool read(const char* path,JsonDocument& json) {
    auto* f=fopen(path,"rb");
    if (!f) return false;
    json.clear();
    JsonFileReader input{f};
    bool ok=!fseek(f,0,SEEK_END) && ftell(f)>0 && ftell(f)<=12288 && !fseek(f,0,SEEK_SET);
    if (ok) {
        ok=!deserializeJson(json,input,DeserializationOption::NestingLimit(5)) && json["schema"]==1;
        int c=fgetc(f);
        while (c==' ' || c=='\n' || c=='\r' || c=='\t') c=fgetc(f);
        ok=ok && c==EOF && !ferror(f);
    }
    fclose(f);
    return ok;
}

bool validId(const char* id) {
    const auto len=strlen(id);
    if (!len || len>=37) return false;
    for (;*id;++id) if ((*id<'a'||*id>'z') && (*id<'0'||*id>'9') && *id!='-') return false;
    return true;
}

uint8_t readStations(JsonArrayConst array,Station* list,bool curated,unsigned limit=SavedSize) {
    uint8_t count=0;
    for (auto item:array) {
        if (count==limit) break;
        if (curated && strcmp(item["eligibility"]|"","eligible")) continue;
        const char* id=item["id"]|"", *url=item["url"]|"";
        Url parsed;
        if (!validId(id) || !parseUrl(url,parsed)) continue;
        bool duplicate=false;
        for (int i=0;i<count;++i) duplicate|=!strcmp(list[i].id,id);
        if (duplicate) continue;
        auto& station=list[count];
        label(station.name,sizeof(station.name),item["name"]|"");
        if (!*station.name) continue;
        strcpy(station.id,id);
        strcpy(station.url,url);
        label(station.country,sizeof(station.country),item["country"]|"");
        label(station.genre,sizeof(station.genre),item["genre"]|"");
        station.bitrate=item["bitrate"].is<uint16_t>()?item["bitrate"].as<uint16_t>():0;
        ++count;
    }
    return count;
}

void writeStations(JsonArray array,const Station* list,unsigned count) {
    for (unsigned i=0;i<count;++i) {
        const auto& s=list[i];
        auto out=array.add<JsonObject>();
        out["id"]=s.id;
        out["name"]=s.name;
        out["url"]=s.url;
        out["country"]=s.country;
        out["genre"]=s.genre;
        out["bitrate"]=s.bitrate;
    }
}
}

void Store::builtins() {
    // These are also in the optional SD catalog. A valid SD list takes precedence.
    presetCount=2;
    strcpy(presets[0].id,"orange-94");
    strcpy(presets[0].name,"ORANGE 94.0");
    strcpy(presets[0].url,"https://securestream.o94.at/live.mp3");
    strcpy(presets[1].id,"radio-paradise");
    strcpy(presets[1].name,"Radio Paradise");
    strcpy(presets[1].url,"https://stream.radioparadise.com/mp3-128");
    presets[1].bitrate=128;
}

bool Store::load() {
    JsonDocument json;
    const bool catalog=read(Catalog,json);
    if (catalog) presetCount=readStations(json["stations"],presets,true);
    if (!presetCount) builtins();
    if (!read(Save,json) && !read(Backup,json) && !read(Pending,json))
        return !exists(Save) && !exists(Backup) && !exists(Pending);
    customCount=readStations(json["custom"],custom,false);
    favoriteCount=readStations(json["favorites"],favorites,false);
    reconnect=json["reconnect"]|true;
    screenOff=json["screen_off"]|false;
    allowHttp=json["allow_http"]|false;
    restore=json["restore"]|true;
    clicks=json["directory_clicks"]|false;
    const char* saved=json["last"]|"";
    if (validId(saved)) strcpy(last,saved);
    readStations(json["last_station"],&lastStation,false,1);
    if (json["next_custom"].is<uint32_t>()) nextCustom=json["next_custom"].as<uint32_t>();
    return true;
}

bool Store::save() const {
    mkdir(RADIO_DIR,0775);
    JsonDocument json;
    json["schema"]=1;
    json["last"]=last;
    json["next_custom"]=nextCustom;
    json["reconnect"]=reconnect;
    json["screen_off"]=screenOff;
    json["allow_http"]=allowHttp;
    json["restore"]=restore;
    json["directory_clicks"]=clicks;
    writeStations(json["custom"].to<JsonArray>(),custom,customCount);
    writeStations(json["favorites"].to<JsonArray>(),favorites,favoriteCount);
    if (*lastStation.id) writeStations(json["last_station"].to<JsonArray>(),&lastStation,1);
    const auto bytes=measureJson(json);
    if (json.overflowed() || bytes>12288) return false;
    auto* f=fopen(Pending,"wb");
    if (!f) return false;
    JsonFileWriter output{f};
    const bool ok=serializeJson(json,output)==bytes && syncFile(f);
    const bool closed=closeChecked(f);
    if (!ok || !closed) return false;
    if (exists(Backup)) {
        JsonDocument check;
        if (!read(Save,check) && read(Backup,check)) {
            if (exists(Save) && unlink(Save)) return false;
            if (rename(Backup,Save)) return false;
        }
    }
    return replaceFile(Save,Pending,Backup);
}
} }
