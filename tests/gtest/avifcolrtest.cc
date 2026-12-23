// Copyright 2023 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <utility>

#include "avif/internal.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

constexpr int kMaxTransferCharacteristic = 18;

// Thresholds in the transfer curve formulas.
// Add a little tolerance for test to pass on MinGW32.
constexpr float kTransferLog100Threshold = 0.01f + 1e-7f;
constexpr float kTransferLog100Sqrt10Threshold = 0.00316227766f;

std::array<float, 3> ApplyTransfer(const avifTransferFunction& tf,
                                   std::array<float, 3> rgb) {
  avifTransferFunctionApply(&tf, rgb.data());
  return rgb;
}

float ApplyGrayTransfer(const avifTransferFunction& tf, float v) {
  float rgb[3] = {v, v, v};
  avifTransferFunctionApply(&tf, rgb);
  return rgb[0];
}

TEST(TransferCharacteristicsTest, RoundTrip) {
  for (int tc_idx = 0; tc_idx <= kMaxTransferCharacteristic; ++tc_idx) {
    const avifTransferCharacteristics tc = (avifTransferCharacteristics)tc_idx;
    SCOPED_TRACE("transfer characteristics: " + std::to_string(tc));

    avifTransferFunction to_linear;
    avifTransferFunctionInitGammaToLinear(&to_linear, tc,
                                          AVIF_COLOR_PRIMARIES_BT2020);
    avifTransferFunction to_gamma;
    avifTransferFunctionInitLinearToGamma(&to_gamma, tc,
                                          AVIF_COLOR_PRIMARIES_BT2020);

    constexpr int kSteps = 1000;
    float min_linear = std::numeric_limits<float>::max();
    float max_linear = 0.0f;
    for (int j = 0; j <= kSteps; ++j) {
      const float v = static_cast<float>(j) / kSteps;

      float epsilon = 0.0001f;
      // Non bijective part of some transfer functions.
      if (tc == AVIF_TRANSFER_CHARACTERISTICS_LOG100 &&
          v <= kTransferLog100Threshold) {
        epsilon = kTransferLog100Threshold / 2.0f;
      } else if (tc == AVIF_TRANSFER_CHARACTERISTICS_LOG100_SQRT10 &&
                 v <= kTransferLog100Sqrt10Threshold) {
        epsilon = kTransferLog100Sqrt10Threshold / 2.0f;
      }

      // Check round trips.
      ASSERT_NEAR(ApplyGrayTransfer(to_linear, ApplyGrayTransfer(to_gamma, v)),
                  v, epsilon);
      ASSERT_NEAR(ApplyGrayTransfer(to_gamma, ApplyGrayTransfer(to_linear, v)),
                  v, epsilon);

      const float linear = ApplyGrayTransfer(to_linear, v);
      if (linear > max_linear) max_linear = linear;
      if (linear < min_linear) min_linear = linear;
    }

    if (tc == AVIF_TRANSFER_CHARACTERISTICS_LOG100) {
      EXPECT_NEAR(min_linear, kTransferLog100Threshold / 2.0f, 1e-7f);
    } else if (tc == AVIF_TRANSFER_CHARACTERISTICS_LOG100_SQRT10) {
      EXPECT_EQ(min_linear, kTransferLog100Sqrt10Threshold / 2.0f);
    } else {
      EXPECT_EQ(min_linear, 0.0f);
    }

    if (tc == AVIF_TRANSFER_CHARACTERISTICS_PQ) {
      EXPECT_NEAR(max_linear, 10000.0f / 203.0f,
                  0.00001);  // PQ max extended SDR value.
    } else if (tc == AVIF_TRANSFER_CHARACTERISTICS_HLG) {
      EXPECT_NEAR(max_linear, 1000.0f / 203.0f,
                  0.00001);  // HLG max extended SDR value.
    } else if (tc == AVIF_TRANSFER_CHARACTERISTICS_SMPTE428) {
      // See formula in Table 3 of ITU-T H.273.
      EXPECT_NEAR(max_linear, 52.37f / 48.0f, 0.00001f);
    } else {
      EXPECT_EQ(max_linear, 1.0f);
    }
  }
}

