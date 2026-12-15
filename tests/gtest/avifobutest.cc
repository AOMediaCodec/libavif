// Copyright 2026 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <cstddef>
#include <cstdint>
#include <vector>

#include "avif/internal.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

constexpr uint32_t kObuSequenceHeader = 1;
constexpr uint32_t kObuTemporalDelimiter = 2;
constexpr uint32_t kObuPadding = 15;

// Writes bits most significant bit first.
class BitWriter {
 public:
  void Write(uint32_t value, uint32_t numBits) {
    for (uint32_t i = numBits; i > 0; --i) {
      if (numBitsWritten_ % 8 == 0) bytes_.push_back(0);
      if ((value >> (i - 1)) & 1) {
        bytes_.back() |= static_cast<uint8_t>(0x80 >> (numBitsWritten_ % 8));
      }
      ++numBitsWritten_;
    }
  }
  // trailing_bits() of the AV1 specification.
  void WriteTrailingBits() {
    Write(1, 1);
    while (numBitsWritten_ % 8 != 0) Write(0, 1);
  }
  size_t NumBitsWritten() const { return numBitsWritten_; }
  const std::vector<uint8_t>& Bytes() const { return bytes_; }

 private:
  std::vector<uint8_t> bytes_;
  size_t numBitsWritten_ = 0;
};

struct SequenceHeaderPayload {
  std::vector<uint8_t> bytes;
  size_t numFieldBits;  // Number of bits parsed by libavif, trailing bits
                        // excluded.
};

// 1920x1080 10-bit 4:2:0 BT.2100 PQ full range, reduced_still_picture_header.
SequenceHeaderPayload ReducedStillPictureSequenceHeader() {
  BitWriter w;
  w.Write(0, 3);      // seq_profile
  w.Write(1, 1);      // still_picture
  w.Write(1, 1);      // reduced_still_picture_header
  w.Write(13, 5);     // seq_level_idx[0]
  w.Write(15, 4);     // frame_width_bits_minus_1
  w.Write(15, 4);     // frame_height_bits_minus_1
  w.Write(1919, 16);  // max_frame_width_minus_1
  w.Write(1079, 16);  // max_frame_height_minus_1
  w.Write(0, 1);      // use_128x128_superblock
  w.Write(0, 2);      // enable_filter_intra, enable_intra_edge_filter
  w.Write(0, 3);      // enable_superres, enable_cdef, enable_restoration
  w.Write(1, 1);      // high_bitdepth
  w.Write(0, 1);      // mono_chrome
  w.Write(1, 1);      // color_description_present_flag
  w.Write(9, 8);      // color_primaries
  w.Write(16, 8);     // transfer_characteristics
  w.Write(9, 8);      // matrix_coefficients
  w.Write(1, 1);      // color_range
  w.Write(1, 2);      // chroma_sample_position
  w.Write(0, 1);      // separate_uv_delta_q
  w.Write(0, 1);      // film_grain_params_present
  const size_t numFieldBits = w.NumBitsWritten();
  w.WriteTrailingBits();
  return {w.Bytes(), numFieldBits};
}

