// Copyright 2023 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <algorithm>
#include <cstdint>
#include <limits>
#include <numeric>
#include <vector>

#include "avif/internal.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

//------------------------------------------------------------------------------

TEST(StreamTest, Roundtrip) {
  // Write some fields.
  testutil::AvifRwData rw_data;
  avifRWStream rw_stream;
  avifRWStreamStart(&rw_stream, &rw_data);
  EXPECT_EQ(avifRWStreamOffset(&rw_stream), size_t{0});

  const uint8_t rw_somedata[] = {3, 1, 4};
  EXPECT_EQ(avifRWStreamWrite(&rw_stream, rw_somedata, sizeof(rw_somedata)),
            AVIF_RESULT_OK);

  const char rw_somechars[] = "somechars";
  EXPECT_EQ(
      avifRWStreamWriteChars(&rw_stream, rw_somechars, sizeof(rw_somechars)),
      AVIF_RESULT_OK);

  const char rw_box_type[] = "type";
  avifBoxMarker rw_box_marker;
  EXPECT_EQ(avifRWStreamWriteBox(&rw_stream, rw_box_type, /*contentSize=*/0,
                                 &rw_box_marker),
            AVIF_RESULT_OK);

  const uint8_t rw_someu8 = 0xAA;
  EXPECT_EQ(avifRWStreamWriteU8(&rw_stream, rw_someu8), AVIF_RESULT_OK);

  const int rw_full_box_version = 7;
  const uint32_t rw_full_box_flags = 0x555;
  avifBoxMarker rw_full_box_marker;
  EXPECT_EQ(avifRWStreamWriteFullBox(&rw_stream, rw_box_type, /*contentSize=*/0,
                                     rw_full_box_version, rw_full_box_flags,
                                     &rw_full_box_marker),
            AVIF_RESULT_OK);

  const uint16_t rw_someu16 = 0xAABB;
  EXPECT_EQ(avifRWStreamWriteU16(&rw_stream, rw_someu16), AVIF_RESULT_OK);

  ASSERT_EQ(avifRWStreamFinishBox(&rw_stream, rw_full_box_marker),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifRWStreamFinishBox(&rw_stream, rw_box_marker), AVIF_RESULT_OK);

  const uint32_t rw_someu32 = 0xAABBCCDD;
  EXPECT_EQ(avifRWStreamWriteU32(&rw_stream, rw_someu32), AVIF_RESULT_OK);

  const uint64_t rw_someu64 = 0xAABBCCDDEEFF0011;
  EXPECT_EQ(avifRWStreamWriteU64(&rw_stream, rw_someu64), AVIF_RESULT_OK);

  const size_t rw_somebitcount = 6;
  const uint32_t rw_somebits = (1 << rw_somebitcount) - 2;
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, rw_somebits, rw_somebitcount),
            AVIF_RESULT_OK);
  const size_t rw_maxbitcount = sizeof(uint32_t) * 8;
  const uint32_t rw_maxbits = std::numeric_limits<uint32_t>::max();
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, rw_maxbits, rw_maxbitcount),
            AVIF_RESULT_OK);

  const uint32_t skipbitcount = 23;
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, 0, skipbitcount), AVIF_RESULT_OK);

  const uint32_t rw_somebit = 1;
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, rw_somebit, /*bitCount=*/1),
            AVIF_RESULT_OK);

  // Pad till byte alignment.
  EXPECT_NE(rw_stream.numUsedBitsInPartialByte, 0);
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, 0,
                                  8 - rw_stream.numUsedBitsInPartialByte),
            AVIF_RESULT_OK);

  const size_t num_zeros = 10000;
  EXPECT_EQ(avifRWStreamWriteZeros(&rw_stream, /*byteCount=*/num_zeros),
            AVIF_RESULT_OK);

  avifRWStreamFinishWrite(&rw_stream);

  // Read and compare the fields.
  avifDiagnostics diag;
  avifDiagnosticsClearError(&diag);
  avifROData ro_data = {rw_data.data, rw_data.size};
  avifROStream ro_stream;
  avifROStreamStart(&ro_stream, &ro_data, &diag, "diagContext");
  EXPECT_EQ(avifROStreamOffset(&ro_stream), size_t{0});
  EXPECT_TRUE(avifROStreamHasBytesLeft(&ro_stream, rw_data.size));
  EXPECT_FALSE(avifROStreamHasBytesLeft(&ro_stream, rw_data.size + 1));
  EXPECT_EQ(avifROStreamRemainingBytes(&ro_stream), rw_data.size);

  std::vector<uint8_t> ro_somedata(sizeof(rw_somedata));
  EXPECT_TRUE(
      avifROStreamRead(&ro_stream, ro_somedata.data(), ro_somedata.size()));
  EXPECT_TRUE(std::equal(rw_somedata, rw_somedata + sizeof(rw_somedata),
                         ro_somedata.data()));

  std::vector<char> ro_somechars(sizeof(rw_somechars));
  EXPECT_TRUE(avifROStreamReadString(&ro_stream, ro_somechars.data(),
                                     ro_somechars.size()));
  EXPECT_TRUE(std::equal(rw_somechars, rw_somechars + sizeof(rw_somechars),
                         ro_somechars.data()));

  avifBoxHeader ro_box_header;
  EXPECT_TRUE(avifROStreamReadBoxHeader(&ro_stream, &ro_box_header));
  EXPECT_TRUE(std::equal(rw_box_type, rw_box_type + 4, ro_box_header.type));

  uint8_t ro_someu8;
  EXPECT_TRUE(avifROStreamRead(&ro_stream, &ro_someu8, /*size=*/1));
  EXPECT_EQ(rw_someu8, ro_someu8);

  avifBoxHeader ro_full_box_header;
  EXPECT_TRUE(avifROStreamReadBoxHeader(&ro_stream, &ro_full_box_header));
  EXPECT_TRUE(
      std::equal(rw_box_type, rw_box_type + 4, ro_full_box_header.type));
  uint8_t ro_full_box_version;
  uint32_t ro_full_box_flags;
  EXPECT_TRUE(avifROStreamReadVersionAndFlags(&ro_stream, &ro_full_box_version,
                                              &ro_full_box_flags));
  EXPECT_EQ(rw_full_box_version, ro_full_box_version);
  EXPECT_EQ(rw_full_box_flags, ro_full_box_flags);

  uint16_t ro_someu16;
  EXPECT_TRUE(avifROStreamReadU16(&ro_stream, &ro_someu16));
  EXPECT_EQ(rw_someu16, ro_someu16);

  uint32_t ro_someu32;
  EXPECT_TRUE(avifROStreamReadU32(&ro_stream, &ro_someu32));
  EXPECT_EQ(rw_someu32, ro_someu32);

  uint64_t ro_someu64;
  EXPECT_TRUE(avifROStreamReadU64(&ro_stream, &ro_someu64));
  EXPECT_EQ(rw_someu64, ro_someu64);

  uint32_t ro_somebits;
  EXPECT_TRUE(
      avifROStreamReadBitsU32(&ro_stream, &ro_somebits, rw_somebitcount));
  EXPECT_EQ(rw_somebits, ro_somebits);
  uint32_t ro_maxbits;
  EXPECT_TRUE(avifROStreamReadBitsU32(&ro_stream, &ro_maxbits, rw_maxbitcount));
  EXPECT_EQ(rw_maxbits, ro_maxbits);

  EXPECT_TRUE(avifROStreamSkipBits(&ro_stream, skipbitcount));

  uint8_t ro_somebit;
  EXPECT_TRUE(avifROStreamReadBitsU8(&ro_stream, &ro_somebit, /*bitCount=*/1));
  EXPECT_EQ(rw_somebit, ro_somebit);

  // Pad till byte alignment.
  EXPECT_TRUE(
      avifROStreamSkipBits(&ro_stream, 8 - ro_stream.numUsedBitsInPartialByte));

  EXPECT_TRUE(avifROStreamSkip(&ro_stream, /*byteCount=*/num_zeros));
  EXPECT_FALSE(avifROStreamSkip(&ro_stream, /*byteCount=*/1));
}