TEST(TransferCharacteristicsTest, NegativeRoundTrip) {
  // Transfer functions that accept negative values.
  const avifTransferCharacteristics tcs[] = {
      AVIF_TRANSFER_CHARACTERISTICS_IEC61966,
      AVIF_TRANSFER_CHARACTERISTICS_BT1361,
  };
  for (const avifTransferCharacteristics tc : tcs) {
    SCOPED_TRACE("transfer characteristics: " + std::to_string(tc));

    avifTransferFunction to_linear;
    avifTransferFunctionInitGammaToLinear(&to_linear, tc,
                                          AVIF_COLOR_PRIMARIES_BT709);
    avifTransferFunction to_gamma;
    avifTransferFunctionInitLinearToGamma(&to_gamma, tc,
                                          AVIF_COLOR_PRIMARIES_BT709);

    const float test_values[] = {-0.1f, -0.05f, -0.2f};
    for (const float v : test_values) {
      // Check round trips.
      EXPECT_NEAR(ApplyGrayTransfer(to_linear, ApplyGrayTransfer(to_gamma, v)),
                  v, 0.00001f);
      EXPECT_NEAR(ApplyGrayTransfer(to_gamma, ApplyGrayTransfer(to_linear, v)),
                  v, 0.00001f);
    }
  }
}

// Check that the linear->gamma function has the right shape, i.e. it's mostly
// above the y=x diagonal.
// This detects bugs where the linear->gamma and
// gamma->linear implementations are swapped.
TEST(TransferCharacteristicsTest, ToGammaHasCorrectShape) {
  for (int tc_idx = 0; tc_idx <= kMaxTransferCharacteristic; ++tc_idx) {
    const avifTransferCharacteristics tc = (avifTransferCharacteristics)tc_idx;
    SCOPED_TRACE("transfer characteristics: " + std::to_string(tc));

    avifTransferFunction to_gamma;
    avifTransferFunctionInitLinearToGamma(&to_gamma, tc,
                                          AVIF_COLOR_PRIMARIES_BT2020);

    constexpr int kSteps = 20;
    for (int j = 0; j <= kSteps; ++j) {
      const float linear = static_cast<float>(j) / kSteps;

      float extended_sdr_scaled = linear;
      if (tc == AVIF_TRANSFER_CHARACTERISTICS_PQ) {
        // Scale to the whole range.
        extended_sdr_scaled *= 10000.0f / 203.0f;
      } else if (tc == AVIF_TRANSFER_CHARACTERISTICS_HLG) {
        extended_sdr_scaled *= 1000.0f / 203.0f;
      }

      const float gamma = ApplyGrayTransfer(to_gamma, extended_sdr_scaled);

      if (tc == AVIF_TRANSFER_CHARACTERISTICS_SMPTE428 && linear > 0.9f) {
        continue;  // Smpte428 is a bit below the y=x diagonal at the high end.
      }

      // Check the point is above (or at) the y=x diagonal, with some tolerance.
      ASSERT_GE(gamma, linear - 1e-6f);
    }
  }
}

