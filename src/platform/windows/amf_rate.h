/**
 * @file src/platform/windows/amf_rate.h
 * @brief Changes the data rate of an AMD encoder while it runs (fork).
 *
 * AMD's encoder takes a new rate between two pictures, with no key frame. ffmpeg, which the
 * AMD path goes through, sets the rate once when it opens the encoder and offers no way to
 * change it. So the encoder is asked directly, through the pointer ffmpeg keeps to it.
 */
#pragma once

struct AVCodecContext;

namespace amf_rate {
  /**
   * @brief Whether the ffmpeg this program is built with keeps its AMD encoder where we look.
   *
   * It is a private structure of ffmpeg's. An ffmpeg that lays it out differently makes this
   * `false`, and the rate then stays what it was when the stream began. Needs no AMD card.
   */
  bool layout_known();

  /**
   * @brief Give a running AMD encoder a new rate. Call between pictures, on the encoding thread.
   * @param ctx An opened h264_amf, hevc_amf or av1_amf encoder.
   * @param kbps New data rate in kilobits per second.
   * @return `true` if the encoder took it.
   */
  bool set(AVCodecContext *ctx, int kbps);
}  // namespace amf_rate