TEST(StreamTest, SkipBits) {
  const uint8_t data[40] = {};
  avifROData ro_data = {data, sizeof(data)};
  avifDiagnostics diag;
  avifDiagnosticsClearError(&diag);
  avifROStream ro_stream;
  avifROStreamStart(&ro_stream, &ro_data, &diag, "diagContext");

  EXPECT_TRUE(avifROStreamSkip(&ro_stream, 32));
  EXPECT_EQ(avifROStreamOffset(&ro_stream), 32);
  EXPECT_EQ(ro_stream.numUsedBitsInPartialByte, 0);

  uint32_t unused;
  EXPECT_TRUE(avifROStreamReadBitsU32(&ro_stream, &unused, 5));
  EXPECT_EQ(avifROStreamOffset(&ro_stream), 33);
  EXPECT_EQ(ro_stream.numUsedBitsInPartialByte, 5);

  EXPECT_TRUE(avifROStreamSkipBits(&ro_stream, 1));
  EXPECT_EQ(avifROStreamOffset(&ro_stream), 33);
  EXPECT_EQ(ro_stream.numUsedBitsInPartialByte, 6);

  EXPECT_TRUE(avifROStreamSkipBits(&ro_stream, 2));
  EXPECT_EQ(avifROStreamOffset(&ro_stream), 33);
  EXPECT_EQ(ro_stream.numUsedBitsInPartialByte, 0);
}