// Verifies BT.2100 Table 5 HLG Reference OOTF and Note 5i Inverse OOTF
// on saturated colors and across color primaries (regression test for #3503).
TEST(TransferCharacteristicsTest, HLGOotf) {
  avifTransferFunction to_linear;
  avifTransferFunctionInitGammaToLinear(&to_linear,
                                        AVIF_TRANSFER_CHARACTERISTICS_HLG,
                                        AVIF_COLOR_PRIMARIES_BT2020);
  avifTransferFunction to_gamma;
  avifTransferFunctionInitLinearToGamma(&to_gamma,
                                        AVIF_TRANSFER_CHARACTERISTICS_HLG,
                                        AVIF_COLOR_PRIMARIES_BT2020);

  const std::pair<std::array<float, 3>, std::array<float, 3>> kCases[] = {
      {{0.6007f, 0.2672f, 0.1466f}, {0.3478f, 0.0645f, 0.0194f}},
      {{0.2329f, 0.2680f, 0.6666f}, {0.0446f, 0.0590f, 0.4315f}},
      {{0.6984f, 0.2322f, 0.0910f}, {0.5851f, 0.0514f, 0.0079f}},
      // Pure BT.2020 blue: 0.0593^0.2 * 1000 / 203 ~= 2.7997 (~568 nits).
      {{0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 2.7997f}},
  };
  for (const auto& [hlg_signal, expected_linear] : kCases) {
    const auto linear = ApplyTransfer(to_linear, hlg_signal);
    const auto round_trip = ApplyTransfer(to_gamma, linear);
    for (int c = 0; c < 3; ++c) {
      EXPECT_NEAR(linear[c], expected_linear[c], 0.0001f);
      EXPECT_NEAR(round_trip[c], hlg_signal[c], 0.0001f);
    }
  }

  // Luminance weights are derived from colorPrimaries (UNSPECIFIED -> BT.709).
  constexpr float kHlgPeakExt = 1000.0f / 203.0f;
  const std::pair<avifColorPrimaries, float> kPrimariesExpectedBlue[] = {
      {AVIF_COLOR_PRIMARIES_SMPTE432, std::pow(0.0792869f, 0.2f) * kHlgPeakExt},
      {AVIF_COLOR_PRIMARIES_BT709, std::pow(0.0721923f, 0.2f) * kHlgPeakExt},
      {AVIF_COLOR_PRIMARIES_UNSPECIFIED,
       std::pow(0.0721923f, 0.2f) * kHlgPeakExt},
  };
  for (const auto& [primaries, expected_blue] : kPrimariesExpectedBlue) {
    SCOPED_TRACE("primaries: " + std::to_string(primaries));
    avifTransferFunctionInitGammaToLinear(
        &to_linear, AVIF_TRANSFER_CHARACTERISTICS_HLG, primaries);
    avifTransferFunctionInitLinearToGamma(
        &to_gamma, AVIF_TRANSFER_CHARACTERISTICS_HLG, primaries);

    const auto blue_lin = ApplyTransfer(to_linear, {0.0f, 0.0f, 1.0f});
    EXPECT_NEAR(blue_lin[2], expected_blue, 0.0001f);

    const std::array<float, 3> signal = {0.7f, 0.2f, 0.9f};
    const auto back = ApplyTransfer(to_gamma, ApplyTransfer(to_linear, signal));
    for (int c = 0; c < 3; ++c) {
      EXPECT_NEAR(back[c], signal[c], 0.0001f);
    }
  }
}

// Verifies clamping of HLG inverse OOTF on out-of-volume, above-peak, and
// negative display-linear inputs.
TEST(TransferCharacteristicsTest, HLGClamping) {
  avifTransferFunction to_gamma;
  avifTransferFunctionInitLinearToGamma(&to_gamma,
                                        AVIF_TRANSFER_CHARACTERISTICS_HLG,
                                        AVIF_COLOR_PRIMARIES_BT2020);
  constexpr float kHlgPeakExt = 1000.0f / 203.0f;

  // Out-of-HLG-volume bright saturated colors (B_S > 1.0 after Note 5i) clamp
  // to [0, 1].
  const auto peak_blue = ApplyTransfer(to_gamma, {0.0f, 0.0f, kHlgPeakExt});
  EXPECT_EQ(peak_blue[0], 0.0f);
  EXPECT_EQ(peak_blue[1], 0.0f);
  EXPECT_EQ(peak_blue[2], 1.0f);

  const auto sat_blue = ApplyTransfer(
      to_gamma,
      {0.05f * kHlgPeakExt, 0.05f * kHlgPeakExt, 0.80f * kHlgPeakExt});
  EXPECT_GT(sat_blue[0], 0.0f);
  EXPECT_LT(sat_blue[0], 1.0f);
  EXPECT_NEAR(sat_blue[0], sat_blue[1], 1e-6f);
  EXPECT_EQ(sat_blue[2], 1.0f);

  // Values above 1000 nits are pre-clamped before inverse OOTF so a clipped
  // channel does not darken other channels via Y_D.
  const auto above_peak = ApplyTransfer(
      to_gamma, {10.0f * kHlgPeakExt, 0.2f * kHlgPeakExt, 0.2f * kHlgPeakExt});
  const auto at_peak = ApplyTransfer(
      to_gamma, {kHlgPeakExt, 0.2f * kHlgPeakExt, 0.2f * kHlgPeakExt});
  for (int c = 0; c < 3; ++c) {
    EXPECT_NEAR(above_peak[c], at_peak[c], 1e-6f);
  }

  // Negative channels (e.g. from gamut conversion) are clamped to 0 before Y_D.
  const auto neg_in = ApplyTransfer(to_gamma, {-0.5f, 0.1f, 0.0f});
  const auto clamped_neg = ApplyTransfer(to_gamma, {0.0f, 0.1f, 0.0f});
  for (int c = 0; c < 3; ++c) {
    EXPECT_NEAR(neg_in[c], clamped_neg[c], 1e-6f);
  }
  const auto all_neg = ApplyTransfer(to_gamma, {-1.0f, -0.5f, -0.1f});
  EXPECT_EQ(all_neg[0], 0.0f);
  EXPECT_EQ(all_neg[1], 0.0f);
  EXPECT_EQ(all_neg[2], 0.0f);
}

