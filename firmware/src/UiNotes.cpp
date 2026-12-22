#include "Ui.h"
#include <algorithm>
#include <cstring>
namespace mnx {
namespace {
constexpr uint16_t NoteAccent=0xc4ff, NoteMuted=0x8472, NoteWhite=0xe77f;
constexpr uint16_t NoteBackgrounds[]={0x0842, 0x0000, 0x08a6, 0x2104, 0x08a3};
constexpr uint16_t NoteTextColors[]={NoteWhite, 0x07ff, 0x67f1, 0xfde8, 0xfd1d};
static_assert(sizeof(NoteBackgrounds)/sizeof(*NoteBackgrounds)==notes::Choices[notes::Background], "Missing note background");
static_assert(sizeof(NoteTextColors)/sizeof(*NoteTextColors)==notes::Choices[notes::TextColor], "Missing note text color");
}

void Ui::notesEditor(notes::Session& n,const notes::Prefs& p) {
    auto& frame = *target;
    using namespace notes;
    auto& d=*n.doc;
    d.layout(p);
    const int scale=p[Font]+1, height=8*scale+1, x=p[Numbers]?40:4;
    const auto background=NoteBackgrounds[p[Background]], ink=NoteTextColors[p[TextColor]];
    const bool md=markdown(n.name);
    const uint16_t style=p[Font] | (p[Numbers]<<2) | (p[Status]<<3) | (md<<4)
        | (p[Background]<<5) | (p[TextColor]<<8);
    const bool full=!noteFrame.valid || noteFrame.style!=style;
    if (full) {
        clear();
        frame.fillRect(0,0,240,119,background);
    }

    char title[32];
    display(title,n.name,29);
    if (d.changed) strcat(title," *");
    if (full || strcmp(noteFrame.title,title)) {
        strcpy(noteFrame.title,title);
        frame.fillRect(0,0,240,16,background);
        text(title,4,4,NoteAccent);
        right(md?"MD":"TXT",234,4,0x07ff);
        if (!full) region(0,0,240,16);
    }

    // Compare the actual display strings and cursor column, including rows that disappeared.
    // Only send consecutive changed rows from the existing 240 x 135 sprite.
    int first=-1;
    const int count=std::max(d.rows,int(full?0:noteFrame.count));
    for (int i=0;i<=count;++i) {
        bool changed=false;
        if (i<count) {
            NotesRow row;
            if (i<d.rows) {
                const auto& visible=d.visible[i];
                int at=visible.begin, length=0;
                for (int skip=0;skip<d.left && at<visible.end;++skip) at=next(d.text,at);
                while (at<visible.end && length<d.cols) {
                    const char c=d.text[at];
                    row.text[length++]=c>=32 && c<127 ? c : c=='\t' ? ' ' : '?';
                    at=next(d.text,at);
                }
                if (p[Numbers]) row.number=visible.line;
                if (n.blink && !n.view && i==d.cy) row.caret=d.cx;
            }
            auto& prev=noteFrame.rows[i];
            changed=full || i>=noteFrame.count || row.caret!=prev.caret || row.number!=prev.number
                || strcmp(row.text,prev.text);
            if (changed) {
                prev=row;
                const int y=20+i*height;
                if (!full) frame.fillRect(0,y,240,height,background);
                if (row.number) {
                    char number[6];
                    snprintf(number,sizeof(number),"%u",unsigned(row.number)%100000);
                    text(number,3,y,NoteMuted);
                }
                text(row.text,x,y,ink,scale);
                if (row.caret>=0) frame.fillRect(x+row.caret*scale*6,y,2,8*scale,ink);
            }
        }
        if (full) continue;
        if (changed && first<0) first=i;
        if (!changed && first>=0) {
            region(0,20+first*height,240,(i-first)*height);
            first=-1;
        }
    }

    if (p[Status]) {
        char status[32];
        snprintf(status,sizeof(status),"Ln %d Col %d   %d B",d.line,d.column,d.size);
        if (full || strcmp(noteFrame.status,status)) {
            strcpy(noteFrame.status,status);
            frame.fillRect(0,108,240,11,background);
            text(status,4,108,NoteMuted);
            if (!full) region(0,108,240,11);
        }
    }
    if (full || noteFrame.message!=n.message || noteFrame.view!=n.view) {
        footer(n.message?n.message:n.view?"READ ONLY":"Fn+S Save",n.message?nullptr:n.view?"DEL Back":"Hold DEL Menu");
        if (!full) region(0,119,240,16);
    }
    noteFrame.valid=true;
    noteFrame.style=style;
    noteFrame.count=d.rows;
    noteFrame.message=n.message;
    noteFrame.view=n.view;
    if (full) present();
}

void Ui::notesView(notes::Session& n,const notes::Prefs& p) {
    auto& frame = *target;
    using namespace notes;
    using P=PageId;
    constexpr uint16_t accent=NoteAccent, muted=NoteMuted, white=NoteWhite;
    static const char* const home[]={"+ New note","Open notes","Recent note","Search","Settings"};
    static const char* const actions[]={"Continue editing","Save","Save as","Rename","Document info","Text size","Word wrap","Background color","Text color","Close note"};
    static const char* const files[]={"Edit","View","Rename","Delete"};
    static const char* const close[]={"Save and exit","Discard changes","Cancel"};
    static const char* const del[]={"Cancel","Delete file"};
    static const char* const recover[]={"Restore note","Discard draft","Cancel"};
    static const char* const prefs[]={"Default format","Text size","Word wrap","Auto save","Resume cursor","Line numbers","Status bar","Sort by","Sort order","Default name","Background color","Text color"};
    static const char* const values[][5]={{"TXT","MD"},{"Small","Normal","Large"},{"OFF","ON"},{"OFF","15 sec","30 sec","60 sec"},{"OFF","ON"},{"OFF","ON"},{"OFF","ON"},{"Name","Modified","Size"},{"Ascending","Descending"},{"Manual","Date-time","Sequential"},{"Midnight","Black","Navy","Charcoal","Forest"},{"White","Cyan","Green","Amber","Pink"}};
    static constexpr Option appearance[]={Font,Wrap,Background,TextColor};
    if (n.page==P::Editor) { notesEditor(n,p); return; }
    clear();
    char buf[46]={}, line[45]={};
    const char* hint="ENTER Select";
    const char* title="MMX NOTES";
    const char* const* labels=home;
    int count=5,sel=n.row;
    switch(n.page) {
    case P::Home: break;
    case P::List: title=*n.browser.filter?"SEARCH RESULTS":"OPEN NOTES"; count=n.browser.count; sel=n.browser.index; break;
    case P::Settings: labels=prefs; count=Options; title="NOTES SETTINGS"; break;
    case P::Actions: labels=actions; count=10; title="EDITOR ACTIONS"; break;
    case P::File: labels=files; count=4; display(buf,n.name,33); title=buf; break;
    case P::Delete: labels=del; count=2; title="DELETE NOTE?"; break;
    case P::Recovery: labels=recover; count=3; title="NOTE RECOVERY"; break;
    case P::Close: labels=close; count=3; title="UNSAVED CHANGES"; break;
    case P::Editor: return;
    case P::Input: {
        title=n.action==Action::Search?"SEARCH FILENAMES":n.action==Action::Rename?"RENAME FILE":"FILE NAME";
        text(title,5,6,accent);
        const char* tail=n.input;
        while(strlen(tail)>36) ++tail;
        display(buf,tail,36); text(buf,5,43,white);
        footer(n.message?n.message:"ENTER Confirm",n.message?nullptr:"Hold DEL Back"); present(); return;
    }
    case P::Info: {
        auto& d=*n.doc;
        int lines=1,chars=0;
        for(int i=0;i<d.size;i=next(d.text,i)){ ++chars; if(d.text[i]=='\n'||d.text[i]=='\r')++lines; }
        text("DOCUMENT INFO",5,6,accent); display(buf,n.name,37); text(buf,5,32,white);
        snprintf(buf,sizeof(buf),"UTF-8   %d bytes",d.size); text(buf,5,54,white);
        snprintf(buf,sizeof(buf),"%d lines   %d characters",lines,chars); text(buf,5,73,white);
        footer("DEL Back");present();return;
    }
    }
    text(title,6,6,accent); frame.drawFastHLine(4,19,232,muted);
    if(n.page==P::List && n.browser.dir){ text("Reading directory...",8,40,white); count=0; }
    else if(n.page==P::List && !count) text("No matching notes",8,40,muted);
    int first=std::max(0,std::min(sel-2,count-5));
    for(int i=first;i<std::min(count,first+5);++i) {
        int y=24+(i-first)*17;
        if(sel==i) frame.fillRect(4,y,232,15,0x29a8);
        if(n.page==P::List) { display(line,n.browser.items[i].name,36); text(line,8,y+3,sel==i?accent:white); }
        else text(labels[i],8,y+3,sel==i?accent:white);
        int option=n.page==P::Settings ? i : n.page==P::Actions && i>=5 && i<=8 ? appearance[i-5] : -1;
        if(option>=0) {
            const int value=p[option];
            bool color=option==Background || option==TextColor;
            right(values[option][value],color?211:231,y+3,accent);
            if (color) {
                frame.fillRect(216,y+2,14,11,NoteMuted);
                frame.fillRect(217,y+3,12,9,option==Background?NoteBackgrounds[value]:NoteTextColors[value]);
            }
        }
    }
    if(n.page==P::Delete) { display(line,n.name,37); text(line,8,83,muted); }
    if(n.page==P::List && count) { snprintf(buf,sizeof(buf),"%d/%d%s",n.browser.base+sel+1,n.browser.total,n.browser.skipped?" (long names omitted)":"");hint=buf; }
    footer(n.message?n.message:hint,n.message?nullptr:"DEL Back");present();
}
}
