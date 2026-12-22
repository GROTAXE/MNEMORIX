#include "MmxConnect.h"
#include "Hal.h"
#include <new>
#ifndef MNX_HOST
#include <USB.h>
#include <USBMSC.h>
#include <esp32-hal-tinyusb.h>
#if ARDUINO_USB_MODE || !CONFIG_TINYUSB_MSC_ENABLED || !CONFIG_TINYUSB_CDC_ENABLED || ARDUINO_USB_MSC_ON_BOOT || ARDUINO_USB_DFU_ON_BOOT
#error "MMX Connect requires native USB CDC + MSC without firmware update endpoints"
#endif
#endif

namespace mnx {
#ifndef MNX_HOST
namespace {
// Register the removable LUN before Arduino starts the composite device.
// Absent media until explicit on-device approval. No internal-flash LUN.
USBMSC disk;
MmxConnect* owner = nullptr;
}

// Arduino's MSC implementation otherwise rejects SYNCHRONIZE CACHE.
extern "C" int32_t __real_tud_msc_scsi_cb(uint8_t,const uint8_t*,void*,uint16_t);
extern "C" int32_t __wrap_tud_msc_scsi_cb(uint8_t lun,const uint8_t* cmd,void* data,uint16_t size) {
    if (!lun && cmd[0] == 0x35) return owner && owner->sync() ? 0 : -1;
    return __real_tud_msc_scsi_cb(lun, cmd, data, size);
}
#endif

void MmxConnect::begin() {
#ifdef MNX_HOST
    available = true;
#else
    owner = this;
    Serial.enableReboot(false);
    Serial.setTxTimeoutMs(100);
    available = tud_inited() && Serial.setRxBufferSize(2048) == 2048;
    disk.vendorID("GROTAXE");
    disk.productID("MNEMORIX SD");
    disk.productRevision("1.0");
    disk.onStartStop([](uint8_t, bool start, bool unload) {
        if (!start && unload && owner->exporting) {
            if (!owner->sync()) return false;
            owner->ejected();
        }
        return true;
    });
    disk.onRead([](uint32_t lba, uint32_t offset, void* data, uint32_t n) {
        return owner->transfer(false,lba,offset,static_cast<uint8_t*>(data),n);
    });
    disk.onWrite([](uint32_t lba, uint32_t offset, uint8_t* data, uint32_t n) {
        return owner->transfer(true,lba,offset,data,n);
    });
#endif
}

int32_t MmxConnect::transfer(bool write, uint32_t lba, uint32_t offset, uint8_t* data, uint32_t n) {
    ++inside;
    const bool permit = exporting && !eject;
    bool valid = permit && data && !offset && n && n <= 4096 && !(n % 512)
        && lba < sectors && n/512 <= sectors-lba;
    for (unsigned pos=0; valid && pos<n; pos+=512)
        valid = cardBlock(write, lba+pos/512, data+pos);
    if (valid) pending += n;
    else if (permit) ioError = 1;
    --inside;
    return valid ? int32_t(n) : -1;
}

bool MmxConnect::sync() {
    ++inside;
    const bool permit = exporting && !eject;
    const bool ok = permit && syncCard();
    if (permit && !ok) ioError = 1;
    --inside;
    return ok;
}

void MmxConnect::ejected() {
    if (exporting) eject = 1;
}

bool MmxConnect::start(Storage& sd, bool raw) {
    if (!available || active || !sd.ready()) return false;
    full = raw;
    error = nullptr;
    if (!full) {
        files.reset(new(std::nothrow) ScopedFiles);
        if (!files) { error = "Low USB memory"; return false; }
#ifndef MNX_HOST
        for (int n=Serial.available(); n>0; --n) Serial.read();
#endif
    }
    sd.handoff();
    eject = ioError = pending = 0;
    bytes = last = 0;
    stopping = unexpected = seen = false;
    if (full) {
        sectors = detachCard();
        bool ready = sectors != 0;
#ifndef MNX_HOST
        ready = ready && disk.begin(sectors,512);
#endif
        if (!ready) {
            error = sd.remount() ? "Detach failed" : "SD mount failed";
            return false;
        }
        exporting = 1;
#ifndef MNX_HOST
        disk.mediaPresent(true);
#endif
    }
    active = true;
    return true;
}

void MmxConnect::stop(bool lost) {
    if (!active || stopping) return;
    unexpected = lost;
    stopping = true;
    exporting = 0;
#ifndef MNX_HOST
    disk.mediaPresent(false);
#endif
}

bool MmxConnect::tick(Storage& sd, uint32_t now) {
#ifndef MNX_HOST
    host = available && tud_mounted();
    suspended = host && tud_suspended();
#endif
    if (!active) return false;
    if (host && !suspended) seen = true;
    if (eject) stop();
    else if (seen && !host) stop(true);
    if (full) {
        const auto n = pending.exchange(0);
        if (n) { bytes += n; last = now; }
        if (ioError) error = "Sector I/O failed";
    } else if (!stopping && !suspended && host) {
#ifndef MNX_HOST
        auto& f = *files;
        if (!Serial) { f.cancel(); last = 0; }
        else for (unsigned i=0; i<ScopedFiles::Max+1 && Serial.available(); ++i) {
            int c = Serial.read();
            if (c < 0) break;
            if (c == '\n') {
                if (!f.request()) error = "Command rejected";
                const size_t size = strlen(f.reply);
                f.reply[size] = '\n';
                if (Serial.write(reinterpret_cast<uint8_t*>(f.reply),size+1) != size+1) {
                    f.cancel();
                    error = "CDC send failed";
                }
                bytes = f.bytes;
                last = now;
                break;
            }
            if (f.used < sizeof(f.line)) f.line[f.used++] = char(c);
        }
#endif
        if (files->eject) stop();
    }
    if (!stopping || inside) return false;
    if (full && !syncCard()) error = "Card sync failed";
    files.reset();
    if (unexpected) error = "USB lost, check SD";
    if (!sd.remount()) error = "SD mount failed";
    active = stopping = false;
    return true;
}

const char* MmxConnect::state(uint32_t now) const {
    if (!available) return "UNSUPPORTED";
    if (stopping) return "RESTORING";
    if (suspended) return "BUS SUSPENDED";
    if (!active) return host ? "USB DETECTED" : "DISCONNECTED";
    if (!host) return "WAITING FOR HOST";
    if (last && now-last < 450) return "TRANSFERRING";
    return (full || last) ? "CONNECTED" : "WAITING FOR CLIENT";
}
}
