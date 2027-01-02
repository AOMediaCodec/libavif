// Copyright 2026 Google LLC
// SPDX-License-Identifier: BSD-2-Clause
//
// Fuzzes libavif's gain map API: avifImageApplyGainMap(),
// avifRGBImageApplyGainMap() and avifImageComputeGainMap(), with fully fuzzed
// gain map metadata (per-channel min/max/gamma and base/alternate offsets as
// signed fractions, HDR headrooms, alternate image colorimetry) and fuzzed
// base/gain map images.
//
// Rationale: no other fuzz target calls any of these entry points, so all of
// src/gainmap.c, src/colrconvert.c (RGB<->XYZD50 matrices used by the gain map
// math), the color transfer functions of src/colr.c and the mismatched-size
// gain map rescaling path were dark in the production coverage reports, while
// the gain map metadata is attacker-controlled data parsed from AVIF files in
// the wild (tone-mapped image box) and applied by consumers (browsers,
// avifgainmaputil) on decoded content.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include "avif/avif.h"
#include "avif_fuzztest_helpers.h"
#include "aviftest_helpers.h"
#include "fuzztest/fuzztest.h"
#include "gtest/gtest.h"

using ::fuzztest::Arbitrary;
using ::fuzztest::ElementOf;
using ::fuzztest::InRange;
using ::fuzztest::Just;
using ::fuzztest::Map;
using ::fuzztest::NonZero;

