// Copyright 2023 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <array>
#include <cmath>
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

}  // namespace
}  // namespace avif
