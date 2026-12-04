// AAudio subset (linux/compat/aaudio/AAudio.h) on SDL2 audio, for the ArmadaOS build of the runtime.
// Each AAudio stream is one SDL audio device opened on the default output; PipeWire / PulseAudio mixes them, as
// Android's mixer does for AAudio streams. The data callback is called on SDL's audio thread with the interleaved
// float32 buffer SDL hands over.

#include <SDL2/SDL.h>
#include <aaudio/AAudio.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <new>

#include "core/logger.hpp"

struct AAudioStreamBuilderStruct {
    int32_t sample_rate = 48000;
    int32_t channels = 2;
    int32_t frames_per_callback = 0;
    aaudio_performance_mode_t perf = AAUDIO_PERFORMANCE_MODE_NONE;
    AAudioStream_dataCallback data_cb = nullptr;
    void* data_user = nullptr;
    AAudioStream_errorCallback error_cb = nullptr;
    void* error_user = nullptr;
};

struct AAudioStreamStruct {
    SDL_AudioDeviceID dev = 0;
    SDL_AudioSpec spec{};
    AAudioStream_dataCallback data_cb = nullptr;
    void* data_user = nullptr;
    std::atomic<bool> stopped_by_callback{false};
};

namespace {

constexpr const char* kTag = "CYP_AAUDIO";

std::once_flag g_sdl_audio_once;
bool g_sdl_audio_ok = false;

bool ensure_sdl_audio() {
    std::call_once(g_sdl_audio_once, [] {
        if (SDL_WasInit(SDL_INIT_AUDIO) == 0 && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            CYP_LOGE(kTag, "SDL audio init failed: %s", SDL_GetError());
            return;
        }
        g_sdl_audio_ok = true;
        CYP_LOGI(kTag, "SDL audio driver: %s", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?");
    });
    return g_sdl_audio_ok;
}

void sdl_callback(void* user, Uint8* buffer, int len) {
    auto* s = static_cast<AAudioStream*>(user);
    const int frame_bytes = static_cast<int>(s->spec.channels) * static_cast<int>(sizeof(float));
    const int32_t frames = frame_bytes > 0 ? len / frame_bytes : 0;
    if (!s->data_cb || frames <= 0 || s->stopped_by_callback.load(std::memory_order_relaxed)) {
        std::memset(buffer, 0, static_cast<size_t>(len));
        return;
    }
    if (s->data_cb(s, s->data_user, buffer, frames) == AAUDIO_CALLBACK_RESULT_STOP) {
        s->stopped_by_callback.store(true, std::memory_order_relaxed);
    }
}

}  // namespace

extern "C" {

aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder** builder) {
    if (!builder) return AAUDIO_ERROR_ILLEGAL_ARGUMENT;
    *builder = new (std::nothrow) AAudioStreamBuilder();
    return *builder ? AAUDIO_OK : AAUDIO_ERROR_INTERNAL;
}

const char* AAudio_convertResultToText(aaudio_result_t result) {
    switch (result) {
        case AAUDIO_OK: return "AAUDIO_OK";
        case AAUDIO_ERROR_DISCONNECTED: return "AAUDIO_ERROR_DISCONNECTED";
        case AAUDIO_ERROR_ILLEGAL_ARGUMENT: return "AAUDIO_ERROR_ILLEGAL_ARGUMENT";
        case AAUDIO_ERROR_INVALID_STATE: return "AAUDIO_ERROR_INVALID_STATE";
        case AAUDIO_ERROR_UNAVAILABLE: return "AAUDIO_ERROR_UNAVAILABLE";
        default: return "AAUDIO_ERROR_INTERNAL";
    }
}

void AAudioStreamBuilder_setDirection(AAudioStreamBuilder*, aaudio_direction_t) {}
void AAudioStreamBuilder_setSampleRate(AAudioStreamBuilder* b, int32_t rate) {
    if (b && rate > 0) b->sample_rate = rate;
}
void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder* b, int32_t channels) {
    if (b && channels > 0) b->channels = channels;
}
void AAudioStreamBuilder_setFormat(AAudioStreamBuilder*, aaudio_format_t) {}  // always float32
void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder* b, aaudio_performance_mode_t mode) {
    if (b) b->perf = mode;
}
void AAudioStreamBuilder_setFramesPerDataCallback(AAudioStreamBuilder* b, int32_t frames) {
    if (b) b->frames_per_callback = frames;
}
void AAudioStreamBuilder_setDataCallback(AAudioStreamBuilder* b, AAudioStream_dataCallback cb, void* user) {
    if (!b) return;
    b->data_cb = cb;
    b->data_user = user;
}
void AAudioStreamBuilder_setErrorCallback(AAudioStreamBuilder* b, AAudioStream_errorCallback cb, void* user) {
    if (!b) return;
    b->error_cb = cb;
    b->error_user = user;
}

aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder* b, AAudioStream** out) {
    if (!b || !out) return AAUDIO_ERROR_ILLEGAL_ARGUMENT;
    *out = nullptr;
    if (!ensure_sdl_audio()) return AAUDIO_ERROR_UNAVAILABLE;
    auto* s = new (std::nothrow) AAudioStream();
    if (!s) return AAUDIO_ERROR_INTERNAL;
    s->data_cb = b->data_cb;
    s->data_user = b->data_user;

    SDL_AudioSpec want{};
    want.freq = b->sample_rate;
    want.format = AUDIO_F32SYS;
    want.channels = static_cast<Uint8>(b->channels > 8 ? 8 : b->channels);
    // Power of two buffer near the requested callback size; low latency asks for a short one.
    int frames = b->frames_per_callback > 0 ? b->frames_per_callback
                 : (b->perf == AAUDIO_PERFORMANCE_MODE_LOW_LATENCY ? 512 : 1024);
    Uint16 pow2 = 128;
    while (pow2 < frames && pow2 < 8192) pow2 = static_cast<Uint16>(pow2 * 2);
    want.samples = pow2;
    want.callback = sdl_callback;
    want.userdata = s;
    // No allowed changes: SDL converts to whatever the device needs, so the callback always gets the requested
    // rate, channel count and float32 frames.
    s->dev = SDL_OpenAudioDevice(nullptr, 0, &want, &s->spec, 0);
    if (s->dev == 0) {
        CYP_LOGW(kTag, "SDL_OpenAudioDevice(%d Hz, %d ch) failed: %s", want.freq, want.channels, SDL_GetError());
        delete s;
        return AAUDIO_ERROR_UNAVAILABLE;
    }
    CYP_LOGI(kTag, "stream %u open: %d Hz, %d ch, %d frames per callback", static_cast<unsigned>(s->dev),
             s->spec.freq, s->spec.channels, s->spec.samples);
    *out = s;
    return AAUDIO_OK;
}

aaudio_result_t AAudioStreamBuilder_delete(AAudioStreamBuilder* b) {
    delete b;
    return AAUDIO_OK;
}

aaudio_result_t AAudioStream_requestStart(AAudioStream* s) {
    if (!s || !s->dev) return AAUDIO_ERROR_INVALID_STATE;
    s->stopped_by_callback.store(false, std::memory_order_relaxed);
    SDL_PauseAudioDevice(s->dev, 0);
    return AAUDIO_OK;
}

aaudio_result_t AAudioStream_requestStop(AAudioStream* s) {
    if (!s || !s->dev) return AAUDIO_ERROR_INVALID_STATE;
    SDL_PauseAudioDevice(s->dev, 1);
    return AAUDIO_OK;
}

aaudio_result_t AAudioStream_close(AAudioStream* s) {
    if (!s) return AAUDIO_ERROR_ILLEGAL_ARGUMENT;
    // Waits for a callback that is running, like AAudioStream_close.
    if (s->dev) SDL_CloseAudioDevice(s->dev);
    delete s;
    return AAUDIO_OK;
}

int32_t AAudioStream_getSampleRate(AAudioStream* s) { return s ? s->spec.freq : 0; }
int32_t AAudioStream_getChannelCount(AAudioStream* s) { return s ? s->spec.channels : 0; }
int32_t AAudioStream_getFramesPerBurst(AAudioStream* s) { return s ? s->spec.samples : 0; }
int32_t AAudioStream_getFramesPerDataCallback(AAudioStream* s) { return s ? s->spec.samples : 0; }

}  // extern "C"