// 64x48 8-bit monochrome limited range, with timing info and 32-bit fields.
SequenceHeaderPayload FullMonochromeSequenceHeader() {
  BitWriter w;
  w.Write(0, 3);            // seq_profile
  w.Write(0, 1);            // still_picture
  w.Write(0, 1);            // reduced_still_picture_header
  w.Write(1, 1);            // timing_info_present_flag
  w.Write(0xFFFFFFFF, 32);  // num_units_in_display_tick
  w.Write(0x12345678, 32);  // time_scale
  w.Write(0, 1);            // equal_picture_interval
  w.Write(0, 1);            // decoder_model_info_present_flag
  w.Write(0, 1);            // initial_display_delay_present_flag
  w.Write(0, 5);            // operating_points_cnt_minus_1
  w.Write(0, 12);           // operating_point_idc[0]
  w.Write(4, 5);            // seq_level_idx[0]
  w.Write(6, 4);            // frame_width_bits_minus_1
  w.Write(5, 4);            // frame_height_bits_minus_1
  w.Write(63, 7);           // max_frame_width_minus_1
  w.Write(47, 6);           // max_frame_height_minus_1
  w.Write(0, 1);            // frame_id_numbers_present_flag
  w.Write(0, 1);            // use_128x128_superblock
  w.Write(0, 2);            // enable_filter_intra, enable_intra_edge_filter
  w.Write(0, 4);            // enable_interintra_compound .. enable_dual_filter
  w.Write(0, 1);            // enable_order_hint
  w.Write(1, 1);            // seq_choose_screen_content_tools
  w.Write(1, 1);            // seq_choose_integer_mv
  w.Write(0, 3);            // enable_superres, enable_cdef, enable_restoration
  w.Write(0, 1);            // high_bitdepth
  w.Write(1, 1);            // mono_chrome
  w.Write(0, 1);            // color_description_present_flag
  w.Write(0, 1);            // color_range
  w.Write(0, 1);            // film_grain_params_present
  const size_t numFieldBits = w.NumBitsWritten();
  w.WriteTrailingBits();
  return {w.Bytes(), numFieldBits};
}

void AppendLeb128(std::vector<uint8_t>& out, uint64_t value) {
  do {
    uint8_t byte = value & 0x7F;
    value >>= 7;
    if (value != 0) byte |= 0x80;
    out.push_back(byte);
  } while (value != 0);
}

// Appends an AV1 OBU. The obu_size field is written if hasSizeField is true.
void AppendObu(std::vector<uint8_t>& out, uint32_t type,
               const std::vector<uint8_t>& payload, bool hasSizeField = true,
               bool hasExtension = false) {
  out.push_back(static_cast<uint8_t>((type << 3) | (hasExtension ? 0x04 : 0) |
                                     (hasSizeField ? 0x02 : 0)));
  if (hasExtension) out.push_back(0);  // temporal_id, spatial_id, reserved
  if (hasSizeField) AppendLeb128(out, payload.size());
  out.insert(out.end(), payload.begin(), payload.end());
}

bool Parse(const std::vector<uint8_t>& data,
           avifSequenceHeader* header = nullptr) {
  avifSequenceHeader localHeader;
  if (header == nullptr) header = &localHeader;
  const avifROData sample = {data.data(), data.size()};
  return avifSequenceHeaderParse(header, &sample, AVIF_CODEC_TYPE_AV1);
}

TEST(ObuTest, ValidReducedStillPictureHeader) {
  std::vector<uint8_t> data;
  AppendObu(data, kObuSequenceHeader,
            ReducedStillPictureSequenceHeader().bytes);
  avifSequenceHeader header;
  ASSERT_TRUE(Parse(data, &header));
  EXPECT_EQ(header.reduced_still_picture_header, 1);
  EXPECT_EQ(header.maxWidth, 1920u);
  EXPECT_EQ(header.maxHeight, 1080u);
  EXPECT_EQ(header.bitDepth, 10u);
  EXPECT_EQ(header.yuvFormat, AVIF_PIXEL_FORMAT_YUV420);
  EXPECT_EQ(header.colorPrimaries, AVIF_COLOR_PRIMARIES_BT2100);
  EXPECT_EQ(header.transferCharacteristics, AVIF_TRANSFER_CHARACTERISTICS_PQ);
  EXPECT_EQ(header.matrixCoefficients, AVIF_MATRIX_COEFFICIENTS_BT2020_NCL);
  EXPECT_EQ(header.range, AVIF_RANGE_FULL);
  EXPECT_EQ(header.chromaSamplePosition, AVIF_CHROMA_SAMPLE_POSITION_VERTICAL);
  EXPECT_EQ(header.av1C.seqLevelIdx0, 13);
  EXPECT_EQ(header.av1C.highBitdepth, 1);
  EXPECT_EQ(header.av1C.chromaSubsamplingX, 1);
  EXPECT_EQ(header.av1C.chromaSubsamplingY, 1);
}

