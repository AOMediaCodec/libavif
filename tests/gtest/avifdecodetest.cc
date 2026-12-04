// Copyright 2023 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <iostream>
#include <string>
#include <vector>

#include "avif/avif.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

// Used to pass the data folder path to the GoogleTest suites.
const char* data_path = nullptr;

TEST(AvifDecodeTest, ColorGridAlphaNoGrid) {
  if (!testutil::Av1DecoderAvailable()) {
    GTEST_SKIP() << "AV1 Codec unavailable, skip test.";
  }
  // Test case from https://github.com/AOMediaCodec/libavif/issues/1203.
  const char* file_name = "color_grid_alpha_nogrid.avif";
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(avifDecoderSetIOFile(decoder.get(),
                                 (std::string(data_path) + file_name).c_str()),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK);
  EXPECT_EQ(decoder->alphaPresent, AVIF_TRUE);
  EXPECT_EQ(decoder->imageSequenceTrackPresent, AVIF_FALSE);
  EXPECT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
  EXPECT_NE(decoder->image->alphaPlane, nullptr);
  EXPECT_GT(decoder->image->alphaRowBytes, 0u);
}

TEST(AvifDecodeTest, ImageContentToDecodeNone) {
  if (!testutil::Av1DecoderAvailable()) {
    GTEST_SKIP() << "AV1 Codec unavailable, skip test.";
  }
  for (const std::string file_name :
       {"paris_icc_exif_xmp.avif", "draw_points_idat.avif",
        "sofa_grid1x5_420.avif", "color_grid_alpha_nogrid.avif",
        "seine_sdr_gainmap_srgb.avif", "draw_points_idat_progressive.avif",
        "weld_sato_12B_8B_q0.avif"}) {
    for (
        avifImageContentTypeFlag image_content_to_decode : {
            AVIF_IMAGE_CONTENT_NONE,
            AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS  // Equivalent to NONE without
                                                  // AVIF_IMAGE_CONTENT_COLOR_AND_ALPHA.
        }) {
      SCOPED_TRACE(file_name);
      DecoderPtr decoder(avifDecoderCreate());
      ASSERT_NE(decoder, nullptr);
      // Do not decode anything.
      decoder->imageContentToDecode = image_content_to_decode;
      ASSERT_EQ(
          avifDecoderSetIOFile(decoder.get(),
                               (std::string(data_path) + file_name).c_str()),
          AVIF_RESULT_OK);
      ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK)
          << decoder->diag.error;
      EXPECT_EQ(decoder->imageSequenceTrackPresent, AVIF_FALSE);
      EXPECT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_NO_CONTENT);
    }
  }
}

TEST(AvifDecodeTest, ParseEmptyData) {
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(avifDecoderSetIOMemory(decoder.get(), nullptr, 0), AVIF_RESULT_OK);
  // No ftyp box was seen.
  ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_INVALID_FTYP);
}

TEST(AvifDecodeTest, ImageContentToDecodeAlphaOnly) {
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(avifDecoderSetIOMemory(decoder.get(), nullptr, 0), AVIF_RESULT_OK);
  decoder->imageContentToDecode = AVIF_IMAGE_CONTENT_ALPHA;
  ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_NOT_IMPLEMENTED);
}

TEST(AvifDecodeTest, Idat) {
  if (!testutil::Av1DecoderAvailable()) {
    GTEST_SKIP() << "AV1 Codec unavailable, skip test.";
  }

  const ImagePtr original = testutil::ReadImage(data_path, "draw_points.png");

  for (const std::string file_name :
       {"draw_points_idat.avif", "draw_points_idat_metasize0.avif",
        "draw_points_idat_progressive.avif",
        "draw_points_idat_progressive_metasize0.avif"}) {
    SCOPED_TRACE(file_name);
    DecoderPtr decoder(avifDecoderCreate());
    ASSERT_NE(decoder, nullptr);
    ASSERT_EQ(avifDecoderSetIOFile(
                  decoder.get(), (std::string(data_path) + file_name).c_str()),
              AVIF_RESULT_OK);
    ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK);
    EXPECT_EQ(decoder->alphaPresent, AVIF_TRUE);
    EXPECT_EQ(decoder->imageSequenceTrackPresent, AVIF_FALSE);
    ASSERT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
    EXPECT_NE(decoder->image->alphaPlane, nullptr);
    EXPECT_GT(decoder->image->alphaRowBytes, 0u);

    EXPECT_EQ(testutil::GetPsnr(*original, *decoder->image), 99.0);
  }
}

