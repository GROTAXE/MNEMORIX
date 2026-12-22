#include "Ui.h"
#include <algorithm>
#include <cstdio>

namespace mnx {

void Ui::radioView(const radio::Session& r,bool wifi,uint8_t volume,unsigned bitrate,bool secure) {
    auto& frame = *target;
    using radio::Page;
    using radio::State;
    constexpr uint16_t amber=0xfde8, cyan=0x0739, green=0x67f1, soft=0x8cdb, light=0xe77f;
    static const char* const home[]={"Stations","Favorites","Radio Browser","My Stations","Radio Settings","Now Playing","Network"};
    static const char* const browser[]={"Popular","Search by name","By country","By genre"};
    static const char* const settings[]={"Reconnect","Screen-off playback","Allow plain HTTP","Restore last station","Directory click report"};
    static const char* const actions[]={"Play / Test","Edit station","Delete station"};
    static const char* const deleteRows[]={"Cancel","Delete station"};
    static const char* const state[]={"STOPPED","CONNECTING","BUFFERING","LIVE","RECONNECTING","ERROR"};
    static const char* const fields[]={"SEARCH RADIO BROWSER","STATION NAME","STREAM URL","COUNTRY (OPTIONAL)","GENRE (OPTIONAL)"};
    clear();
    top("MMX RADIO");
    const auto put=[&](const char* value,int x,int y,uint16_t color) {
        char label[39];
        radio::label(label,sizeof(label),value);
        text(label,x,y,color);
    };

    if (r.page==Page::Now) {
        right(wifi?state[unsigned(r.state)]:"WI-FI DISCONNECTED",232,28,
            r.state==State::Playing?green:amber);
        put(*r.active.name?r.active.name:"Select a station",6,45,light);
        char info[48];
        snprintf(info,sizeof(info),"%.20s%s%.15s",r.active.genre,*r.active.genre&&*r.active.country?" / ":"",r.active.country);
        put(*info?info:"Genre / country unavailable",6,59,soft);
        put(*r.title?r.title:"No broadcast title",6,74,cyan);
        if (bitrate) snprintf(info,sizeof(info),"MP3 %u kbps / %s",bitrate,secure?"HTTPS":"PLAIN HTTP");
        else if (r.tuned) snprintf(info,sizeof(info),"%s",secure?"HTTPS":"PLAIN HTTP");
        else *info=0;
        put(info,6,89,soft);
        snprintf(info,sizeof(info),r.muted?"MUTED":"VOL %u%%",unsigned(volume)*100/255);
        right(info,232,89,amber);
        put(r.message?r.message:"Arrows Tune / - + Vol / M Mute",6,105,soft);
        footer(r.tuned?"ENTER Stop":"ENTER Play","F Fav / DEL List");
        present();
        return;
    }
    if (r.page==Page::Text) {
        text(fields[r.field],6,28,amber);
        char chars[39];
        const unsigned start=r.cursor>35?r.cursor-35:0;
        radio::label(chars,sizeof(chars),r.input+start);
        text(chars,6,55,light);
        frame.drawFastHLine(6+(r.cursor-start)*6,64,5,amber);
        put(r.message?r.message:"Fn + , / moves cursor",6,85,soft);
        footer("ENTER Next","Hold DEL Cancel");
        present();
        return;
    }
    const char* heading="MMX RADIO";
    const char* hint="ENTER Select";
    const char* const* names=nullptr;
    unsigned count=0;
    const auto* entries=r.items(count);
    switch (r.page) {
    case Page::Home: names=home; count=7; heading=wifi?"WI-FI CONNECTED":"WI-FI DISCONNECTED"; break;
    case Page::Browser: names=browser; count=4; heading="RADIO BROWSER"; break;
    case Page::Settings: names=settings; count=5; heading="RADIO SETTINGS"; break;
    case Page::CustomAction: names=actions; count=3; heading="MY STATION"; break;
    case Page::Delete: names=deleteRows; count=2; heading="DELETE MY STATION?"; break;
    case Page::Presets: heading="STATIONS"; hint="ENTER Play / F Fav"; break;
    case Page::Favorites: heading="FAVORITES"; hint="ENTER Play / F Remove"; break;
    case Page::Custom: heading="MY STATIONS"; hint="A Add / ENTER Open"; break;
    case Page::Directory: heading="RADIO BROWSER"; hint="< > Page / F Fav"; break;
    default: break;
    }
    text(heading,6,27,amber);
    if (r.page==Page::Directory) {
        char page[12];
        snprintf(page,sizeof(page),"PAGE %u",r.offset/unsigned(radio::PageSize)+1);
        right(page,233,27,soft);
    }
    const int first=std::max(0,std::min(r.row-2,int(count)-5));
    bool opt[]={r.store.reconnect,r.store.screenOff,r.store.allowHttp,r.store.restore,r.store.clicks};
    for (int i=first;i<std::min(first+5,int(count));++i) {
        const int y=40+(i-first)*13;
        if (i==r.row) frame.fillRect(4,y,232,12,0x2149);
        put(entries?entries[i].name:names[i],7,y+2,i==r.row?cyan:light);
        if (r.page==Page::Settings) right(opt[i]?"ON":"OFF",232,y+2,cyan);
    }
    const char* empty=r.page==Page::Presets?"No stations available":r.page==Page::Custom?"Press A to add a URL"
        :r.page==Page::Favorites?"Press F on a station":"";
    if (!count) put(r.message?r.message:empty,7,56,soft);
    else if (r.message) put(r.message,7,107,soft);
    else if (r.tuned && entries) put("TAB Now Playing",7,107,green);
    else if (r.page==Page::Home && *r.active.name) put(r.active.name,7,107,soft);
    footer(hint,"DEL Back");
    present();
}
}
