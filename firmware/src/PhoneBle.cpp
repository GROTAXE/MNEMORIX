#include <nvs.h>
#include <cstring>
#include <sys/queue.h>
extern "C" {
#include <nimble/nimble/host/include/host/ble_hs_stop.h>
}
#include <nimble/nimble/host/include/host/ble_hs.h>

// Keep the SDK's bond format and APIs, isolated from other Launcher apps.
extern "C" esp_err_t __real_nvs_open(const char*, nvs_open_mode_t, nvs_handle_t*);
extern "C" esp_err_t __wrap_nvs_open(const char* name, nvs_open_mode_t mode, nvs_handle_t* handle) {
    return __real_nvs_open(name && !strcmp(name,"nimble_bond") ? "mnx_ble_keys" : name, mode, handle);
}

#include "PhoneTime.h"
#include <Arduino.h>
#include <esp_bt.h>
#include <nimble/esp_port/esp-hci/include/esp_nimble_hci.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <nvs_flash.h>
#include <sys/time.h>
#include <nimble/porting/nimble/include/nimble/nimble_port.h>
#include <nimble/nimble/host/util/include/host/util/util.h>
#include <nimble/nimble/host/services/gap/include/services/gap/ble_svc_gap.h>
#include <nimble/nimble/host/services/gatt/include/services/gatt/ble_svc_gatt.h>
extern "C" void ble_store_config_init(void);

namespace mnx { namespace phone {
namespace {
RTC_NOINIT_ATTR uint32_t retainedMagic;
RTC_NOINIT_ATTR uint32_t retainedEpoch;
constexpr uint32_t Magic = 0x4d4e5838;
bool nvsReady = false;
}
bool load(Preferences& p) {
    // Do not call NimBLEDevice::init(). Its recovery branch erases shared NVS.
    if (nvs_flash_init() != ESP_OK) return false;
    nvs_handle_t h;
    if (nvs_open("mnx_time",NVS_READWRITE,&h) != ESP_OK) return false;
    Preferences next;
    size_t size = sizeof(next);
    auto err = nvs_get_blob(h,"prefs",&next,&size);
    nvs_close(h);
    if (err != ESP_ERR_NVS_NOT_FOUND && (err != ESP_OK || size != sizeof(next) || !next.valid())) return false;
    nvsReady = true;
    p = next;
    return true;
}
bool save(const Preferences& p) {
    nvs_handle_t h;
    if (!nvsReady || !p.valid() || nvs_open("mnx_time",NVS_READWRITE,&h) != ESP_OK) return false;
    bool ok = nvs_set_blob(h,"prefs",&p,sizeof(p)) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}
bool install(int64_t utc) {
    retainedMagic = 0;
    if (utc < FirstEpoch-50400 || utc > INT32_MAX) return false;
    timeval tv{time_t(utc),0};
    if (settimeofday(&tv,nullptr)) return false;
    retainedEpoch = utc;
    retainedMagic = Magic ^ retainedEpoch;
    return true;
}
bool retained(int64_t& utc, bool& restart) {
    const auto reason = esp_reset_reason();
    restart = reason == ESP_RST_SW;
    utc = time(nullptr);
    bool ok = (restart || reason == ESP_RST_DEEPSLEEP) && retainedMagic == (Magic ^ retainedEpoch)
        && retainedEpoch >= FirstEpoch-50400 && utc >= retainedEpoch && utc <= INT32_MAX;
    if (!ok) retainedMagic = 0;
    return ok;
}
void measure(const char* point) {
    Serial.printf("MNX_TIME %s heap=%u min=%u largest=%u stack_free=%u\n",point,
        unsigned(ESP.getFreeHeap()),unsigned(ESP.getMinFreeHeap()),
        unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)),unsigned(uxTaskGetStackHighWaterMark(nullptr)));
}