TEST(TransferCharacteristicsTest, ClampsOutOfRangeInputs) {
  const float kPosInf = std::numeric_limits<float>::infinity();
  const float kNegInf = -std::numeric_limits<float>::infinity();
  const float kHighGammas[] = {1.5f, 2.0f, 100.0f, kPosInf};
  const float kHighLinears[] = {2.0f, 1000.0f / 203.0f, 10000.0f / 203.0f,
                                std::numeric_limits<float>::max(), kPosInf};
  const float kNegInputs[] = {-1.0f, -std::numeric_limits<float>::max(),
                              kNegInf};

  for (int tc_idx = 0; tc_idx <= kMaxTransferCharacteristic; ++tc_idx) {
    const avifTransferCharacteristics tc = (avifTransferCharacteristics)tc_idx;
    if (tc == AVIF_TRANSFER_CHARACTERISTICS_IEC61966) {
      // IEC 61966-2-4 (xvYCC) is intentionally unbounded for extended range.
      continue;
    }
    SCOPED_TRACE("transfer characteristics: " + std::to_string(tc));

    avifTransferFunction to_linear;
    avifTransferFunctionInitGammaToLinear(&to_linear, tc,
                                          AVIF_COLOR_PRIMARIES_BT2020);
    avifTransferFunction to_gamma;
    avifTransferFunctionInitLinearToGamma(&to_gamma, tc,
                                          AVIF_COLOR_PRIMARIES_BT2020);

    const float expected_max_linear = ApplyGrayTransfer(to_linear, 1.0f);
    for (const float g : kHighGammas) {
      const float linear = ApplyGrayTransfer(to_linear, g);
      EXPECT_TRUE(std::isfinite(linear)) << "gamma=" << g;
      EXPECT_NEAR(linear, expected_max_linear, 1e-5f) << "gamma=" << g;
    }

    for (const float lin : kHighLinears) {
      const float gamma = ApplyGrayTransfer(to_gamma, lin);
      EXPECT_TRUE(std::isfinite(gamma)) << "linear=" << lin;
      EXPECT_GE(gamma, 0.0f) << "linear=" << lin;
      EXPECT_LE(gamma, 1.0f) << "linear=" << lin;
      if (lin >= expected_max_linear) {
        EXPECT_NEAR(gamma, 1.0f, 1e-5f) << "linear=" << lin;
      }
    }

    const float expected_min_linear =
        (tc == AVIF_TRANSFER_CHARACTERISTICS_BT1361)
            ? -0.25f
            : ApplyGrayTransfer(to_linear, 0.0f);
    const float expected_min_gamma =
        (tc == AVIF_TRANSFER_CHARACTERISTICS_BT1361) ? -0.25f : 0.0f;
    for (const float v : kNegInputs) {
      const float linear = ApplyGrayTransfer(to_linear, v);
      EXPECT_TRUE(std::isfinite(linear)) << "gamma=" << v;
      EXPECT_NEAR(linear, expected_min_linear, 1e-6f) << "gamma=" << v;

      const float gamma = ApplyGrayTransfer(to_gamma, v);
      EXPECT_TRUE(std::isfinite(gamma)) << "linear=" << v;
      EXPECT_NEAR(gamma, expected_min_gamma, 1e-6f) << "linear=" << v;
    }
  }
}

