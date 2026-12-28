/**
 * @file tests/unit/platform/windows/test_amf_rate.cpp
 * @brief Test src/platform/windows/amf_rate.* (fork).
 */
#ifdef _WIN32

  #include "../../../tests_common.h"

  #include <src/platform/windows/amf_rate.h>

// Fails when ffmpeg is updated and keeps its AMD encoder somewhere else: read AmfContext in the
// new libavcodec/amfenc.h, and bring amf_context_t in amf_rate.cpp in line with it.
TEST(AmfRateTest, KnowsWhereFfmpegKeepsTheEncoder) {
  EXPECT_TRUE(amf_rate::layout_known());
}

TEST(AmfRateTest, LeavesNothingAlone) {
  EXPECT_FALSE(amf_rate::set(nullptr, 20000));
}

#endif
