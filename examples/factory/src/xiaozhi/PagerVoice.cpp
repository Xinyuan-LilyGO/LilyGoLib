// Xiaozhi provisioning, conversation and audio protocol from the T-Display Factory.
#include "../../factory_features.h"
#if FACTORY_HAS_XIAOZHI
#include "../../ui_define.h"
#include "PagerVoice.h"
#include "FactoryXiaozhiConfig.h"
#include "FactoryXiaozhiProtocol.h"
#include "FactoryXiaozhiInput.h"
#include "FactoryXiaozhiState.h"
#include "esp_websocket_client.h"
// The music player also links Opus. This archive uses private symbols and a
// PSRAM scratch allocator shared only by the two voice workers.
#define opus_encoder_create pager_opus_encoder_create
#define opus_encoder_ctl pager_opus_encoder_ctl
#define opus_encode pager_opus_encode
#define opus_encoder_destroy pager_opus_encoder_destroy
#define opus_decoder_create pager_opus_decoder_create
#define opus_decode pager_opus_decode
#define opus_decoder_destroy pager_opus_decoder_destroy
#include "opus.h"
#include <esp_wn_models.h>
#include <model_path.h>
#include <esp_mac.h>
#include <esp_heap_caps.h>
#include <algorithm>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_tls_errors.h>
#include <mbedtls/platform.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509.h>
#include <Preferences.h>
#include <cJSON.h>
#include <esp_system.h>
#include <freertos/event_groups.h>
#include <freertos/idf_additions.h>
#include <freertos/stream_buffer.h>
#include <atomic>
#include <memory>
#include <math.h>
#include <mqtt_client.h>
#include <WiFiUdp.h>
#include <mbedtls/aes.h>
#include <sys/time.h>
extern "C" const uint8_t pager_wake_model[];
extern const lv_font_t pager_voice_font;
extern void ui_wireless_enter(lv_obj_t *);
extern lv_group_t *app_g;
// Opus' bounded shared scratch arena is protected by codecLock.
extern "C" { extern char *pager_scratch_ptr; extern char *pager_global_stack; }

