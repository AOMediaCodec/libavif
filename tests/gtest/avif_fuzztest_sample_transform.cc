// Copyright 2026 Google LLC
// SPDX-License-Identifier: BSD-2-Clause
//
// Fuzzes libavif's Sample Transform ('sato') bit-depth extension feature:
// encoder->sampleTransformRecipe (including values outside of the enum) on
// 16-bit images, decoded with fuzzed decoder options whose
// imageContentToDecode flag toggles AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS.
//
// The BIT_DEPTH_EXTENSION_12B_8B_OVERLAP_4B recipe additionally drives the
// encoder-internal encode/decode of the base image
// (avifEncoderDecodeSatoBaseImage), exercising the 'sato' metadata parsing
// (read.c) and the sample transform apply paths (sampletransform.c) that no
// other fuzz target reaches (the only shipped 'sato' file in the corpus is a
// single fixed sample, and no harness sets the recipe).
//
// Contract verified against src/write.c avifEncoderAddImageInternal():
//  - recipes 1..3 with a 16-bit image and no gain map encode successfully;
//  - any other recipe value is rejected with AVIF_RESULT_NOT_IMPLEMENTED
//    (out-of-enum recipes hit the CHECKERR at the bit depth extension gate,
//    AVIF_SAMPLE_TRANSFORM_NONE fails at the codec because AV1 cannot encode
//    16-bit samples).

#include <cstdint>
#include <vector>

#include "avif/avif.h"
#include "avif_fuzztest_helpers.h"
#include "aviftest_helpers.h"
#include "fuzztest/fuzztest.h"
#include "gtest/gtest.h"

using ::fuzztest::Arbitrary;
using ::fuzztest::ContainerOf;
using ::fuzztest::FlatMap;
using ::fuzztest::InRange;
using ::fuzztest::Just;
using ::fuzztest::Map;

namespace avif {
namespace testutil {
namespace {

//------------------------------------------------------------------------------
// 16-bit image generator: Sample Transforms are only supported for 16-bit
// input images (write.c rejects other depths with NOT_IMPLEMENTED), so the
// domain is restricted to depth 16 to keep every fuzzed input on the sato
// paths instead of tripping a known rejection.

ImagePtr CreateAvifImage16bitOnly(size_t width, size_t height,
                                  avifPixelFormat pixel_format, bool has_alpha,
                                  const std::vector<uint16_t>& samples) {
  return CreateAvifImage16b(width, height, /*depth=*/16, pixel_format,
                            has_alpha, samples);
}

inline auto ArbitraryAvifImage16bitOnly() {
  return FlatMap(
      [](size_t width, size_t height, avifPixelFormat pixel_format,
         bool has_alpha) {
        return Map(
            CreateAvifImage16bitOnly, Just(width), Just(height),
            Just(pixel_format), Just(has_alpha),
            ContainerOf<std::vector<uint16_t>>(InRange<uint16_t>(0, 65535))
                .WithSize(GetNumSamples(/*num_frames=*/1, width, height,
                                        pixel_format, has_alpha)));
      },
      InRange<uint16_t>(1, kMaxDimension), InRange<uint16_t>(1, kMaxDimension),
      ArbitraryPixelFormat(), Arbitrary<bool>());
}

//------------------------------------------------------------------------------
// Encodes a 16-bit image with the fuzzed sample transform recipe, then decodes
// it back with fuzzed decoder options.

void EncodeDecodeSampleTransform(ImagePtr image, EncoderPtr encoder,
                                 DecoderPtr decoder, int recipe) {
  ASSERT_NE(image.get(), nullptr);
  ASSERT_NE(encoder.get(), nullptr);
  ASSERT_NE(decoder.get(), nullptr);
  ASSERT_EQ(image->depth, 16);

  encoder->sampleTransformRecipe =
      static_cast<avifSampleTransformRecipe>(recipe);

  const bool valid_recipe =
      recipe == AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B ||
      recipe == AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_4B ||
      recipe == AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_8B_OVERLAP_4B;

  AvifRwData encoded_data;
  const avifResult encoder_result =
      avifEncoderWrite(encoder.get(), image.get(), &encoded_data);
  // Contract from avifEncoderAddImageInternal()/avifValidateEncoderState:
  //  - recipes 1..3 with a 16-bit image and no gain map encode successfully;
  //  - AVIF_SAMPLE_TRANSFORM_NONE with a 16-bit image is rejected with
  //    AVIF_RESULT_UNSUPPORTED_DEPTH (the generic depth check runs first and
  //    AV1 cannot encode 16-bit samples);
  //  - any other recipe value is rejected with AVIF_RESULT_NOT_IMPLEMENTED
  //    at the bit depth extension gate.
  avifResult expected_result = AVIF_RESULT_NOT_IMPLEMENTED;
  if (valid_recipe) {
    expected_result = AVIF_RESULT_OK;
  } else if (recipe == AVIF_SAMPLE_TRANSFORM_NONE) {
    expected_result = AVIF_RESULT_UNSUPPORTED_DEPTH;
  }
  ASSERT_EQ(encoder_result, expected_result)
      << avifResultToString(encoder_result) << ": " << encoder->diag.error;
  if (encoder_result != AVIF_RESULT_OK) {
    return;
  }

  ImagePtr decoded_image(avifImageCreateEmpty());
  ASSERT_NE(decoded_image.get(), nullptr);
  const avifResult decoder_result = avifDecoderReadMemory(
      decoder.get(), decoded_image.get(), encoded_data.data, encoded_data.size);
  ASSERT_EQ(decoder_result, AVIF_RESULT_OK)
      << avifResultToString(decoder_result) << ": " << decoder->diag.error;

  EXPECT_EQ(decoded_image->width, image->width);
  EXPECT_EQ(decoded_image->height, image->height);

  if (decoder->imageContentToDecode & AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS) {
    // The hidden item is combined with the base image, reconstructing the
    // original 16-bit samples.
    EXPECT_EQ(decoded_image->depth, 16);
  } else {
    // Backward-compatible base-only decode: the base item holds the top 8
    // bits for 8B_8B (QUOTIENT 256), and the top 12 bits for 12B_4B and
    // 12B_8B_OVERLAP_4B (QUOTIENT 16).
    EXPECT_EQ(
        decoded_image->depth,
        recipe == AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B ? 8 : 12);
  }
}

FUZZ_TEST(SampleTransformAvifFuzzTest, EncodeDecodeSampleTransform)
    .WithDomains(ArbitraryAvifImage16bitOnly(), ArbitraryAvifEncoder(),
                 ArbitraryAvifDecoder(),
                 /*recipe=*/InRange(0, 4));

//------------------------------------------------------------------------------
}  // namespace
}  // namespace testutil
}  // namespace avif