TEST(TransferCharacteristicsTest, NaNInputsDoNotPropagateOrReturnPeakWhite) {
  const float kNaN = std::numeric_limits<float>::quiet_NaN();

  for (int tc_idx = 0; tc_idx <= kMaxTransferCharacteristic; ++tc_idx) {
    const avifTransferCharacteristics tc = (avifTransferCharacteristics)tc_idx;
    SCOPED_TRACE("transfer characteristics: " + std::to_string(tc));

    avifTransferFunction to_linear;
    avifTransferFunctionInitGammaToLinear(&to_linear, tc,
                                          AVIF_COLOR_PRIMARIES_BT2020);
    avifTransferFunction to_gamma;
    avifTransferFunctionInitLinearToGamma(&to_gamma, tc,
                                          AVIF_COLOR_PRIMARIES_BT2020);

    const float expected_linear = ApplyGrayTransfer(to_linear, 0.0f);
    const float lin_from_nan = ApplyGrayTransfer(to_linear, kNaN);
    EXPECT_FALSE(std::isnan(lin_from_nan));
    EXPECT_NEAR(lin_from_nan, expected_linear, 1e-6f);

    const float gamma_from_nan = ApplyGrayTransfer(to_gamma, kNaN);
    EXPECT_FALSE(std::isnan(gamma_from_nan));
    EXPECT_EQ(gamma_from_nan, 0.0f);
  }

  // In HLG inverse EOTF, a single NaN channel should clamp only that channel
  // to 0.0f instead of poisoning Y_D and zeroing out the other valid channels.
  avifTransferFunction hlg_to_gamma;
  avifTransferFunctionInitLinearToGamma(&hlg_to_gamma,
                                        AVIF_TRANSFER_CHARACTERISTICS_HLG,
                                        AVIF_COLOR_PRIMARIES_BT2020);
  const auto with_nan = ApplyTransfer(hlg_to_gamma, {kNaN, 1.0f, 1.0f});
  const auto with_zero = ApplyTransfer(hlg_to_gamma, {0.0f, 1.0f, 1.0f});
  for (int c = 0; c < 3; ++c) {
    EXPECT_FALSE(std::isnan(with_nan[c]));
    EXPECT_NEAR(with_nan[c], with_zero[c], 1e-6f);
  }
  EXPECT_GT(with_nan[1], 0.0f);
  EXPECT_GT(with_nan[2], 0.0f);
}