namespace PagerVoice {
namespace {
#if FACTORY_EMBED_ROTARY
lv_obj_t *micLabel = nullptr;
#if defined(ARDUINO_T_EMBED_PLUS_V2)
constexpr char BoardName[] = "lilygo-t-embed-plus-v2";
constexpr char UserAgent[] = "lilygo-t-embed-plus-v2/1.0.1";
#elif defined(ARDUINO_T_EMBED_PLUS)
constexpr char BoardName[] = "lilygo-t-embed-plus";
constexpr char UserAgent[] = "lilygo-t-embed-plus/1.0.1";
#else
constexpr char BoardName[] = "lilygo-t-embed";
constexpr char UserAgent[] = "lilygo-t-embed/1.0.1";
#endif
#else
constexpr char BoardName[] = "lilygo-t-vibe-pager";
constexpr char UserAgent[] = "lilygo-t-vibe-pager/1.0.1";
#endif
enum class Phase : uint8_t { Starting, Configuring, Offline, Binding, Idle, Connecting, Listening, Thinking, Speaking, Error };
struct ScreenState {
    Phase phase = Phase::Starting;
    uint32_t connectingSince = 0;
    char detail[160] = "正在启动本地语音唤醒";
    char activation[32] = {};
    char heard[240] = {}, reply[480] = {};
    char audioError[128] = {};
};
struct Packet {
    uint32_t epoch;
    uint16_t length;
    uint8_t bytes[FactoryXiaozhiProtocol::MaxPacket];
};
// Only the network worker accesses these buffers. Keep them off the TLS task
// stack, and allocate them in PSRAM only when audio is available.
struct NetworkAudioBuffers {
    Packet outgoing, incoming;
    uint8_t transmit[FactoryXiaozhiProtocol::MaxPacket+16];
    uint8_t receive[FactoryXiaozhiProtocol::MaxPacket+16];
};
NetworkAudioBuffers *networkAudio = nullptr;
constexpr int MicRate = 16000, FrameSamples = 960;
#if defined(ARDUINO_T_EMBED_PLUS) || defined(ARDUINO_T_EMBED_PLUS_V2)
constexpr int MicChannels = 1; // PDM, already started by the board at 16 kHz.
#else
constexpr int MicChannels = 2;
#endif
// ESP-IDF task stack sizes are bytes. The linked Xtensa SILK encoder alone
// reserves 9,504 bytes in silk_encode_frame_FIX, excluding its callers.
// Opus' PSRAM pseudostack does not cover these ordinary C local variables.
constexpr uint32_t MicStackBytes = 32768, SpeakerStackBytes = 16384;
std::atomic<bool> armed{false}, foreground{false}, wakeRequested{false}, talkRequested{false};
std::atomic<bool> dialog{false}, capture{false}, speaking{false}, abortRequested{false};
std::atomic<bool> connected{false}, hello{false}, ttsStopped{false}, streamFault{false}, captureDone{false};
std::atomic<bool> micReady{false}, wakeReady{false}, hardwareFailed{false};
std::atomic<bool> inputFault{false}, cueRequested{false}, cuePlaying{false};
// Only the foreground LED timer drives the strips. Audio workers publish levels.
std::atomic<uint32_t> ledMicLevel{0}, ledSpeakerLevel{0};
std::atomic<uint32_t> uploadedFrames{0}, receivedFrames{0}, playedFrames{0};
std::atomic<bool> retryConfiguration{false}, audioStarted{false};
std::atomic<bool> connectTimedOut{false}, subscribed{false};
std::atomic<int> serverRate{24000};
std::atomic<uint32_t> epoch{0};
std::atomic<uint32_t> releaseRequest{0}, managerReleased{0};
portMUX_TYPE uiLock = portMUX_INITIALIZER_UNLOCKED;
ScreenState shared;
QueueHandle_t outgoing = nullptr, incoming = nullptr;
StaticQueue_t outgoingControl, incomingControl;
uint8_t *outgoingStorage = nullptr, *incomingStorage = nullptr;
SemaphoreHandle_t codecLock = nullptr;
esp_websocket_client_handle_t websocket = nullptr; // Manager task owns lifecycle.
FactoryXiaozhiProtocol::Message message; // WebSocket callback owns assembly.
lv_obj_t *page = nullptr, *parentTile = nullptr, *backButton = nullptr;
lv_obj_t *detailLabel = nullptr, *heardLabel = nullptr, *replyLabel = nullptr, *actionLabel = nullptr;
bool initialized = false, wifiPage = false, resumeOnMenu = false;
lv_timer_t *watch = nullptr;
SemaphoreHandle_t audioMutex = xSemaphoreCreateMutex();
bool codecOpen = false, externalAudio = false;
bool externalPlayback = false;
int externalBits = 0, externalChannels = 0, externalRate = 0, externalLane = 0, samplePhase = 0;
StreamBufferHandle_t wakeSamples = nullptr;
bool sleeping = false, wantWifi = false, actionPending = false, backPending = false, micPending = false;
bool autoTalk = false;
bool queuedTalk = false;
uint32_t queuedSince = 0;
std::atomic<bool> captureAllowed{false};
thread_local bool internalAudioCall = false;
const esp_wn_iface_t *wakeNet = nullptr;
model_iface_data_t *wakeModel = nullptr;
int protocolVersion = 1;
char sessionId[128] = {};
String serverUrl, serverToken, clientId, deviceId;
Preferences settings;
bool provisioned = false;
std::atomic<bool> serviceReady{false};
bool useMqtt = false;
String mqttEndpoint, mqttId, mqttUsername, mqttPassword, mqttTopic, mqttSubscription;
int mqttKeepalive = 240;
esp_mqtt_client_handle_t mqtt = nullptr;
WiFiUDP udp;
IPAddress udpPeer;
char udpHost[128] = {};
uint16_t udpPort = 0;
uint8_t udpKey[16] = {}, udpNonce[16] = {};
uint32_t sendSequence = 0, receiveSequence = 0;
mbedtls_aes_context aes;
bool wakeBegin()
{
    static srmodel_list_t *models = srmodel_load(pager_wake_model);
    if (!models) return false;
    char *name = esp_srmodel_filter(models, ESP_WN_PREFIX, "nihaoxiaozhi");
    if (!name) return false;
    wakeNet = esp_wn_handle_from_name(name);
    if (wakeNet && !wakeModel) wakeModel = wakeNet->create(name, DET_MODE_90);
    return wakeModel && wakeNet->get_samp_rate(wakeModel) == MicRate && wakeNet->get_channel_num(wakeModel) == 1;
}

// The Pager opens both directions on its ES8311. T-Embed has two I2S ports.
bool openAudioLocked()
{
#if FACTORY_EMBED_ROTARY
    if (hw_player_running() || !instance.isDeviceOnline(HW_CODEC_ONLINE)) return false;
    auto *input = instance.getAudioInput();
    if (!input->open(16, MicChannels, MicRate)) return false;
    if (instance.getAudioOutput()->open(16, 2, MicRate)) return true;
    input->close();
    return false;
#else
    return instance.getAudioOutput()->open(16, 2, MicRate);
#endif
}

void closeCodecLocked()
{
    if (!codecOpen) return;
    internalAudioCall = true;
    instance.getAudioOutput()->close();
#if FACTORY_EMBED_ROTARY
    instance.getAudioInput()->close();
#endif
    internalAudioCall = false;
    codecOpen = false;
    micReady.store(false);
}

void allowCapture(bool allow)
{
    captureAllowed.store(allow);
    if (!allow && audioMutex) {
        xSemaphoreTake(audioMutex, portMAX_DELAY);
        closeCodecLocked();
        xSemaphoreGive(audioMutex);
        wakeRequested.store(false);
    }
}

// Convert the foreground app's microphone PCM to WakeNet's mono 16 kHz stream.
// audioMutex serializes format changes, the producer and the detector's reads.
void queueWakeSamples(const int16_t *pcm, size_t frames)
{
    if (externalChannels == 2) {
        const size_t sampleCount = std::min(frames, size_t(256));
        const auto left = FactoryXiaozhiInput::measure(pcm, sampleCount, 0);
        const auto right = FactoryXiaozhiInput::measure(pcm, sampleCount, 1);
        const int lane = FactoryXiaozhiInput::select(left, right, externalLane);
        if (lane >= 0) externalLane = lane;
    }
    int16_t part[128];
    size_t used = 0;
    for (size_t i = 0; i < frames; ++i) {
        samplePhase += MicRate;
        while (samplePhase >= externalRate) {
            samplePhase -= externalRate;
            part[used++] = pcm[i * externalChannels + externalLane];
            if (used == 128) {
                xStreamBufferSend(wakeSamples, part, sizeof(part), 0);
                used = 0;
            }
        }
    }
    if (used) xStreamBufferSend(wakeSamples, part, used * sizeof(int16_t), 0);
}

bool canBorrowInput()
{
    return externalAudio && wakeSamples && !foreground.load() && captureAllowed.load() &&
           armed.load() && externalBits == 16 && (externalChannels == 1 || externalChannels == 2) &&
           externalRate >= 8000 && externalRate <= 96000;
}

template<size_t N> void copy(char (&target)[N], const char *value) {
    if (!value) value = "";
    size_t count = strnlen(value, N - 1);
    if (value[count]) while (count && (uint8_t(value[count]) & 0xc0) == 0x80) --count;
    memcpy(target, value, count); target[count] = 0;
}
void status(Phase phase, const char *detail) {
    const uint32_t now = millis();
    portENTER_CRITICAL(&uiLock);
    if (phase == Phase::Configuring || (phase == Phase::Connecting && shared.phase != phase))
        shared.connectingSince = now;
    shared.phase = phase; copy(shared.detail, detail);
    portEXIT_CRITICAL(&uiLock);
}
void audioError(const char *detail) {
    portENTER_CRITICAL(&uiLock); copy(shared.audioError,detail); portEXIT_CRITICAL(&uiLock);
    if (!*detail) return;
    Serial.printf("[Xiaozhi] Audio: %s; internal=%u largest=%u PSRAM=%u\n",detail,
        heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),ESP.getFreePsram());
}
const char *field(const cJSON *object, const char *key) {
    const auto *item = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsString(item) ? item->valuestring : "";
}
int number(const cJSON *object, const char *key, int fallback) {
    const auto *item = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsNumber(item) ? item->valueint : fallback;
}
void micTask(void *) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    bool wakeOk = wakeBegin();
    int chunk = wakeOk ? wakeNet->get_samp_chunksize(wakeModel) : 512;
    if (chunk <= 0 || chunk > 2048) { wakeOk = false; chunk = 512; }
    wakeReady.store(wakeOk);
    if (!wakeOk) audioError("唤醒词不可用，仍可手动对话");
    Serial.printf("[Xiaozhi] WakeNet=%s, chunk=%d, heap=%u, PSRAM=%u\n",
        wakeOk ? "ready" : "unavailable", chunk, ESP.getFreeHeap(), ESP.getFreePsram());
    std::unique_ptr<int16_t[]> raw(new (std::nothrow) int16_t[chunk * 2]);
    std::unique_ptr<int16_t[]> mono(new (std::nothrow) int16_t[chunk]);
    std::unique_ptr<int16_t[]> frame(new (std::nothrow) int16_t[FrameSamples]);
    std::unique_ptr<Packet> packetStorage(new (std::nothrow) Packet{});
    int error = 0;
    xSemaphoreTake(codecLock, portMAX_DELAY);
    OpusEncoder *encoder = opus_encoder_create(MicRate, 1, OPUS_APPLICATION_VOIP, &error);
    if (encoder) {
        opus_encoder_ctl(encoder, OPUS_SET_BITRATE(24000));
        opus_encoder_ctl(encoder, OPUS_SET_COMPLEXITY(0));
        opus_encoder_ctl(encoder, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
    }
    xSemaphoreGive(codecLock);
    if (!raw || !mono || !frame || !packetStorage || !encoder) {
        audioError("语音内存不足，请重启");
        wakeReady.store(false); hardwareFailed.store(true);
        if (encoder) { xSemaphoreTake(codecLock, portMAX_DELAY); opus_encoder_destroy(encoder); xSemaphoreGive(codecLock); }
        raw.reset(); mono.reset(); frame.reset(); packetStorage.reset();
        vTaskDeleteWithCaps(nullptr); return;
    }
    bool running = false;
    int frameUsed = 0;
    uint32_t recordingEpoch = 0, started = 0, lastSpeech = 0;
    bool heardSpeech = false;
    Packet &packet = *packetStorage;
    uint32_t lastDiagnostic = 0;
    uint32_t badSamples = 0, goodSamples = 0, discardSamples = MicRate / 5;
    unsigned readFailures = 0;
    int activeLane = 0;
    enum class WakeInput { Paused, PagerMic, SharedMic };
    WakeInput wakeInput = WakeInput::Paused;
    int wakeWarmup = 0;
    auto detectWake = [&](WakeInput source) {
        if (!wakeOk) return;
        // ESP-SR 2.4.6's WakeNet9 clean() faults in dl_convq_queue_bzero
        // for this single-channel model. Feed actual frames to the existing
        // detector and ignore hits during the first second of each stream.
        if (wakeInput != source) {
            wakeInput = source;
            wakeWarmup = MicRate;
        }
        const auto result = wakeNet->detect(wakeModel, mono.get());
        if (wakeWarmup > 0) {
            wakeWarmup -= chunk;
            if (wakeWarmup <= 0) Serial.println("[Xiaozhi] Wake detection active");
        } else if (result == WAKENET_DETECTED) {
            wakeRequested.store(true);
            Serial.println("[Xiaozhi] Wake word detected");
        }
    };
    for (;;) {
        xSemaphoreTake(audioMutex, portMAX_DELAY);
        if (externalAudio && canBorrowInput() && wakeOk) {
            if (externalPlayback) {
                // The pager codec opens both ADC and DAC on the same clock. During
                // playback we can read the ADC. Recording apps supply their own samples.
                const int frames = std::min(chunk, 256);
                internalAudioCall = true;
                const int got = instance.getAudioInput()->read(reinterpret_cast<uint8_t *>(raw.get()),
                                                              frames * externalChannels * 2);
                internalAudioCall = false;
                if (got > 0) queueWakeSamples(raw.get(), got / (externalChannels * 2));
            }
            const size_t needed = chunk * sizeof(int16_t);
            const bool filled = xStreamBufferBytesAvailable(wakeSamples) >= needed &&
                xStreamBufferReceive(wakeSamples, mono.get(), needed, 0) == needed;
            xSemaphoreGive(audioMutex);
            if (filled) detectWake(WakeInput::SharedMic);
            vTaskDelay(pdMS_TO_TICKS(2));
            continue;
        }
        if (!armed.load() || !captureAllowed.load() || externalAudio) {
            closeCodecLocked();
            xSemaphoreGive(audioMutex);
            wakeInput = WakeInput::Paused;
            running = false;
            vTaskDelay(pdMS_TO_TICKS(30));
            continue;
        }
        if (!codecOpen) {
            internalAudioCall = true;
            codecOpen = openAudioLocked();
            internalAudioCall = false;
            running = false;
        }
        if (!codecOpen) {
            xSemaphoreGive(audioMutex);
            if (!hardwareFailed.exchange(true)) audioError("无法打开音频，请检查麦克风");
            vTaskDelay(pdMS_TO_TICKS(350));
            continue;
        }
        if (!running) {
            micReady.store(true);
            if (hardwareFailed.exchange(false)) audioError("");
            running = true;
            wakeInput = WakeInput::Paused;
            discardSamples = MicRate / 5; badSamples = goodSamples = 0;
        }
        const size_t wanted = chunk * MicChannels * sizeof(int16_t);
        if (speaking.load() || cuePlaying.load()) {
            wakeInput = WakeInput::Paused;
            discardSamples = MicRate / 5;
            xSemaphoreGive(audioMutex);
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        internalAudioCall = true;
        const int bytes = instance.getAudioInput()->read(reinterpret_cast<uint8_t *>(raw.get()), wanted);
        internalAudioCall = false;
        xSemaphoreGive(audioMutex);
        const esp_err_t readResult = bytes == static_cast<int>(wanted) ? ESP_OK : ESP_FAIL;
        if (readResult != ESP_OK || bytes != wanted) {
            wakeInput = WakeInput::Paused;
            frameUsed = 0; goodSamples = 0;
            if (++readFailures >= 6) {
                inputFault.store(true);
                if (capture.load()) streamFault.store(true);
            }
            if (millis()-lastDiagnostic >= 5000) {
                lastDiagnostic = millis();
                Serial.printf("[Xiaozhi] mic read error=%s bytes=%u/%u\n",esp_err_to_name(readResult),unsigned(bytes),unsigned(wanted));
            }
            vTaskDelay(1); continue;
        }
        readFailures = 0;
        // Drain power/clock startup data and the local speaker cue before wake
        // detection; sleeping alone would leave those samples in the DMA queue.
        if (cuePlaying.load()) discardSamples = MicRate / 5;
        if (discardSamples) {
            discardSamples = discardSamples > unsigned(chunk) ? discardSamples-chunk : 0;
            frameUsed = 0; continue;
        }
        const auto left = FactoryXiaozhiInput::measure(raw.get(),chunk,0,MicChannels);
        const auto right = FactoryXiaozhiInput::measure(raw.get(),chunk,1,MicChannels);
        const int lane = FactoryXiaozhiInput::select(left,right,activeLane);
        if (millis()-lastDiagnostic >= 5000) {
            lastDiagnostic = millis();
            Serial.printf("[Xiaozhi] mic=%s levelL=%u levelR=%u acL=%u acR=%u dcL=%ld dcR=%ld spanL=%u spanR=%u lane=%d stack_free=%u/%u\n",
                capture.load() ? "recording" : dialog.load() ? "dialog" : "wake",
                unsigned(left.absolute),unsigned(right.absolute),unsigned(left.ac),unsigned(right.ac),
                long(left.dc),long(right.dc),unsigned(left.span),unsigned(right.span),lane,
                unsigned(uxTaskGetStackHighWaterMark(nullptr)),unsigned(MicStackBytes));
        }
        if (lane < 0) {
            goodSamples = 0; frameUsed = 0;
            badSamples += unsigned(chunk);
            if (badSamples >= unsigned(MicRate)) {
                badSamples = MicRate;
                wakeInput = WakeInput::Paused;
                if (!inputFault.exchange(true)) Serial.println("[Xiaozhi] Microphone has no valid PCM signal");
                if (capture.load()) streamFault.store(true);
            }
            vTaskDelay(1); continue;
        }
        activeLane = lane; badSamples = 0;
        goodSamples += unsigned(chunk);
        if (goodSamples >= unsigned(MicRate / 5)) {
            goodSamples = MicRate / 5;
            if (inputFault.exchange(false)) {
                Serial.println("[Xiaozhi] Microphone signal recovered");
                portENTER_CRITICAL(&uiLock);
                if (shared.phase == Phase::Error && !strcmp(shared.detail,"麦克风无有效信号，请检查麦克风")) {
                    shared.phase = Phase::Idle; copy(shared.detail,"麦克风收音已恢复，可重新唤醒");
                }
                portEXIT_CRITICAL(&uiLock);
            }
        }
        if (inputFault.load()) { frameUsed = 0; continue; }
        for (int i = 0; i < chunk; ++i) mono[i] = raw[MicChannels*i+lane];
        if (!dialog.load()) {
            frameUsed = 0;
            if (!wakeRequested.load()) detectWake(WakeInput::PagerMic);
            vTaskDelay(1); // WakeNet must leave time for touch/UI even if DMA is full.
            continue;
        }
        wakeInput = WakeInput::Paused;
        if (!capture.load() || speaking.load() || !foreground.load()) { frameUsed = 0; continue; }
        const uint32_t currentEpoch = epoch.load();
        if (recordingEpoch != currentEpoch) {
            recordingEpoch = currentEpoch; frameUsed = 0; heardSpeech = false; started = lastSpeech = millis();
            xSemaphoreTake(codecLock, portMAX_DELAY); opus_encoder_ctl(encoder, OPUS_RESET_STATE); xSemaphoreGive(codecLock);
        }
        const uint32_t energy = lane ? right.ac : left.ac;
        ledMicLevel.store(energy);
        if (energy > 300) { heardSpeech = true; lastSpeech = millis(); }
        for (int i = 0; i < chunk; ++i) {
            frame[frameUsed++] = mono[i];
            if (frameUsed != FrameSamples) continue;
            packet.epoch = currentEpoch;
            xSemaphoreTake(codecLock, portMAX_DELAY);
            const int n = opus_encode(encoder, frame.get(), FrameSamples, packet.bytes, sizeof(packet.bytes));
            xSemaphoreGive(codecLock);
            frameUsed = 0;
            if (n > 0) {
                packet.length = n;
                if (xQueueSend(outgoing, &packet, 0) != pdTRUE) streamFault.store(true);
            } else streamFault.store(true);
        }
        if ((heardSpeech && millis() - lastSpeech > 900) || millis() - started > (heardSpeech ? 20000u : 10000u)) {
            capture.store(false); captureDone.store(true); frameUsed = 0;
        }
    }
}

// Decode at the rate negotiated by the server. The shared capture/playback clock stays at 16 kHz.
bool playPcm(const int16_t *pcm, int samples, int rate)
{
    int16_t stereo[160 * 2];
    uint32_t levelSum = 0;
    for (int i = 0; i < samples; i += 16) levelSum += abs(int(pcm[i]));
    ledSpeakerLevel.store(levelSum / ((samples + 15) / 16));
    const int frames = samples * MicRate / rate;
    for (int start = 0; start < frames; start += 160) {
        if (!foreground.load() || abortRequested.load()) return false;
        const int count = std::min(160, frames - start);
        for (int i = 0; i < count; ++i) {
            const int pos = (start + i) * rate;
            const int a = pos / MicRate, frac = pos % MicRate;
            const int b = std::min(a + 1, samples - 1);
            stereo[2*i] = stereo[2*i+1] = (int32_t(pcm[a]) * (MicRate-frac) + int32_t(pcm[b]) * frac) / MicRate;
        }
        xSemaphoreTake(audioMutex, portMAX_DELAY);
        const int bytes = count * sizeof(int16_t) * 2;
        const int result = codecOpen ? instance.getAudioOutput()->write(
            reinterpret_cast<const uint8_t *>(stereo), bytes) : -1;
        xSemaphoreGive(audioMutex);
#if FACTORY_EMBED_ROTARY
        if (result != bytes) return false;
#else
        if (result != ESP_CODEC_DEV_OK) return false;
#endif
    }
    return true;
}

void speakerTask(void *)
{
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    OpusDecoder *decoder = nullptr;
    int decoderRate = 0;
    uint32_t decoderEpoch = 0;
    std::unique_ptr<int16_t[]> pcm(new (std::nothrow) int16_t[5760]);
    std::unique_ptr<Packet> storage(new (std::nothrow) Packet{});
    for (;;) {
        if (!pcm || !storage) {
            audioError("播放缓冲内存不足，请重启");
            pcm.reset(); storage.reset();
            vTaskDeleteWithCaps(nullptr); return;
        }
        if (!foreground.load() || abortRequested.load()) { vTaskDelay(pdMS_TO_TICKS(20)); continue; }
        if (micReady.load() && cueRequested.exchange(false) && !dialog.load()) {
            cuePlaying.store(true);
            for (int i = 0; i < 3200; ++i) {
                const int pos = i % 1600;
                const float gain = pos < 1280 ? std::min(1.0f, std::min(pos,1280-pos)/160.0f) : 0.0f;
                pcm[i] = sinf(2 * PI * (i < 1600 ? 660 : 880) * pos / MicRate) * 3600 * gain;
            }
            playPcm(pcm.get(), 3200, MicRate);
            cuePlaying.store(false);
        }
        Packet &packet = *storage;
        if (xQueueReceive(incoming, &packet, pdMS_TO_TICKS(15)) != pdTRUE) continue;
        if (!dialog.load() || packet.epoch != epoch.load()) continue;
        const int rate = serverRate.load();
        xSemaphoreTake(codecLock, portMAX_DELAY);
        if (rate != decoderRate || decoderEpoch != packet.epoch || !decoder) {
            if (decoder) opus_decoder_destroy(decoder);
            int error;
            decoder = opus_decoder_create(rate, 1, &error);
            decoderRate = rate; decoderEpoch = packet.epoch;
        }
        int count = decoder ? opus_decode(decoder, packet.bytes, packet.length, pcm.get(), 5760, 0) : -1;
        xSemaphoreGive(codecLock);
        if (count <= 0 || !playPcm(pcm.get(), count, rate)) streamFault.store(true);
        else ++playedFrames;
    }
}

void handleJson(const char *text,size_t length);
void mqttEvent(void *,esp_event_base_t,int32_t event,void *arg) {
    auto *data = static_cast<esp_mqtt_event_handle_t>(arg);
    if (event == MQTT_EVENT_CONNECTED) { connected.store(true); return; }
    if (event == MQTT_EVENT_SUBSCRIBED) { subscribed.store(true); return; }
    if (event == MQTT_EVENT_DISCONNECTED || event == MQTT_EVENT_ERROR) {
        connected.store(false);
        if (dialog.load() && !hello.load()) streamFault.store(true);
        if (event == MQTT_EVENT_ERROR) {
            streamFault.store(true);
            if (data && data->error_handle) {
                const auto &err = *data->error_handle;
                Serial.printf("[Xiaozhi] MQTT error: TLS=%d stack=%d verify=0x%x broker=%d errno=%d\n",
                    err.esp_tls_last_esp_err,err.esp_tls_stack_err,err.esp_tls_cert_verify_flags,
                    err.connect_return_code,err.esp_transport_sock_errno);
            }
        }
        return;
    }
    if (event != MQTT_EVENT_DATA || !dialog.load() || data->total_data_len<0 || data->data_len<0 || data->current_data_offset<0) return;
    if (message.append(1,data->total_data_len,data->current_data_offset,data->data,data->data_len))
        handleJson(reinterpret_cast<char *>(message.bytes),message.used);
}
void websocketEvent(void *, esp_event_base_t, int32_t event, void *arg) {
    if (event == WEBSOCKET_EVENT_CONNECTED) { connected.store(true); return; }
    if (event == WEBSOCKET_EVENT_DISCONNECTED || event == WEBSOCKET_EVENT_CLOSED || event == WEBSOCKET_EVENT_ERROR) {
        if (dialog.load() && !hello.load()) streamFault.store(true);
        if (event == WEBSOCKET_EVENT_ERROR && arg) {
            const auto &err = static_cast<esp_websocket_event_data_t *>(arg)->error_handle;
            Serial.printf("[Xiaozhi] WebSocket error: HTTP=%d TLS=%d verify=0x%x errno=%d\n",
                err.esp_ws_handshake_status_code,err.esp_tls_last_esp_err,err.esp_tls_cert_verify_flags,err.esp_transport_sock_errno);
        }
        connected.store(false); hello.store(false); return;
    }
    if (event != WEBSOCKET_EVENT_DATA || !dialog.load()) return;
    const auto *data = static_cast<esp_websocket_event_data_t *>(arg);
    if (data->op_code != 1 && data->op_code != 2) return;
    if (data->payload_len < 0 || data->payload_offset < 0 || data->data_len < 0) return;
    if (!message.append(data->op_code, data->payload_len, data->payload_offset, data->data_ptr, data->data_len)) return;
    if (message.opcode == 2) {
        const uint8_t *payload = nullptr; size_t length = 0;
        if (!hello.load() || !FactoryXiaozhiProtocol::audioPayload(message.bytes, message.used, protocolVersion, payload, length)) {
            streamFault.store(true); return;
        }
        Packet packet; packet.epoch = epoch.load(); packet.length = length; memcpy(packet.bytes, payload, length);
        speaking.store(true); capture.store(false);
        while (dialog.load() && foreground.load() && !abortRequested.load())
            if (xQueueSend(incoming, &packet, pdMS_TO_TICKS(20)) == pdTRUE) { ++receivedFrames; break; }
        return;
    }
    handleJson(reinterpret_cast<char *>(message.bytes),message.used);
}
void handleJson(const char *text,size_t length) {
    cJSON *root = cJSON_ParseWithLength(text,length+1);
    const char *type = field(root, "type");
    if (!strcmp(type, "hello") && !hello.load()) {
        const auto *params = cJSON_GetObjectItemCaseSensitive(root, "audio_params");
        const int rate = number(params, "sample_rate", 24000);
        const char *format = field(params, "format");
        if (strcmp(field(root,"transport"),useMqtt ? "udp" : "websocket") || (*format && strcmp(format,"opus")) ||
            (rate != 8000 && rate != 12000 && rate != 16000 && rate != 24000 && rate != 48000) ||
            number(params,"channels",1) != 1 || !*field(root,"session_id")) streamFault.store(true);
        else {
            bool valid = true;
            if (useMqtt) {
                const auto *channel = cJSON_GetObjectItemCaseSensitive(root,"udp");
                const int port = number(channel,"port",0);
                const char *host = field(channel,"server");
                valid = *host && strlen(host)<sizeof(udpHost) && port>0 && port<65536 &&
                    FactoryXiaozhiProtocol::hex16(field(channel,"key"),udpKey) &&
                    FactoryXiaozhiProtocol::hex16(field(channel,"nonce"),udpNonce);
                if (valid) { copy(udpHost,host); udpPort = port; }
            }
            if (valid) { copy(sessionId, field(root,"session_id")); serverRate.store(rate); hello.store(true); }
            else streamFault.store(true);
        }
    } else if (!strcmp(type, "stt")) {
        Serial.printf("[Xiaozhi] STT received: %u bytes\n",unsigned(strlen(field(root,"text"))));
        portENTER_CRITICAL(&uiLock); copy(shared.heard, field(root,"text")); portEXIT_CRITICAL(&uiLock);
    } else if (!strcmp(type, "tts")) {
        const char *state = field(root,"state");
        if (!strcmp(state,"start") || !strcmp(state,"stop")) Serial.printf("[Xiaozhi] TTS %s\n",state);
        if (!strcmp(state,"start")) { capture.store(false); speaking.store(true); ttsStopped.store(false); status(Phase::Speaking,"小智正在回答"); }
        else if (!strcmp(state,"stop")) ttsStopped.store(true);
        else if (!strcmp(state,"sentence_start")) {
            portENTER_CRITICAL(&uiLock); copy(shared.reply, field(root,"text")); portEXIT_CRITICAL(&uiLock);
        }
    } else if (!strcmp(type,"goodbye")) {
        if (hello.load()) abortRequested.store(true);
        else streamFault.store(true);
    }
    else if (!strcmp(type,"error")) { status(Phase::Error,"服务返回错误，请稍后重试"); streamFault.store(true); }
    cJSON_Delete(root);
}

struct ConfigResponse {
    String &body;
    esp_err_t error = ESP_OK;
};

esp_err_t readConfigResponse(esp_http_client_event_t *event) {
    if (event->event_id != HTTP_EVENT_ON_DATA || event->data_len <= 0) return ESP_OK;
    auto &response = *static_cast<ConfigResponse *>(event->user_data);
    if (response.error != ESP_OK) return response.error;
    const size_t length = event->data_len;
    if (length > 16384 - response.body.length()) response.error = ESP_ERR_INVALID_SIZE;
    else if (!response.body.concat(static_cast<const char *>(event->data), length)) response.error = ESP_ERR_NO_MEM;
    return response.error;
}

void configConnectionError(esp_err_t result, esp_http_client_handle_t client) {
    int tls = 0, flags = 0;
    const int sock = client ? esp_http_client_get_errno(client) : 0;
    const esp_err_t transport = client ? esp_http_client_get_and_clear_last_tls_error(client, &tls, &flags) : ESP_OK;
    // ESP-TLS can return the positive magnitude of an mbedTLS error.
    const int mbedtlsError = tls > 0 ? -tls : tls;
    const char *detail = "网络请求失败，稍后自动重试";
    if (WiFi.status() != WL_CONNECTED) detail = "Wi-Fi 已断开，请重新联网";
    else if (transport == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME) detail = "DNS 解析失败，请检查 Wi-Fi 网络";
    else if (flags & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE)) detail = "TLS 证书日期校验失败，请检查系统时间";
    else if (flags || mbedtlsError == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) detail = "TLS 证书校验失败，请检查网络";
    else if (result == ESP_ERR_NO_MEM || mbedtlsError == MBEDTLS_ERR_SSL_ALLOC_FAILED) detail = "HTTPS 连接可用内存不足，稍后重试";
    else if (result == ESP_ERR_INVALID_SIZE) detail = "官方配置响应超过 16 KiB";
    else if (transport == ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT || sock == ETIMEDOUT ||
             result == ESP_ERR_TIMEOUT || result == ESP_ERR_HTTP_READ_TIMEOUT) detail = "连接小智服务超时，稍后自动重试";
    else if (tls || transport == ESP_ERR_MBEDTLS_SSL_HANDSHAKE_FAILED) detail = "TLS 握手失败，稍后自动重试";
    else if (result == ESP_ERR_HTTP_CONNECT) detail = "无法连接小智服务器，请检查网络";
    Serial.printf("[Xiaozhi] HTTPS failed: http_client=%s transport=%s mbedtls=%d verify=0x%x errno=%d "
                  "ip=%s dns=%s rssi=%d utc=%lld heap=%u largest=%u psram_largest=%u\n",
                  esp_err_to_name(result), esp_err_to_name(transport), tls, flags, sock,
                  WiFi.localIP().toString().c_str(), WiFi.dnsIP().toString().c_str(), int(WiFi.RSSI()),
                  static_cast<long long>(time(nullptr)), heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                  heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                  heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    status(Phase::Error, detail);
}

int post(const String &url, const String &body, String &reply) {
    reply.clear();
    ConfigResponse response{reply};
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.method = HTTP_METHOD_POST;
    config.transport_type = HTTP_TRANSPORT_OVER_SSL;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.timeout_ms = 15000;
    config.disable_auto_redirect = true;
    config.user_agent = UserAgent;
    config.event_handler = readConfigResponse;
    config.user_data = &response;
    auto client = esp_http_client_init(&config);
    if (!client) { configConnectionError(ESP_ERR_NO_MEM, nullptr); return 0; }
    const struct { const char *key, *value; } headers[] = {
        {"Activation-Version", "1"}, {"Device-Id", deviceId.c_str()}, {"Client-Id", clientId.c_str()},
        {"Accept-Language", "zh-CN"}, {"Content-Type", "application/json"}
    };
    esp_err_t result = esp_http_client_set_post_field(client, body.c_str(), body.length());
    for (const auto &header : headers) {
        if (result != ESP_OK) break;
        result = esp_http_client_set_header(client, header.key, header.value);
    }
    if (result == ESP_OK) result = esp_http_client_perform(client);
    if (response.error != ESP_OK) result = response.error;
    int code = 0;
    if (result == ESP_OK) code = esp_http_client_get_status_code(client);
    else configConnectionError(result, client);
    esp_http_client_cleanup(client);
    return code;
}
String encoded(cJSON *root) {
    char *json = cJSON_PrintUnformatted(root);
    String result(json ? json : "{}"); cJSON_free(json); cJSON_Delete(root); return result;
}
bool validServer(const String &value) {
    return value.length() < 512 && (value.startsWith("wss://") || value.startsWith("ws://")) &&
        value.indexOf('\r') < 0 && value.indexOf('\n') < 0;
}
bool configureServer() {
    if (*FactoryXiaozhiServer) {
        useMqtt = false;
        serverUrl = FactoryXiaozhiServer; serverToken = FactoryXiaozhiToken; protocolVersion = 1;
        provisioned = validServer(serverUrl); serviceReady.store(provisioned);
        if (!provisioned) status(Phase::Error,"WebSocket 地址无效");
        return provisioned;
    }
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root,"version",2); cJSON_AddStringToObject(root,"mac_address",deviceId.c_str());
    cJSON_AddStringToObject(root,"uuid",clientId.c_str()); cJSON_AddStringToObject(root,"language","zh-CN");
    cJSON_AddStringToObject(root,"chip_model_name","esp32s3");
    cJSON_AddNumberToObject(root,"flash_size",ESP.getFlashChipSize());
    cJSON_AddNumberToObject(root,"minimum_free_heap_size",ESP.getMinFreeHeap());
    cJSON *app = cJSON_AddObjectToObject(root,"application");
    cJSON_AddStringToObject(app,"name","Factory"); cJSON_AddStringToObject(app,"version","1.0.1");
    cJSON_AddStringToObject(app,"idf_version",esp_get_idf_version());
    cJSON *board = cJSON_AddObjectToObject(root,"board");
    cJSON_AddStringToObject(board,"type",BoardName);
    cJSON_AddStringToObject(board,"name",BoardName);
    cJSON_AddStringToObject(board,"manufacturer","lilygo");
    cJSON *protocol = cJSON_AddObjectToObject(root,"protocol");
    cJSON *features = cJSON_AddObjectToObject(protocol,"features");
    cJSON_AddBoolToObject(features,"mcp",false); cJSON_AddBoolToObject(features,"aec",false);
    cJSON_AddBoolToObject(features,"udp_probe",false);
    String response;
    const int codeStatus = post(FactoryXiaozhiOta, encoded(root), response);
    if (!codeStatus) return false;
    if (codeStatus != 200) {
        Serial.printf("[Xiaozhi] Provisioning HTTP status: %d\n", codeStatus);
        char detail[128]; snprintf(detail,sizeof(detail),"官方配置请求失败（HTTP %d），请重试",codeStatus);
        status(Phase::Error,detail); return false;
    }
    root = cJSON_Parse(response.c_str());
    if (!root) { status(Phase::Error,"服务配置解析失败"); return false; }
    const auto *serverTime = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(root,"server_time"),"timestamp");
    if (cJSON_IsNumber(serverTime) && serverTime->valuedouble > 1700000000000.0) {
        timeval tv = {}; tv.tv_sec = time_t(serverTime->valuedouble/1000.0); settimeofday(&tv,nullptr);
    }
    const auto *activation = cJSON_GetObjectItemCaseSensitive(root,"activation");
    const char *code = field(activation,"code");
    if (*code) {
        portENTER_CRITICAL(&uiLock); copy(shared.activation, code); portEXIT_CRITICAL(&uiLock);
        provisioned = false; serviceReady.store(false);
        Serial.printf("[Xiaozhi] Official activation code received (%u digits)\n",unsigned(strlen(code)));
        status(Phase::Binding,"请在 xiaozhi.me 控制台添加设备"); cJSON_Delete(root); return false;
    }
    const auto *mq = cJSON_GetObjectItemCaseSensitive(root,"mqtt");
    if (cJSON_IsObject(mq) && *field(mq,"endpoint")) {
        mqttEndpoint = field(mq,"endpoint"); mqttId = field(mq,"client_id");
        mqttUsername = field(mq,"username"); mqttPassword = field(mq,"password"); mqttTopic = field(mq,"publish_topic");
        mqttSubscription = field(mq,"subscribe_topic");
        if (mqttEndpoint.startsWith("mqtts://")) mqttEndpoint.remove(0,8);
        mqttKeepalive = constrain(number(mq,"keepalive",240),30,1200);
        if (!mqttEndpoint.length() || mqttEndpoint.length()>255 || mqttEndpoint.indexOf('/')>=0 ||
            mqttEndpoint.indexOf('\n')>=0 || mqttEndpoint.indexOf('\r')>=0 || mqttSubscription.length()>512 ||
            !mqttId.length() || mqttId.length()>512 || mqttUsername.length()>2048 || mqttPassword.length()>2048 ||
            !mqttTopic.length() || mqttTopic.length()>512) {
            status(Phase::Error,"官方 MQTT 配置格式错误"); cJSON_Delete(root); return false;
        }
        useMqtt = true; provisioned = true; serviceReady.store(true);
        portENTER_CRITICAL(&uiLock); shared.activation[0] = 0; portEXIT_CRITICAL(&uiLock);
        Serial.println("[Xiaozhi] Official MQTT/UDP configuration ready");
        cJSON_Delete(root); return true;
    }
    const auto *ws = cJSON_GetObjectItemCaseSensitive(root,"websocket");
    const String url(field(ws,"url")), token(field(ws,"token"));
    const int version = number(ws,"version",1);
    if (!validServer(url) || version < 1 || version > 3 || token.length() > 2048 || token.indexOf('\r') >= 0 || token.indexOf('\n') >= 0) {
        status(Phase::Error,"服务未提供可用的 WebSocket 配置"); cJSON_Delete(root); return false;
    }
    serverUrl = url; serverToken = token; protocolVersion = version; provisioned = true;
    useMqtt = false; serviceReady.store(true);
    portENTER_CRITICAL(&uiLock); shared.activation[0] = 0; portEXIT_CRITICAL(&uiLock);
    cJSON_Delete(root); return true;
}
bool sendText(const String &text) {
    if (useMqtt) return mqtt && connected.load() &&
        esp_mqtt_client_publish(mqtt,mqttTopic.c_str(),text.c_str(),text.length(),0,0)>=0;
    return websocket && connected.load() &&
        esp_websocket_client_send_text(websocket,text.c_str(),text.length(),pdMS_TO_TICKS(1000)) == int(text.length());
}
bool listenMessage(const char *state) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root,"session_id",sessionId); cJSON_AddStringToObject(root,"type","listen");
    cJSON_AddStringToObject(root,"state",state);
    if (!strcmp(state,"start")) cJSON_AddStringToObject(root,"mode","manual");
    const bool sent = sendText(encoded(root));
    Serial.printf("[Xiaozhi] listen %s: %s\n",state,sent ? "sent" : "failed");
    return sent;
}
void finishConversation() {
    if (useMqtt && mqtt && connected.load() && hello.load()) {
        cJSON *bye = cJSON_CreateObject();
        cJSON_AddStringToObject(bye,"type","goodbye"); cJSON_AddStringToObject(bye,"session_id",sessionId);
        sendText(encoded(bye));
    }
    capture.store(false); dialog.store(false); speaking.store(false);
    Serial.printf("[Xiaozhi] Audio frames: uploaded=%u received=%u played=%u input_fault=%d\n",
        unsigned(uploadedFrames.load()),unsigned(receivedFrames.load()),unsigned(playedFrames.load()),inputFault.load());
    if (websocket) {
        esp_websocket_client_stop(websocket); esp_websocket_client_destroy(websocket); websocket = nullptr;
    }
    if (mqtt) { esp_mqtt_client_stop(mqtt); esp_mqtt_client_destroy(mqtt); mqtt = nullptr; }
    udp.stop(); mbedtls_aes_free(&aes);
    connected.store(false); hello.store(false);
    xQueueReset(outgoing);
}
bool sendAudio(const Packet &packet,uint8_t *buffer,size_t capacity) {
    if (!useMqtt) {
        const size_t n = FactoryXiaozhiProtocol::wrap(buffer,capacity,packet.bytes,packet.length,protocolVersion);
        return n && esp_websocket_client_send_bin(websocket,reinterpret_cast<char *>(buffer),n,pdMS_TO_TICKS(1000)) == int(n);
    }
    if (packet.length+16u>capacity || sendSequence == UINT32_MAX) return false;
    memcpy(buffer,udpNonce,16); buffer[2]=packet.length>>8; buffer[3]=packet.length;
    FactoryXiaozhiProtocol::write32(buffer+8,0);
    FactoryXiaozhiProtocol::write32(buffer+12,++sendSequence);
    uint8_t nonce[16], block[16] = {}; memcpy(nonce,buffer,16); size_t offset=0;
    if (mbedtls_aes_crypt_ctr(&aes,packet.length,&offset,nonce,block,packet.bytes,buffer+16)) return false;
    return udp.beginPacket(udpPeer,udpPort) && udp.write(buffer,packet.length+16)==packet.length+16u && udp.endPacket();
}
void receiveAudio() {
    if (!useMqtt) return;
    auto &bytes = networkAudio->receive;
    // Bound the work so touch/stop and microphone uplink keep making progress.
    for (int i=0;i<4;++i) {
        const int size=udp.parsePacket(); if (!size) break;
        if (size>int(sizeof(bytes)) || udp.remoteIP()!=udpPeer || udp.remotePort()!=udpPort) { udp.clear(); continue; }
        const int n=udp.read(bytes,sizeof(bytes)); size_t length=0; uint32_t sequence=0;
        if (n!=size || !FactoryXiaozhiProtocol::udpPayload(bytes,n,receiveSequence,length,sequence)) continue;
        auto &packet = networkAudio->incoming; packet.epoch=epoch.load(); packet.length=length;
        uint8_t nonce[16], block[16] = {}; memcpy(nonce,bytes,16); size_t offset=0;
        if (mbedtls_aes_crypt_ctr(&aes,length,&offset,nonce,block,bytes+16,packet.bytes)) { streamFault.store(true); break; }
        receiveSequence=sequence;
        if (xQueueSend(incoming,&packet,pdMS_TO_TICKS(10))!=pdTRUE) { streamFault.store(true); break; }
        ++receivedFrames;
        speaking.store(true); capture.store(false);
    }
}
// All callbacks publish flags only. The manager remains the sole transport owner.
bool connectConversation(const char *&failure) {
    const uint32_t started = millis();
    connectTimedOut.store(false);
    subscribed.store(false);
    status(Phase::Connecting, useMqtt ? "正在连接 MQTT 服务" : "正在连接 WebSocket 服务");
    Serial.printf("[Xiaozhi] Connecting via %s\n",useMqtt ? "MQTT/UDP" : "WebSocket");
    auto active = [started]() {
        return !abortRequested.load() && foreground.load() && armed.load() && !streamFault.load() &&
            WiFi.isConnected() && !FactoryXiaozhiState::expired(millis(), started);
    };
    auto waitFor = [&](const std::atomic<bool> &flag, uint32_t limit) {
        const uint32_t begin = millis();
        while (active() && !flag.load() && !FactoryXiaozhiState::expired(millis(), begin, limit))
            vTaskDelay(pdMS_TO_TICKS(20));
        return active() && flag.load();
    };
    dialog.store(true); capture.store(false); speaking.store(false); streamFault.store(false); ttsStopped.store(false);
    connected.store(false); hello.store(false); message.used = message.expected = 0;
    xQueueReset(outgoing); xQueueReset(incoming);
    uploadedFrames.store(0); receivedFrames.store(0); playedFrames.store(0);
    ++epoch;
    failure = "无法启动联网任务，请重试";
    if (useMqtt) {
        const String uri = "mqtts://"+mqttEndpoint;
        esp_mqtt_client_config_t cfg = {};
        cfg.broker.address.uri=uri.c_str(); cfg.credentials.client_id=mqttId.c_str(); cfg.credentials.username=mqttUsername.c_str(); cfg.credentials.authentication.password=mqttPassword.c_str();
        cfg.broker.verification.crt_bundle_attach=esp_crt_bundle_attach;
        cfg.session.keepalive=mqttKeepalive; cfg.network.disable_auto_reconnect=true;
        cfg.network.timeout_ms=7000;
        cfg.task.stack_size=8192; cfg.buffer.size=2048;
        mqtt=esp_mqtt_client_init(&cfg);
        if (!mqtt) return false;
        if (esp_mqtt_client_register_event(mqtt,MQTT_EVENT_ANY,mqttEvent,nullptr)!=ESP_OK) return false;
        if (esp_mqtt_client_start(mqtt)!=ESP_OK) return false;
    } else {
        String headers = "Device-Id: " + deviceId + "\r\nClient-Id: " + clientId + "\r\nProtocol-Version: " + String(protocolVersion) + "\r\n";
        if (serverToken.length()) headers += "Authorization: " + (serverToken.indexOf(' ') < 0 ? "Bearer " + serverToken : serverToken) + "\r\n";
        esp_websocket_client_config_t cfg = {};
        cfg.uri = serverUrl.c_str(); cfg.headers = headers.c_str(); cfg.disable_auto_reconnect = true;
        cfg.crt_bundle_attach = esp_crt_bundle_attach;
        cfg.network_timeout_ms = 7000;
        cfg.task_stack = 8192; cfg.buffer_size = 4096; cfg.ping_interval_sec = 15; cfg.pingpong_timeout_sec = 15;
        websocket = esp_websocket_client_init(&cfg);
        if (!websocket) return false;
        if (esp_websocket_register_events(websocket, WEBSOCKET_EVENT_ANY, websocketEvent, nullptr) != ESP_OK) return false;
        if (esp_websocket_client_start(websocket) != ESP_OK) return false;
    }
    if (!waitFor(connected, 9000)) {
        failure = !streamFault.load() ? "连接超时，请重试" :
            useMqtt ? "MQTT 连接失败，请重试" : "WebSocket 连接失败，请重试";
        return false;
    }
    if (useMqtt && mqttSubscription.length()) {
        status(Phase::Connecting,"正在订阅小智消息");
        failure = "MQTT 订阅失败，请重试";
        if (esp_mqtt_client_subscribe(mqtt,mqttSubscription.c_str(),0)<0 || !waitFor(subscribed,3000)) return false;
    }
    status(Phase::Connecting,"正在等待小智握手");
    failure = "发送小智握手失败，请重试";
    const String greeting = "{\"type\":\"hello\",\"version\":" + String(useMqtt ? 3 : protocolVersion) +
        ",\"transport\":\"" + (useMqtt ? "udp" : "websocket") + "\",\"features\":{\"mcp\":false,\"aec\":false,\"udp_probe\":false},"
        "\"audio_params\":{\"format\":\"opus\",\"sample_rate\":16000,\"channels\":1,\"frame_duration\":60}}";
    if (!sendText(greeting)) return false;
    if (!waitFor(hello, 6500) || !connected.load()) {
        failure = streamFault.load() ? "小智握手失败，请重试" : "等待小智握手超时，请重试";
        return false;
    }
    if (useMqtt) {
        status(Phase::Connecting,"正在建立 UDP 语音通道");
        failure = "语音服务器 DNS 解析失败";
        if (!WiFi.hostByName(udpHost,udpPeer)) return false;
        failure = "UDP 语音通道建立失败";
        if (!active() || !udp.begin(uint16_t(10000+esp_random()%50000))) return false;
        mbedtls_aes_init(&aes);
        if (mbedtls_aes_setkey_enc(&aes,udpKey,128)) return false;
        sendSequence=receiveSequence=0;
    }
    failure = "语音连接中断，请重试";
    return active() && connected.load();
}
void managerTask(void *) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    settings.begin("factory-xz",false);
    uint8_t mac[6]; esp_read_mac(mac, ESP_MAC_WIFI_STA);
    char id[18]; snprintf(id,sizeof(id),"%02x:%02x:%02x:%02x:%02x:%02x",mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
    deviceId = id;
    clientId = settings.getString("uuid","");
    if (clientId.length() != 36) {
        uint8_t bytes[16]; esp_fill_random(bytes,sizeof(bytes)); bytes[6] = (bytes[6]&15)|64; bytes[8] = (bytes[8]&63)|128;
        char uuid[37]; snprintf(uuid,sizeof(uuid),"%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
            bytes[0],bytes[1],bytes[2],bytes[3],bytes[4],bytes[5],bytes[6],bytes[7],bytes[8],bytes[9],bytes[10],bytes[11],bytes[12],bytes[13],bytes[14],bytes[15]);
        clientId = uuid; settings.putString("uuid",clientId);
    }
    // Connection credentials are refreshed from the official configuration
    // below. MQTT devices need not have the old WebSocket url/token keys.
    provisioned = false; // Recheck official binding/token state on every boot.
    uint32_t nextCheck = millis();
    for (;;) {
        managerReleased.store(releaseRequest.load());
#if FACTORY_EMBED_ROTARY
        if (!foreground.load()) { vTaskDelay(pdMS_TO_TICKS(150)); continue; }
#endif
        if (retryConfiguration.exchange(false)) { provisioned = false; serviceReady.store(false); nextCheck = millis(); }
        if (WiFi.status() != WL_CONNECTED) {
            status(Phase::Offline,"请先连接 Wi-Fi");
            nextCheck = millis();
            talkRequested.store(false); vTaskDelay(pdMS_TO_TICKS(300)); continue;
        }
        if (time(nullptr) < 1700000000) {
            // Bootstrap certificate date validation using the build time, then
            // replace it with NTP/verified official server time. Never disable TLS.
            tm built = {}; strptime(__DATE__ " " __TIME__,"%b %d %Y %H:%M:%S",&built);
            timeval tv = {}; tv.tv_sec = mktime(&built); settimeofday(&tv,nullptr);
            configTime(hw_get_timezone_offset(),hw_get_daylight_offset(),"ntp.aliyun.com","ntp.tencent.com","pool.ntp.org");
        }
        if (!provisioned && int32_t(millis() - nextCheck) >= 0) {
            bool binding;
            portENTER_CRITICAL(&uiLock); binding = shared.activation[0] != 0; portEXIT_CRITICAL(&uiLock);
            if (binding) {
                String response;
                status(Phase::Configuring,"正在检查设备绑定");
                const int result = post(String(FactoryXiaozhiOta) + "activate", "{}", response);
                if (!result) { nextCheck = millis()+10000; continue; }
                if (result == 202) {
                    status(Phase::Binding,"等待绑定：在 xiaozhi.me 添加设备"); nextCheck = millis()+3000;
                    vTaskDelay(pdMS_TO_TICKS(30)); continue;
                }
                if (result != 200) {
                    char detail[128]; snprintf(detail,sizeof(detail),"检查绑定失败（HTTP %d），稍后重试",result);
                    status(Phase::Error,detail); nextCheck = millis()+10000;
                    vTaskDelay(pdMS_TO_TICKS(30)); continue;
                }
            }
            status(Phase::Configuring,"正在获取小智服务配置");
            configureServer(); nextCheck = millis() + 15000;
            if (provisioned) status(Phase::Idle,"小智已就绪");
        }
        if (provisioned && micReady.load()) {
            portENTER_CRITICAL(&uiLock);
            if (shared.phase == Phase::Starting || shared.phase == Phase::Offline)
                { shared.phase = Phase::Idle; copy(shared.detail,"小智已就绪"); }
            portEXIT_CRITICAL(&uiLock);
        }
        if (!talkRequested.exchange(false)) { vTaskDelay(pdMS_TO_TICKS(30)); continue; }
        if (abortRequested.load()) continue;
        if (!foreground.load() || !micReady.load()) { status(Phase::Error,"麦克风尚未就绪，请稍后重试"); continue; }
        if (!provisioned) { nextCheck = millis(); continue; }
        if (!networkAudio) { status(Phase::Error,"语音缓冲区未就绪，请重试"); continue; }
        auto &packet = networkAudio->outgoing;
        auto &wrapped = networkAudio->transmit;
        const char *failure = nullptr;
        if (!connectConversation(failure) || abortRequested.load() || !listenMessage("start") || abortRequested.load()) {
            // Show a terminal state before waiting for the transport task to stop.
            if (!WiFi.isConnected()) status(Phase::Offline,"Wi-Fi 已断开，请重新联网");
            else if (abortRequested.load() && !connectTimedOut.load()) status(Phase::Idle,"对话已取消");
            else {
                if (connectTimedOut.load()) failure = "语音连接超时，请重试";
                Serial.printf("[Xiaozhi] %s\n",failure);
                status(Phase::Error,failure);
                provisioned = false;
                serviceReady.store(false);
                nextCheck = millis()+5000;
            }
            finishConversation();
            continue;
        }
        captureDone.store(false); capture.store(true); status(Phase::Listening,"我在听，请说话…");
        uint32_t activity = millis(), drainStarted = 0, lastAudioDiagnostic = millis();
        const uint32_t dialogStarted = millis();
        bool stopSent = false;
        while (foreground.load() && armed.load() && !abortRequested.load() && connected.load() && !streamFault.load() && WiFi.status()==WL_CONNECTED) {
            receiveAudio();
            if (xQueueReceive(outgoing,&packet,pdMS_TO_TICKS(10)) == pdTRUE && packet.epoch == epoch.load()) {
                if (!sendAudio(packet,wrapped,sizeof(wrapped))) { streamFault.store(true); break; }
                if (++uploadedFrames == 1) Serial.printf("[Xiaozhi] First microphone packet sent: %u bytes via %s\n",
                    unsigned(packet.length),useMqtt ? "UDP" : "WebSocket");
                activity = millis();
            }
            if (millis()-lastAudioDiagnostic >= 5000) {
                lastAudioDiagnostic = millis();
                Serial.printf("[Xiaozhi] Audio frames: uploaded=%u received=%u played=%u\n",
                    unsigned(uploadedFrames.load()),unsigned(receivedFrames.load()),unsigned(playedFrames.load()));
            }
            if (captureDone.load() && !stopSent && uxQueueMessagesWaiting(outgoing)==0) {
                if (!listenMessage("stop")) break;
                stopSent = true; status(Phase::Thinking,"小智正在思考…"); activity = millis();
            }
            if (speaking.load()) activity = millis();
            if (ttsStopped.load() && uxQueueMessagesWaiting(incoming)==0) {
                if (!drainStarted) drainStarted = millis();
                // Wait beyond the longest supported packet and DMA queue.
                if (millis()-drainStarted > 500) break;
            } else drainStarted = 0;
            if (millis()-activity > 45000 || millis()-dialogStarted > 120000) { streamFault.store(true); break; }
        }
        const bool failed = streamFault.load() || (!connected.load() && !ttsStopped.load() && !abortRequested.load());
        finishConversation();
        if (inputFault.load()) status(Phase::Error,"麦克风无有效信号，请检查麦克风");
        else if (failed) status(Phase::Error,"语音连接中断，请重新唤醒");
        else status(Phase::Idle,"说“你好小智”开始下一次对话");
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

bool startService() {
    // No TLS/model/task allocations if the board's external RAM did not start.
    // Microphone-only failures can still leave activation available below.
    if (!psramFound() || heap_caps_get_total_size(MALLOC_CAP_SPIRAM) == 0) {
        audioError("PSRAM 不可用，请 Clean 后重新编译");
        status(Phase::Error,"启动已停止：请检查 PSRAM 配置");
        return false;
    }
    if (!initialized) {
        TaskHandle_t manager = nullptr;
        if (xTaskCreatePinnedToCore(managerTask,"xz-network",16384,nullptr,1,&manager,0) != pdPASS) {
            status(Phase::Error,"联网任务内存不足，请重试连接"); return false;
        }
        initialized = true;
        status(Phase::Starting,"正在连接 xiaozhi.me 获取设备配置");
        xTaskNotifyGive(manager);
    }
    if (audioStarted.load()) return true;
    if (!audioMutex) { audioError("音频初始化内存不足，请重启"); return false; }
#if defined(ARDUINO_T_VIBE_PAGER)
    xSemaphoreTake(audioMutex, portMAX_DELAY);
    if (!wakeSamples) wakeSamples = xStreamBufferCreateWithCaps(8192, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    xSemaphoreGive(audioMutex);
#endif
    audioError("");
    outgoingStorage = static_cast<uint8_t *>(heap_caps_malloc(12 * sizeof(Packet), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    incomingStorage = static_cast<uint8_t *>(heap_caps_malloc(16 * sizeof(Packet), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (outgoingStorage) outgoing = xQueueCreateStatic(12, sizeof(Packet), outgoingStorage, &outgoingControl);
    if (incomingStorage) incoming = xQueueCreateStatic(16, sizeof(Packet), incomingStorage, &incomingControl);
    codecLock = xSemaphoreCreateMutex();
    pager_scratch_ptr = static_cast<char *>(heap_caps_malloc(120000, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    pager_global_stack = pager_scratch_ptr;
    networkAudio = static_cast<NetworkAudioBuffers *>(heap_caps_malloc(sizeof(NetworkAudioBuffers),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    TaskHandle_t mic = nullptr, speaker = nullptr;
    bool ok = outgoing && incoming && codecLock && pager_scratch_ptr && networkAudio;
    // The network worker writes NVS using an internal stack. The two PCM
    // workers keep their large codec call frames in the board's external RAM.
    constexpr auto stackCaps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    if (ok) ok = xTaskCreatePinnedToCoreWithCaps(micTask,"xz-mic",MicStackBytes,nullptr,3,&mic,1,stackCaps) == pdPASS;
    if (ok) ok = xTaskCreatePinnedToCoreWithCaps(speakerTask,"xz-speaker",SpeakerStackBytes,nullptr,2,&speaker,0,stackCaps) == pdPASS;
    if (!ok) {
        // All workers are still waiting at their startup barrier.
        if (mic) vTaskDeleteWithCaps(mic);
        if (speaker) vTaskDeleteWithCaps(speaker);
        if (outgoing) vQueueDelete(outgoing);
        if (incoming) vQueueDelete(incoming);
        if (codecLock) vSemaphoreDelete(codecLock);
        outgoing = incoming = nullptr; codecLock = nullptr;
        free(outgoingStorage); free(incomingStorage); outgoingStorage = incomingStorage = nullptr;
        free(pager_scratch_ptr); pager_scratch_ptr = pager_global_stack = nullptr;
        free(networkAudio); networkAudio = nullptr;
        audioError("语音任务内存不足，请重试"); return true;
    }
    audioStarted.store(true);
    armed.store(true);
    xTaskNotifyGive(mic); xTaskNotifyGive(speaker);
    return true;
}


void stopDialog()
{
    actionPending = autoTalk = queuedTalk = false;
    wakeRequested.store(false);
    cueRequested.store(false);
    talkRequested.store(false);
    capture.store(false);
    abortRequested.store(true);
    ++releaseRequest;
}

bool conversationBusy()
{
    return queuedTalk || talkRequested.load() || (dialog.load() && !abortRequested.load());
}

void talk()
{
    using Action = FactoryXiaozhiState::Action;
    Action action = FactoryXiaozhiState::action(WiFi.isConnected(), initialized, serviceReady.load(),
                                               micReady.load(), conversationBusy());
    switch (action) {
    case Action::ConnectWifi: wantWifi = true; break;
    case Action::Stop:
        stopDialog();
        status(Phase::Idle,"对话已取消");
        break;
    case Action::RetryService:
        if (!startService()) break;
        [[fallthrough]];
    case Action::CheckActivation:
        retryConfiguration.store(true);
        status(Phase::Starting, "正在检查设备绑定");
        break;
    case Action::WaitMicrophone:
        armed.store(true);
        allowCapture(true);
        startService();
        status(Phase::Starting, "正在准备麦克风");
        break;
    case Action::Talk:
        // Only the network task may release the old client and acknowledge cancellation.
        if (dialog.load() || managerReleased.load() != releaseRequest.load()) {
            queuedTalk = true;
            queuedSince = millis();
            break;
        }
        abortRequested.store(false);
        portENTER_CRITICAL(&uiLock);
        shared.heard[0] = shared.reply[0] = 0;
        portEXIT_CRITICAL(&uiLock);
        talkRequested.store(true);
        break;
    }
}

void leavePage(bool openWifi)
{
    foreground.store(false);
    stopDialog();
#if defined(ARDUINO_T_VIBE_PAGER)
    ui_ws2812_app_exit();
    hw_set_keyboard_read_callback(nullptr);
    disable_keyboard();
    allowCapture(!openWifi && armed.load());
#else
    // T-Embed only listens on this page. Release both ports before navigation.
    allowCapture(false);
#endif
    ui_destroy_app_page(page);
    page = nullptr;
    backPending = actionPending = micPending = wantWifi = false;
    if (openWifi) {
        wifiPage = true;
        ui_wireless_enter(parentTile);
    } else {
        menu_show();
    }
}

void back(lv_event_t *) { if (page) leavePage(false); }

#if defined(ARDUINO_T_VIBE_PAGER)
void keyboard(int state, char &ch)
{
    if (state != 1 || !page) return;
    lv_display_trigger_activity(nullptr);
    switch (tolower(static_cast<unsigned char>(ch))) {
    case '\b': backPending = true; break;
    case 'w': wantWifi = true; break;
    case 'm': micPending = true; break;
    case '\r': case '\n': case ' ': actionPending = true; break;
    }
}
#else
lv_obj_t *control(lv_obj_t *row, const char *text, bool *pending)
{
    auto *button = lv_button_create(row);
    lv_obj_set_size(button, 1, 31);
    lv_obj_set_flex_grow(button, 1);
    lv_obj_set_style_pad_all(button, 0, 0);
    lv_obj_set_style_radius(button, 6, 0);
    lv_obj_set_style_bg_color(button, UI_COLOR_CARD_BG, 0);
    ui_add_accent_focus_style(button);
    auto *caption = lv_label_create(button);
    lv_obj_set_style_text_font(caption, &pager_voice_font, 0);
    lv_obj_set_style_text_color(caption, UI_COLOR_TEXT_PRIMARY, 0);
    lv_label_set_text(caption, text);
    lv_obj_center(caption);
    lv_obj_add_event_cb(button, [](lv_event_t *e) {
        *static_cast<bool *>(lv_event_get_user_data(e)) = true;
    }, LV_EVENT_CLICKED, pending);
    return caption;
}

void createControls()
{
    auto *row = lv_obj_create(page);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), 37);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_column(row, 6, 0);
    lv_obj_set_style_pad_hor(row, 3, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    actionLabel = control(row, "对话", &actionPending);
    micLabel = control(row, "麦克风开", &micPending);
    control(row, "Wi-Fi", &wantWifi);
    lv_group_focus_obj(lv_obj_get_parent(actionLabel));
}
#endif

void setLabel(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

void refresh()
{
    ScreenState state;
    portENTER_CRITICAL(&uiLock); state = shared; portEXIT_CRITICAL(&uiLock);
    if ((state.phase == Phase::Connecting || state.phase == Phase::Configuring) &&
        FactoryXiaozhiState::expired(millis(),state.connectingSince)) {
        // DNS, TLS and client shutdown can outlive a single socket timeout.
        // Cancel this attempt, never destroy client handles from the UI thread.
        portENTER_CRITICAL(&uiLock);
        if (shared.phase == state.phase && shared.connectingSince == state.connectingSince) {
            if (state.phase == Phase::Connecting) {
                connectTimedOut.store(true);
                abortRequested.store(true);
                copy(shared.detail,"语音连接超时，请重试");
            } else {
                copy(shared.detail,"获取配置超时，请检查网络后重试");
            }
            shared.phase = Phase::Error;
        }
        state = shared;
        portEXIT_CRITICAL(&uiLock);
    }
    const bool waiting = state.activation[0] != 0 && !serviceReady.load();
    setLabel(detailLabel, queuedTalk ? "正在释放上次连接，随后重试" : FactoryXiaozhiState::detail(state.detail,state.audioError,
                     !armed.load(), waiting, state.phase == Phase::Error));
    if (waiting) {
        char activation[64];
        snprintf(activation, sizeof(activation), "激活码   %s", state.activation);
        setLabel(heardLabel, activation);
        setLabel(replyLabel, "在 xiaozhi.me 添加设备并输入激活码");
    } else {
        setLabel(heardLabel, state.heard);
#if FACTORY_EMBED_ROTARY
        setLabel(replyLabel, state.reply[0] ? state.reply :
            wakeReady.load() && armed.load() && !dialog.load() ? "唤醒词：你好小智" : "");
#else
        setLabel(replyLabel, state.reply[0] ? state.reply :
            wakeReady.load() && armed.load() ? "说“你好小智”，或按空格开始对话" : "按空格开始语音对话");
#endif
    }
    const char *action = conversationBusy() ? "结束" : !WiFi.isConnected() ? "联网" :
        !serviceReady.load() ? "检查绑定" : !armed.load() ? "开启收音" : "对话";
#if FACTORY_EMBED_ROTARY
    setLabel(actionLabel, action);
    setLabel(micLabel, armed.load() ? "麦克风开" : "麦克风关");
#else
    char keys[96];
    snprintf(keys, sizeof(keys), "空格 %s    M 麦克风%s    W 联网    退格 返回", action, armed.load() ? "开" : "关");
    setLabel(actionLabel, keys);
#endif
}

lv_obj_t *label(lv_color_t color)
{
    lv_obj_t *obj = lv_label_create(page);
    lv_obj_set_width(obj, LV_PCT(100));
    lv_obj_set_style_text_font(obj, &pager_voice_font, 0);
    lv_obj_set_style_text_color(obj, color, 0);
#if FACTORY_EMBED_ROTARY
    lv_label_set_long_mode(obj, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_height(obj, 20);
#endif
    lv_label_set_text(obj, "");
    return obj;
}

void open(lv_obj_t *parent);
void tick(lv_timer_t *)
{
    const bool active = !sleeping && main_screen && !lv_obj_has_flag(main_screen, LV_OBJ_FLAG_HIDDEN);
    bool allow = active && !wifiPage && armed.load();
#if FACTORY_EMBED_ROTARY
    allow = allow && page;
#endif
    if (captureAllowed.load() != allow) allowCapture(allow);
    if (!active) {
        if (!abortRequested.load() && (dialog.load() || talkRequested.load())) stopDialog();
        wakeRequested.store(false);
        return;
    }
    bool detected = wakeRequested.exchange(false);
#if FACTORY_EMBED_ROTARY
    if (!page || !armed.load() || !serviceReady.load() || !WiFi.isConnected() || dialog.load()) detected = false;
#endif
    if (!page) {
        if (wifiPage || !(resumeOnMenu || detected)) return;
        if (lv_tileview_get_tile_active(main_screen) != lv_obj_get_child(main_screen, 0)) {
            if (detected && backButton && lv_obj_is_valid(backButton)) {
                autoTalk = resumeOnMenu = true;
                lv_obj_send_event(backButton, LV_EVENT_CLICKED, nullptr);
            }
            return;
        }
        autoTalk |= detected;
        resumeOnMenu = false;
        set_default_group(app_g);
        open(lv_obj_get_child(main_screen, 1));
        menu_hidden();
        return;
    }
    if (backPending || wantWifi) { leavePage(wantWifi); return; }
    if (micPending) {
        micPending = false;
        if (armed.load()) { armed.store(false); stopDialog(); allowCapture(false); }
        else if (startService() && audioStarted.load()) { armed.store(true); allowCapture(true); }
    }
    if (queuedTalk && !actionPending) {
        if (FactoryXiaozhiState::expired(millis(),queuedSince) || !WiFi.isConnected()) {
            queuedTalk = false;
            status(Phase::Error,"重试已取消，请检查网络");
        } else if (!dialog.load() && managerReleased.load() == releaseRequest.load()) {
            queuedTalk = false;
            talk();
        }
    } else if (actionPending || detected || autoTalk) {
        actionPending = false;
        if (!autoTalk || micReady.load() || hardwareFailed.load()) {
            autoTalk = false; talk();
        }
    }
    if (dialog.load()) lv_display_trigger_activity(nullptr);
    refresh();
}

#if defined(ARDUINO_T_VIBE_PAGER)
void voiceLeds(uint32_t *pixels, unsigned count, uint32_t now)
{
    portENTER_CRITICAL(&uiLock);
    const Phase phase = shared.phase;
    portEXIT_CRITICAL(&uiLock);
    const unsigned step = now / 140 % count;
    switch (phase) {
    case Phase::Error:
    case Phase::Offline:
        if (now % 1400 < 300) std::fill_n(pixels, count, 0xdf320c);
        break;
    case Phase::Binding:
        pixels[step] = 0xffa028;
        break;
    case Phase::Starting:
    case Phase::Configuring:
    case Phase::Connecting:
        pixels[step] = 0x318dff;
        break;
    case Phase::Thinking:
        pixels[step] = pixels[(step + count / 2) % count] = 0xad56ff;
        break;
    case Phase::Listening:
    case Phase::Speaking: {
        const bool listening = phase == Phase::Listening;
        const uint32_t level = listening ? ledMicLevel.load() : ledSpeakerLevel.load();
        // Each successive LED needs twice the amplitude of the previous one.
        uint32_t threshold = listening ? 120 : 220;
        pixels[0] = listening ? 0x169786 : 0x9048b8;
        for (unsigned i = 1; i < count && level >= threshold; ++i) {
            pixels[i] = listening ? 0x25eabb : 0xce68ff;
            threshold *= 2;
        }
        break;
    }
    case Phase::Idle: {
        const unsigned triangle = abs(int(now % 2000) - 1000);
        const uint32_t blue = 18 + triangle / 15;
        std::fill_n(pixels, count, armed.load() ? ((blue / 2) << 8) | blue : 0x2a1704);
        break;
    }
    }
}
#endif

void open(lv_obj_t *parent)
{
    if (page) return;
    parentTile = parent; sleeping = false;
    page = ui_create_app_page(parent, "Xiaozhi", back);
    lv_obj_set_style_pad_row(page, 4, 0);
#if FACTORY_EMBED_ROTARY
    lv_obj_set_style_pad_ver(page, 4, 0);
    createControls();
#else
    actionLabel = label(UI_COLOR_ACCENT);
#endif
    detailLabel = label(UI_COLOR_TEXT_SECONDARY);
    heardLabel = label(UI_COLOR_TEXT_SECONDARY);
    replyLabel = label(UI_COLOR_TEXT_PRIMARY);
#if defined(ARDUINO_T_VIBE_PAGER)
    hw_disable_keyboard(); hw_flush_keyboard();
    hw_set_keyboard_read_callback(keyboard);
#endif
    foreground.store(true);
    if (!dialog.load() && managerReleased.load() == releaseRequest.load()) abortRequested.store(false);
    if (hw_player_running()) hw_set_play_stop_async();
    startService();
    allowCapture(armed.load());
    cueRequested.store(true);
#if defined(ARDUINO_T_VIBE_PAGER)
    ui_ws2812_app_enter(voiceLeds);
#endif
    if (!watch) watch = lv_timer_create(tick, 150, nullptr);
    refresh();
}
} // namespace

void configureTlsMemory()
{
    if (!psramFound()) return;
    // mbedTLS shares one allocator across HTTPS, MQTT and WebSocket workers.
    // Install it at boot, before any worker starts a handshake.
    mbedtls_platform_set_calloc_free([](size_t count, size_t size) -> void * {
        return heap_caps_calloc_prefer(count, size, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT,
                                                       MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }, heap_caps_free);
}

void menuVisible() { backButton = nullptr; }
void pageBackButton(lv_obj_t *button)
{
    backButton = button;
    lv_obj_add_event_cb(button, [](lv_event_t *e) {
        if (backButton == lv_event_get_target_obj(e)) backButton = nullptr;
    }, LV_EVENT_DELETE, nullptr);
}
void suspendForSleep() { sleeping = true; stopDialog(); allowCapture(false); }
void resumeFromSleep() { sleeping = false; }
bool ownsWifiPage() { return wifiPage; }
void returnFromWifi()
{
    wifiPage = false;
    resumeOnMenu = true;
    menu_show();
}
} // namespace PagerVoice

#if defined(ARDUINO_T_VIBE_PAGER)
// Called by the shared codec before another Factory application opens or closes it.
extern "C" void pagerVoiceCodecBegin()
{
    using namespace PagerVoice;
    if (internalAudioCall || !audioMutex) return;
    xSemaphoreTake(audioMutex, portMAX_DELAY);
    closeCodecLocked();
}
extern "C" void pagerVoiceCodecEnd(bool open, int bits, int channels, int rate)
{
    using namespace PagerVoice;
    if (internalAudioCall || !audioMutex) return;
    externalAudio = open;
    externalPlayback = false;
    externalBits = bits;
    externalChannels = channels;
    externalRate = rate;
    externalLane = 0;
    samplePhase = 0;
    if (wakeSamples) xStreamBufferReset(wakeSamples);
    xSemaphoreGive(audioMutex);
}

extern "C" void pagerVoiceOutputOpened()
{
    using namespace PagerVoice;
    if (internalAudioCall || !audioMutex) return;
    xSemaphoreTake(audioMutex, portMAX_DELAY);
    externalPlayback = externalAudio;
    xSemaphoreGive(audioMutex);
}

extern "C" void pagerVoiceInputSamples(const uint8_t *pcm, size_t bytes)
{
    using namespace PagerVoice;
    if (internalAudioCall || !audioMutex || !armed.load() || foreground.load()) return;
    xSemaphoreTake(audioMutex, portMAX_DELAY);
    if (canBorrowInput() && !externalPlayback) {
        queueWakeSamples(reinterpret_cast<const int16_t *>(pcm), bytes / (externalChannels * 2));
    }
    xSemaphoreGive(audioMutex);
}

#endif
app_t ui_xiaozhi_main = { .setup_func_cb = PagerVoice::open, .exit_func_cb = nullptr, .user_data = nullptr };
#endif