// From https://crbug.com/334281983.
TEST(AvifDecodeTest, PeekCompatibleFileTypeBad1) {
  constexpr uint8_t kData[] = {0x00, 0x00, 0x00, 0x1c, 0x66,
                               0x74, 0x79, 0x70, 0x84, 0xca};
  avifROData input = {kData, sizeof(kData)};
  EXPECT_FALSE(avifPeekCompatibleFileType(&input));
}

// From https://crbug.com/334682511.
TEST(AvifDecodeTest, PeekCompatibleFileTypeBad2) {
  constexpr uint8_t kData[] = {0x00, 0x00, 0x00, 0x20, 0x66, 0x74, 0x79,
                               0x70, 0x61, 0x73, 0x31, 0x6d, 0x00, 0x00,
                               0x08, 0x00, 0xd7, 0x89, 0xdb, 0x7f};
  avifROData input = {kData, sizeof(kData)};
  EXPECT_FALSE(avifPeekCompatibleFileType(&input));
}

struct NonPersistentIO {
  std::vector<uint8_t> data;
  avifROData ro_data;
};

// Every read call will explicitly invalidate the pointer returned by the
// previous read call to ensure non-persistent IO.
avifResult NonPersistentRead(struct avifIO* io, uint32_t flags, uint64_t offset,
                             size_t size, avifROData* out) {
  NonPersistentIO* io_data = reinterpret_cast<NonPersistentIO*>(io->data);
  if (flags != 0 || offset > io_data->ro_data.size) {
    return AVIF_RESULT_IO_ERROR;
  }
  uint64_t available_size = io_data->ro_data.size - offset;
  if (size > available_size) {
    size = static_cast<size_t>(available_size);
  }
  // Clear the existing vector.
  std::vector<uint8_t>().swap(io_data->data);
  // Copy new data into the vector.
  io_data->data.reserve(size);
  io_data->data.assign(io_data->ro_data.data + offset,
                       io_data->ro_data.data + offset + size);
  // Set the output.
  out->data = io_data->data.data();
  out->size = size;
  return AVIF_RESULT_OK;
}

TEST(AvifDecodeTest, NonPersistentIOBug506387278) {
  const testutil::AvifRwData avif =
      testutil::ReadFile(std::string(data_path) + "poc_b_506387278.avif");
  NonPersistentIO io_data;
  io_data.ro_data = {/*.data=*/avif.data, /*.size=*/avif.size};
  avifIO io = {/*.destroy=*/nullptr,
               /*.read=*/NonPersistentRead,
               /*.write=*/nullptr,
               /*.sizeHint=*/avif.size,
               /*.persistent=*/false,
               /*.data=*/&io_data};
  // |io| must outlive the decoder.
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  avifDecoderSetIO(decoder.get(), &io);
  ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK);
  EXPECT_EQ(decoder->imageSequenceTrackPresent, AVIF_TRUE);
  EXPECT_EQ(decoder->imageCount, 2);
  if (testutil::Av1DecoderAvailable()) {
    avifResult result = avifDecoderNextImage(decoder.get());
    if (result != AVIF_RESULT_OK) {
      EXPECT_EQ(result, AVIF_RESULT_DECODE_COLOR_FAILED);
      return;
    }
    result = avifDecoderNextImage(decoder.get());
    if (result != AVIF_RESULT_OK) {
      EXPECT_EQ(result, AVIF_RESULT_DECODE_COLOR_FAILED);
      return;
    }
    EXPECT_EQ(avifDecoderNextImage(decoder.get()),
              AVIF_RESULT_NO_IMAGES_REMAINING);
  }
}