TEST(StreamTest, WriteBitsLimit) {
  testutil::AvifRwData rw_data;
  avifRWStream rw_stream;
  avifRWStreamStart(&rw_stream, &rw_data);
  EXPECT_EQ(avifRWStreamWriteZeros(&rw_stream, 0), AVIF_RESULT_OK);
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, 7, 3), AVIF_RESULT_OK);
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, 8, 3),
            AVIF_RESULT_INVALID_ARGUMENT);
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, 0, 33),
            AVIF_RESULT_INVALID_ARGUMENT);
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, 1, 64),
            AVIF_RESULT_INVALID_ARGUMENT);
}

TEST(StreamTest, ReadDataAndSubStream) {
  const uint8_t bytes[] = {0x10, 0x20, 0x30, 0x40, 0x50};
  avifROData ro_data = {bytes, sizeof(bytes)};
  avifDiagnostics diag;
  avifDiagnosticsClearError(&diag);
  avifROStream parent;
  avifROStreamStart(&parent, &ro_data, &diag, "parent");

  avifROData slice;
  EXPECT_TRUE(avifROStreamReadData(&parent, &slice, 2));
  EXPECT_EQ(slice.data, bytes);
  EXPECT_EQ(slice.size, size_t{2});
  EXPECT_EQ(avifROStreamOffset(&parent), size_t{2});

  avifROData sub_raw;
  avifROStream sub;
  EXPECT_TRUE(avifROStreamReadSubStream(&parent, &sub, &sub_raw, 2, "child"));
  EXPECT_EQ(avifROStreamOffset(&parent), size_t{4});
  EXPECT_EQ(avifROStreamRemainingBytes(&sub), size_t{2});
  uint16_t val = 0;
  EXPECT_TRUE(avifROStreamReadU16(&sub, &val));
  EXPECT_EQ(val, uint16_t{0x3040});
  EXPECT_FALSE(avifROStreamSkip(&sub, 1));

  // Zero-length slice and remaining data.
  avifROData zero_slice;
  EXPECT_TRUE(avifROStreamReadData(&parent, &zero_slice, 0));
  EXPECT_EQ(zero_slice.data, nullptr);
  EXPECT_EQ(zero_slice.size, size_t{0});

  avifROData rem;
  ASSERT_TRUE(avifROStreamReadRemainingData(&parent, &rem));
  EXPECT_EQ(rem.size, size_t{1});
  EXPECT_EQ(rem.data[0], 0x50);
  EXPECT_EQ(avifROStreamRemainingBytes(&parent), size_t{0});

  // Out-of-bounds slice fails without advancing offset.
  EXPECT_FALSE(avifROStreamReadData(&parent, &slice, 1));
  EXPECT_EQ(avifROStreamOffset(&parent), sizeof(bytes));
}

TEST(StreamTest, EmptyNullStreamAndSetOffset) {
  avifROData empty = {nullptr, 0};
  avifROStream stream;
  avifROStreamStart(&stream, &empty, nullptr, nullptr);
  EXPECT_TRUE(avifROStreamRead(&stream, nullptr, 0));
  EXPECT_TRUE(avifROStreamSetOffset(&stream, 0));
  EXPECT_FALSE(avifROStreamSetOffset(&stream, 1));
  EXPECT_EQ(avifROStreamOffset(&stream), size_t{0});
  EXPECT_FALSE(avifROStreamReadString(&stream, nullptr, 0));

  const uint8_t bytes[] = {1, 2, 3};
  avifROData data = {bytes, sizeof(bytes)};
  avifROStreamStart(&stream, &data, nullptr, nullptr);
  EXPECT_TRUE(avifROStreamSetOffset(&stream, 2));
  EXPECT_EQ(avifROStreamOffset(&stream), size_t{2});
  EXPECT_FALSE(avifROStreamSetOffset(&stream, 4));
  EXPECT_EQ(avifROStreamOffset(&stream), size_t{2});
}

