/**
 * @file src/platform/windows/amf_rate.cpp
 * @brief Changes the data rate of an AMD encoder while it runs (fork).
 */
// standard includes
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

// lib includes
#include <AMF/components/VideoEncoderAV1.h>
#include <AMF/components/VideoEncoderHEVC.h>
#include <AMF/components/VideoEncoderVCE.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
}

// local includes
#include "amf_rate.h"

using namespace std::literals;

namespace amf_rate {
  namespace {
    /**
     * The start of `AmfContext` in ffmpeg 7.1's libavcodec/amfenc.h, as far as the first of its
     * options. ffmpeg publishes where each option is, which is what layout_known() compares.
     */
    struct amf_context_t {
      const AVClass *avclass;
      void *library;
      void *factory;
      void *debug;
      void *trace;
      std::uint64_t version;
      struct {
        void *vtbl;
        AVCodecContext *avctx;
      } tracer;
      void *context;
      amf::AMFComponent *encoder;
      amf_bool eof;
      amf::AMF_SURFACE_FORMAT format;
      AVBufferRef *hw_device_ctx;
      AVBufferRef *hw_frames_ctx;
      int hwsurfaces_in_queue;
      int hwsurfaces_in_queue_max;
      int delayed_drain;
      void *delayed_surface;
      AVFrame *delayed_frame;
      void *timestamp_list;
      std::int64_t dts_delay;
      int log_to_dbg;
      int usage;
    };

    struct names_t {
      std::string_view codec;
      const wchar_t *target;
      const wchar_t *peak;
      const wchar_t *buffer;
    };

    constexpr names_t codecs[] {
      {"h264_amf"sv, AMF_VIDEO_ENCODER_TARGET_BITRATE, AMF_VIDEO_ENCODER_PEAK_BITRATE, AMF_VIDEO_ENCODER_VBV_BUFFER_SIZE},
      {"hevc_amf"sv, AMF_VIDEO_ENCODER_HEVC_TARGET_BITRATE, AMF_VIDEO_ENCODER_HEVC_PEAK_BITRATE, AMF_VIDEO_ENCODER_HEVC_VBV_BUFFER_SIZE},
      {"av1_amf"sv, AMF_VIDEO_ENCODER_AV1_TARGET_BITRATE, AMF_VIDEO_ENCODER_AV1_PEAK_BITRATE, AMF_VIDEO_ENCODER_AV1_VBV_BUFFER_SIZE},
    };

    bool option_at(const AVClass *options, const char *name, std::size_t offset) {
      auto option = av_opt_find(&options, name, nullptr, 0, AV_OPT_SEARCH_FAKE_OBJ);
      return option && option->offset == (int) offset;
    }

    bool as_expected(const AVCodec *codec) {
      return codec && codec->priv_class &&
             option_at(codec->priv_class, "log_to_dbg", offsetof(amf_context_t, log_to_dbg)) &&
             option_at(codec->priv_class, "usage", offsetof(amf_context_t, usage));
    }
  }  // namespace

  bool layout_known() {
    // The version as well as the places: fields could change about in front of the options
    // without moving them.
    static const bool known = std::string_view {av_version_info()}.starts_with("n7.1."sv) &&
                              std::all_of(std::begin(codecs), std::end(codecs), [](const names_t &names) {
                                return as_expected(avcodec_find_encoder_by_name(names.codec.data()));
                              });
    return known;
  }

  bool set(AVCodecContext *ctx, int kbps) {
    if (!ctx || !ctx->codec || !ctx->priv_data || kbps <= 0 || kbps > INT32_MAX / 1000 || !layout_known()) {
      return false;
    }

    auto names = std::find_if(std::begin(codecs), std::end(codecs), [&](const names_t &names) {
      return names.codec == ctx->codec->name;
    });
    if (names == std::end(codecs)) {
      return false;
    }

    // With a constant quality there is no rate to change
    std::int64_t mode = 0;
    auto constant = av_opt_find(ctx->priv_data, "cqp", "rc", 0, 0);
    if (av_opt_get_int(ctx->priv_data, "rc", 0, &mode) < 0 || (constant && constant->default_val.i64 == mode)) {
      return false;
    }

    auto encoder = static_cast<amf_context_t *>(ctx->priv_data)->encoder;
    if (!encoder) {
      return false;
    }

    // The buffer keeps the length in time it was opened with
    const std::int64_t rate = std::int64_t {kbps} * 1000;
    const std::int64_t buffer = ctx->rc_max_rate > 0 ? av_rescale(ctx->rc_buffer_size, rate, ctx->rc_max_rate) : 0;

    if (encoder->SetProperty(names->target, (amf_int64) rate) != AMF_OK ||
        encoder->SetProperty(names->peak, (amf_int64) rate) != AMF_OK ||
        (buffer > 0 && encoder->SetProperty(names->buffer, (amf_int64) buffer) != AMF_OK)) {
      // Back to one rate throughout, rather than half of each
      encoder->SetProperty(names->target, (amf_int64) ctx->bit_rate);
      encoder->SetProperty(names->peak, (amf_int64) ctx->rc_max_rate);
      encoder->SetProperty(names->buffer, (amf_int64) ctx->rc_buffer_size);
      return false;
    }

    ctx->bit_rate = ctx->rc_max_rate = ctx->rc_min_rate = rate;
    if (buffer > 0) {
      ctx->rc_buffer_size = (int) buffer;
    }
    return true;
  }
}  // namespace amf_rate