TEST(AvifDecodeTest, CodedDimensionsRespectImageDimensionLimit) {
  if (!testutil::Av1EncoderAvailable() || !testutil::Av1DecoderAvailable()) {
    GTEST_SKIP() << "AV1 codec unavailable, skip test.";
  }

  ImagePtr image =
      testutil::CreateImage(/*width=*/64, /*height=*/64, /*depth=*/8,
                            AVIF_PIXEL_FORMAT_YUV420, AVIF_PLANES_YUV);
  ASSERT_NE(image, nullptr);
  testutil::FillImageGradient(image.get());

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  encoder->speed = AVIF_SPEED_FASTEST;
  testutil::AvifRwData encoded;
  ASSERT_EQ(avifEncoderWrite(encoder.get(), image.get(), &encoded),
            AVIF_RESULT_OK);

  // Make a copy with container ispe patched from 64x64 down to 32x32 while
  // keeping the coded 64x64 AV1 frame unchanged so container parsing passes
  // a 32px limit.
  std::vector<uint8_t> patched(encoded.data, encoded.data + encoded.size);
  bool patched_ispe = false;
  for (size_t i = 0; i + 16 <= patched.size(); ++i) {
    if (patched[i] == 'i' && patched[i + 1] == 's' && patched[i + 2] == 'p' &&
        patched[i + 3] == 'e') {
      const uint32_t w = (static_cast<uint32_t>(patched[i + 8]) << 24) |
                         (static_cast<uint32_t>(patched[i + 9]) << 16) |
                         (static_cast<uint32_t>(patched[i + 10]) << 8) |
                         static_cast<uint32_t>(patched[i + 11]);
      const uint32_t h = (static_cast<uint32_t>(patched[i + 12]) << 24) |
                         (static_cast<uint32_t>(patched[i + 13]) << 16) |
                         (static_cast<uint32_t>(patched[i + 14]) << 8) |
                         static_cast<uint32_t>(patched[i + 15]);
      if (w == 64 && h == 64) {
        patched[i + 11] = 32;
        patched[i + 15] = 32;
        patched_ispe = true;
        break;
      }
    }
  }
  ASSERT_TRUE(patched_ispe);

  const avifCodecChoice decoders[] = {
      AVIF_CODEC_CHOICE_AOM,
      AVIF_CODEC_CHOICE_DAV1D,
      AVIF_CODEC_CHOICE_LIBGAV1,
  };
  for (avifCodecChoice codec : decoders) {
    if (avifCodecName(codec, AVIF_CODEC_FLAG_CAN_DECODE) == nullptr) {
      continue;
    }

    // Exceeds imageDimensionLimit (64 > 32) even with imageSizeLimit disabled.
    DecoderPtr decoder(avifDecoderCreate());
    ASSERT_NE(decoder, nullptr);
    decoder->codecChoice = codec;
    decoder->imageSizeLimit = 0;
    decoder->imageDimensionLimit = 32;
    ASSERT_EQ(
        avifDecoderSetIOMemory(decoder.get(), patched.data(), patched.size()),
        AVIF_RESULT_OK);
    ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK);
    EXPECT_EQ(avifDecoderNextImage(decoder.get()),
              AVIF_RESULT_DECODE_COLOR_FAILED);

    // Exceeds imageSizeLimit (64*64 = 4096 > 4095).
    DecoderPtr size_decoder(avifDecoderCreate());
    ASSERT_NE(size_decoder, nullptr);
    size_decoder->codecChoice = codec;
    size_decoder->imageSizeLimit = 4095;
    size_decoder->imageDimensionLimit = 128;
    ASSERT_EQ(avifDecoderSetIOMemory(size_decoder.get(), patched.data(),
                                     patched.size()),
              AVIF_RESULT_OK);
    ASSERT_EQ(avifDecoderParse(size_decoder.get()), AVIF_RESULT_OK);
    EXPECT_EQ(avifDecoderNextImage(size_decoder.get()),
              AVIF_RESULT_DECODE_COLOR_FAILED);

    // Within limits (64 <= 64, 4096 <= 4096) still succeeds.
    DecoderPtr ok_decoder(avifDecoderCreate());
    ASSERT_NE(ok_decoder, nullptr);
    ok_decoder->codecChoice = codec;
    ok_decoder->imageSizeLimit = 4096;
    ok_decoder->imageDimensionLimit = 64;
    ASSERT_EQ(
        avifDecoderSetIOMemory(ok_decoder.get(), encoded.data, encoded.size),
        AVIF_RESULT_OK);
    ASSERT_EQ(avifDecoderParse(ok_decoder.get()), AVIF_RESULT_OK);
    EXPECT_EQ(avifDecoderNextImage(ok_decoder.get()), AVIF_RESULT_OK);
  }
}

}  // namespace
}  // namespace avif

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  if (argc != 2) {
    std::cerr << "There must be exactly one argument containing the path to "
                 "the test data folder"
              << std::endl;
    return 1;
  }
  avif::data_path = argv[1];
  return RUN_ALL_TESTS();
}