TEST(ObuTest, ValidFullHeaderWith32BitFields) {
  std::vector<uint8_t> data;
  AppendObu(data, kObuSequenceHeader, FullMonochromeSequenceHeader().bytes);
  avifSequenceHeader header;
  ASSERT_TRUE(Parse(data, &header));
  EXPECT_EQ(header.reduced_still_picture_header, 0);
  EXPECT_EQ(header.maxWidth, 64u);
  EXPECT_EQ(header.maxHeight, 48u);
  EXPECT_EQ(header.bitDepth, 8u);
  EXPECT_EQ(header.yuvFormat, AVIF_PIXEL_FORMAT_YUV400);
  EXPECT_EQ(header.range, AVIF_RANGE_LIMITED);
  EXPECT_EQ(header.av1C.seqLevelIdx0, 4);
  EXPECT_EQ(header.av1C.monochrome, 1);
}

TEST(ObuTest, ValidHeaderWithoutSizeField) {
  std::vector<uint8_t> data;
  AppendObu(data, kObuSequenceHeader, ReducedStillPictureSequenceHeader().bytes,
            /*hasSizeField=*/false, /*hasExtension=*/true);
  avifSequenceHeader header;
  ASSERT_TRUE(Parse(data, &header));
  EXPECT_EQ(header.maxWidth, 1920u);
  EXPECT_EQ(header.maxHeight, 1080u);
}

TEST(ObuTest, SkipsPrecedingObus) {
  std::vector<uint8_t> data;
  AppendObu(data, kObuTemporalDelimiter, {});
  AppendObu(data, kObuPadding, std::vector<uint8_t>(300, 0xAA),
            /*hasSizeField=*/true, /*hasExtension=*/true);
  AppendObu(data, kObuPadding, {});
  AppendObu(data, kObuSequenceHeader, FullMonochromeSequenceHeader().bytes);
  avifSequenceHeader header;
  ASSERT_TRUE(Parse(data, &header));
  EXPECT_EQ(header.maxWidth, 64u);
  EXPECT_EQ(header.maxHeight, 48u);
}

TEST(ObuTest, EveryTruncationOfTheInputFails) {
  for (const SequenceHeaderPayload& payload :
       {ReducedStillPictureSequenceHeader(), FullMonochromeSequenceHeader()}) {
    std::vector<uint8_t> data;
    AppendObu(data, kObuTemporalDelimiter, {});
    AppendObu(data, kObuPadding, {1, 2, 3});
    AppendObu(data, kObuSequenceHeader, payload.bytes);
    ASSERT_TRUE(Parse(data));
    for (size_t size = 0; size < data.size(); ++size) {
      const std::vector<uint8_t> truncated(data.begin(), data.begin() + size);
      EXPECT_FALSE(Parse(truncated)) << "size " << size;
    }
  }
}

TEST(ObuTest, EveryTruncationOfThePayloadFails) {
  for (const SequenceHeaderPayload& payload :
       {ReducedStillPictureSequenceHeader(), FullMonochromeSequenceHeader()}) {
    for (size_t size = 0; size <= payload.bytes.size(); ++size) {
      // The obu_size field matches the truncated payload.
      std::vector<uint8_t> data;
      AppendObu(data, kObuSequenceHeader,
                std::vector<uint8_t>(payload.bytes.begin(),
                                     payload.bytes.begin() + size));
      EXPECT_EQ(Parse(data), size * 8 >= payload.numFieldBits)
          << "size " << size;
    }
  }
}

