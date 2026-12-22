#include "App.h"
#include <new>
#include <cstring>
#include <strings.h>
#include <cctype>

namespace mnx {
using namespace notes;
namespace {
using P=PageId;
using A=notes::Action;
constexpr char NoMemory[]="NOT ENOUGH MEMORY";
void metrics(const char* point) {
#ifndef MNX_HOST
    Serial.printf("MNX_NOTES %s heap=%u min=%u largest=%u stack_free=%u\n",point,
        unsigned(ESP.getFreeHeap()),unsigned(ESP.getMinFreeHeap()),unsigned(ESP.getMaxAllocHeap()),
        unsigned(uxTaskGetStackHighWaterMark(nullptr)));
#else
    (void)point;
#endif
}
bool allocate(Session& n) {
    if (ESP.getMaxAllocHeap()>=sizeof(Document) && ESP.getFreeHeap()>=sizeof(Document)+24576)
        n.doc.reset(new(std::nothrow) Document);
    if (!n.doc) { n.message=NoMemory; return false; }
    metrics("editor");
    n.failed=false; n.blink=true; n.changedAt=0; n.blinkAt=n.idleAt=millis();
    return true;
}
void prompt(Session& n,A action) {
    n.action=action; n.from=n.page; n.input[0]=0;
    n.show(P::Input);
}
void list(Session& n) {
    n.show(P::List);
    n.message=n.browser.scan();
}
}
void App::openNotes() {
    if (usb.active || recovering || session || mmxActive() || mmxRequested) {
        notice("SD CARD BUSY","Close active SD service",Screen::Home);
        return;
    }
    metrics("open");
    notebook.reset(new(std::nothrow) notes::Session);
    if (!notebook) { notice(NoMemory,"Close apps and retry",Screen::Home); return; }
    show(Screen::Notes);
    PowerManager::Lease lease(power,PowerOwner::Storage);
    auto& n=*notebook;
    n.message=storage.ready() ? notes::prepare() : "SD CARD NOT AVAILABLE";
    if (!n.message && pending()) n.show(P::Recovery);
}
void App::rememberNote() {
    auto& n=*notebook;
    auto& p=settings.notePrefs;
    if (!n.doc || !n.doc->existing) return;
    if (!strcmp(p.recent,n.name) && p.cursor==n.doc->pos) return;
    strcpy(p.recent,n.name);
    p.cursor=n.doc->pos;
    if (!persist()) n.message="RECENT NOT SAVED";
}
void App::loadDocument(const char* name,bool view) {
    auto& n=*notebook;
    auto& prefs=settings.notePrefs;
    if (!allocate(n)) return;
    if ((n.message=notes::read(*n.doc,name))) { n.doc.reset(); return; }
    if (prefs[Resume] && !strcmp(prefs.recent,name)) n.doc->seek(prefs.cursor);
    if (name!=n.name) strcpy(n.name,name);
    n.view=view;
    n.show(P::Editor);
    rememberNote();
}
bool App::writeDocument(bool saveAs) {
    auto& n=*notebook;
    auto& d=*n.doc;
    if (d.existing && !d.changed && !saveAs) { n.message="SAVED"; return true; }
    PowerManager::Lease lease(power,PowerOwner::Storage);
    const auto space=storage.space();
    const bool existed=d.existing;
    if (saveAs) d.existing=false;
    if (usb.active || session || recovering || mmxActive()) n.message="SD CARD BUSY";
    else if (!storage.ready()) n.message="SD CARD NOT AVAILABLE";
    else if (space.capacity && space.free<uint64_t(d.size)+512) n.message="NOT ENOUGH STORAGE";
    else n.message=notes::save(d,saveAs ? n.input : n.name);
    if (n.message) { d.existing=existed; n.failed=true; return false; }
    if (saveAs) strcpy(n.name,n.input);
    n.failed=false; n.changedAt=0; n.message="SAVED";
    rememberNote();
    return true;
}
void App::noteActionGo(notes::Action action) {
    auto& n=*notebook;
    auto& p=settings.notePrefs;
    if (n.doc) {
        if (n.doc->changed) { n.destination=action; n.show(P::Close); return; }
        rememberNote();
        n.doc.reset();
    }
    n.show(P::Home);
    if (action==A::Exit) return;
    if (!storage.ready()) { n.message="SD CARD NOT AVAILABLE"; return; }
    if ((n.message=notes::prepare())) return;
    if (pending()) { n.show(P::Recovery); return; }
    switch (action) {
    case A::New: {
        if (!p[Naming]) { prompt(n,A::New); return; }
        char stem[48]={};
        if (p[Naming]==1 && settings.wallTime().reliable) {
            const auto dt=settings.dateTime();
            snprintf(stem,sizeof(stem),"note_%04d-%02d-%02d_%02d%02d%02d",
                dt.year,dt.month,dt.day,dt.hour,dt.minute,dt.second);
        }
        n.message=generate(n.name,*stem ? stem : nullptr,p[Format]);
        if (!n.message && allocate(n)) { n.view=false; n.show(P::Editor); }
        break;
    }
    case A::Open: *n.browser.filter=0; list(n); break;
    case A::Recent:
        if (!*p.recent) n.message="NO RECENT NOTE";
        else loadDocument(p.recent);
        break;
    case A::Search: prompt(n,A::Search); break;
    case A::Settings: n.show(P::Settings); break;
    default: break;
    }
}
void App::handleNotes(Key k) {
    auto& n=*notebook;
    auto& p=settings.notePrefs;
    auto& b=n.browser;
    n.message=nullptr;
    auto leave=[&]() { notebook.reset(); show(Screen::Home); metrics("closed"); };
    auto change=[&](int option) {
        auto& v=p.value[option];
        const auto old=v;
        v=(v+(k.x<0 ? -1 : 1)+Choices[option])%Choices[option];
        if (!persist()) { v=old; n.message="SETTINGS NOT SAVED"; }
    };
    if (n.page==P::Home) {
        if (k.back) { leave(); return; }
        if (k.y) n.row=(n.row+k.y+5)%5;
        if (k.enter) noteActionGo(A(n.row));
        return;
    }
    if (usb.active || session || recovering || mmxActive()) { n.message="SD CARD BUSY"; return; }
    if (n.page==P::List) {
        if (k.back) { b.close(); n.show(P::Home,1); }
        else if (!b.dir && b.count) {
            if (k.y) {
                if (b.index+k.y<0 || b.index+k.y>=b.count) n.message=b.scan(k.y,true);
                else b.index+=k.y;
            } else if (k.enter) {
                strcpy(n.name,b.items[b.index].name);
                n.show(P::File);
            }
        }
        return;
    }
    if (n.page==P::Editor) {
        auto& d=*n.doc;
        n.idleAt=n.blinkAt=millis(); n.blink=true;
        if (k.back) {
            if (n.view) { rememberNote(); n.doc.reset(); n.show(P::File); }
            else n.show(P::Actions);
            return;
        }
        if (n.view && k.enter) { n.view=false; return; }
        if (k.physical.down(FnKey) || k.physical.down(42)) {
            const int c=tolower((unsigned char)k.text);
            if (c=='s') { writeDocument(); return; }
            if (c=='n' || c=='o' || c=='f') {
                noteActionGo(c=='n' ? A::New : c=='o' ? A::Open : A::Search);
                return;
            }
            if (c=='h' || c=='e') { d.seek(c=='h'?0:d.size); return; }
            k.x=c==',' ? -1 : c=='/' ? 1 : 0;
            k.y=c==';' ? -1 : c=='.' ? 1 : 0;
            k.text=0;
        }
        const int before=d.size;
        if ((!n.view || k.x || k.y) && !d.edit(k,p)) n.message="FILE TOO LARGE";
        if (d.size!=before) {
            if (!n.changedAt || n.failed) n.changedAt=n.idleAt;
            n.failed=false;
        }
        return;
    }
    if (n.page==P::Input) {
        if (k.back) { n.show(n.from); return; }
        int len=strlen(n.input);
        if (k.erase && len) n.input[prev(n.input,len)]=0;
        else if (k.text>=32 && k.text<127 && !k.physical.down(FnKey)) {
            if (len>=Name-1) { n.message="NAME TOO LONG"; return; }
            n.input[len]=k.text; n.input[len+1]=0;
        }
        if (!k.enter) return;
        if (n.action==A::Search) { strcpy(b.filter,n.input); list(n); return; }
        bool md=n.action==A::New ? bool(p[Format]) : markdown(n.name);
        auto ext=strrchr(n.input,'.');
        if (len && (!ext || (strcasecmp(ext,".txt") && strcasecmp(ext,".md"))) && len<=Name-5)
            strcat(n.input,md ? ".md" : ".txt");
        if (!validName(n.input)) { n.message="INVALID FILE NAME"; return; }
        if (n.action==A::SaveAs) {
            if (writeDocument(true)) { n.show(P::Editor); n.message="SAVED"; }
        } else if (n.action==A::Rename) {
            if (n.doc && !n.doc->existing) n.message=available(n.input);
            else n.message=renameNote(n.name,n.input,n.doc.get());
            if (n.message) return;
            if (!strcmp(n.name,p.recent)) { strcpy(p.recent,n.input); persist(); }
            strcpy(n.name,n.input);
            if (n.doc) n.show(P::Editor); else list(n);
        } else {
            if ((n.message=available(n.input))) return;
            if (allocate(n)) { strcpy(n.name,n.input); n.view=false; n.show(P::Editor); }
        }
        return;
    }
    int count=n.page==P::Actions ? 10 : n.page==P::Settings ? Options :
        n.page==P::File ? 4 : n.page==P::Delete ? 2 : 3;
    if (k.y) { n.row=(n.row+count+k.y)%count; return; }
    if (n.page==P::Settings) {
        if (k.back) n.show(P::Home,4);
        else if (k.x || k.enter) change(n.row);
    } else if (n.page==P::File) {
        if (k.back) n.show(P::List);
        else if (k.enter) {
            if (n.row<2) loadDocument(n.name,n.row==1);
            else if (n.row==2) prompt(n,A::Rename);
            else n.show(P::Delete);
        }
    } else if (n.page==P::Delete) {
        if (k.back || (k.enter && !n.row)) n.show(P::File,3);
        else if (k.enter && !(n.message=removeNote(n.name))) {
            if (!strcmp(p.recent,n.name)) { *p.recent=0; p.cursor=0; persist(); }
            list(n);
        }
    } else if (n.page==P::Actions) {
        if (k.back) n.show(P::Editor);
        else if (k.enter || (k.x && n.row>=5 && n.row<=8)) {
            switch(n.row) {
            case 0: n.show(P::Editor); break;
            case 1: n.show(P::Editor); writeDocument(); break;
            case 2: prompt(n,A::SaveAs); break;
            case 3: prompt(n,A::Rename); break;
            case 4: n.show(P::Info); break;
            case 5: change(Font); break;
            case 6: change(Wrap); break;
            case 7: change(Background); break;
            case 8: change(TextColor); break;
            case 9: noteActionGo(A::Exit); break;
            }
        }
    } else if (n.page==P::Info) {
        if (k.back || k.enter) n.show(P::Actions,4);
    } else if (n.page==P::Close) {
        if (k.back || (k.enter && n.row==2)) n.show(P::Editor);
        else if (k.enter && (n.row==1 || writeDocument())) {
            n.doc->changed=false; noteActionGo(n.destination);
        }
    } else if (n.page==P::Recovery) {
        if (k.back || (k.enter && n.row==2)) { leave(); return; }
        if (k.enter) {
            char restored[Name];
            if ((n.message=recovery(!n.row,restored))) return;
            n.show(P::Home);
            if (*restored) {
                loadDocument(restored);
                if (n.doc) n.message="RECOVERED";
            }
        }
    }
}
void App::tickNotes(uint32_t now) {
    auto& n=*notebook;
    if (n.page==P::List) {
        if (n.rescan) { n.rescan=false; list(n); }
        if (n.browser.dir) {
            n.message=n.browser.tick(settings.notePrefs);
            if (!n.browser.dir) dirty=true;
        }
    }
    if (!n.doc || n.view) return;
    const int interval=settings.notePrefs.delayMs();
    if (n.page!=P::Close && n.page!=P::Input && interval && n.doc->changed && !n.failed && now-n.changedAt>=uint32_t(interval)
        && now-n.idleAt>=800 && !session && !usb.active && !recovering && !mmxActive()) {
        writeDocument();
        dirty=true;
    }
    if (n.page==P::Editor && !alertOverlay && !power.dark() && now-n.blinkAt>=500) {
        n.blink=!n.blink; n.blinkAt=now; dirty=true;
    }
}
}
