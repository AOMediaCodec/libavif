// Copyright 2022 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <tuple>
#include <vector>

#include "avif/avif.h"
#include "avifincrtest_helpers.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

using testing::Bool;
using testing::Combine;
using testing::Values;

namespace avif {
namespace {

// Used to pass the data folder path to the GoogleTest suites.
const char* data_path = nullptr;

//------------------------------------------------------------------------------

// Check that non-incremental and incremental decodings of a grid AVIF produce
// the same pixels.
TEST(IncrementalTest, Decode) {
  const testutil::AvifRwData encoded_avif =
      testutil::ReadFile(std::string(data_path) + "sofa_grid1x5_420.avif");
  ASSERT_NE(encoded_avif.size, 0u);
  ImagePtr reference(avifImageCreateEmpty());
  ASSERT_NE(reference, nullptr);
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(avifDecoderReadMemory(decoder.get(), reference.get(),
                                  encoded_avif.data, encoded_avif.size),
            AVIF_RESULT_OK);

  // Cell height is hardcoded because there is no API to extract it from an
  // encoded payload.
  ASSERT_EQ(testutil::DecodeIncrementally(
                encoded_avif, decoder.get(),
                /*is_persistent=*/true, /*give_size_hint=*/true,
                /*use_nth_image_api=*/false, *reference,
                /*cell_height=*/154,
                /*enable_fine_incremental_check=*/true),
            AVIF_RESULT_OK);
}

//------------------------------------------------------------------------------

class IncrementalTest
    : public testing::TestWithParam<std::tuple<
          /*width=*/uint32_t, /*height=*/uint32_t, /*create_alpha=*/bool,
          /*flat_cells=*/bool, /*encoded_avif_is_persistent=*/bool,
          /*give_size_hint=*/bool, /*use_nth_image_api=*/bool>> {};

// Encodes then decodes a window of width*height pixels at the middle of the
// image. Check that non-incremental and incremental decodings produce the same
// pixels.
TEST_P(IncrementalTest, EncodeDecode) {
  const uint32_t width = std::get<0>(GetParam());
  const uint32_t height = std::get<1>(GetParam());
  const bool create_alpha = std::get<2>(GetParam());
  const bool flat_cells = std::get<3>(GetParam());
  const bool encoded_avif_is_persistent = std::get<4>(GetParam());
  const bool give_size_hint = std::get<5>(GetParam());
  const bool use_nth_image_api = std::get<6>(GetParam());

  // Load an image. It does not matter that it comes from an AVIF file.
  ImagePtr image(avifImageCreateEmpty());
  ASSERT_NE(image, nullptr);
  const testutil::AvifRwData image_bytes =
      testutil::ReadFile(std::string(data_path) + "sofa_grid1x5_420.avif");
  ASSERT_NE(image_bytes.size, 0u);
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(avifDecoderReadMemory(decoder.get(), image.get(), image_bytes.data,
                                  image_bytes.size),
            AVIF_RESULT_OK);

  // Encode then decode it.
  testutil::AvifRwData encoded_avif;
  uint32_t cell_width, cell_height;
  testutil::EncodeRectAsIncremental(*image, width, height, create_alpha,
                                    flat_cells, &encoded_avif, &cell_width,
                                    &cell_height);

  ASSERT_EQ(testutil::DecodeNonIncrementallyAndIncrementally(
                encoded_avif, decoder.get(), encoded_avif_is_persistent,
                give_size_hint, use_nth_image_api, cell_height,
                /*enable_fine_incremental_check=*/true),
            AVIF_RESULT_OK);
}

INSTANTIATE_TEST_SUITE_P(WholeImage, IncrementalTest,
                         Combine(/*width=*/Values(1024),
                                 /*height=*/Values(770),
                                 /*create_alpha=*/Values(true),
                                 /*flat_cells=*/Bool(),
                                 /*encoded_avif_is_persistent=*/Values(true),
                                 /*give_size_hint=*/Values(true),
                                 /*use_nth_image_api=*/Values(false)));

// avifEncoderAddImageInternal() only accepts grids of one unique cell, or grids
// where width and height are both at least 64.
INSTANTIATE_TEST_SUITE_P(SingleCell, IncrementalTest,
                         Combine(/*width=*/Values(1),
                                 /*height=*/Values(1),
                                 /*create_alpha=*/Bool(),
                                 /*flat_cells=*/Bool(),
                                 /*encoded_avif_is_persistent=*/Bool(),
                                 /*give_size_hint=*/Bool(),
                                 /*use_nth_image_api=*/Bool()));

// Chroma subsampling requires even dimensions. See ISO 23000-22
// section 7.3.11.4.2.
INSTANTIATE_TEST_SUITE_P(SinglePixel, IncrementalTest,
                         Combine(/*width=*/Values(64, 66),
                                 /*height=*/Values(64, 66),
                                 /*create_alpha=*/Bool(),
                                 /*flat_cells=*/Bool(),
                                 /*encoded_avif_is_persistent=*/Bool(),
                                 /*give_size_hint=*/Bool(),
                                 /*use_nth_image_api=*/Bool()));

//------------------------------------------------------------------------------

// Check that avifDecoderDecodedRowCount() returns 0 unless
// decoder->imageContentToDecode is set to at least
// AVIF_IMAGE_CONTENT_COLOR_AND_ALPHA.
// Regression test for b/481550106.
TEST(IncrementalTest, DecodeGainMapOnly) {
  const testutil::AvifRwData encoded_avif = testutil::ReadFile(
      std::string(data_path) + "seine_sdr_gainmap_srgb.avif");
  ASSERT_NE(encoded_avif.size, 0u);
  ImagePtr reference(avifImageCreateEmpty());
  ASSERT_NE(reference, nullptr);
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(avifDecoderReadMemory(decoder.get(), reference.get(),
                                  encoded_avif.data, encoded_avif.size),
            AVIF_RESULT_OK);
  ASSERT_NE(reference->gainMap, nullptr);

  decoder->imageContentToDecode = AVIF_IMAGE_CONTENT_GAIN_MAP;
  ASSERT_EQ(
      testutil::DecodeIncrementally(
          encoded_avif, decoder.get(), /*is_persistent=*/true,
          /*give_size_hint=*/true, /*use_nth_image_api=*/false, *reference,
          /*cell_height=*/154, /*enable_fine_incremental_check=*/true),
      AVIF_RESULT_OK);
}

//------------------------------------------------------------------------------

TEST(IncrementalTest, DecodedRowCountBeforeParse) {
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  EXPECT_EQ(avifDecoderDecodedRowCount(decoder.get()), 0u);
}

// Verifies that incremental decoding does not decode alpha tiles ahead of color
// tile 0 and crash when color tile 0 establishes different dimensions and frees
// decoder->image planes.
TEST(IncrementalTest, MismatchedColorGridAfterPartialAlpha) {
  ImagePtr cell0 =
      testutil::CreateImage(/*width=*/64, /*height=*/64, /*depth=*/8,
                            AVIF_PIXEL_FORMAT_YUV420, AVIF_PLANES_ALL);
  ImagePtr cell1 =
      testutil::CreateImage(/*width=*/64, /*height=*/64, /*depth=*/8,
                            AVIF_PIXEL_FORMAT_YUV420, AVIF_PLANES_ALL);
  ASSERT_NE(cell0, nullptr);
  ASSERT_NE(cell1, nullptr);
  testutil::FillImageGradient(cell0.get());
  testutil::FillImageGradient(cell1.get(), /*offset=*/17);

  // Reserve 8 bytes at the very start of mdat (metadataPass) so both grid
  // payloads can be read during avifDecoderParse() before alpha tile 0.
  const uint8_t kMarker[8] = {'G', 'R', 'I', 'D', 'M', 'A', 'R', 'K'};
  ASSERT_EQ(avifImageSetMetadataXMP(cell0.get(), kMarker, sizeof(kMarker)),
            AVIF_RESULT_OK);

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  encoder->speed = AVIF_SPEED_FASTEST;
  const avifImage* cells[2] = {cell0.get(), cell1.get()};
  ASSERT_EQ(avifEncoderAddImageGrid(encoder.get(), /*gridCols=*/2,
                                    /*gridRows=*/1, cells,
                                    AVIF_ADD_IMAGE_FLAG_SINGLE),
            AVIF_RESULT_OK);
  testutil::AvifRwData encoded;
  ASSERT_EQ(avifEncoderFinish(encoder.get(), &encoded), AVIF_RESULT_OK);

  std::vector<uint8_t> bytes(encoded.data, encoded.data + encoded.size);
  auto find_all = [&](const uint8_t* pat, size_t len) {
    std::vector<size_t> hits;
    for (size_t i = 0; i + len <= bytes.size(); ++i) {
      if (std::memcmp(bytes.data() + i, pat, len) == 0) {
        hits.push_back(i);
      }
    }
    return hits;
  };

  // Locate the reserved XMP marker slot and the deduplicated 2x1 128x64 grid
  // payload.
  const std::vector<size_t> marker_hits = find_all(kMarker, sizeof(kMarker));
  ASSERT_EQ(marker_hits.size(), 1u);
  const size_t color_grid_offset = marker_hits[0];

  const uint8_t kGrid128x64[8] = {0x00, 0x00, 0x00, 0x01,
                                  0x00, 0x80, 0x00, 0x40};
  const std::vector<size_t> grid_hits =
      find_all(kGrid128x64, sizeof(kGrid128x64));
  ASSERT_EQ(grid_hits.size(), 1u);
  const size_t alpha_grid_offset = grid_hits[0];

  // Put the 128x64 color grid payload into the marker slot, shrink the alpha
  // grid and shared ispe height to 62, and retarget the first iloc extent
  // (color grid item 1) to the 128x64 payload.
  std::memcpy(bytes.data() + color_grid_offset, kGrid128x64,
              sizeof(kGrid128x64));
  bytes[alpha_grid_offset + 7] = 0x3E;

  const uint8_t kIspe128x64[16] = {'i',  's',  'p',  'e',  0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x80,
                                   0x00, 0x00, 0x00, 0x40};
  const std::vector<size_t> ispe_hits =
      find_all(kIspe128x64, sizeof(kIspe128x64));
  ASSERT_EQ(ispe_hits.size(), 1u);
  bytes[ispe_hits[0] + 15] = 0x3E;

  auto encode_be32 = [](uint32_t v, uint8_t out[4]) {
    out[0] = static_cast<uint8_t>((v >> 24) & 0xFF);
    out[1] = static_cast<uint8_t>((v >> 16) & 0xFF);
    out[2] = static_cast<uint8_t>((v >> 8) & 0xFF);
    out[3] = static_cast<uint8_t>(v & 0xFF);
  };
  uint8_t iloc_entry[8];
  encode_be32(static_cast<uint32_t>(alpha_grid_offset), iloc_entry);
  encode_be32(8u, iloc_entry + 4);
  const std::vector<size_t> iloc_hits =
      find_all(iloc_entry, sizeof(iloc_entry));
  ASSERT_EQ(iloc_hits.size(), 2u);
  encode_be32(static_cast<uint32_t>(color_grid_offset),
              bytes.data() + iloc_hits[0]);

  struct PartialReader {
    const std::vector<uint8_t>* data;
    size_t available;
  } reader{&bytes, 0};

  avifIO io = {};
  io.persistent = AVIF_TRUE;
  io.sizeHint = bytes.size();
  io.data = &reader;
  io.read = [](avifIO* io_ptr, uint32_t read_flags, uint64_t offset,
               size_t size, avifROData* out) -> avifResult {
    if (read_flags != 0) {
      return AVIF_RESULT_IO_ERROR;
    }
    const auto* r = static_cast<const PartialReader*>(io_ptr->data);
    if (offset > r->data->size()) {
      return AVIF_RESULT_IO_ERROR;
    }
    const uint64_t available_size = r->data->size() - offset;
    const size_t clamped =
        size > available_size ? static_cast<size_t>(available_size) : size;
    if (offset + clamped > r->available) {
      return AVIF_RESULT_WAITING_ON_IO;
    }
    out->data = r->data->data() + offset;
    out->size = clamped;
    return AVIF_RESULT_OK;
  };

  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->allowIncremental = AVIF_TRUE;
  decoder->ignoreXMP = AVIF_TRUE;
  avifDecoderSetIO(decoder.get(), &io);

  avifResult parse_result = AVIF_RESULT_WAITING_ON_IO;
  while (parse_result == AVIF_RESULT_WAITING_ON_IO) {
    ASSERT_LT(reader.available, bytes.size());
    reader.available = std::min(reader.available + 32, bytes.size());
    parse_result = avifDecoderParse(decoder.get());
  }
  ASSERT_EQ(parse_result, AVIF_RESULT_OK);

  avifResult decode_result = AVIF_RESULT_WAITING_ON_IO;
  while (decode_result == AVIF_RESULT_WAITING_ON_IO) {
    ASSERT_LT(reader.available, bytes.size());
    reader.available = std::min(reader.available + 32, bytes.size());
    decode_result = avifDecoderNextImage(decoder.get());
  }
  EXPECT_EQ(decode_result, AVIF_RESULT_INVALID_IMAGE_GRID);
}

//------------------------------------------------------------------------------

}  // namespace
}  // namespace avif

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  if (argc < 2) {
    std::cerr
        << "The path to the test data folder must be provided as an argument"
        << std::endl;
    return 1;
  }
  avif::data_path = argv[1];
  return RUN_ALL_TESTS();
}