namespace avif {
namespace testutil {
namespace {

//------------------------------------------------------------------------------
// Fuzzed gain map metadata (scalars; fractions are rebuilt in the body so that
// most combinations satisfy avifGainMapValidateMetadata() and reach the math,
// while inverted ones deterministically exercise the rejection paths).

struct GainMapMetadata {
  int min_n0, min_n1, min_n2;        // gainMapMin numerators.
  int max_n0, max_n1, max_n2;        // gainMapMax numerators.
  int gamma_n0, gamma_n1, gamma_n2;  // gainMapGamma numerators (0 rejected).
  uint32_t gamma_d0, gamma_d1, gamma_d2;      // gainMapGamma denominators.
  int base_off_n0, base_off_n1, base_off_n2;  // baseOffset numerators.
  int alt_off_n0, alt_off_n1, alt_off_n2;     // alternateOffset numerators.
  uint32_t den0, den1, den2;                  // shared non-zero denominators.
  uint32_t base_hr_n, base_hr_d;              // baseHdrHeadroom fraction.
  uint32_t alt_hr_n, alt_hr_d;                // alternateHdrHeadroom fraction.
  bool use_base_color_space;
  int alt_color_primaries;           // 0..255, valid or not.
  int alt_transfer_characteristics;  // 0..255, valid or not.
  bool has_alt_icc;
  std::vector<uint8_t> alt_icc;
};

GainMapMetadata MakeGainMapMetadata(
    const std::pair<avifSignedFraction, avifSignedFraction>& minmax0,
    const std::pair<avifSignedFraction, avifSignedFraction>& minmax1,
    const std::pair<avifSignedFraction, avifSignedFraction>& minmax2,
    int gamma_n0, int gamma_n1, int gamma_n2, uint32_t gamma_d0,
    uint32_t gamma_d1, uint32_t gamma_d2, int base_off_n0, int base_off_n1,
    int base_off_n2, int alt_off_n0, int alt_off_n1, int alt_off_n2,
    uint32_t base_hr_n, uint32_t base_hr_d, uint32_t alt_hr_n,
    uint32_t alt_hr_d, bool use_base_color_space, int alt_color_primaries,
    int alt_transfer_characteristics, bool has_alt_icc,
    std::vector<uint8_t> alt_icc) {
  GainMapMetadata m;
  m.min_n0 = minmax0.first.n;
  m.max_n0 = minmax0.second.n;
  m.min_n1 = minmax1.first.n;
  m.max_n1 = minmax1.second.n;
  m.min_n2 = minmax2.first.n;
  m.max_n2 = minmax2.second.n;
  m.den0 = minmax0.first.d;
  m.den1 = minmax1.first.d;
  m.den2 = minmax2.first.d;
  m.gamma_n0 = gamma_n0;
  m.gamma_n1 = gamma_n1;
  m.gamma_n2 = gamma_n2;
  m.gamma_d0 = gamma_d0;
  m.gamma_d1 = gamma_d1;
  m.gamma_d2 = gamma_d2;
  m.base_off_n0 = base_off_n0;
  m.base_off_n1 = base_off_n1;
  m.base_off_n2 = base_off_n2;
  m.alt_off_n0 = alt_off_n0;
  m.alt_off_n1 = alt_off_n1;
  m.alt_off_n2 = alt_off_n2;
  m.base_hr_n = base_hr_n;
  m.base_hr_d = base_hr_d;
  m.alt_hr_n = alt_hr_n;
  m.alt_hr_d = alt_hr_d;
  m.use_base_color_space = use_base_color_space;
  m.alt_color_primaries = alt_color_primaries;
  m.alt_transfer_characteristics = alt_transfer_characteristics;
  m.has_alt_icc = has_alt_icc;
  m.alt_icc = std::move(alt_icc);
  return m;
}

// Same as ArbitraryMinMaxSignedFraction() but with min > max, to exercise the
// metadata validation rejection path deterministically.
inline auto ArbitraryMinMaxSignedFractionSwapped() {
  return Map(
      [](const std::pair<avifSignedFraction, avifSignedFraction>& minmax) {
        return std::make_pair(minmax.second, minmax.first);
      },
      ArbitraryMinMaxSignedFraction());
}

inline auto ArbitraryGainMapMetadata() {
  return Map(MakeGainMapMetadata,
             /*minmax0=*/
             fuzztest::OneOf(ArbitraryMinMaxSignedFraction(),
                             ArbitraryMinMaxSignedFractionSwapped()),
             /*minmax1=*/
             fuzztest::OneOf(ArbitraryMinMaxSignedFraction(),
                             ArbitraryMinMaxSignedFractionSwapped()),
             /*minmax2=*/
             fuzztest::OneOf(ArbitraryMinMaxSignedFraction(),
                             ArbitraryMinMaxSignedFractionSwapped()),
             /*gamma_n0=*/InRange(-4, 4), /*gamma_n1=*/InRange(-4, 4),
             /*gamma_n2=*/InRange(-4, 4),
             /*gamma_d0=*/NonZero<uint32_t>(), /*gamma_d1=*/NonZero<uint32_t>(),
             /*gamma_d2=*/NonZero<uint32_t>(),
             /*base_off_n0=*/Arbitrary<int32_t>(),
             /*base_off_n1=*/Arbitrary<int32_t>(),
             /*base_off_n2=*/Arbitrary<int32_t>(),
             /*alt_off_n0=*/Arbitrary<int32_t>(),
             /*alt_off_n1=*/Arbitrary<int32_t>(),
             /*alt_off_n2=*/Arbitrary<int32_t>(),
             /*base_hr_n=*/InRange(0, 1000), /*base_hr_d=*/NonZero<uint32_t>(),
             /*alt_hr_n=*/InRange(0, 1000), /*alt_hr_d=*/NonZero<uint32_t>(),
             /*use_base_color_space=*/Arbitrary<bool>(),
             /*alt_color_primaries=*/InRange(0, 255),
             /*alt_transfer_characteristics=*/InRange(0, 255),
             /*has_alt_icc=*/Arbitrary<bool>(),
             /*alt_icc=*/Arbitrary<std::vector<uint8_t>>().WithMaxSize(1024));
}

//------------------------------------------------------------------------------
// Fills a freshly created avifGainMap with fuzzed metadata.

void FillGainMapMetadata(const GainMapMetadata& m, avifGainMap* gain_map) {
  gain_map->gainMapMin[0] = {m.min_n0, m.den0};
  gain_map->gainMapMin[1] = {m.min_n1, m.den1};
  gain_map->gainMapMin[2] = {m.min_n2, m.den2};
  gain_map->gainMapMax[0] = {m.max_n0, m.den0};
  gain_map->gainMapMax[1] = {m.max_n1, m.den1};
  gain_map->gainMapMax[2] = {m.max_n2, m.den2};
  // gainMapGamma is an unsigned fraction; the fuzzed numerator is a small
  // signed int (negative values wrap deterministically and are only rejected
  // when exactly 0 by avifGainMapValidateMetadata).
  gain_map->gainMapGamma[0] = {static_cast<uint32_t>(m.gamma_n0), m.gamma_d0};
  gain_map->gainMapGamma[1] = {static_cast<uint32_t>(m.gamma_n1), m.gamma_d1};
  gain_map->gainMapGamma[2] = {static_cast<uint32_t>(m.gamma_n2), m.gamma_d2};
  gain_map->baseOffset[0] = {m.base_off_n0, m.den0};
  gain_map->baseOffset[1] = {m.base_off_n1, m.den1};
  gain_map->baseOffset[2] = {m.base_off_n2, m.den2};
  gain_map->alternateOffset[0] = {m.alt_off_n0, m.den0};
  gain_map->alternateOffset[1] = {m.alt_off_n1, m.den1};
  gain_map->alternateOffset[2] = {m.alt_off_n2, m.den2};
  gain_map->baseHdrHeadroom = {m.base_hr_n, m.base_hr_d};
  gain_map->alternateHdrHeadroom = {m.alt_hr_n, m.alt_hr_d};
  gain_map->useBaseColorSpace = m.use_base_color_space ? 1 : 0;
  gain_map->altColorPrimaries =
      static_cast<avifColorPrimaries>(m.alt_color_primaries);
  gain_map->altTransferCharacteristics =
      static_cast<avifTransferCharacteristics>(m.alt_transfer_characteristics);
  if (m.has_alt_icc && !m.alt_icc.empty()) {
    avifRWDataSet(&gain_map->altICC, m.alt_icc.data(), m.alt_icc.size());
  }
}

// The apply API has several valid outcomes: success, rejection of the fuzzed
// arguments (invalid metadata or headroom), unsupported configurations, and
// documented degenerate-parameter rejections (NaN detection) or internal
// reformat failures on fuzzed colorimetry.
bool IsValidApplyResult(avifResult result) {
  return result == AVIF_RESULT_OK || result == AVIF_RESULT_INVALID_ARGUMENT ||
         result == AVIF_RESULT_NOT_IMPLEMENTED ||
         result == AVIF_RESULT_REFORMAT_FAILED ||
         result == AVIF_RESULT_INVALID_TONE_MAPPED_IMAGE;
}

void ConfigureToneMappedImage(avifRGBImage* tone_mapped, int rgb_format,
                              int depth, bool is_float, bool avoid_libyuv) {
  std::memset(tone_mapped, 0, sizeof(*tone_mapped));
  tone_mapped->format = static_cast<avifRGBFormat>(rgb_format);
  tone_mapped->depth = depth;
  tone_mapped->isFloat = is_float;
  tone_mapped->avoidLibYUV = avoid_libyuv;
  tone_mapped->chromaUpsampling = AVIF_CHROMA_UPSAMPLING_AUTOMATIC;
  tone_mapped->chromaDownsampling = AVIF_CHROMA_DOWNSAMPLING_AUTOMATIC;
}

//------------------------------------------------------------------------------
// Applies a fully fuzzed gain map to a fuzzed base image.

void ApplyGainMap(ImagePtr base_image, ImagePtr gain_map_image,
                  const GainMapMetadata& metadata, int headroom_x4,
                  int output_cp, int output_tc, int output_rgb_format,
                  int output_depth, bool output_is_float,
                  bool output_avoid_libyuv, bool fill_clli) {
  ASSERT_NE(base_image.get(), nullptr);
  ASSERT_NE(gain_map_image.get(), nullptr);

  GainMapPtr gain_map(avifGainMapCreate());
  ASSERT_NE(gain_map.get(), nullptr);
  FillGainMapMetadata(metadata, gain_map.get());
  // Ownership of the gain map image is transferred to the avifGainMap.
  gain_map->image = gain_map_image.release();

  avifDiagnostics diag;
  avifDiagnosticsClearError(&diag);

  avifRGBImage tone_mapped;
  ConfigureToneMappedImage(&tone_mapped, output_rgb_format, output_depth,
                           output_is_float, output_avoid_libyuv);
  avifContentLightLevelInformationBox clli;
  std::memset(&clli, 0, sizeof(clli));
  avifContentLightLevelInformationBox* const clli_ptr =
      fill_clli ? &clli : nullptr;

  // headroom_x4 spans a small negative value (rejected) to large headrooms,
  // in steps of 0.25.
  const float hdr_headroom = static_cast<float>(headroom_x4) * 0.25f;
  const avifResult result =
      avifImageApplyGainMap(base_image.get(), gain_map.get(), hdr_headroom,
                            static_cast<avifColorPrimaries>(output_cp),
                            static_cast<avifTransferCharacteristics>(output_tc),
                            &tone_mapped, clli_ptr, &diag);
  EXPECT_TRUE(IsValidApplyResult(result))
      << avifResultToString(result) << ": " << diag.error;
  if (result == AVIF_RESULT_OK) {
    EXPECT_EQ(tone_mapped.width, base_image->width);
    EXPECT_EQ(tone_mapped.height, base_image->height);
    if (clli_ptr != nullptr) {
      // maxPALL (average) cannot exceed maxCLL (maximum).
      EXPECT_LE(clli.maxPALL, clli.maxCLL);
    }
  }
  avifRGBImageFreePixels(&tone_mapped);
}

FUZZ_TEST(GainMapAvifFuzzTest, ApplyGainMap)
    .WithDomains(
        ArbitraryAvifImage(), ArbitraryAvifImage(), ArbitraryGainMapMetadata(),
        /*headroom_x4=*/InRange(-1, 64),
        /*output_cp=*/InRange(0, 255),
        /*output_tc=*/InRange(0, 255),
        /*output_rgb_format=*/InRange(0, int{AVIF_RGB_FORMAT_COUNT} - 1),
        /*output_depth=*/ElementOf({8, 10, 12, 16}),
        /*output_is_float=*/Arbitrary<bool>(),
        /*output_avoid_libyuv=*/Arbitrary<bool>(),
        /*fill_clli=*/Arbitrary<bool>());

//------------------------------------------------------------------------------
// Same as ApplyGainMap but drives avifRGBImageApplyGainMap() directly, with a
// fuzzed RGB conversion of the base image (exercising float RGB pixels).

void ApplyGainMapRgb(ImagePtr base_image, ImagePtr gain_map_image,
                     const GainMapMetadata& metadata, int base_rgb_format,
                     int base_depth, bool base_is_float, bool base_avoid_libyuv,
                     int headroom_x4, int output_cp, int output_tc,
                     int output_rgb_format, int output_depth,
                     bool output_is_float, bool output_avoid_libyuv) {
  ASSERT_NE(base_image.get(), nullptr);
  ASSERT_NE(gain_map_image.get(), nullptr);

  avifRGBImage base_rgb;
  ConfigureToneMappedImage(&base_rgb, base_rgb_format, base_depth,
                           base_is_float, base_avoid_libyuv);
  const avifResult conversion_result =
      avifImageYUVToRGB(base_image.get(), &base_rgb);
  if (conversion_result != AVIF_RESULT_OK) {
    // Unsupported base RGB configuration (e.g. RGB_565 with depth != 8):
    // deterministic rejection, nothing else to do.
    avifRGBImageFreePixels(&base_rgb);
    return;
  }

  GainMapPtr gain_map(avifGainMapCreate());
  ASSERT_NE(gain_map.get(), nullptr);
  FillGainMapMetadata(metadata, gain_map.get());
  gain_map->image = gain_map_image.release();

  avifDiagnostics diag;
  avifDiagnosticsClearError(&diag);

  avifRGBImage tone_mapped;
  ConfigureToneMappedImage(&tone_mapped, output_rgb_format, output_depth,
                           output_is_float, output_avoid_libyuv);

  const float hdr_headroom = static_cast<float>(headroom_x4) * 0.25f;
  const avifResult result = avifRGBImageApplyGainMap(
      &base_rgb, base_image->colorPrimaries,
      base_image->transferCharacteristics, gain_map.get(), hdr_headroom,
      static_cast<avifColorPrimaries>(output_cp),
      static_cast<avifTransferCharacteristics>(output_tc), &tone_mapped,
      /*clli=*/nullptr, &diag);
  EXPECT_TRUE(IsValidApplyResult(result))
      << avifResultToString(result) << ": " << diag.error;
  if (result == AVIF_RESULT_OK) {
    EXPECT_EQ(tone_mapped.width, base_image->width);
    EXPECT_EQ(tone_mapped.height, base_image->height);
  }
  avifRGBImageFreePixels(&base_rgb);
  avifRGBImageFreePixels(&tone_mapped);
}

FUZZ_TEST(GainMapAvifFuzzTest, ApplyGainMapRgb)
    .WithDomains(
        ArbitraryAvifImage(), ArbitraryAvifImage(), ArbitraryGainMapMetadata(),
        /*base_rgb_format=*/InRange(0, int{AVIF_RGB_FORMAT_COUNT} - 1),
        /*base_depth=*/ElementOf({8, 10, 12, 16}),
        /*base_is_float=*/Arbitrary<bool>(),
        /*base_avoid_libyuv=*/Arbitrary<bool>(),
        /*headroom_x4=*/InRange(0, 64),
        /*output_cp=*/InRange(0, 255),
        /*output_tc=*/InRange(0, 255),
        /*output_rgb_format=*/InRange(0, int{AVIF_RGB_FORMAT_COUNT} - 1),
        /*output_depth=*/ElementOf({8, 10, 12, 16}),
        /*output_is_float=*/Arbitrary<bool>(),
        /*output_avoid_libyuv=*/Arbitrary<bool>());

//------------------------------------------------------------------------------
// Computes a gain map between two fuzzed same-sized images (the alternate
// image pixel content is derived from a fuzzed byte seed), then checks the
// result is one of the documented outcomes.

void ComputeGainMap(ImagePtr base_image, const std::vector<uint8_t>& alt_seed,
                    int alt_color_primaries, int alt_transfer_characteristics,
                    int gain_map_depth, avifPixelFormat gain_map_format) {
  ASSERT_NE(base_image.get(), nullptr);
  ASSERT_FALSE(alt_seed.empty());

  // The alternate image must have the same dimensions as the base image.
  ImagePtr alt_image(avifImageCreate(base_image->width, base_image->height,
                                     base_image->depth, base_image->yuvFormat));
  ASSERT_NE(alt_image.get(), nullptr);
  alt_image->colorPrimaries =
      static_cast<avifColorPrimaries>(alt_color_primaries);
  alt_image->transferCharacteristics =
      static_cast<avifTransferCharacteristics>(alt_transfer_characteristics);
  // Fill all planes deterministically from the fuzzed seed.
  const uint8_t* seed = alt_seed.data();
  const size_t seed_size = alt_seed.size();
  size_t seed_idx = 0;
  for (int c = AVIF_CHAN_Y; c <= AVIF_CHAN_A; ++c) {
    uint8_t* plane = avifImagePlane(alt_image.get(), c);
    if (plane == nullptr) {
      continue;
    }
    const uint32_t plane_width = avifImagePlaneWidth(alt_image.get(), c);
    const uint32_t plane_height = avifImagePlaneHeight(alt_image.get(), c);
    const size_t row_size = static_cast<size_t>(plane_width) *
                            (avifImageUsesU16(alt_image.get()) ? 2 : 1);
    for (uint32_t y = 0; y < plane_height; ++y) {
      uint8_t* row = plane + static_cast<size_t>(y) *
                                 avifImagePlaneRowBytes(alt_image.get(), c);
      for (size_t x = 0; x < row_size; ++x) {
        row[x] = seed[seed_idx++];
        if (seed_idx == seed_size) {
          seed_idx = 0;
        }
      }
    }
  }

  GainMapPtr gain_map(avifGainMapCreate());
  ASSERT_NE(gain_map.get(), nullptr);
  // The avifGainMap owns its image member (freed by avifGainMapDestroy).
  gain_map->image = avifImageCreate(base_image->width, base_image->height,
                                    gain_map_depth, gain_map_format);
  ASSERT_NE(gain_map->image, nullptr);

  avifDiagnostics diag;
  avifDiagnosticsClearError(&diag);
  const avifResult result = avifImageComputeGainMap(
      base_image.get(), alt_image.get(), gain_map.get(), &diag);
  EXPECT_TRUE(result == AVIF_RESULT_OK ||
              result == AVIF_RESULT_NOT_IMPLEMENTED ||
              result == AVIF_RESULT_INVALID_ARGUMENT ||
              result == AVIF_RESULT_REFORMAT_FAILED)
      << avifResultToString(result) << ": " << diag.error;
}

FUZZ_TEST(GainMapAvifFuzzTest, ComputeGainMap)
    .WithDomains(
        ArbitraryAvifImage(),
        /*alt_seed=*/
        Arbitrary<std::vector<uint8_t>>().WithMinSize(1).WithMaxSize(4096),
        /*alt_color_primaries=*/InRange(0, 255),
        /*alt_transfer_characteristics=*/InRange(0, 255),
        /*gain_map_depth=*/ElementOf({8, 10, 12}),
        /*gain_map_format=*/ArbitraryPixelFormat());

//------------------------------------------------------------------------------
}  // namespace
}  // namespace testutil
}  // namespace avif