TEST(StreamTest, SkipBitsOverflowAndByteAlign) {
  const uint8_t bytes[] = {0xA0, 0xA1};
  avifROData data = {bytes, sizeof(bytes)};
  avifROStream stream;
  avifROStreamStart(&stream, &data, nullptr, nullptr);

  // Must not overflow (bitCount + 7) / 8.
  EXPECT_FALSE(
      avifROStreamSkipBits(&stream, std::numeric_limits<size_t>::max()));
  EXPECT_FALSE(
      avifROStreamSkipBits(&stream, std::numeric_limits<size_t>::max() - 1));
  EXPECT_EQ(avifROStreamOffset(&stream), size_t{0});

  uint8_t top3 = 0;
  EXPECT_TRUE(avifROStreamReadBitsU8(&stream, &top3, 3));
  EXPECT_EQ(top3, 0x5);
  // Failed skip from a non-byte-aligned position preserves offset and bit
  // state.
  EXPECT_FALSE(avifROStreamSkipBits(&stream, 100));
  EXPECT_EQ(avifROStreamOffset(&stream), size_t{1});
  EXPECT_EQ(stream.numUsedBitsInPartialByte, size_t{3});
  EXPECT_TRUE(
      avifROStreamSkipToByteAlign(&stream, /*requireZeroPadding=*/AVIF_TRUE));
  EXPECT_EQ(avifROStreamOffset(&stream), size_t{1});

  EXPECT_TRUE(avifROStreamReadBitsU8(&stream, &top3, 3));
  EXPECT_FALSE(
      avifROStreamSkipToByteAlign(&stream, /*requireZeroPadding=*/AVIF_TRUE));
}

TEST(StreamTest, ReadUleb128AndUvlc) {
  // Valid 1-byte, multi-byte, and UINT32_MAX uleb128 encodings.
  const uint8_t uleb_valid[] = {0x05, 0x80, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F};
  avifROData ro_valid = {uleb_valid, sizeof(uleb_valid)};
  avifROStream s;
  avifROStreamStart(&s, &ro_valid, nullptr, nullptr);
  uint32_t v = 0;
  EXPECT_TRUE(avifROStreamReadUleb128(&s, &v));
  EXPECT_EQ(v, 5u);
  EXPECT_TRUE(avifROStreamReadUleb128(&s, &v));
  EXPECT_EQ(v, 128u);
  EXPECT_TRUE(avifROStreamReadUleb128(&s, &v));
  EXPECT_EQ(v, std::numeric_limits<uint32_t>::max());

  // Overflow > UINT32_MAX must fail.
  const uint8_t uleb_overflow[] = {0x80, 0x80, 0x80, 0x80, 0x10};
  avifROData ro_overflow = {uleb_overflow, sizeof(uleb_overflow)};
  avifROStreamStart(&s, &ro_overflow, nullptr, nullptr);
  EXPECT_FALSE(avifROStreamReadUleb128(&s, &v));

  // >8 continuation bytes must fail.
  const uint8_t uleb_long[] = {0x80, 0x80, 0x80, 0x80, 0x80,
                               0x80, 0x80, 0x80, 0x00};
  avifROData ro_long = {uleb_long, sizeof(uleb_long)};
  avifROStreamStart(&s, &ro_long, nullptr, nullptr);
  EXPECT_FALSE(avifROStreamReadUleb128(&s, &v));

  // Valid UVLC: '1' -> 0; '010' -> 1; '011' -> 2; '00100' -> 3.
  // Bits: 1 010 011 00100 0000 = 0xA6 0x40
  const uint8_t uvlc_valid[] = {0xA6, 0x40};
  avifROData ro_uvlc = {uvlc_valid, sizeof(uvlc_valid)};
  avifROStreamStart(&s, &ro_uvlc, nullptr, nullptr);
  EXPECT_TRUE(avifROStreamReadUvlc(&s, &v));
  EXPECT_EQ(v, 0u);
  EXPECT_TRUE(avifROStreamReadUvlc(&s, &v));
  EXPECT_EQ(v, 1u);
  EXPECT_TRUE(avifROStreamReadUvlc(&s, &v));
  EXPECT_EQ(v, 2u);
  EXPECT_TRUE(avifROStreamReadUvlc(&s, &v));
  EXPECT_EQ(v, 3u);

  // 32 leading zero bits must fail.
  const uint8_t uvlc_zeros[] = {0, 0, 0, 0, 0x80};
  avifROData ro_zeros = {uvlc_zeros, sizeof(uvlc_zeros)};
  avifROStreamStart(&s, &ro_zeros, nullptr, nullptr);
  EXPECT_FALSE(avifROStreamReadUvlc(&s, &v));
}