TEST(TransferCharacteristicsTest, HdrToSmpte428PixelConversionDoesNotOverflow) {
  avifTransferFunction pq_to_linear;
  avifTransferFunctionInitGammaToLinear(&pq_to_linear,
                                        AVIF_TRANSFER_CHARACTERISTICS_PQ,
                                        AVIF_COLOR_PRIMARIES_BT2020);
  avifTransferFunction smpte428_to_gamma;
  avifTransferFunctionInitLinearToGamma(&smpte428_to_gamma,
                                        AVIF_TRANSFER_CHARACTERISTICS_SMPTE428,
                                        AVIF_COLOR_PRIMARIES_XYZ);

  float rgba[4] = {1.0f, 0.8f, 0.5f, 1.0f};
  avifTransferFunctionApply(&pq_to_linear, rgba);
  avifTransferFunctionApply(&smpte428_to_gamma, rgba);
  for (int c = 0; c < 3; ++c) {
    ASSERT_TRUE(std::isfinite(rgba[c]));
    ASSERT_GE(rgba[c], 0.0f);
    ASSERT_LE(rgba[c], 1.0f);
  }

  // Converting the output directly into 8-bit and 16-bit integer RGB pixels
  // must not assert or trigger float-cast-overflow in avifSetRGBAPixel().
  for (uint32_t depth : {8u, 16u}) {
    ImagePtr img(avifImageCreate(1, 1, depth, AVIF_PIXEL_FORMAT_YUV444));
    ASSERT_NE(img, nullptr);
    testutil::AvifRgbImage dst(img.get(), depth, AVIF_RGB_FORMAT_RGB);
    avifRGBColorSpaceInfo dst_info;
    ASSERT_TRUE(avifGetRGBColorSpaceInfo(&dst, &dst_info));
    avifSetRGBAPixel(&dst, 0, 0, &dst_info, rgba);
    float round_trip[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    avifGetRGBAPixel(&dst, 0, 0, &dst_info, round_trip);
    EXPECT_NEAR(round_trip[0], 1.0f, 1e-3f);
  }
}

TEST(TransferCharacteristicsTest, HalfFloatPQAboveOneGainMapSucceeds) {
  // Build a 1x1 16-bit half-float RGB PQ BT.2020 image containing 2.0f
  // (IEEE 754 binary16 0x4000), which exceeds the PQ asymptote (~1.996f) if
  // avifToLinearPQ() does not clamp gamma to [0, 1].
  GainMapPtr gain_map(avifGainMapCreate());
  ASSERT_NE(gain_map, nullptr);
  gain_map->image = avifImageCreate(1, 1, 8, AVIF_PIXEL_FORMAT_YUV444);
  ASSERT_NE(gain_map->image, nullptr);
  gain_map->image->yuvRange = AVIF_RANGE_FULL;
  gain_map->image->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_IDENTITY;
  ASSERT_EQ(avifImageAllocatePlanes(gain_map->image, AVIF_PLANES_YUV),
            AVIF_RESULT_OK);
  gain_map->image->yuvPlanes[0][0] = 0;
  gain_map->image->yuvPlanes[1][0] = 0;
  gain_map->image->yuvPlanes[2][0] = 0;
  for (int c = 0; c < 3; ++c) {
    gain_map->gainMapMin[c] = {0, 1};
    gain_map->gainMapMax[c] = {1, 1};
    gain_map->gainMapGamma[c] = {1, 1};
    gain_map->baseOffset[c] = {1, 64};
    gain_map->alternateOffset[c] = {1, 64};
  }
  gain_map->baseHdrHeadroom = {0, 1};
  gain_map->alternateHdrHeadroom = {1, 1};
  gain_map->useBaseColorSpace = AVIF_TRUE;

  ImagePtr base_tmpl(avifImageCreate(1, 1, 16, AVIF_PIXEL_FORMAT_YUV444));
  ASSERT_NE(base_tmpl, nullptr);
  avifRGBImage base_rgb;
  avifRGBImageSetDefaults(&base_rgb, base_tmpl.get());
  base_rgb.format = AVIF_RGB_FORMAT_RGB;
  base_rgb.depth = 16;
  base_rgb.isFloat = AVIF_TRUE;
  ASSERT_EQ(avifRGBImageAllocatePixels(&base_rgb), AVIF_RESULT_OK);
  uint16_t* const pixels = reinterpret_cast<uint16_t*>(base_rgb.pixels);
  pixels[0] = 0x4000;  // 2.0f in IEEE 754 half-float
  pixels[1] = 0x4000;
  pixels[2] = 0x4000;

  avifRGBImage out_rgb;
  memset(&out_rgb, 0, sizeof(out_rgb));
  out_rgb.depth = 8;
  out_rgb.format = AVIF_RGB_FORMAT_RGB;

  avifContentLightLevelInformationBox clli;
  memset(&clli, 0, sizeof(clli));
  avifDiagnostics diag;
  avifDiagnosticsClearError(&diag);

  const avifResult res = avifRGBImageApplyGainMap(
      &base_rgb, AVIF_COLOR_PRIMARIES_BT2020, AVIF_TRANSFER_CHARACTERISTICS_PQ,
      gain_map.get(), /*hdrHeadroom=*/1.0f, AVIF_COLOR_PRIMARIES_BT709,
      AVIF_TRANSFER_CHARACTERISTICS_SRGB, &out_rgb, &clli, &diag);
  EXPECT_EQ(res, AVIF_RESULT_OK) << diag.error;
  if (res == AVIF_RESULT_OK) {
    EXPECT_NE(out_rgb.pixels, nullptr);
    if (out_rgb.pixels != nullptr) {
      EXPECT_EQ(out_rgb.pixels[0], 255u);
      EXPECT_EQ(out_rgb.pixels[1], 255u);
      EXPECT_EQ(out_rgb.pixels[2], 255u);
    }
  }

  avifRGBImageFreePixels(&out_rgb);
  avifRGBImageFreePixels(&base_rgb);
}

TEST(ColorPrimariesTest, NullAndEdgeInputs) {
  avifColorPrimariesGetValues(AVIF_COLOR_PRIMARIES_BT709, nullptr);

  const char* name = "sentinel";
  EXPECT_EQ(avifColorPrimariesFind(nullptr, &name),
            AVIF_COLOR_PRIMARIES_UNKNOWN);
  EXPECT_EQ(name, nullptr);
  EXPECT_EQ(avifColorPrimariesFind(nullptr, nullptr),
            AVIF_COLOR_PRIMARIES_UNKNOWN);

  const float kNaN = std::numeric_limits<float>::quiet_NaN();
  const float nan_primaries[8] = {kNaN, kNaN, kNaN, kNaN,
                                  kNaN, kNaN, kNaN, kNaN};
  name = "sentinel";
  EXPECT_EQ(avifColorPrimariesFind(nan_primaries, &name),
            AVIF_COLOR_PRIMARIES_UNKNOWN);
  EXPECT_EQ(name, nullptr);

  EXPECT_EQ(avifTransferCharacteristicsGetGamma(
                AVIF_TRANSFER_CHARACTERISTICS_LINEAR, nullptr),
            AVIF_RESULT_INVALID_ARGUMENT);
  EXPECT_EQ(avifTransferCharacteristicsFindByGamma(kNaN),
            AVIF_TRANSFER_CHARACTERISTICS_UNKNOWN);
  EXPECT_EQ(avifTransferCharacteristicsFindByGamma(
                std::numeric_limits<float>::infinity()),
            AVIF_TRANSFER_CHARACTERISTICS_UNKNOWN);
  EXPECT_EQ(avifTransferCharacteristicsFindByGamma(
                -std::numeric_limits<float>::infinity()),
            AVIF_TRANSFER_CHARACTERISTICS_UNKNOWN);

  float kr = -1.0f;
  float kg = -1.0f;
  float kb = -1.0f;
  avifCalcYUVCoefficients(nullptr, &kr, &kg, &kb);
  EXPECT_NEAR(kr, 0.299f, 1e-6f);
  EXPECT_NEAR(kb, 0.114f, 1e-6f);
  EXPECT_NEAR(kr + kg + kb, 1.0f, 1e-6f);
  avifCalcYUVCoefficients(nullptr, nullptr, nullptr, nullptr);

  avifColorPrimariesComputeYCoeffs(AVIF_COLOR_PRIMARIES_BT709, nullptr);
  const avifColorPrimaries all_primaries[] = {
      AVIF_COLOR_PRIMARIES_UNKNOWN,     AVIF_COLOR_PRIMARIES_BT709,
      AVIF_COLOR_PRIMARIES_UNSPECIFIED, AVIF_COLOR_PRIMARIES_BT470M,
      AVIF_COLOR_PRIMARIES_BT470BG,     AVIF_COLOR_PRIMARIES_BT601,
      AVIF_COLOR_PRIMARIES_SMPTE240,    AVIF_COLOR_PRIMARIES_GENERIC_FILM,
      AVIF_COLOR_PRIMARIES_BT2020,      AVIF_COLOR_PRIMARIES_XYZ,
      AVIF_COLOR_PRIMARIES_SMPTE431,    AVIF_COLOR_PRIMARIES_SMPTE432,
      AVIF_COLOR_PRIMARIES_EBU3213,
  };
  for (const avifColorPrimaries cp : all_primaries) {
    float coeffs[3] = {-1.0f, -1.0f, -1.0f};
    avifColorPrimariesComputeYCoeffs(cp, coeffs);
    EXPECT_TRUE(std::isfinite(coeffs[0]));
    EXPECT_TRUE(std::isfinite(coeffs[1]));
    EXPECT_TRUE(std::isfinite(coeffs[2]));
    EXPECT_GE(coeffs[0], 0.0f);
    EXPECT_GT(coeffs[1], 0.0f);
    EXPECT_GE(coeffs[2], 0.0f);
    EXPECT_NEAR(coeffs[0] + coeffs[1] + coeffs[2], 1.0f, 1e-5f);
  }

  avifTransferFunctionInitGammaToLinear(
      nullptr, AVIF_TRANSFER_CHARACTERISTICS_SRGB, AVIF_COLOR_PRIMARIES_BT709);
  avifTransferFunctionInitLinearToGamma(
      nullptr, AVIF_TRANSFER_CHARACTERISTICS_HLG, AVIF_COLOR_PRIMARIES_BT2020);
  float rgb[3] = {0.25f, 0.5f, 0.75f};
  avifTransferFunctionApply(nullptr, rgb);
  avifTransferFunction tf;
  avifTransferFunctionInitGammaToLinear(&tf, AVIF_TRANSFER_CHARACTERISTICS_SRGB,
                                        AVIF_COLOR_PRIMARIES_BT709);
  avifTransferFunctionApply(&tf, nullptr);
  avifTransferFunction zero_tf;
  memset(&zero_tf, 0, sizeof(zero_tf));
  avifTransferFunctionApply(&zero_tf, rgb);
  EXPECT_EQ(rgb[0], 0.25f);
  EXPECT_EQ(rgb[1], 0.5f);
  EXPECT_EQ(rgb[2], 0.75f);
}

}  // namespace
}  // namespace avif