TEST(ObuTest, OversizedObuSizeFails) {
  const std::vector<uint8_t> payload =
      ReducedStillPictureSequenceHeader().bytes;
  for (uint64_t obuSize : {static_cast<uint64_t>(payload.size() + 1),
                           uint64_t{1} << 20, uint64_t{UINT32_MAX}}) {
    std::vector<uint8_t> data = {kObuSequenceHeader << 3 | 0x02};
    AppendLeb128(data, obuSize);
    data.insert(data.end(), payload.begin(), payload.end());
    EXPECT_FALSE(Parse(data)) << "obu_size " << obuSize;
  }
  // A skipped OBU larger than the input.
  std::vector<uint8_t> data = {kObuPadding << 3 | 0x02};
  AppendLeb128(data, UINT32_MAX);
  AppendObu(data, kObuSequenceHeader, payload);
  EXPECT_FALSE(Parse(data));
}

TEST(ObuTest, MalformedLeb128Fails) {
  const std::vector<uint8_t> payload =
      ReducedStillPictureSequenceHeader().bytes;
  // Truncated leb128 at the end of the input.
  for (const std::vector<uint8_t>& sizeField :
       std::vector<std::vector<uint8_t>>{{}, {0x80}, {0xFF, 0xFF, 0xFF}}) {
    std::vector<uint8_t> data = {kObuSequenceHeader << 3 | 0x02};
    data.insert(data.end(), sizeField.begin(), sizeField.end());
    EXPECT_FALSE(Parse(data)) << "leb128 of " << sizeField.size() << " bytes";
  }
  // Too long or too large leb128 followed by a valid payload.
  for (const std::vector<uint8_t>& sizeField :
       std::vector<std::vector<uint8_t>>{
           {0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
            0x80},                                   // More than 8 bytes.
           {0xFF, 0xFF, 0xFF, 0xFF, 0x1F},           // > UINT32_MAX.
           {0x80, 0x80, 0x80, 0x80, 0x80, 0x01}}) {  // > UINT32_MAX.
    std::vector<uint8_t> data = {kObuSequenceHeader << 3 | 0x02};
    data.insert(data.end(), sizeField.begin(), sizeField.end());
    data.insert(data.end(), payload.begin(), payload.end());
    EXPECT_FALSE(Parse(data)) << "leb128 of " << sizeField.size() << " bytes";
  }
  // Non-minimal but valid leb128 encoding is accepted.
  std::vector<uint8_t> data = {kObuSequenceHeader << 3 | 0x02,
                               static_cast<uint8_t>(payload.size() | 0x80),
                               0x80, 0x00};
  data.insert(data.end(), payload.begin(), payload.end());
  EXPECT_TRUE(Parse(data));
}

TEST(ObuTest, MissingSequenceHeaderFails) {
  EXPECT_FALSE(Parse({}));
  std::vector<uint8_t> data;
  AppendObu(data, kObuTemporalDelimiter, {});
  AppendObu(data, kObuPadding, {0, 0, 0, 0});
  EXPECT_FALSE(Parse(data));
  // An OBU without obu_size field extends to the end of the input.
  AppendObu(data, kObuPadding, {0}, /*hasSizeField=*/false);
  EXPECT_FALSE(Parse(data));
}

TEST(ObuTest, InvalidObuHeaderOrProfileFails) {
  std::vector<uint8_t> data;
  AppendObu(data, kObuSequenceHeader,
            ReducedStillPictureSequenceHeader().bytes);
  ASSERT_TRUE(Parse(data));

  std::vector<uint8_t> forbiddenBit = data;
  forbiddenBit[0] |= 0x80;  // obu_forbidden_bit
  EXPECT_FALSE(Parse(forbiddenBit));

  std::vector<uint8_t> badProfile = data;
  badProfile[2] |= 0xE0;  // seq_profile = 7
  EXPECT_FALSE(Parse(badProfile));

  // Only the extension header byte is missing.
  EXPECT_FALSE(Parse({kObuSequenceHeader << 3 | 0x04}));
}

}  // namespace
}  // namespace avif
