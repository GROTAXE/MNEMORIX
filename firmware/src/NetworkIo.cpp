#include "Network.h"
#include "Clock.h"
#include "Radio.h"
#ifndef MNX_HOST
#include "Hal.h"
#include <ArduinoJson.h>
#include <strings.h>
#endif

#ifdef MNX_HOST
namespace mnx {
bool startNetJob(const NetJob&) { return false; }
bool readNetJob(NetResult&) { return false; }
void cancelNetJob() {}
namespace radio { bool start(Job&) { return false; } }
}
#else
#include <Arduino.h>
#include <esp_system.h>
#include <freertos/queue.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ssl.h>
#include <mbedtls/sha256.h>
#include <atomic>
#include <cerrno>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <memory>

namespace mnx {
namespace {
QueueHandle_t results;
NetJob pending;
radio::Job* activeRadio=nullptr;
std::atomic<bool> running{false}, cancelled{false};

struct Socket {
    explicit Socket(int fd) : fd(fd) {}
    ~Socket() { if (fd >= 0) close(fd); }
    int fd;
};

bool before(uint32_t deadline) { return !cancelled && (!activeRadio || !activeRadio->cancel.load()) && int32_t(deadline - millis()) > 0; }

bool waitFor(int fd, bool read, uint32_t deadline) {
    while (before(deadline)) {
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(fd, &fds);
        timeval delay{0, 100000};
        const auto result = select(fd + 1, read ? &fds : nullptr, read ? nullptr : &fds, nullptr, &delay);
        if (result > 0) return true;
        if (result < 0 && errno != EINTR) return false;
    }
    return false;
}

bool resolve(const Endpoint& endpoint, sockaddr_in& address) {
    if (cancelled) return false;
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo* result = nullptr;
    if (getaddrinfo(endpoint.host, nullptr, &hints, &result) != 0 || !result) return false;
    address = *reinterpret_cast<sockaddr_in*>(result->ai_addr);
    freeaddrinfo(result);
    address.sin_port = htons(endpoint.port);
    return !cancelled;
}

bool connectTcp(const Socket& sock, const sockaddr_in& address, uint32_t deadline) {
    if (cancelled || sock.fd < 0 || fcntl(sock.fd, F_SETFL, O_NONBLOCK) < 0) return false;
    if (connect(sock.fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0) return true;
    if (errno != EINPROGRESS || !waitFor(sock.fd, false, deadline)) return false;
    int error = 0;
    socklen_t size = sizeof(error);
    return getsockopt(sock.fd, SOL_SOCKET, SO_ERROR, &error, &size) == 0 && !error;
}

int writeTls(void* context, const unsigned char* bytes, size_t count) {
    if (cancelled) return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    const int written = send(*static_cast<int*>(context), bytes, count, 0);
    if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return MBEDTLS_ERR_SSL_WANT_WRITE;
    return written < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : written;
}

int readTls(void* context, unsigned char* bytes, size_t count) {
    const int read = recv(*static_cast<int*>(context), bytes, count, 0);
    if (read < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return MBEDTLS_ERR_SSL_WANT_READ;
    return read < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : read;
}

bool waitTls(int code, int fd, uint32_t deadline) {
    if (code == MBEDTLS_ERR_SSL_WANT_READ) return waitFor(fd, true, deadline);
    if (code == MBEDTLS_ERR_SSL_WANT_WRITE) return waitFor(fd, false, deadline);
    return false;
}

int64_t certificateEpoch(const mbedtls_x509_time& boundary) {
    // Public roots can predate the application's supported clock range.
    if (boundary.year < MinYear && boundary.year >= 1950) return 1;
    if (boundary.year > MaxYear && boundary.year <= 9999) return EndEpoch;
    DateTime date;
    date.year = boundary.year; date.month = boundary.mon; date.day = boundary.day;
    date.hour = boundary.hour; date.minute = boundary.min; date.second = boundary.sec;
    int64_t epoch = 0;
    return toUtc(date, epoch) ? epoch : 0;
}

int verifyDates(void* context, mbedtls_x509_crt* cert, int, uint32_t* flags) {
    const auto reference = *static_cast<const int64_t*>(context);
    const auto start = certificateEpoch(cert->valid_from);
    const auto end = certificateEpoch(cert->valid_to);
    if (!certificateTimeValid(reference, start, end)) {
        if (!start || !end || reference < start) *flags |= MBEDTLS_X509_BADCERT_FUTURE;
        if (!start || !end || reference > end) *flags |= MBEDTLS_X509_BADCERT_EXPIRED;
    }
    return 0;
}

#include "RadioTrust.h"

struct Tls {
    mbedtls_ssl_context session;
    mbedtls_ssl_config config;
    mbedtls_x509_crt trust;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context random;
    int64_t verifyAt = 0;
    Tls() {
        mbedtls_ssl_init(&session);
        mbedtls_ssl_config_init(&config);
        mbedtls_x509_crt_init(&trust);
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&random);
    }
    ~Tls() {
        mbedtls_ssl_free(&session);
        mbedtls_ssl_config_free(&config);
        mbedtls_x509_crt_free(&trust);
        mbedtls_ctr_drbg_free(&random);
        mbedtls_entropy_free(&entropy);
    }
    bool connect(Socket& sock, const Endpoint& target, bool remote, uint32_t deadline, int64_t reference, const char* roots=nullptr);
    int get(Socket& sock, const Endpoint& target, const char* path, uint32_t deadline);
};

bool Tls::connect(Socket& sock, const Endpoint& target, bool remote, uint32_t deadline, int64_t reference, const char* roots) {
    const char* path = roots ? roots : remote ? "/sd/MNEMORIX/CONFIG/remote_ca.pem" : "/sd/MNEMORIX/CONFIG/local_ca.pem";
    constexpr size_t maxBytes = 8192;
    if (!before(deadline)) return false;
    FILE* file = fopen(path, "rb");
    int parsed;
    if (!file) {
        if (!roots || errno != ENOENT) return false;
        parsed = mbedtls_x509_crt_parse(&trust, RadioTrust, sizeof(RadioTrust));
    } else {
        std::unique_ptr<unsigned char[]> certificate(new(std::nothrow) unsigned char[maxBytes + 1]);
        if (!certificate) { fclose(file); return false; }
        const auto length = fread(certificate.get(), 1, maxBytes, file);
        const bool present = length && fgetc(file) == EOF && !ferror(file);
        fclose(file);
        certificate[length] = 0;
        constexpr char tag[] = "-----BEGIN CERTIFICATE-----";
        if (!present || length < sizeof(tag) || memcmp(certificate.get(), tag, sizeof(tag)-1)
            || memchr(certificate.get(), 0, length)) return false;
        parsed = mbedtls_x509_crt_parse(&trust, certificate.get(), length + 1);
    }
    if (parsed
        || mbedtls_ctr_drbg_seed(&random, mbedtls_entropy_func, &entropy, nullptr, 0)
        || mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT)) return false;
    mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_min_version(&config, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);
    verifyAt = reference;
    mbedtls_ssl_conf_verify(&config, verifyDates, &verifyAt);
    mbedtls_ssl_conf_ca_chain(&config, &trust, nullptr);
    mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &random);
    if (mbedtls_ssl_setup(&session, &config) || mbedtls_ssl_set_hostname(&session, target.host)) return false;
    mbedtls_ssl_set_bio(&session, &sock.fd, writeTls, readTls, nullptr);
    int result = 0;
    while (before(deadline)) {
        result = mbedtls_ssl_handshake(&session);
        if (!result) return mbedtls_ssl_get_verify_result(&session) == 0;
        if (!waitTls(result, sock.fd, deadline)) break;
    }
    return false;
}

int Tls::get(Socket& sock, const Endpoint& target, const char* path, uint32_t deadline) {
    char request[256];
    const int size = snprintf(request, sizeof(request), "GET %s HTTP/1.1\r\nHost: %s:%u\r\nAccept: application/json\r\nConnection: close\r\n\r\n",
        path, target.host, target.port);
    if (size <= 0 || size >= int(sizeof(request))) return 0;
    int offset = 0;
    while (offset < size && before(deadline)) {
        const int sent = mbedtls_ssl_write(&session, reinterpret_cast<const unsigned char*>(request + offset), size - offset);
        if (sent > 0) offset += sent;
        else if (!waitTls(sent, sock.fd, deadline)) return 0;
    }
    char line[128];
    offset = 0;
    while (offset < int(sizeof(line)) - 1 && before(deadline)) {
        const auto got = mbedtls_ssl_read(&session, reinterpret_cast<unsigned char*>(line + offset), sizeof(line) - 1 - offset);
        if (got > 0) {
            offset += got;
            if (memchr(line, '\n', offset)) {
                line[offset] = 0;
                const bool standard = !strncmp(line, "HTTP/1.1 ", 9) || !strncmp(line, "HTTP/1.0 ", 9);
                if (!standard || offset < 13 || line[9] < '1' || line[9] > '5' || line[10] < '0'
                    || line[10] > '9' || line[11] < '0' || line[11] > '9' || line[12] != ' ') return 0;
                return (line[9] - '0') * 100 + (line[10] - '0') * 10 + line[11] - '0';
            }
        } else if (!waitTls(got, sock.fd, deadline)) return 0;
    }
    return 0;
}

int request(const Endpoint& target, bool remote, const char* path, uint32_t deadline,
        const sockaddr_in& address, int64_t reference, NetResult& result) {
    Socket sock(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (!connectTcp(sock, address, deadline)) { result.error = NetError::Server; result.tcp = NetCheck::Fail; return 0; }
    result.tcp = NetCheck::Pass;
    Tls tls;
    if (!tls.connect(sock, target, remote, deadline, reference)) {
        result.error = NetError::Tls;
        result.tls = NetCheck::Fail;
        result.verifyFlags = mbedtls_ssl_get_verify_result(&tls.session);
        return 0;
    }
    result.tls = NetCheck::Pass;
    if (const auto* cert = mbedtls_ssl_get_peer_cert(&tls.session)) {
        unsigned char digest[32];
        if (!mbedtls_sha256_ret(cert->raw.p, cert->raw.len, digest, 0))
            for (unsigned i = 0; i < 8; ++i) snprintf(result.fingerprint + 2 * i, 3, "%02x", digest[i]);
    }
    return tls.get(sock, target, path, deadline);
}

NetResult probe(const NetJob& job, unsigned index) {
    NetResult result;
    result.candidate = index;
    const auto& endpoint = job.endpoint[index];
    sockaddr_in address{};
    if (!resolve(endpoint, address)) { result.error = NetError::Dns; result.dns = NetCheck::Fail; return result; }
    result.dns = NetCheck::Pass;
    result.health = request(endpoint, job.remote[index], "/api/v1/health", millis() + job.timeout * 1000, address, job.reference, result);
    if (result.tls != NetCheck::Pass) return result;
    result.https = result.health ? NetCheck::Pass : NetCheck::Fail;
    if (!result.health) { result.error = NetError::Server; return result; }
    NetResult capabilities;
    result.capabilities = request(endpoint, job.remote[index], "/api/v1/capabilities", millis() + job.timeout * 1000, address, job.reference, capabilities);
    result.protocol = NetCheck::Unavailable;
    return result;
}

NetResult clockSample(const NetJob& job, unsigned index) {
    NetResult result;
    result.candidate = index;
    sockaddr_in address{};
    if (!resolve(job.endpoint[index], address)) { result.error = NetError::Dns; result.dns = NetCheck::Fail; return result; }
    result.dns = NetCheck::Pass;
    Socket sock(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    if (cancelled || sock.fd < 0 || fcntl(sock.fd, F_SETFL, O_NONBLOCK) < 0
        || connect(sock.fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) < 0) { result.error = NetError::Server; return result; }
    unsigned char query[48] = {0x23};
    esp_fill_random(query + 40, 8);
    if (cancelled || send(sock.fd, query, sizeof(query), 0) != sizeof(query)) { result.error = NetError::Server; return result; }
    uint8_t response[48];
    const auto deadline = millis() + job.timeout * 1000;
    while (waitFor(sock.fd, true, deadline)) {
        const auto size = recv(sock.fd, response, sizeof(response), 0);
        if (size < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) break;
        if (size >= 48) {
            result.epoch = ntpEpoch(response, size, query + 40, job.reference);
            break;
        }
    }
    if (!result.epoch) result.error = NetError::Time;
    return result;
}

#include "RadioTransport.inc"

void worker(void*) {
    NetResult result;
    for (unsigned i = 0; i < pending.count && !cancelled; ++i) {
        result = pending.mode == NetJobMode::Clock ? clockSample(pending, i) : probe(pending, i);
        if (result.error == NetError::None || result.error == NetError::Tls) break;
    }
    if (cancelled) { result = {}; result.error = NetError::Cancel; }
    result.done = true;
    xQueueOverwrite(results, &result);
    running = false;
    vTaskDelete(nullptr);
}
}

bool startNetJob(const NetJob& job) {
    if (!job.count || job.count > 2 || running.exchange(true)) return false;
    if (!results) results = xQueueCreate(1, sizeof(NetResult));
    pending = job;
    cancelled = false;
    if (results && xTaskCreatePinnedToCore(worker, "mnx_net_io", 10240, nullptr, 1, nullptr, 0) == pdPASS) return true;
    running = false;
    return false;
}

bool readNetJob(NetResult& result) { return results && xQueueReceive(results, &result, 0) == pdPASS; }
void cancelNetJob() { cancelled = true; }

namespace radio {
bool start(Job& job) {
    if (running.exchange(true)) return false;
    cancelled=false;
    if (xTaskCreatePinnedToCore(radioWorker,"mnx_radio",10240,&job,1,nullptr,0)==pdPASS) return true;
    running=false;
    return false;
}
}

}
#endif