namespace {
// All GAP, SMP, GATT and stop callbacks run on this single event pump.
// Only the atomic command/status fields cross to the main loop.
struct Session {
    Radio* client = nullptr;
    uint16_t conn = BLE_HS_CONN_HANDLE_NONE;
    uint16_t first = 0, last = 0, handles[3] = {};
    int reading = 0;
    bool confirmed = false, stopping = false, stopped = false, ready = false, wrote = false;
    Cts data;
    ble_store_write_fn* write = nullptr;
    ble_hs_stop_listener listener{};
    uint32_t started = 0, duration = 0;
};
Session s;
std::atomic<bool> leased{false};
Radio& job() { return *s.client; }
void finish(Result r) {
    if (!s.stopping && job().outcome == Result::None) job().outcome = r;
}
Peer identity(const ble_addr_t& a) {
    Peer p;
    p.type = a.type & 1;
    memcpy(p.id,a.val,6);
    return p;
}
ble_addr_t address(const Peer& p) {
    ble_addr_t a{};
    a.type = p.type;
    memcpy(a.val,p.id,6);
    return a;
}
bool hasBond(const Peer& p) {
    ble_store_key_sec key{};
    key.peer_addr = address(p);
    ble_store_value_sec sec{};
    const bool secure = !ble_store_read_our_sec(&key,&sec) && sec.ltk_present && sec.sc &&
        sec.authenticated && sec.key_size == 16;
    volatile uint8_t* bytes = reinterpret_cast<volatile uint8_t*>(&sec);
    for (unsigned i=0; i<sizeof(sec); ++i) bytes[i] = 0;
    return secure;
}
int store(int type, const ble_store_value* v) {
    const bool keys = type == BLE_STORE_OBJ_TYPE_OUR_SEC || type == BLE_STORE_OBJ_TYPE_PEER_SEC;
    if (keys && (job().work != Work::Pair || !s.confirmed || job().cancel || s.stopping ||
        !v->sec.sc || !v->sec.authenticated)) return BLE_HS_ESTORE_FAIL;
    const int rc = s.write(type,v);
    if (keys) {
        job().peer = identity(v->sec.peer_addr);
        s.wrote = true;
        if (rc) finish(Result::Storage);
    }
    return rc;
}
bool secure(uint16_t conn) {
    ble_gap_conn_desc d{};
    if (conn != s.conn || ble_gap_conn_find(conn,&d) || !d.sec_state.encrypted ||
        !d.sec_state.authenticated || !d.sec_state.bonded || d.sec_state.key_size != 16) return false;
    const auto peer = identity(d.peer_id_addr);
    return peer.matches(job().peer) && (job().work == Work::Pair ? s.confirmed && s.wrote :
        peer.matches(job().request.peer)) && hasBond(peer);
}
bool current(uint16_t conn) {
    return !s.stopping && !job().cancel && job().outcome == Result::None && conn == s.conn;
}
int readValue(uint16_t conn, const ble_gatt_error* e, ble_gatt_attr* attr, void*);
void nextRead() {
    while (s.reading < 2 && !s.handles[s.reading]) ++s.reading;
    if (!s.handles[2]) { finish(Result::Missing); return; }
    job().stage = Stage::Read;
    if (ble_gattc_read(s.conn,s.handles[s.reading],readValue,nullptr)) finish(Result::Radio);
}
int readValue(uint16_t conn, const ble_gatt_error* e, ble_gatt_attr* attr, void*) {
    if (!current(conn)) return 0;
    if (!secure(conn)) { finish(Result::Auth); return 0; }
    const int i = s.reading;
    if (e->status || !attr || attr->handle != s.handles[i]) { finish(Result::Missing); return 0; }
    uint8_t* dest = i == 0 ? s.data.local : i == 1 ? s.data.reference : s.data.current;
    const int length = i == 0 ? 2 : i == 1 ? 4 : 10;
    if (!attr->om || OS_MBUF_PKTLEN(attr->om) != length || os_mbuf_copydata(attr->om,0,length,dest)) {
        finish(Result::Invalid);
    } else if (i < 2) {
        if (i == 0) s.data.hasLocal = true; else s.data.hasReference = true;
        ++s.reading;
        nextRead();
    } else {
        job().sample.at = millis();
        const int64_t reference = job().reference;
        finish(s.data.parse(job().request,job().sample,reference ? reference+(millis()-s.started)/1000 : 0));
    }
    return 0;
}
int characteristic(uint16_t conn,const ble_gatt_error* e,const ble_gatt_chr* c,void*) {
    if (!current(conn)) return 0;
    if (e->status == BLE_HS_EDONE) nextRead();
    else if (e->status || !c) finish(Result::Missing);
    else if (c->properties & BLE_GATT_CHR_PROP_READ) {
        const auto uuid = ble_uuid_u16(&c->uuid.u);
        const int i = uuid == 0x2a0f ? 0 : uuid == 0x2a14 ? 1 : uuid == 0x2a2b ? 2 : -1;
        if (i >= 0) {
            if (s.handles[i]) finish(Result::Invalid);
            s.handles[i] = c->val_handle;
        }
    }
    return 0;
}
int service(uint16_t conn,const ble_gatt_error* e,const ble_gatt_svc* svc,void*) {
    if (!current(conn)) return 0;
    if (e->status == BLE_HS_EDONE && s.first) {
        if (ble_gattc_disc_all_chrs(conn,s.first,s.last,characteristic,nullptr)) finish(Result::Radio);
    } else if (e->status || !svc || s.first) finish(Result::Missing);
    else { s.first = svc->start_handle; s.last = svc->end_handle; }
    return 0;
}
int gap(ble_gap_event* ev,void*) {
    if (ev->type == BLE_GAP_EVENT_REPEAT_PAIRING) {
        finish(Result::Auth);
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    }
    if (s.stopping || job().cancel || job().outcome != Result::None) return 0;
    switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT: {
        if (ev->connect.status) { finish(Result::Lost); break; }
        s.conn = ev->connect.conn_handle;
        ble_gap_conn_desc d{};
        if (ble_gap_conn_find(s.conn,&d) || (job().work == Work::Sync &&
            !identity(d.peer_id_addr).matches(job().request.peer))) { finish(Result::Auth); break; }
        job().stage = Stage::Auth;
        const int rc = ble_gap_security_initiate(s.conn);
        if (rc && rc != BLE_HS_EALREADY) finish(Result::Auth);
        break;
    }
    case BLE_GAP_EVENT_PASSKEY_ACTION:
        if (job().work != Work::Pair || ev->passkey.conn_handle != s.conn ||
            ev->passkey.params.action != BLE_SM_IOACT_NUMCMP || s.confirmed) { finish(Result::Auth); break; }
        job().code = ev->passkey.params.numcmp;
        job().stage = Stage::Compare;
        break;
    case BLE_GAP_EVENT_ENC_CHANGE: {
        if (ev->enc_change.status || !secure(ev->enc_change.conn_handle)) { finish(Result::Auth); break; }
        job().stage = Stage::Discover;
        const ble_uuid16_t cts = BLE_UUID16_INIT(0x1805);
        if (ble_gattc_disc_svc_by_uuid(s.conn,&cts.u,service,nullptr)) finish(Result::Radio);
        break;
    }
    case BLE_GAP_EVENT_DISCONNECT: finish(Result::Lost); break;
    case BLE_GAP_EVENT_ADV_COMPLETE: finish(Result::Timeout); break;
    }
    return 0;
}
void synced() {
    if (s.stopping || s.ready || job().cancel) return;
    s.ready = true;
    if (job().work == Work::Remove) {
        const auto peer = address(job().request.peer);
        finish(ble_store_util_delete_peer(&peer) || hasBond(job().request.peer) ? Result::Storage : Result::Removed);
        return;
    }
    if (job().work == Work::Pair) {
        // Recover a bond left by a power loss between SMP and metadata commit.
        // Only this single-purpose namespace is visible to this stack.
        ble_addr_t orphan[CONFIG_BT_NIMBLE_MAX_BONDS];
        int count = 0;
        if (ble_store_util_bonded_peers(orphan,&count,CONFIG_BT_NIMBLE_MAX_BONDS) || count > 1 ||
            (count == 1 && ble_store_util_delete_peer(orphan))) { finish(Result::Storage); return; }
    }
    if (job().work == Work::Sync && !hasBond(job().request.peer)) { finish(Result::Auth); return; }
    // Solicit CTS. We are a GAP peripheral and a GATT client, not a time server.
    uint8_t adv[] = {2,1,6, 3,0x14,5,0x18, 9,9,'M','N','E','M','O','R','I','X'};
    ble_gap_adv_params params{};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = job().work == Work::Pair ? BLE_GAP_DISC_MODE_GEN : BLE_GAP_DISC_MODE_NON;
    if (job().work != Work::Pair) adv[2] = 4;
    params.itvl_min = params.itvl_max = 32;
    if (ble_hs_util_ensure_addr(0) || ble_gap_adv_set_data(adv,sizeof(adv)) ||
        ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC,nullptr,s.duration,&params,gap,nullptr)) finish(Result::Radio);
    else job().stage = Stage::Waiting;
}
void pump() {
    auto ev = ble_npl_eventq_get(nimble_port_get_dflt_eventq(),ble_npl_time_ms_to_ticks32(15));
    if (ev) ble_npl_event_run(ev);
}
void drive() {
    auto& j = job();
    ble_hs_cfg.sync_cb = synced;
    ble_hs_cfg.reset_cb = [](int){ finish(Result::Radio); };
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_YESNO;
    ble_hs_cfg.sm_bonding = ble_hs_cfg.sm_mitm = ble_hs_cfg.sm_sc = ble_hs_cfg.sm_sc_only = 1;
    ble_hs_cfg.sm_our_key_dist = ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set("MNEMORIX");
    ble_store_config_init();
    s.write = ble_hs_cfg.store_write_cb;
    ble_hs_cfg.store_write_cb = store;
    ble_hs_cfg.store_status_cb = [](ble_store_status_event*,void*) { return BLE_HS_ESTORE_CAP; };
    measure("active");
    while (j.outcome == Result::None) {
        if (j.cancel) { finish(Result::Cancel); break; }
        if (millis()-s.started >= s.duration) { finish(Result::Timeout); break; }
        if (j.stage == Stage::Compare && j.accept.exchange(false)) {
            s.confirmed = true;
            j.stage = Stage::Bonding;
            ble_sm_io io{};
            io.action = BLE_SM_IOACT_NUMCMP;
            io.numcmp_accept = 1;
            if (ble_sm_inject_io(s.conn,&io)) finish(Result::Auth);
        }
        pump();
    }
    s.stopping = true;
    j.stage = Stage::Closing;
    j.code = 0;
    measure("closing");
    // Drain GAP before releasing the host. Avoid nimble_port_stop's unbounded wait.
    const int rc = ble_hs_stop(&s.listener,[](int status, void*){ s.stopped = status == 0; },nullptr);
    const uint32_t start = millis();
    if (rc == BLE_HS_EALREADY) s.stopped = true;
    while (!s.stopped && millis()-start < 2500) pump();
    if (j.work == Work::Pair && s.wrote && (j.outcome != Result::Ok || j.cancel)) {
        auto addr = address(j.peer);
        if (ble_store_util_delete_peer(&addr)) j.outcome = Result::Storage;
    }
    if (!s.stopped) j.outcome = Result::Stop;
}
void run(void* ptr) {
    auto& j = *static_cast<Radio*>(ptr);
    s = Session{};
    s.client = &j;
    s.duration = j.work == Work::Pair ? 60000 : j.request.seconds()*1000;
    s.started = millis();
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    cfg.ble_max_act = 2;
    bool fault = false;
    // Preserve headroom for the high-priority capture and writer tasks.
    if (j.cancel) finish(Result::Cancel);
    else if (ESP.getFreeHeap() < 70000 || heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT) < 24576)
        finish(Result::Memory);
    else if (esp_bt_controller_get_status() != ESP_BT_CONTROLLER_STATUS_IDLE) finish(Result::Busy);
    else if (esp_bt_controller_init(&cfg) != ESP_OK) finish(Result::Memory);
    else {
        if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) finish(Result::Radio);
        else if (esp_nimble_hci_init() != ESP_OK) finish(Result::Memory);
        else if (nimble_port_init() != ESP_OK) {
            esp_nimble_hci_deinit();
            finish(Result::Radio);
        }
        else {
            drive();
            if (nimble_port_deinit() != ESP_OK || !s.stopped) fault = true;
        }
        if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_ENABLED && esp_bt_controller_disable()) fault = true;
        if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_INITED && esp_bt_controller_deinit()) fault = true;
    }
    if (fault) j.outcome = Result::Stop;
    j.stage = fault ? Stage::Fault : Stage::Off;
    if (!fault) leased = false;
    j.running = false;
    vTaskDelete(nullptr);
}
}
bool Radio::start(Work action,const Preferences& prefs) {
    if (running || !nvsReady || !prefs.valid() || (action == Work::Sync && !prefs.trusted)
        || (action == Work::Pair && (prefs.trusted || prefs.removing))
        || (action == Work::Remove && !prefs.removing) || leased.exchange(true)) return false;
    cancel = false; accept = false; code = 0;
    peer = action == Work::Pair ? Peer{} : prefs.peer;
    request = prefs;
    sample = Sample{};
    outcome = Result::None;
    work = action;
    stage = Stage::Starting;
    running = true;
    if (xTaskCreatePinnedToCore(run,"mnx_cts",7168,this,2,nullptr,0) == pdPASS) return true;
    running = false;
    leased = false;
    stage = Stage::Off;
    return false;
}
}}
