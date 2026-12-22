#pragma once

#include "Config.h"
#include "Hal.h"
#include "Player.h"
#include "Recorder.h"
#include "Network.h"
#include "Radio.h"

namespace mnx {

#ifdef MNX_HOST
using UiSurface = M5Canvas;
#else
using UiSurface = lgfx::LGFXBase;
#endif

constexpr char Product[] = ":MNEMORIX:";
constexpr char Signature[] = "by GROTAXE INGENIREENG";
constexpr char Repository[] = MNX_REPOSITORY_URL;
static_assert(sizeof(Repository) <= 79, "Repository QR requires a URL of up to 78 bytes");

enum class ControlPage { Power, Quick, Quality, Duration, Led, SoundFeedback, SoundProfiles, LedEvent, Backlight, QuickDisplay, FeedbackPreview, Device, Storage, BatteryMonitor, BatteryDiagnostics, Time, Network, Dashboard, RgbStudio, Hold, Toggle, Hardware, ButtonTest, MenuLayout, Carousel };
struct ControlRow {
    const char* label = "";
    char value[22] = {};
    int meter = -1;
    uint32_t swatch = 0x1000000;
};

enum class Icon { Moon, Sleep, Lightning, Hold, Toggle, Quality, Rgb, Timer, Wake, Standby, Record, Folder, Sync, Network, Gear, Info, Play, Pause, Stop, Sd, Warning, Battery, Cassette };

class Ui {
public:
    Ui() : canvas(&M5Cardputer.Display), target(&canvas) {}
    void radioDisplay(bool active);
    bool begin();
    void blank();
    void metronome(const metro::Settings&,const metro::Event&,bool running,uint64_t now,bool full,const char* status=nullptr);
    void notesView(notes::Session&,const notes::Prefs&);
    void radioView(const radio::Session&,bool wifi,uint8_t volume,unsigned bitrate,bool secure);
    void boot(uint8_t stage, unsigned progress);
    void reactorView(const reactor::Analysis& a, const reactor::Settings& p, bool ledOnly, bool full, bool limited);
    void home(int selected, CardSpace space, bool preview = false);
    void carousel(int selected, const menu::Layout& layout, int offset, bool full, bool preview);
    void mmxHome(const char* status, const char* ssid, uint32_t ip, const MmxStatus& stats, int selection, bool active, bool sd, const char* message);
    void mmxQr(const char* payload, const char* caption);
    void mmxPassword(const char* password);
    void dashboard(const DashboardView& view, const DashboardSettings& prefs, uint8_t changed, bool redraw, bool preview);
    void rgbLibrary(const RgbStudioSettings& studio, int selected);
    void rgbPreview(const char* title, const RgbFrame& frame, bool paused, bool redraw, const char* hardware, const char* owner);
    void recording(RecordState state, RecordIssue issue, const RecordingView& take, const CaptureInfo& capture,
        Quality quality, StopReason reason, CardSpace space, const DisplaySettings& display, SdIssue sdIssue, bool redraw);
    void controls(ControlPage page, const ControlRow* rows, int count, int selection, const char* footerText, const char* heading = nullptr);
    void timeFace(bool countdown, const char* digits, const char* state, const char* first, const char* second,
        const char* action, unsigned percent, bool redraw);
    void timeAlert(bool alarm, const char* digits, const char* label, bool canSnooze, unsigned percent, bool redraw);
    void assignment(CaptureMode mode, Hotkey current, Hotkey candidate, const char* message);
    void brightnessEditor(uint8_t value, const char* message);
    void phoneProgress(const char* stage, int code, bool removing);
    void dateEditor(const DateTime& date, const ClockDisplay& prefs, int selection, const char* accuracy);
    void status(const Config& config, bool cardReady, bool quickReady);
    void tickClock(const Config& config);
    void tickWifi(WifiState state, int signal, bool trusted, NetCheck server, bool partial);
    void connect(const struct MmxConnect& usb, bool full, bool ready, const char* message);
    void library(const LibraryPage& page, int selection, const char* message, const ClockDisplay& prefs, const MusicBrowser& music);
    void note(const Note& note, bool extra, int action, const ClockDisplay& prefs);
    void player(const Note& note, const Player& player, uint8_t volume, uint8_t step, bool redraw);
    void settings(int active, const char* message);
    void about(unsigned page, const char* device, CardSpace space);
    void notice(const char* title, const char* line1, const char* line2, bool warning = false);
    void passwordEditor(const char* title, const char* text, unsigned limit, unsigned cursor, bool visible, bool cancel, const char* message);
    void editor(const char* title, const char* value, const char* detail, const char* error, bool cancel);
    void confirm(const char* title, const char* detail, const char* action, bool selected);
    void tickBattery(const BatteryStatus& status, const BatterySettings& settings,
        bool show, bool visible, bool allowAnimation, uint32_t now);

private:
    M5Canvas canvas;
    UiSurface* target;
    struct NotesRow {
        char text[39] = {};
        int number = 0;
        int caret = -1;
    };
    struct {
        NotesRow rows[11];
        char title[32] = {}, status[32] = {};
        const char* message = nullptr;
        uint16_t style = 0;
        uint8_t count = 0;
        bool valid = false, view = false;
    } noteFrame;
    void notesEditor(notes::Session&, const notes::Prefs&);
    BatteryIndicator batteryView;
    char clockBar[25] = {}, statusBar[34] = {};
    bool menuCardReady = true;
    bool tabReserved = false, hasStatus = false, showBattery = true, clockWarning = false;
    uint32_t clockDrawAt = 0;
    WifiState wifiState = WifiState::Disabled;
    int8_t wifiBars = 0;
    NetCheck wifiServer = NetCheck::Waiting;
    uint8_t wifiFrame = 0;
    bool wifiTrusted = false;
    void menuLabel(const char* label, int x, int y, uint16_t color);
    void drawClock();
    void drawBattery();
    void drawWifi();
    void clear();
    void present();
    void region(int x, int y, int width, int height);
    void top(const char* title);
    void footer(const char* left, const char* right = nullptr);
    void text(const char* value, int x, int y, uint16_t color, uint8_t scale = 1);
    void centered(const char* value, int y, uint16_t color, uint8_t scale = 1);
    void right(const char* value, int x, int y, uint16_t color);
    void icon(Icon shape, int x, int y, uint16_t color);
    void progressBar(int x, int y, int width, int value, uint16_t color);
};

const char* settingLabel(int position);
constexpr int SettingCount = 13;

}
