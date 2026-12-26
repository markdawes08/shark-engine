#include "audio_output_backend.hpp"

#include "shark/client/audio_mixer.hpp"

#include <miniaudio.h>

#include <memory>
#include <string>
#include <utility>

namespace shark::client::detail {
namespace {

Error unavailable(std::string message) {
    return Error{ErrorCode::capability_unavailable,
                 std::move(message),
                 {.operation = "audio.output.wasapi"}};
}

Error native_error(const char* operation, ma_result result) {
    return unavailable(std::string(operation) + ": " + ma_result_description(result));
}

ma_bool32 select_default(ma_context*, ma_device_type type, const ma_device_info* info,
                         void* data) noexcept {
    if (type != ma_device_type_playback) {
        return MA_FALSE;
    }
    if (!info->isDefault) {
        return MA_TRUE;
    }
    *static_cast<ma_device_info*>(data) = *info;
    return MA_FALSE;
}

Result<ma_device_info> default_playback(ma_context& context) {
    ma_device_info info{};
    const auto result = ma_context_enumerate_devices(&context, select_default, &info);
    if (result != MA_SUCCESS) {
        return native_error("Could not enumerate WASAPI endpoints", result);
    }
    if (!info.isDefault || !info.id.wasapi[0]) {
        return unavailable("No default WASAPI playback endpoint is available.");
    }
    return info;
}

void playback(ma_device* device, void* output, const void*, ma_uint32 frames) noexcept {
    auto& consumer = *static_cast<AudioConsumer*>(device->pUserData);
    consumer.render({static_cast<float*>(output), frames * audio_mixer_channels});
}

// The context and device must stay at stable addresses until the worker has exited.
struct Stream final {
    ma_context context{};
    ma_device device{};
    ma_device_id endpoint{};
    bool initialized_context{};
    bool initialized_device{};

    Stream() = default;
    Stream(const Stream&) = delete;
    Stream& operator=(const Stream&) = delete;
    ~Stream() {
        if (initialized_device) {
            ma_device_stop(&device);
            ma_device_uninit(&device); // Joins the worker before releasing the consumer.
        }
        if (initialized_context) {
            ma_context_uninit(&context);
        }
    }
};

class WasapiOutput final : public AudioOutputBackend {
  public:
    Result<std::string> start(AudioConsumer& consumer) override {
        stop();
        auto stream = std::make_unique<Stream>();
        const ma_backend backend = ma_backend_wasapi;
        auto result = ma_context_init(&backend, 1, nullptr, &stream->context);
        if (result != MA_SUCCESS) {
            return native_error("Could not initialize WASAPI", result);
        }
        stream->initialized_context = true;

        const auto selected = default_playback(stream->context);
        if (!selected) {
            return selected.error();
        }
        stream->endpoint = selected.value().id;
        const auto& name = selected.value().name;
        std::string label = name[0] ? name : "Default WASAPI playback";

        // Bind this stream to one endpoint. The owner changes devices between generations.
        auto config = ma_device_config_init(ma_device_type_playback);
        config.playback.pDeviceID = &stream->endpoint;
        config.playback.shareMode = ma_share_mode_shared;
        config.playback.channels = static_cast<ma_uint32>(audio_mixer_channels);
        config.playback.format = ma_format_f32;
        config.sampleRate = audio_mixer_sample_rate;
        config.noFixedSizedCallback = MA_TRUE;
        config.wasapi.noAutoStreamRouting = MA_TRUE;
        config.wasapi.noHardwareOffloading = MA_TRUE;
        config.pUserData = &consumer;
        config.dataCallback = playback;

        result = ma_device_init(&stream->context, &config, &stream->device);
        if (result != MA_SUCCESS) {
            return native_error("Could not open WASAPI playback", result);
        }
        stream->initialized_device = true;
        result = ma_device_start(&stream->device);
        if (result != MA_SUCCESS) {
            return native_error("Could not start WASAPI playback", result);
        }
        if (ma_device_get_state(&stream->device) != ma_device_state_started) {
            return unavailable("WASAPI playback stopped during startup.");
        }
        stream_ = std::move(stream);
        return label;
    }

    Result<bool> current() override {
        if (!stream_ || ma_device_get_state(&stream_->device) != ma_device_state_started) {
            return unavailable("WASAPI playback is stopped.");
        }
        const auto selected = default_playback(stream_->context);
        if (!selected) {
            return selected.error();
        }
        return ma_device_id_equal(&stream_->endpoint, &selected.value().id) == MA_TRUE;
    }

    void stop() noexcept override {
        stream_.reset();
    }

  private:
    std::unique_ptr<Stream> stream_;
};

} // namespace

std::unique_ptr<AudioOutputBackend> make_audio_output_backend() {
    return std::make_unique<WasapiOutput>();
}

} // namespace shark::client::detail