TEST(StreamTest, SequenceHeaderParseHardening) {
  avifSequenceHeader hdr;
  // Empty / NULL input must fail cleanly without UB.
  const avifROData empty = {nullptr, 0};
  EXPECT_FALSE(avifSequenceHeaderParse(&hdr, &empty, AVIF_CODEC_TYPE_AV1));

  // Forbidden bit set must fail.
  const uint8_t forbidden[] = {0x8A, 0x00};
  const avifROData ro_forbidden = {forbidden, sizeof(forbidden)};
  EXPECT_FALSE(
      avifSequenceHeaderParse(&hdr, &ro_forbidden, AVIF_CODEC_TYPE_AV1));

  // Valid Temporal Delimiter (obu_type=2, has_size=1, size=0) followed by
  // minimal AV1 Sequence Header (obu_type=1, has_size=0, profile=0,
  // still_picture=1, reduced_still_picture_header=1, level=0, 1x1, 8-bit 420;
  // 34 bits total -> 5 bytes).
  const uint8_t valid_seq_no_size[] = {
      0x12, 0x00,  // Temporal Delimiter OBU (size 0)
      0x08,        // Sequence Header OBU, obu_has_size_field=0
      0x18, 0x00, 0x00,
      0x00, 0x00  // reduced_still_picture_header seq hdr payload
  };
  const avifROData ro_seq = {valid_seq_no_size, sizeof(valid_seq_no_size)};
  EXPECT_TRUE(avifSequenceHeaderParse(&hdr, &ro_seq, AVIF_CODEC_TYPE_AV1));
  EXPECT_EQ(hdr.maxWidth, 1u);
  EXPECT_EQ(hdr.maxHeight, 1u);
  EXPECT_EQ(hdr.bitDepth, 8u);
  EXPECT_EQ(hdr.yuvFormat, AVIF_PIXEL_FORMAT_YUV420);

  // Truncated Sequence Header payload (only 4 bytes = 32 bits < 34 bits) must
  // fail.
  const avifROData ro_trunc = {valid_seq_no_size,
                               sizeof(valid_seq_no_size) - 1};
  EXPECT_FALSE(avifSequenceHeaderParse(&hdr, &ro_trunc, AVIF_CODEC_TYPE_AV1));
}

TEST(StreamTest, ExifOutOfBoundsIfdOffsetRejected) {
  // Valid LE TIFF header ('II', 42) with out-of-bounds offsetTo0thIfd = 0x1000.
  const uint8_t bad_exif[] = {'I', 'I', 42, 0, 0x00, 0x10, 0x00, 0x00};
  size_t offset = 0;
  EXPECT_EQ(avifGetExifOrientationOffset(bad_exif, sizeof(bad_exif), &offset),
            AVIF_RESULT_INVALID_EXIF_PAYLOAD);
  EXPECT_EQ(avifGetExifTiffHeaderOffset(nullptr, 0, &offset),
            AVIF_RESULT_INVALID_EXIF_PAYLOAD);
}

// Test the overflow checks in the makeRoom() function in src/stream.c.
TEST(StreamTest, OverflowChecksInMakeRoom) {
  testutil::AvifRwData rw_data;
  avifRWStream rw_stream;
  avifRWStreamStart(&rw_stream, &rw_data);
  const char ten_bytes[10] = {0};
  EXPECT_EQ(avifRWStreamWrite(&rw_stream, ten_bytes, 10), AVIF_RESULT_OK);
  EXPECT_EQ(avifRWStreamWrite(&rw_stream, ten_bytes, SIZE_MAX - 9),
            AVIF_RESULT_OUT_OF_MEMORY);
  EXPECT_EQ(avifRWStreamWrite(&rw_stream, ten_bytes, SIZE_MAX - 10),
            AVIF_RESULT_OUT_OF_MEMORY);
}

//------------------------------------------------------------------------------

}  // namespace
}  // namespace avif
