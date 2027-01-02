// Copyright 2023 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <cstdint>
#include <cstring>

#include "avif/avif.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

TEST(BasicTest, EncodeDecode) {
  ImagePtr image =
      testutil::CreateImage(/*width=*/12, /*height=*/34, /*depth=*/8,
                            AVIF_PIXEL_FORMAT_YUV420, AVIF_PLANES_ALL);
  ASSERT_NE(image, nullptr);
  testutil::FillImageGradient(image.get());

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  testutil::AvifRwData encoded;
  avifResult result = avifEncoderWrite(encoder.get(), image.get(), &encoded);
  ASSERT_EQ(result, AVIF_RESULT_OK) << avifResultToString(result);

  ImagePtr decoded(avifImageCreateEmpty());
  ASSERT_NE(decoded, nullptr);
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  result = avifDecoderReadMemory(decoder.get(), decoded.get(), encoded.data,
                                 encoded.size);
  ASSERT_EQ(result, AVIF_RESULT_OK) << avifResultToString(result);
  EXPECT_EQ(decoder->imageSequenceTrackPresent, AVIF_FALSE);

  // Verify that the input and decoded images are close.
  ASSERT_GT(testutil::GetPsnr(*image, *decoded), 40.0);

  // Uncomment the following to save the encoded image as an AVIF file.
  //  std::ofstream("/tmp/avifbasictest.avif", std::ios::binary)
  //      .write(reinterpret_cast<char*>(encoded.data), encoded.size);

  // Uncomment the following to save the decoded image as a PNG file.
  //  testutil::WriteImage(decoded.get(), "/tmp/avifbasictest.png");
}

TEST(BasicTest, RGBImageCleanup) {
  // Make sure the following does not create sanitizer bugs.
  ImagePtr image =
      testutil::CreateImage(/*width=*/12, /*height=*/34, /*depth=*/8,
                            AVIF_PIXEL_FORMAT_YUV420, AVIF_PLANES_ALL);

  avifRGBImage rgb;
  avifRGBImageSetDefaults(&rgb, image.get());
  RGBImageCleanup cleanup(&rgb);
  ASSERT_EQ(avifRGBImageAllocatePixels(&rgb), AVIF_RESULT_OK);
}

TEST(BasicTest, RWDataSetSelfAndSlice) {
  testutil::AvifRwData raw;
  const uint8_t kInput[10] = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9'};
  ASSERT_EQ(avifRWDataSet(&raw, kInput, sizeof(kInput)), AVIF_RESULT_OK);
  ASSERT_EQ(raw.size, sizeof(kInput));
  EXPECT_EQ(std::memcmp(raw.data, kInput, sizeof(kInput)), 0);

  // Self-assignment of the same buffer must not trigger memcpy overlap UB.
  ASSERT_EQ(avifRWDataSet(&raw, raw.data, raw.size), AVIF_RESULT_OK);
  ASSERT_EQ(raw.size, sizeof(kInput));
  EXPECT_EQ(std::memcmp(raw.data, kInput, sizeof(kInput)), 0);

  // Slicing into raw.data itself must copy before freeing the old buffer.
  ASSERT_EQ(avifRWDataSet(&raw, raw.data + 3, 4), AVIF_RESULT_OK);
  ASSERT_EQ(raw.size, 4u);
  EXPECT_EQ(std::memcmp(raw.data, "3456", 4), 0);

  // NULL source with nonzero length must fail without mutating raw.
  EXPECT_EQ(avifRWDataSet(&raw, nullptr, 4), AVIF_RESULT_INVALID_ARGUMENT);
  ASSERT_EQ(raw.size, 4u);
  EXPECT_EQ(std::memcmp(raw.data, "3456", 4), 0);

  // Zero length clears the buffer.
  ASSERT_EQ(avifRWDataSet(&raw, nullptr, 0), AVIF_RESULT_OK);
  EXPECT_EQ(raw.data, nullptr);
  EXPECT_EQ(raw.size, 0u);
}

}  // namespace
}  // namespace avif
