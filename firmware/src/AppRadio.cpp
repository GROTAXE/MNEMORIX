#include "UsbAudio.h"
#include "App.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <new>

namespace mnx {
using radio::Error;
using radio::JobKind;
using radio::Page;
using radio::State;
using radio::Station;
namespace {
void measure(const char* at) {
#ifndef MNX_HOST
    Serial.printf("MNX_RADIO %s heap=%u min=%u largest=%u stack_free=%u\n",at,
        unsigned(ESP.getFreeHeap()),unsigned(ESP.getMinFreeHeap()),unsigned(ESP.getMaxAllocHeap()),
        unsigned(uxTaskGetStackHighWaterMark(nullptr)));
#else
    (void)at;
#endif
}
int cycle(int row,int step,unsigned count) {
    return count ? (row+step+int(count))%int(count) : 0;
}
int stationIndex(const Station* list,unsigned count,const char* id) {
    for (unsigned i=0;i<count;++i) if (!strcmp(list[i].id,id)) return i;
    return -1;
}
void removeStation(Station* list,uint8_t& count,unsigned index) {
    for (unsigned i=index+1;i<count;++i) list[i-1]=list[i];
    list[--count]={};
}
}

bool App::radioActive() const { return radioApp && (radioApp->tuned || radioApp->searching); }
bool App::radioTyping() const { return screen==Screen::Radio && radioApp && radioApp->page==Page::Text; }

bool App::radioLink() const {
    return netSettings.policy!=NetworkPolicy::Offline && netOn && netRequest==netStatus.requestId
        && networkAvailability(netSettings,netStatus).dhcp && !mmxActive() && !mmxRequested && !mmxStopping
        && !usb.active && !session && !recovering && !battery.status().critical;
}

void App::radioTransition(bool entering) {
    radioEntering = entering;
    radioTransitionAt = millis();
    show(Screen::RadioTransition);
}

void App::openRadio() {
    if (usb.active || recovering || mmxActive() || mmxRequested || session) {
        notice("RADIO BUSY","Close USB, MMX or recording",Screen::Home);
        return;
    }
    ui.radioDisplay(true);
    if (!radioApp) {
        radioApp.reset(new(std::nothrow) radio::Session);
        if (!radioApp) { ui.radioDisplay(false); notice("RADIO","No memory for station list",Screen::Home); return; }
        auto& r=*radioApp;
        r.disk=storage.ready();
        r.store.builtins();
        if (r.disk && !r.store.load()) r.message="RADIO SETTINGS RECOVERY";
        if (!r.disk) r.message="SD UNAVAILABLE";
        bool restored=false;
        if (r.store.restore && *r.store.last) {
            for (Page list:{Page::Presets,Page::Favorites,Page::Custom}) {
                r.page=list;
                unsigned count;
                const auto* items=r.items(count);
                const auto last=stationIndex(items,count,r.store.last);
                if (last<0) continue;
                r.row=last;
                r.active=items[last];
                restored=true;
                break;
            }
        }
        if (!restored && r.store.restore && *r.store.lastStation.id)
            r.active=r.store.lastStation;
        if (!restored) r.page=Page::Home;
        measure("list");
    }
    show(Screen::Radio);
}

bool App::saveRadio() {
    auto& r=*radioApp;
    if (storage.ready() && !usb.active && !recovering && !session && !mmxActive()) {
        PowerManager::Lease lease(power,PowerOwner::Storage);
        if (r.store.save()) { r.selectionDirty=false; return true; }
    }
    r.message="SD SAVE FAILED";
    return false;
}

void App::stopRadio() {
    if (!radioApp) return;
    auto& r=*radioApp;
    if (radioJob) radioJob->cancel=true;
    if (radioPlayer) { player.close(); radioPlayer=false; }
    r.tuned=r.searching=r.click=false;
    r.state=State::Stopped;
    r.due=0;
    *r.title=0;
    usbAudio::mute(false);
    if (r.muted) M5Cardputer.Speaker.setVolume(settings.volume);
    r.muted=false;
    dirty=true;
}

void App::tuneRadio(const Station& station) {
    const auto copy=station;
    const auto list=radioApp->page;
    const auto row=radioApp->row;
    const bool muted=radioApp->muted;
    stopRadio();
    auto& r=*radioApp;
    radio::Url source;
    r.active=copy;
    if (list!=Page::Now) { r.list=list; r.listRow=row; }
    r.page=Page::Now;
    r.attempt=0;
    r.message=nullptr;
    r.muted=muted;
    const bool valid=radio::parseUrl(copy.url,source);
    r.secure=source.tls;
    if (!valid || (!source.tls && !r.store.allowHttp))
        r.message="HTTP DISABLED OR BAD URL";
    else if (!radioLink()) r.message="CONNECT WI-FI IN NETWORK";
    else if (source.tls && !settings.tlsTime()) r.message="SET TRUSTED TIME FOR TLS";
    
    if (r.message) { r.state=State::Failed; return; }
    sound.cancel();
    r.tuned=true;
    r.state=State::Connecting;
    r.due=millis();
    // The optional click is a best-effort report for a user's explicit selection.
    r.click=r.store.clicks && radio::uuid(copy.id);
    if (r.store.restore && (strcmp(r.store.last,copy.id) || strcmp(r.store.lastStation.url,copy.url))) {
        strcpy(r.store.last,copy.id);
        r.store.lastStation=copy;
        r.selectionDirty=true;
        r.selectionAt=millis();
    }
}

void App::findRadio() {
    stopRadio();
    auto& r=*radioApp;
    r.page=Page::Directory;
    r.row=0;
    r.directoryCount=r.scanned=0;
    if (!radioLink()) { r.message="CONNECT WI-FI IN NETWORK"; return; }
    if (!settings.tlsTime()) { r.message="SET TRUSTED TIME FOR TLS"; return; }
    r.message="LOADING DIRECTORY";
    r.searching=true;
}

void App::tickRadio(uint32_t now) {
    if (!radioApp) return;
    auto& r=*radioApp;
    const auto update=[&](State state,const char* text) {
        if (r.state!=state || r.message!=text) dirty=true;
        r.state=state;
        r.message=text;
    };
    const auto failed=[&](Error error,const char* text) {
        if (radioPlayer) { player.close(); radioPlayer=false; }
        *r.title=0;
        if (radioJob) radioJob->cancel=true;
        const bool retry=r.store.reconnect && r.attempt<3 && (error==Error::Wifi || error==Error::Tcp
            || error==Error::Timeout || error==Error::Dns || error==Error::Http);
        r.tuned=retry;
        if (retry) {
            r.due=now+(2000u<<r.attempt++)+(now&511);
            update(State::Retry,text);
        } else update(State::Failed,text);
    };

    if (radioJob && radioJob->done.load()) {
        const auto kind=radioJob->kind;
        const auto result=radioJob->error;
        const bool ignored=radioJob->cancel.load();
        if (kind==JobKind::Directory && !ignored && r.searching) {
            if (result==Error::None) {
                r.directoryCount=radioJob->count;
                r.scanned=radioJob->scanned;
                r.message=r.directoryCount?nullptr:"NO MP3 RESULTS";
                measure("directory");
            } else r.message=radio::errorName(result);
            r.searching=false;
            dirty=true;
        }
        if (kind==JobKind::Stream) {
            if (!ignored && r.tuned) failed(result,radio::errorName(result));
            if (radioPlayer) { player.close(); radioPlayer=false; }
            radioRing.reset();
        }
        radioJob.reset();
        measure("released");
    }

    if (screen!=Screen::Radio) {
        if (!radioJob && !radioFromNetwork && screen!=Screen::Error && (!session || captureReturn!=Screen::Radio))
        {
            radioApp.reset();
            ui.radioDisplay(false);
            dirty=true;
            measure("unloaded");
        }
        return;
    }

    if (r.volumeDirty && now-r.volumeAt>=1500 && !session) {
        if (storage.ready()) persist();
        r.volumeDirty=false;
    }
    if (r.selectionDirty && now-r.selectionAt>=1500 && storage.ready()
        && (!radioPlayer || player.buffers()==2)) {
        r.selectionDirty=false;
        if (!saveRadio()) dirty=true;
    }
    if (!radioActive()) return;
    if (usb.active || recovering || mmxActive() || session || battery.status().critical
        || netSettings.policy==NetworkPolicy::Offline || !netOn) {
        stopRadio();
        update(State::Stopped,"RADIO STOPPED");
        return;
    }
    if (!radioLink()) {
        if (r.searching) {
            stopRadio();
            update(State::Stopped,"WI-FI DISCONNECTED");
        } else if (r.state!=State::Retry || int32_t(now-r.due)>=0) failed(Error::Wifi,"WI-FI DISCONNECTED");
        return;
    }

    if (radioJob) {
        if (radioJob->cancel.load() || radioJob->kind!=JobKind::Stream) return;
        if (radioJob->readTitle(r.title)) dirty=true;
        if (!radioJob->opened.load()) return;
        if (!radioPlayer) {
            update(State::Buffering,nullptr);
            if (radioRing->size()<6144) return;
            usbAudio::mute(r.muted);
            if (!player.openRadio(*radioRing)) { failed(Error::LowMemory,player.error); return; }
            radioPlayer=true;
            M5Cardputer.Speaker.setVolume(r.muted?0:settings.volume);
            r.progress=now;
            measure("decoder");
        } else player.tick();
        if (player.state()==PlayState::Error) { failed(Error::Format,player.error); return; }
        if (player.buffers()) {
            r.progress=now;
            update(State::Playing,nullptr);
        } else if (now-r.progress>=5000) failed(Error::Timeout,"BUFFER TIMEOUT");
        else update(State::Buffering,nullptr);
        return;
    }

    if (r.tuned && int32_t(now-r.due)<0) return;
    if (netJobActive) {
        update(r.state,"WAITING FOR NETWORK TASK");
        return;
    }
    const auto kind=r.searching?JobKind::Directory:r.click?JobKind::Click:JobKind::Stream;
    radio::Url source;
    radio::parseUrl(r.active.url,source);
    // A click is optional. Its prerequisites must not block an HTTP stream.
    if (kind==JobKind::Click && (!settings.tlsTime() || ESP.getFreeHeap()<62000)) {
        r.click=false;
        return;
    }
    const bool needsTls=kind!=JobKind::Stream || source.tls;
    if (needsTls && !settings.tlsTime()) {
        r.searching=false;
        failed(Error::Clock,"SET TRUSTED TIME FOR TLS");
        return;
    }
    const unsigned reserve=needsTls?62000:45000;
    if (ESP.getFreeHeap()<reserve || ESP.getMaxAllocHeap()<16384) {
        r.searching=false;
        failed(Error::LowMemory,"LOW MEMORY FOR RADIO");
        return;
    }
    radioJob.reset(new(std::nothrow) radio::Job);
    if (radioJob && kind==JobKind::Stream) radioRing.reset(new(std::nothrow) radio::Ring);
    if (!radioJob || (kind==JobKind::Stream && !radioRing)) {
        radioJob.reset();
        r.searching=false;
        failed(Error::LowMemory,"LOW MEMORY FOR RADIO");
        return;
    }
    auto& job=*radioJob;
    job.kind=kind;
    job.reference=settings.tlsTime();
    job.allowHttp=r.store.allowHttp;
    if (kind==JobKind::Stream) {
        strcpy(job.url,r.active.url);
        job.secure=source.tls;
        job.ring=radioRing.get();
    } else if (kind==JobKind::Directory) {
        job.results=r.directory;
        job.offset=r.offset;
        job.filter=r.filter;
        strcpy(job.query,r.query);
    } else strcpy(job.query,r.active.id);
    if (!radio::start(job)) {
        radioJob.reset();
        radioRing.reset();
        if (kind==JobKind::Click) { r.click=false; return; }
        r.searching=false;
        failed(Error::Busy,"NETWORK TASK UNAVAILABLE");
        return;
    }
    if (kind==JobKind::Click) r.click=false;
    if (kind==JobKind::Stream) update(State::Connecting,nullptr);
    measure("request");
}

void App::handleRadio(Key k) {
    auto& r=*radioApp;
    const char c=tolower(static_cast<unsigned char>(k.text));
    const auto changePage=[&](Page page) { r.page=page; r.row=0; r.message=nullptr; };
    const auto beginField=[&](unsigned field,const char* text,Page back) {
        r.page=Page::Text;
        r.field=field;
        r.textBack=back;
        strcpy(r.input,text);
        r.cursor=strlen(text);
        r.message=nullptr;
    };
    const auto favorite=[&](const Station& station) {
        auto& store=r.store;
        const auto found=stationIndex(store.favorites,store.favoriteCount,station.id);
        if (found>=0) removeStation(store.favorites,store.favoriteCount,found);
        else if (store.favoriteCount<radio::SavedSize) store.favorites[store.favoriteCount++]=station;
        else { r.message="FAVORITES FULL"; return; }
        if (!storage.ready() || saveRadio()) r.message=found<0?"FAVORITE ADDED":"FAVORITE REMOVED";
    };
    if (r.page==Page::Text) {
        const auto fn=k.physical.down(FnKey);
        size_t length=strlen(r.input);
        if (k.back) { changePage(r.textBack); return; }
        if (fn && c==',' && r.cursor) --r.cursor;
        else if (fn && c=='/' && r.cursor<length) ++r.cursor;
        else if (k.erase && r.cursor) {
            memmove(r.input+r.cursor-1,r.input+r.cursor,length-r.cursor+1);
            --r.cursor;
        } else if (!fn && k.text>=32 && k.text<127) {
            const size_t max=r.field==0?32:r.field==1?sizeof(r.draft.name)-1:r.field==2?radio::UrlSize-1:
                r.field==3?sizeof(r.draft.country)-1:sizeof(r.draft.genre)-1;
            if (length<max) {
                memmove(r.input+r.cursor+1,r.input+r.cursor,length-r.cursor+1);
                r.input[r.cursor++]=k.text;
            }
        }
        if (!k.enter) return;
        if (r.field==0) {
            strcpy(r.query,r.input);
            r.offset=0;
            findRadio();
        } else if (r.field==1) {
            if (!*r.input) { r.message="NAME REQUIRED"; return; }
            strcpy(r.draft.name,r.input);
            beginField(2,r.draft.url,r.textBack);
        } else if (r.field==2) {
            radio::Url url;
            if (!radio::parseUrl(r.input,url)) { r.message="INVALID HTTP(S) URL"; return; }
            strcpy(r.draft.url,r.input);
            beginField(3,r.draft.country,r.textBack);
        } else if (r.field==3) {
            strcpy(r.draft.country,r.input);
            beginField(4,r.draft.genre,r.textBack);
        } else {
            auto& store=r.store;
            strcpy(r.draft.genre,r.input);
            int i=stationIndex(store.custom,store.customCount,r.draft.id);
            if (i<0) {
                if (store.customCount==radio::SavedSize) { r.message="MY STATIONS FULL"; return; }
                do {
                    snprintf(r.draft.id,sizeof(r.draft.id),"user-%lu",(unsigned long)store.nextCustom++);
                } while (stationIndex(store.custom,store.customCount,r.draft.id)>=0);
                i=store.customCount++;
            }
            store.custom[i]=r.draft;
            const auto fav=stationIndex(store.favorites,store.favoriteCount,r.draft.id);
            if (fav>=0) store.favorites[fav]=r.draft;
            if (!strcmp(store.last,r.draft.id)) store.lastStation=r.draft;
            changePage(Page::Custom);
            r.row=i;
            if (storage.ready()) saveRadio();
        }
        return;
    }
    if (r.page==Page::Home) {
        if (k.back) { radioTransition(false); return; }
        if (k.y) r.row=cycle(r.row,k.y,7);
        if (k.enter) {
            static const Page pages[]={Page::Presets,Page::Favorites,Page::Browser,Page::Custom,Page::Settings,Page::Now};
            if (r.row==6) { radioFromNetwork=true; openNetwork(NetPage::Home); }
            else changePage(pages[r.row]);
        }
        return;
    }
    if (r.page==Page::Now) {
        if (k.back) { changePage(r.list); r.row=r.listRow; return; }
        if ((k.enter || k.space) && *r.active.url) {
            if (r.tuned) stopRadio(); else tuneRadio(r.active);
        } else if (k.x || k.y) {
            unsigned count;
            const auto* list=r.items(count);
            if (!count) return;
            r.listRow=cycle(r.listRow,k.x?k.x:k.y,count);
            tuneRadio(list[r.listRow]);
        } else if (c=='f' && *r.active.id) favorite(r.active);
        else if (c=='m') {
            r.muted=!r.muted;
            usbAudio::mute(r.muted);
            if (radioPlayer) M5Cardputer.Speaker.setVolume(r.muted?0:settings.volume);
        } else if (c=='-' || c=='+' || c=='=') {
            if (usbAudio::selected()) { usbAudio::adjust(c=='-'?-1:1); return; }
            settings.volume=constrain(settings.volume+(c=='-'?-16:16),0,255);
            if (radioPlayer && !r.muted) M5Cardputer.Speaker.setVolume(settings.volume);
            r.volumeDirty=true;
            r.volumeAt=millis();
        }
        return;
    }
    if (r.page==Page::Browser) {
        if (k.back) changePage(Page::Home);
        else if (k.y) r.row=cycle(r.row,k.y,4);
        else if (k.enter) {
            r.filter=r.row;
            r.offset=0;
            *r.query=0;
            if (!r.filter) findRadio(); else beginField(0,"",Page::Browser);
        }
        return;
    }
    if (r.page==Page::Settings) {
        if (k.back) changePage(Page::Home);
        else if (k.y) r.row=cycle(r.row,k.y,5);
        else if (k.enter || k.x) {
            bool* option[]={&r.store.reconnect,&r.store.screenOff,&r.store.allowHttp,&r.store.restore,&r.store.clicks};
            *option[r.row]=!*option[r.row];
            if (r.row==2 && !r.store.allowHttp && r.tuned && (!radioJob || !radioJob->secure.load())) stopRadio();
            r.message=nullptr;
            if (storage.ready()) saveRadio();
        }
        return;
    }
    if (r.page==Page::CustomAction || r.page==Page::Delete) {
        auto& store=r.store;
        auto& station=store.custom[r.customRow];
        if (k.back) { changePage(Page::Custom); r.row=r.customRow; return; }
        if (k.y) r.row=cycle(r.row,k.y,r.page==Page::Delete?2:3);
        if (!k.enter) return;
        if (r.page==Page::Delete) {
            if (r.row) {
                const auto favoriteRow=stationIndex(store.favorites,store.favoriteCount,station.id);
                if (favoriteRow>=0) removeStation(store.favorites,store.favoriteCount,favoriteRow);
                if (!strcmp(r.active.id,station.id)) { stopRadio(); r.active={}; }
                if (!strcmp(store.last,station.id)) { *store.last=0; store.lastStation={}; }
                removeStation(store.custom,store.customCount,r.customRow);
                changePage(Page::Custom);
                if (storage.ready()) saveRadio();
            } else changePage(Page::Custom);
        } else if (!r.row) {
            r.page=Page::Custom; r.row=r.customRow;
            tuneRadio(station);
        } else if (r.row==1) {
            r.draft=station;
            beginField(1,r.draft.name,Page::Custom);
        } else changePage(Page::Delete);
        return;
    }

    unsigned count;
    const auto* list=r.items(count);
    if (k.back) {
        if (r.page==Page::Directory) {
            if (r.searching) stopRadio();
            changePage(Page::Browser);
        } else changePage(Page::Home);
        return;
    }
    if (k.tab && *r.active.name) { r.page=Page::Now; return; }
    if (r.page==Page::Directory && k.x) {
        if ((k.x<0 && r.offset) || (k.x>0 && r.scanned==radio::PageSize && r.offset<600)) {
            r.offset+=k.x*int(radio::PageSize);
            findRadio();
        }
        return;
    }
    if (r.page==Page::Custom && c=='a') {
        r.draft={};
        beginField(1,"",Page::Custom);
    } else if (k.y) r.row=cycle(r.row,k.y,count);
    else if (count && c=='f') {
        favorite(list[r.row]);
        if (r.page==Page::Favorites && r.row>=r.store.favoriteCount) r.row=0;
    } else if (count && k.enter) {
        if (r.page==Page::Custom) {
            r.customRow=r.row;
            changePage(Page::CustomAction);
        } else tuneRadio(list[r.row]);
    }
}
}
