#pragma once
#include <cstdint>
#include <memory>
#include <dirent.h>
#include "Input.h"

namespace mnx { namespace notes {
constexpr int Limit=16384, Name=181, Page=5;
enum Option { Format, Font, Wrap, Auto, Resume, Numbers, Status, Sort, Desc, Naming, Background, TextColor, Options };
constexpr uint8_t Choices[Options]={2,3,2,4,2,2,2,3,2,3,5,5};
struct Prefs {
    uint8_t value[Options]={0,1,1,2,1,0,1,1,1,1};
    char recent[Name]={};
    uint16_t cursor=0;
    int operator[](int i) const { return value[i]; }
    int delayMs() const { return value[Auto]==3 ? 60000 : value[Auto]*15000; }
};
bool validText(const char*,int);
bool validName(const char*);
bool markdown(const char*);
int next(const char*,int);
int prev(const char*,int);
void display(char*,const char*,int);
struct Row { int begin=0,end=0,after=0,line=1; };
struct Document {
    char text[Limit+1]={};
    int size=0, pos=0, top=0, left=0, line=1, column=1, goal=-1;
    int cx=0,cy=0,cols=0,rows=0;
    Row visible[11];
    uint32_t original=0;
    bool changed=false, existing=false;
    void layout(const Prefs&,int move=0);
    bool edit(const Key&,const Prefs&);
    void seek(int);
};
struct Entry {
    char name[Name]={};
    uint32_t bytes=0;
    int64_t modified=0;
};
struct Browser {
    DIR* dir=nullptr;
    Entry items[Page], pivot;
    char filter[Name]={};
    int count=0, index=0, total=0, base=0, direction=1;
    bool edge=false, skipped=false;
    void close();
    ~Browser() { close(); }
    const char* scan(int step=1,bool boundary=false);
    const char* tick(const Prefs&);
};
const char* prepare();
const char* available(const char*);
const char* read(Document&,const char*);
const char* save(Document&,const char*);
const char* renameNote(const char*,const char*,const Document*);
const char* removeNote(const char*);
const char* generate(char*,const char*,bool);
const char* recovery(bool restore,char* recovered);
bool pending();
enum class PageId { Home,List,File,Editor,Actions,Settings,Input,Close,Delete,Recovery,Info };
enum class Action { New,Open,Recent,Search,Settings,Exit,SaveAs,Rename };
struct Session {
    PageId page=PageId::Home, from=PageId::Home;
    Action action=Action::New, destination=Action::Exit;
    Browser browser;
    std::unique_ptr<Document> doc;
    char name[Name]={}, input[Name]={};
    int row=0;
    bool view=false, blink=true, failed=false, rescan=false;
    uint32_t blinkAt=0, changedAt=0, idleAt=0, pressedAt=0, repeatedAt=0;
    Key repeated;
    const char* message=nullptr;
    bool typing() const { return page==PageId::Input || (page==PageId::Editor && !view); }
    void show(PageId p,int at=0) { page=p; row=at; message=nullptr; repeated=Key{}; }
    void repeat(Key&,uint32_t);
};
} }
