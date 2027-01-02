// Copyright 2026 Google LLC
// SPDX-License-Identifier: BSD-2-Clause
//
// Fuzzes libavif's encode/decode roundtrip of container metadata:
//   - CICP (color primaries / transfer characteristics / matrix coefficients),
//     including values unknown to libavif, and YUV range;
//   - ICC profile blob ('colr'/'prof' box);
//   - Exif payload ('ExifDataBlock' with TIFF header offset reconstruction and
//     orientation-tag to irot/imir extraction);
//   - XMP payload;
//   - 'pasp'/'clap'/'irot'/'imir' transformative properties;
//   - content light level information ('clli');
//   - premultiplied alpha signaling;
//   - encoder codec-specific options.
//
// Rationale: no other fuzz target generates any of these payloads or options,
// so their encoder write paths, property dedup paths and decoder parse paths
// (src/write.c, src/read.c metadata parsing, src/avif.c, src/codec_aom.c) are
// dark in the production coverage reports, while the corresponding payloads
// are attacker-controlled data in real files exchanged in the wild.

#include <cstddef>
#include <cstdint>
#include <string>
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
using ::fuzztest::Map;
using ::fuzztest::VectorOf;

namespace avif {
namespace testutil {
namespace {

//------------------------------------------------------------------------------
// Fuzzed metadata.

struct ImageMetadata {
  int color_primaries;           // 0..255, valid or not.
  int transfer_characteristics;  // 0..255, valid or not.
  int matrix_coefficients;       // 0..255, valid or not.
  bool full_range;
  bool alpha_premultiplied;
  std::vector<uint8_t> icc;   // Arbitrary blob, may be an invalid ICC profile.
  std::vector<uint8_t> exif;  // Arbitrary blob, may be an invalid Exif payload.
  std::vector<uint8_t> xmp;   // Arbitrary blob.
  bool has_pasp;
  uint32_t pasp_h_spacing;
  uint32_t pasp_v_spacing;
  bool has_irot;
  int irot_angle;  // 0..3
  bool has_imir;
  int imir_axis;  // 0..1
  bool has_clap;
  uint32_t clap_crop_x;  // Crop rectangle fed to
  uint32_t clap_crop_y;  // avifCleanApertureBoxFromCropRect(), clamped to the
  uint32_t clap_crop_w;  // image bounds in EncodeDecodeMetadata().
  uint32_t clap_crop_h;
  bool has_clli;
  int max_cll;   // 0..65535
  int max_pall;  // 0..65535
};

ImageMetadata MakeImageMetadata(
    int color_primaries, int transfer_characteristics, int matrix_coefficients,
    bool full_range, bool alpha_premultiplied, std::vector<uint8_t> icc,
    std::vector<uint8_t> exif, std::vector<uint8_t> xmp, bool has_pasp,
    uint32_t pasp_h_spacing, uint32_t pasp_v_spacing, bool has_irot,
    int irot_angle, bool has_imir, int imir_axis, bool has_clap,
    uint32_t clap_crop_x, uint32_t clap_crop_y, uint32_t clap_crop_w,
    uint32_t clap_crop_h, bool has_clli, int max_cll, int max_pall) {
  return {/*color_primaries=*/color_primaries,
          /*transfer_characteristics=*/transfer_characteristics,
          /*matrix_coefficients=*/matrix_coefficients,
          /*full_range=*/full_range,
          /*alpha_premultiplied=*/alpha_premultiplied,
          /*icc=*/std::move(icc),
          /*exif=*/std::move(exif),
          /*xmp=*/std::move(xmp),
          /*has_pasp=*/has_pasp,
          /*pasp_h_spacing=*/pasp_h_spacing,
          /*pasp_v_spacing=*/pasp_v_spacing,
          /*has_irot=*/has_irot,
          /*irot_angle=*/irot_angle,
          /*has_imir=*/has_imir,
          /*imir_axis=*/imir_axis,
          /*has_clap=*/has_clap,
          /*clap_crop_x=*/clap_crop_x,
          /*clap_crop_y=*/clap_crop_y,
          /*clap_crop_w=*/clap_crop_w,
          /*clap_crop_h=*/clap_crop_h,
          /*has_clli=*/has_clli,
          /*max_cll=*/max_cll,
          /*max_pall=*/max_pall};
}

//------------------------------------------------------------------------------
// Minimal little-endian TIFF payload with an orientation tag, plus arbitrary
// trailing bytes. Used to keep the Exif domain mostly valid (so the roundtrip
// reaches the decoder) while still letting the mutator destroy any byte.
std::vector<uint8_t> MakeExifPayload(int orientation, int num_dummy_fields,
                                     bool with_exif_prefix,
                                     const std::vector<uint8_t>& garbage) {
  const uint8_t orientation_byte = static_cast<uint8_t>(
      (orientation >= 1 && orientation <= 8) ? orientation
                                             : 0);  // 0 is reserved.
  const int num_fields = 1 + num_dummy_fields;
  std::vector<uint8_t> payload;
  if (with_exif_prefix) {
    const uint8_t prefix[] = {'E', 'x', 'i', 'f', 0, 0};
    payload.insert(payload.end(), prefix, prefix + 6);
  }
  // TIFF header (II, little endian) + offset to the 0th IFD (right here).
  const uint8_t header[] = {'I', 'I', 42, 0, 8, 0, 0, 0};
  payload.insert(payload.end(), header, header + 8);
  payload.push_back(static_cast<uint8_t>(num_fields & 0xff));
  payload.push_back(static_cast<uint8_t>((num_fields >> 8) & 0xff));
  for (int i = 0; i < num_dummy_fields; ++i) {
    // A dummy SHORT field with a single value: tag, type=3, count=1, value=0.
    const uint8_t dummy[] = {
        static_cast<uint8_t>(i), 0, 3, 0, 1, 0, 0, 0, 0, 0, 0, 0};
    payload.insert(payload.end(), dummy, dummy + 12);
  }
  // Orientation tag 0x0112, type SHORT=3, count=1, value=orientation_byte.
  const uint8_t orientation_field[] = {
      0x12, 0x01, 3, 0, 1, 0, 0, 0, orientation_byte, 0, 0, 0};
  payload.insert(payload.end(), orientation_field, orientation_field + 12);
  // Next IFD offset.
  const uint8_t next_ifd[] = {0, 0, 0, 0};
  payload.insert(payload.end(), next_ifd, next_ifd + 4);
  payload.insert(payload.end(), garbage.begin(), garbage.end());
  return payload;
}

inline auto ArbitraryExifPayload() {
  return Map(MakeExifPayload,
             /*orientation=*/InRange(0, 9),
             /*num_dummy_fields=*/InRange(0, 4),
             /*with_exif_prefix=*/Arbitrary<bool>(),
             /*garbage=*/Arbitrary<std::vector<uint8_t>>().WithMaxSize(1024));
}
inline auto ArbitraryImageMetadata() {
  return Map(
      MakeImageMetadata,
      /*color_primaries=*/InRange(0, 255),
      /*transfer_characteristics=*/InRange(0, 255),
      /*matrix_coefficients=*/InRange(0, 255),
      /*full_range=*/Arbitrary<bool>(),
      /*alpha_premultiplied=*/Arbitrary<bool>(),
      /*icc=*/Arbitrary<std::vector<uint8_t>>().WithMaxSize(8192),
      /*exif=*/
      fuzztest::OneOf(Arbitrary<std::vector<uint8_t>>().WithMaxSize(4096),
                      ArbitraryExifPayload()),
      /*xmp=*/Arbitrary<std::vector<uint8_t>>().WithMaxSize(4096),
      /*has_pasp=*/Arbitrary<bool>(),
      /*pasp_h_spacing=*/Arbitrary<uint32_t>(),
      /*pasp_v_spacing=*/Arbitrary<uint32_t>(),
      /*has_irot=*/Arbitrary<bool>(),
      /*irot_angle=*/InRange(0, 3),
      /*has_imir=*/Arbitrary<bool>(),
      /*imir_axis=*/InRange(0, 1),
      /*has_clap=*/Arbitrary<bool>(),
      /*clap_crop_x=*/Arbitrary<uint32_t>(),
      /*clap_crop_y=*/Arbitrary<uint32_t>(),
      /*clap_crop_w=*/Arbitrary<uint32_t>(),
      /*clap_crop_h=*/Arbitrary<uint32_t>(),
      /*has_clli=*/Arbitrary<bool>(),
      /*max_cll=*/InRange(0, 65535),
      /*max_pall=*/InRange(0, 65535));
}

//------------------------------------------------------------------------------
// Applies the fuzzed metadata to the image, and reports whether the encoder is
// expected to accept it.

avifResult ExpectedEncodeResult(const ImageMetadata& metadata,
                                const avifImage& image) {
  // See avifEncoderAddImageInternal(): identity matrix coefficients require
  // 4:4:4 (no chroma subsampling), otherwise the encoder rejects the image.
  if (image.matrixCoefficients == AVIF_MATRIX_COEFFICIENTS_IDENTITY &&
      image.yuvFormat != AVIF_PIXEL_FORMAT_YUV444) {
    return AVIF_RESULT_INVALID_ARGUMENT;
  }
  // An Exif payload without a TIFF header is rejected by the encoder.
  if (!metadata.exif.empty()) {
    size_t offset = 0;
    if (avifGetExifTiffHeaderOffset(metadata.exif.data(), metadata.exif.size(),
                                    &offset) != AVIF_RESULT_OK) {
      return AVIF_RESULT_INVALID_EXIF_PAYLOAD;
    }
  }
  return AVIF_RESULT_OK;
}

void ApplyImageMetadata(const ImageMetadata& metadata, avifImage* image) {
  image->colorPrimaries =
      static_cast<avifColorPrimaries>(metadata.color_primaries);
  image->transferCharacteristics = static_cast<avifTransferCharacteristics>(
      metadata.transfer_characteristics);
  image->matrixCoefficients =
      static_cast<avifMatrixCoefficients>(metadata.matrix_coefficients);
  image->yuvRange = metadata.full_range ? AVIF_RANGE_FULL : AVIF_RANGE_LIMITED;
  image->alphaPremultiplied = metadata.alpha_premultiplied;

  if (!metadata.icc.empty()) {
    EXPECT_EQ(
        avifImageSetProfileICC(image, metadata.icc.data(), metadata.icc.size()),
        AVIF_RESULT_OK);
  }
  if (!metadata.exif.empty()) {
    // Parses the orientation tag into irot/imir, best effort.
    EXPECT_EQ(avifImageSetMetadataExif(image, metadata.exif.data(),
                                       metadata.exif.size()),
              AVIF_RESULT_OK);
  }
  if (!metadata.xmp.empty()) {
    EXPECT_EQ(avifImageSetMetadataXMP(image, metadata.xmp.data(),
                                      metadata.xmp.size()),
              AVIF_RESULT_OK);
  }

  if (metadata.has_pasp) {
    image->transformFlags |= AVIF_TRANSFORM_PASP;
    image->pasp.hSpacing = metadata.pasp_h_spacing;
    image->pasp.vSpacing = metadata.pasp_v_spacing;
  }
  if (metadata.has_irot) {
    image->transformFlags |= AVIF_TRANSFORM_IROT;
    image->irot.angle = static_cast<uint8_t>(metadata.irot_angle);
  }
  if (metadata.has_imir) {
    image->transformFlags |= AVIF_TRANSFORM_IMIR;
    image->imir.axis = static_cast<uint8_t>(metadata.imir_axis);
  }
  if (metadata.has_clap) {
    // Build a Clean Aperture box from a fuzzed, always in-bounds crop
    // rectangle. Skip if the crop rectangle is invalid for this image (e.g.
    // odd coordinates with chroma subsampling), which keeps the encoder result
    // deterministic. Note: diag must be non-NULL.
    avifCropRect crop_rect;
    crop_rect.x = metadata.clap_crop_x % image->width;
    crop_rect.y = metadata.clap_crop_y % image->height;
    crop_rect.width = 1 + metadata.clap_crop_w % (image->width - crop_rect.x);
    crop_rect.height = 1 + metadata.clap_crop_h % (image->height - crop_rect.y);
    avifCleanApertureBox clap;
    avifDiagnostics clap_diag;
    avifDiagnosticsClearError(&clap_diag);
    if (avifCleanApertureBoxFromCropRect(&clap, &crop_rect, image->width,
                                         image->height, &clap_diag)) {
      image->transformFlags |= AVIF_TRANSFORM_CLAP;
      image->clap = clap;
    }
  }
  if (metadata.has_clli) {
    image->clli.maxCLL = static_cast<uint16_t>(metadata.max_cll);
    image->clli.maxPALL = static_cast<uint16_t>(metadata.max_pall);
  }
}

//------------------------------------------------------------------------------
// Encodes an image with fuzzed metadata and decodes it back, asserting exact
// metadata equality (libavif always writes an nclx box, so CICP/range survive
// the roundtrip even when the values are unknown to libavif).

void EncodeDecodeMetadata(ImagePtr image, EncoderPtr encoder,
                          DecoderPtr decoder, const ImageMetadata& metadata) {
  ASSERT_NE(image.get(), nullptr);
  ASSERT_NE(encoder.get(), nullptr);
  ASSERT_NE(decoder.get(), nullptr);

  ApplyImageMetadata(metadata, image.get());

  AvifRwData encoded_data;
  const avifResult encoder_result =
      avifEncoderWrite(encoder.get(), image.get(), &encoded_data);
  const avifResult expected_result = ExpectedEncodeResult(metadata, *image);
  if (expected_result == AVIF_RESULT_OK) {
    // libavif passes CICP values straight to the underlying encoder, which
    // rejects values outside of its own CICP enum range with a codec error
    // (deterministic for a given input, but the exact avifResult code is an
    // implementation detail), so only the aom-accepted range is asserted
    // exactly.
    const bool cicp_outside_aom_range =
        metadata.color_primaries < 1 || metadata.color_primaries > 22 ||
        metadata.transfer_characteristics < 1 ||
        metadata.transfer_characteristics > 18 ||
        metadata.matrix_coefficients < 0 || metadata.matrix_coefficients > 14;
    if (!cicp_outside_aom_range) {
      ASSERT_EQ(encoder_result, AVIF_RESULT_OK)
          << avifResultToString(encoder_result) << ": " << encoder->diag.error;
    }
  } else {
    ASSERT_EQ(encoder_result, expected_result)
        << avifResultToString(encoder_result) << ": " << encoder->diag.error;
  }
  if (encoder_result != AVIF_RESULT_OK) {
    return;
  }

  ImagePtr decoded_image(avifImageCreateEmpty());
  ASSERT_NE(decoded_image.get(), nullptr);
  const avifResult decoder_result = avifDecoderReadMemory(
      decoder.get(), decoded_image.get(), encoded_data.data, encoded_data.size);
  ASSERT_EQ(decoder_result, AVIF_RESULT_OK)
      << avifResultToString(decoder_result) << ": " << decoder->diag.error;

  // Color properties: nclx is always written and parsed back verbatim.
  EXPECT_EQ(decoded_image->colorPrimaries, image->colorPrimaries);
  EXPECT_EQ(decoded_image->transferCharacteristics,
            image->transferCharacteristics);
  EXPECT_EQ(decoded_image->matrixCoefficients, image->matrixCoefficients);
  EXPECT_EQ(decoded_image->yuvRange, image->yuvRange);

  // ICC profile: written as a 'prof' colr box, returned as-is by the decoder.
  EXPECT_EQ(
      std::vector<uint8_t>(decoded_image->icc.data,
                           decoded_image->icc.data + decoded_image->icc.size),
      metadata.icc);

  // Exif: the encoder writes the payload verbatim into the ExifDataBlock,
  // prefixed by the 4-byte TIFF header offset; the decoder returns the payload
  // without that 4-byte offset field. 'ignoreExif' must drop it entirely.
  if (!metadata.exif.empty() && !decoder->ignoreExif) {
    EXPECT_EQ(std::vector<uint8_t>(
                  decoded_image->exif.data,
                  decoded_image->exif.data + decoded_image->exif.size),
              metadata.exif);
  } else {
    EXPECT_EQ(decoded_image->exif.size, 0u);
  }

  // XMP is returned as-is unless ignored.
  if (decoder->ignoreXMP) {
    EXPECT_EQ(decoded_image->xmp.size, 0u);
  } else {
    EXPECT_EQ(
        std::vector<uint8_t>(decoded_image->xmp.data,
                             decoded_image->xmp.data + decoded_image->xmp.size),
        metadata.xmp);
  }

  // Transformative properties are written and parsed back verbatim.
  EXPECT_EQ(decoded_image->transformFlags & AVIF_TRANSFORM_PASP,
            image->transformFlags & AVIF_TRANSFORM_PASP);
  if (metadata.has_pasp) {
    EXPECT_EQ(decoded_image->pasp.hSpacing, image->pasp.hSpacing);
    EXPECT_EQ(decoded_image->pasp.vSpacing, image->pasp.vSpacing);
  }
  EXPECT_EQ(decoded_image->transformFlags & AVIF_TRANSFORM_CLAP,
            image->transformFlags & AVIF_TRANSFORM_CLAP);
  if (image->transformFlags & AVIF_TRANSFORM_CLAP) {
    EXPECT_EQ(decoded_image->clap.widthN, image->clap.widthN);
    EXPECT_EQ(decoded_image->clap.widthD, image->clap.widthD);
    EXPECT_EQ(decoded_image->clap.heightN, image->clap.heightN);
    EXPECT_EQ(decoded_image->clap.heightD, image->clap.heightD);
    EXPECT_EQ(decoded_image->clap.horizOffN, image->clap.horizOffN);
    EXPECT_EQ(decoded_image->clap.horizOffD, image->clap.horizOffD);
    EXPECT_EQ(decoded_image->clap.vertOffN, image->clap.vertOffN);
    EXPECT_EQ(decoded_image->clap.vertOffD, image->clap.vertOffD);
  }
  EXPECT_EQ(decoded_image->transformFlags & AVIF_TRANSFORM_IROT,
            image->transformFlags & AVIF_TRANSFORM_IROT);
  if (image->transformFlags & AVIF_TRANSFORM_IROT) {
    EXPECT_EQ(decoded_image->irot.angle, image->irot.angle);
  }
  EXPECT_EQ(decoded_image->transformFlags & AVIF_TRANSFORM_IMIR,
            image->transformFlags & AVIF_TRANSFORM_IMIR);
  if (image->transformFlags & AVIF_TRANSFORM_IMIR) {
    EXPECT_EQ(decoded_image->imir.axis, image->imir.axis);
  }

  // Content light level: absent fields decode back to zeros.
  EXPECT_EQ(decoded_image->clli.maxCLL, image->clli.maxCLL);
  EXPECT_EQ(decoded_image->clli.maxPALL, image->clli.maxPALL);

  // Pixel integrity of the decoded image.
  EXPECT_EQ(decoded_image->width, image->width);
  EXPECT_EQ(decoded_image->height, image->height);
  EXPECT_EQ(decoded_image->depth, image->depth);
}

FUZZ_TEST(EncodeDecodeAvifFuzzTest, EncodeDecodeMetadata)
    .WithDomains(ArbitraryAvifImage(), ArbitraryAvifEncoder(),
                 ArbitraryAvifDecoder(), ArbitraryImageMetadata());

//------------------------------------------------------------------------------
// Encoder codec-specific options: exercises the option-application loop of the
// codec implementations (avifEncoderSetCodecSpecificOption() plumbing into
// aom_codec_set_option() / option tables). Only documented, always-applicable
// aom options are generated; a rejection by the codec is still a valid outcome
// and simply stops the test before decoding.

void EncodeWithCodecSpecificOptions(
    ImagePtr image, EncoderPtr encoder,
    const std::vector<std::pair<std::string, std::string>>& options) {
  ASSERT_NE(image.get(), nullptr);
  ASSERT_NE(encoder.get(), nullptr);

  for (const auto& option : options) {
    const avifResult result = avifEncoderSetCodecSpecificOption(
        encoder.get(), option.first.c_str(), option.second.c_str());
    ASSERT_EQ(result, AVIF_RESULT_OK) << avifResultToString(result);
  }

  AvifRwData encoded_data;
  const avifResult encoder_result =
      avifEncoderWrite(encoder.get(), image.get(), &encoded_data);
  ASSERT_TRUE(encoder_result == AVIF_RESULT_OK ||
              encoder_result == AVIF_RESULT_INVALID_CODEC_SPECIFIC_OPTION)
      << avifResultToString(encoder_result) << ": " << encoder->diag.error;
}

inline auto ArbitraryCodecSpecificOptions() {
  // Real libaom options that apply to still-image encoding (key, value).
  return VectorOf(ElementOf<std::pair<std::string, std::string>>(
                      {{"aq-mode", "0"},
                       {"aq-mode", "1"},
                       {"enable-cdef", "0"},
                       {"enable-cdef", "1"},
                       {"enable-deblocking", "0"},
                       {"enable-deblocking", "1"},
                       {"enable-restoration", "0"},
                       {"enable-restoration", "1"},
                       {"enable-intrabc", "0"},
                       {"enable-intrabc", "1"},
                       {"enable-order", "0"},
                       {"enable-order", "1"},
                       {"enable-palette", "0"},
                       {"enable-palette", "1"},
                       {"sharpness", "0"},
                       {"sharpness", "7"},
                       {"tune", "psnr"},
                       {"tune", "ssim"}}))
      .WithMaxSize(4);
}

FUZZ_TEST(EncodeDecodeAvifFuzzTest, EncodeWithCodecSpecificOptions)
    .WithDomains(ArbitraryAvifImage(), ArbitraryAvifEncoder(),
                 ArbitraryCodecSpecificOptions());

//------------------------------------------------------------------------------
}  // namespace
}  // namespace testutil
}  // namespace avif
