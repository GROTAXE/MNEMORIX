#include "Notes.h"
#include <algorithm>
#include <cstring>

namespace mnx { namespace notes {
static bool trail(char c) { return (c&0xc0)==0x80; }
bool validText(const char* data,int n) {
    auto s=reinterpret_cast<const unsigned char*>(data);
    for (int i=0;i<n;) {
        unsigned c=s[i++];
        if (!c) return false;
        if (c<128) continue;
        int bytes=c<224 ? 1 : c<240 ? 2 : 3;
        if (c<194 || c>244 || i+bytes>n || (c==224 && s[i]<160) ||
            (c==237 && s[i]>=160) || (c==240 && s[i]<144) || (c==244 && s[i]>=144)) return false;
        while (bytes--) if (!trail(s[i++])) return false;
    }
    return true;
}
// The buffer is validated on load. Treat CRLF as one cursor step.
int next(const char* s,int i) {
    if (s[i]=='\r' && s[i+1]=='\n') return i+2;
    do { ++i; } while (trail(s[i]));
    return i;
}
int prev(const char* s,int i) {
    if (i>=2 && s[i-1]=='\n' && s[i-2]=='\r') return i-2;
    do { --i; } while (i && trail(s[i]));
    return i;
}
void display(char* dest,const char* s,int cells) {
    for (int i=0;s[i] && cells--;i=next(s,i))
        *dest++=s[i]>=32 && s[i]<127 ? s[i] : s[i]=='\t' ? ' ' : '?';
    *dest=0;
}
void Document::seek(int i) {
    pos=std::min(size,std::max(0,i));
    while (pos && (trail(text[pos]) || (text[pos]=='\n' && text[pos-1]=='\r'))) --pos;
    goal=-1;
}
static Row segment(const char* s,int start,int number,int width) {
    Row r;
    r.line=number; r.begin=start;
    int i=start, space=-1;
    while (s[i] && s[i]!='\n' && s[i]!='\r') {
        if (!width--) {
            r.after=r.end=space>start ? space : i;
            return r;
        }
        if (s[i]==' ' || s[i]=='\t') space=i+1;
        i=next(s,i);
    }
    r.end=i;
    r.after=s[i] ? next(s,i) : i;
    return r;
}
static int distance(const char* s,int a,int b) {
    int n=0;
    for (;a<b;a=next(s,a)) ++n;
    return n;
}
void Document::layout(const Prefs& p,int move) {
    cols=(232-(p[Numbers]?36:0))/(6*(1+p[Font]));
    const int width=p[Wrap] ? cols-1 : Limit+1;
    const int height=(p[Status]?86:100)/(8*(1+p[Font])+1);
    int at=0, number=1, row=0, start=0, slot=0;
    Row previous, current;
    Row preceding[11];
    // Keep up to a screenful of preceding rows so drawing does not rescan the document.
    for (;;) {
        current=segment(text,at,number,width);
        bool soft=current.end==current.after && current.end<size;
        if (pos<current.end || (pos==current.end && !soft)) break;
        preceding[slot]=current;
        if (++slot==height) slot=0;
        if (!soft) { ++number; start=current.after; }
        previous=current;
        at=current.after;
        ++row;
    }
    int offset=distance(text,at,pos);
    if (move) {
        if ((move<0 && !row) || (move>0 && current.end==size)) return;
        if (goal<0) goal=offset;
        Row target=move<0 ? previous : segment(text,current.after,0,width);
        pos=target.begin;
        for (int i=0;i<goal && pos<target.end;++i) pos=next(text,pos);
        if (pos==target.end && pos==target.after && pos<size) pos=prev(text,pos);
        layout(p);
        return;
    }
    line=number; column=1+distance(text,start,pos);
    top=std::max(row-height+1,std::min(top,row));
    left=p[Wrap] ? 0 : std::max(offset-cols+1,std::min(left,offset));
    cx=offset-left; cy=row-top;
    rows=0;
    for (int i=top;i<row;++i) visible[rows++]=preceding[i%height];
    visible[rows++]=current;
    while (rows<height && current.end<size) {
        number+=current.end!=current.after;
        current=segment(text,current.after,number,width);
        visible[rows++]=current;
    }
}
bool Document::edit(const Key& k,const Prefs& p) {
    if (k.y) { layout(p,k.y); return true; }
    goal=-1;
    if (k.x<0 && pos) pos=prev(text,pos);
    else if (k.x>0 && pos<size) pos=next(text,pos);
    else if (k.erase && pos) {
        const int before=prev(text,pos);
        memmove(text+before,text+pos,size-pos+1);
        size-=pos-before; pos=before; changed=true;
    } else if (k.enter || k.tab || (k.text>=32 && k.text<127)) {
        if (size==Limit) return false;
        memmove(text+pos+1,text+pos,size-pos+1);
        text[pos++]=k.enter ? '\n' : k.tab ? '\t' : k.text;
        ++size; changed=true;
    }
    seek(pos);
    return true;
}
void Session::repeat(Key& k,uint32_t now) {
    if (k.physical.fresh || !k.physical.held) {
        repeated=Key{};
        if (k.physical.held && !k.back && !k.tab && (k.text || k.enter)) {
            repeated=k; pressedAt=repeatedAt=now;
        }
    } else if (repeated.physical.held==k.physical.held && now-pressedAt>=380 && now-repeatedAt>=70) {
        k=repeated; repeatedAt=now;
    } else if (repeated.physical.held!=k.physical.held) repeated=Key{};
}
} }
