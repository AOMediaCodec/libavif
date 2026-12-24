// Copyright 2022 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <array>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "avif/avif.h"
#include "avif/internal.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

TEST(OpaqueTest, AlphaAndNoAlpha) {
  for (bool alpha_is_opaque : {false, true}) {
    for (int depth : {8, 10, 12}) {
      ImagePtr alpha = testutil::CreateImage(
          1, 1, depth, AVIF_PIXEL_FORMAT_YUV444, AVIF_PLANES_ALL);
      ImagePtr no_alpha = testutil::CreateImage(
          1, 1, depth, AVIF_PIXEL_FORMAT_YUV444, AVIF_PLANES_YUV);

      const uint32_t max_value = (1u << depth) - 1;
      const uint32_t yuva[] = {max_value, max_value, max_value,
                               alpha_is_opaque ? max_value : (max_value - 1)};
      testutil::FillImagePlain(alpha.get(), yuva);
      testutil::FillImagePlain(no_alpha.get(), yuva);

      EXPECT_EQ(testutil::AreImagesEqual(*alpha, *no_alpha), alpha_is_opaque);
    }
  }
}

TEST(ReformatHardeningTest, GrayFormatsSetGetRGBAPixel) {
  const avifRGBFormat kGrayFormats[] = {
      AVIF_RGB_FORMAT_GRAY,
      AVIF_RGB_FORMAT_GRAYA,
      AVIF_RGB_FORMAT_AGRAY,
  };
  struct DepthMode {
    uint32_t depth;
    avifBool is_float;
  };
  const DepthMode kModes[] = {
      {8, AVIF_FALSE},  {10, AVIF_FALSE}, {12, AVIF_FALSE},
      {16, AVIF_FALSE}, {16, AVIF_TRUE},
  };

  for (avifRGBFormat format : kGrayFormats) {
    for (const DepthMode& mode : kModes) {
      ImagePtr yuv(avifImageCreate(4, 2, 8, AVIF_PIXEL_FORMAT_YUV444));
      ASSERT_NE(yuv, nullptr);
      testutil::AvifRgbImage rgb(yuv.get(), mode.depth, format);
      rgb.isFloat = mode.is_float;

      avifRGBColorSpaceInfo info;
      ASSERT_TRUE(avifGetRGBColorSpaceInfo(&rgb, &info));

      // Poison the entire pixel buffer to catch any unwritten channel bytes
      // (such as the gray channel in AVIF_RGB_FORMAT_AGRAY).
      std::memset(rgb.pixels, 0xA5,
                  static_cast<size_t>(rgb.rowBytes) * rgb.height);

      const float epsilon =
          mode.is_float ? 0.002f : (1.0f / info.maxChannelF + 1e-5f);

      // Neutral gray pixel with distinct alpha to catch channel swaps.
      const std::array<float, 4> neutral = {0.25f, 0.25f, 0.25f, 0.75f};
      avifSetRGBAPixel(&rgb, 0, 0, &info, neutral.data());

      // Pure red, pure green, and pure blue pixels to verify luminance
      // conversion (rather than silently dropping R and G and storing B).
      const std::array<float, 4> red = {1.0f, 0.0f, 0.0f, 0.5f};
      const std::array<float, 4> green = {0.0f, 1.0f, 0.0f, 0.5f};
      const std::array<float, 4> blue = {0.0f, 0.0f, 1.0f, 0.5f};
      avifSetRGBAPixel(&rgb, 1, 0, &info, red.data());
      avifSetRGBAPixel(&rgb, 2, 0, &info, green.data());
      avifSetRGBAPixel(&rgb, 3, 0, &info, blue.data());

      // Verify exact byte layout for 8-bit AGRAY (alpha at byte 0, gray at 1).
      if (mode.depth == 8 && format == AVIF_RGB_FORMAT_AGRAY) {
        EXPECT_EQ(rgb.pixels[0], 191u);  // round(0.75 * 255)
        EXPECT_EQ(rgb.pixels[1], 64u);   // round(0.25 * 255), never 0xA5
      }

      std::array<float, 4> out = {};
      avifGetRGBAPixel(&rgb, 0, 0, &info, out.data());
      EXPECT_NEAR(out[0], 0.25f, epsilon);
      EXPECT_NEAR(out[1], 0.25f, epsilon);
      EXPECT_NEAR(out[2], 0.25f, epsilon);
      EXPECT_NEAR(out[3], avifRGBFormatHasAlpha(format) ? 0.75f : 1.0f,
                  epsilon);

      avifGetRGBAPixel(&rgb, 1, 0, &info, out.data());
      EXPECT_NEAR(out[0], 0.2126f, epsilon);
      EXPECT_NEAR(out[1], 0.2126f, epsilon);
      EXPECT_NEAR(out[2], 0.2126f, epsilon);
      EXPECT_NEAR(out[3], avifRGBFormatHasAlpha(format) ? 0.5f : 1.0f, epsilon);

      avifGetRGBAPixel(&rgb, 2, 0, &info, out.data());
      EXPECT_NEAR(out[0], 0.7152f, epsilon);
      EXPECT_NEAR(out[1], 0.7152f, epsilon);
      EXPECT_NEAR(out[2], 0.7152f, epsilon);

      avifGetRGBAPixel(&rgb, 3, 0, &info, out.data());
      EXPECT_NEAR(out[0], 0.0722f, epsilon);
      EXPECT_NEAR(out[1], 0.0722f, epsilon);
      EXPECT_NEAR(out[2], 0.0722f, epsilon);
    }
  }
}

TEST(ReformatHardeningTest, GainMapApplyWithAGrayAndGrayA) {
  struct ScopedRgbImage : avifRGBImage {
    ScopedRgbImage() : avifRGBImage{} {}
    ~ScopedRgbImage() { avifRGBImageFreePixels(this); }
  };

  ImagePtr gm_img =
      testutil::CreateImage(2, 1, 8, AVIF_PIXEL_FORMAT_YUV400, AVIF_PLANES_YUV);
  ASSERT_NE(gm_img, nullptr);
  gm_img->yuvPlanes[AVIF_CHAN_Y][0] = 255;
  gm_img->yuvPlanes[AVIF_CHAN_Y][1] = 255;

  GainMapPtr gm(avifGainMapCreate());
  ASSERT_NE(gm, nullptr);
  gm->baseHdrHeadroom = {1, 1};
  gm->alternateHdrHeadroom = {2, 1};
  gm->gainMapMin[0] = gm->gainMapMin[1] = gm->gainMapMin[2] = {0, 1};
  gm->gainMapMax[0] = gm->gainMapMax[1] = gm->gainMapMax[2] = {0, 1};
  gm->image = gm_img.release();

  // Case 1: RGBA -> AGRAY / GRAYA (weight == 0 and weight == 1 paths).
  ScopedRgbImage base_rgba;
  base_rgba.width = 2;
  base_rgba.height = 1;
  base_rgba.depth = 8;
  base_rgba.format = AVIF_RGB_FORMAT_RGBA;
  ASSERT_EQ(avifRGBImageAllocatePixels(&base_rgba), AVIF_RESULT_OK);
  // Pixel 0: neutral gray 200, alpha 64. Pixel 1: pure red 255, alpha 128.
  const uint8_t kRgbaPixels[8] = {200, 200, 200, 64, 255, 0, 0, 128};
  std::memcpy(base_rgba.pixels, kRgbaPixels, sizeof(kRgbaPixels));

  for (avifRGBFormat gray_format :
       {AVIF_RGB_FORMAT_AGRAY, AVIF_RGB_FORMAT_GRAYA}) {
    const size_t alpha_offset = (gray_format == AVIF_RGB_FORMAT_AGRAY) ? 0 : 1;
    const size_t gray_offset = (gray_format == AVIF_RGB_FORMAT_AGRAY) ? 1 : 0;

    for (float headroom : {1.0f, 2.0f}) {
      ScopedRgbImage out_gray;
      out_gray.depth = 8;
      out_gray.format = gray_format;
      avifDiagnostics diag;
      avifDiagnosticsClearError(&diag);
      ASSERT_EQ(
          avifRGBImageApplyGainMap(&base_rgba, AVIF_COLOR_PRIMARIES_BT709,
                                   AVIF_TRANSFER_CHARACTERISTICS_SRGB, gm.get(),
                                   headroom, AVIF_COLOR_PRIMARIES_BT709,
                                   AVIF_TRANSFER_CHARACTERISTICS_SRGB,
                                   &out_gray, nullptr, &diag),
          AVIF_RESULT_OK)
          << diag.error;
      ASSERT_NE(out_gray.pixels, nullptr);
      // Pixel 0: alpha=64, gray=200.
      EXPECT_EQ(out_gray.pixels[alpha_offset], 64u);
      EXPECT_NEAR(out_gray.pixels[gray_offset], 200u, 1u);
      // Pixel 1: alpha=128, gray=round(0.2126 * 255)=54 (not uninitialized or
      // dropped to B=0).
      EXPECT_EQ(out_gray.pixels[2 + alpha_offset], 128u);
      EXPECT_NEAR(out_gray.pixels[2 + gray_offset], 54u, 1u);
    }

    // Case 2: AGRAY / GRAYA -> RGBA (verifies avifGetRGBAPixel reads gray,
    // not alpha).
    ScopedRgbImage base_gray;
    base_gray.width = 2;
    base_gray.height = 1;
    base_gray.depth = 8;
    base_gray.format = gray_format;
    ASSERT_EQ(avifRGBImageAllocatePixels(&base_gray), AVIF_RESULT_OK);
    // Pixel 0: alpha=32, gray=220. Pixel 1: alpha=240, gray=40.
    base_gray.pixels[alpha_offset] = 32;
    base_gray.pixels[gray_offset] = 220;
    base_gray.pixels[2 + alpha_offset] = 240;
    base_gray.pixels[2 + gray_offset] = 40;

    ScopedRgbImage out_rgba;
    out_rgba.depth = 8;
    out_rgba.format = AVIF_RGB_FORMAT_RGBA;
    avifDiagnostics diag;
    avifDiagnosticsClearError(&diag);
    ASSERT_EQ(
        avifRGBImageApplyGainMap(&base_gray, AVIF_COLOR_PRIMARIES_BT709,
                                 AVIF_TRANSFER_CHARACTERISTICS_SRGB, gm.get(),
                                 1.0f, AVIF_COLOR_PRIMARIES_BT709,
                                 AVIF_TRANSFER_CHARACTERISTICS_SRGB, &out_rgba,
                                 nullptr, &diag),
        AVIF_RESULT_OK)
        << diag.error;
    EXPECT_EQ(out_rgba.pixels[0], 220u);
    EXPECT_EQ(out_rgba.pixels[1], 220u);
    EXPECT_EQ(out_rgba.pixels[2], 220u);
    EXPECT_EQ(out_rgba.pixels[3], 32u);
    EXPECT_EQ(out_rgba.pixels[4], 40u);
    EXPECT_EQ(out_rgba.pixels[5], 40u);
    EXPECT_EQ(out_rgba.pixels[6], 40u);
    EXPECT_EQ(out_rgba.pixels[7], 240u);
  }
}

TEST(ReformatHardeningTest, YUVToRGBMissingChromaPlanesFallsBackToMono) {
  const avifPixelFormat kFormats[] = {
      AVIF_PIXEL_FORMAT_YUV444,
      AVIF_PIXEL_FORMAT_YUV422,
      AVIF_PIXEL_FORMAT_YUV420,
  };
  const avifMatrixCoefficients kMatrixCoeffs[] = {
      AVIF_MATRIX_COEFFICIENTS_BT601,
      AVIF_MATRIX_COEFFICIENTS_IDENTITY,
  };
  for (avifPixelFormat yuv_format : kFormats) {
    for (avifMatrixCoefficients mc : kMatrixCoeffs) {
      if (mc == AVIF_MATRIX_COEFFICIENTS_IDENTITY &&
          yuv_format != AVIF_PIXEL_FORMAT_YUV444) {
        continue;
      }
      for (bool stale_row_bytes : {false, true}) {
        for (bool avoid_libyuv : {false, true}) {
          for (int max_threads : {1, 2}) {
            const uint32_t width = 4;
            const uint32_t height = (max_threads > 1) ? 8 : 4;
            ImagePtr yuv(avifImageCreate(width, height, 8, yuv_format));
            ASSERT_NE(yuv, nullptr);
            yuv->matrixCoefficients = mc;
            yuv->yuvRange = AVIF_RANGE_FULL;

            std::vector<uint8_t> y_plane(width * height, 180);
            yuv->yuvPlanes[AVIF_CHAN_Y] = y_plane.data();
            yuv->yuvRowBytes[AVIF_CHAN_Y] = width;
            yuv->yuvPlanes[AVIF_CHAN_U] = nullptr;
            yuv->yuvPlanes[AVIF_CHAN_V] = nullptr;
            yuv->yuvRowBytes[AVIF_CHAN_U] = stale_row_bytes ? width : 0;
            yuv->yuvRowBytes[AVIF_CHAN_V] = stale_row_bytes ? width : 0;
            yuv->imageOwnsYUVPlanes = AVIF_FALSE;

            testutil::AvifRgbImage rgb(yuv.get(), 8, AVIF_RGB_FORMAT_RGBA);
            rgb.avoidLibYUV = avoid_libyuv ? AVIF_TRUE : AVIF_FALSE;
            rgb.maxThreads = max_threads;
            if (max_threads > 1 && yuv_format == AVIF_PIXEL_FORMAT_YUV420) {
              rgb.chromaUpsampling = AVIF_CHROMA_UPSAMPLING_FASTEST;
            }
            ASSERT_EQ(avifImageYUVToRGB(yuv.get(), &rgb), AVIF_RESULT_OK);

            for (uint32_t y = 0; y < height; ++y) {
              for (uint32_t x = 0; x < width; ++x) {
                const uint8_t* p = &rgb.pixels[y * rgb.rowBytes + x * 4];
                EXPECT_EQ(p[0], 180u);
                EXPECT_EQ(p[1], 180u);
                EXPECT_EQ(p[2], 180u);
                EXPECT_EQ(p[3], 255u);
              }
            }
          }
        }
      }
    }
  }
}

TEST(ReformatHardeningTest, NullPointerAndZeroAlphaStrideGuards) {
  ImagePtr yuv =
      testutil::CreateImage(2, 2, 8, AVIF_PIXEL_FORMAT_YUV444, AVIF_PLANES_YUV);
  ASSERT_NE(yuv, nullptr);
  testutil::AvifRgbImage rgb(yuv.get(), 8, AVIF_RGB_FORMAT_RGBA);

  avifRGBColorSpaceInfo rgb_info;
  EXPECT_FALSE(avifGetRGBColorSpaceInfo(nullptr, &rgb_info));
  EXPECT_FALSE(avifGetRGBColorSpaceInfo(&rgb, nullptr));

  avifYUVColorSpaceInfo yuv_info;
  EXPECT_FALSE(avifGetYUVColorSpaceInfo(nullptr, &yuv_info));
  EXPECT_FALSE(avifGetYUVColorSpaceInfo(yuv.get(), nullptr));

  EXPECT_EQ(avifImageYUVToRGB(nullptr, &rgb), AVIF_RESULT_REFORMAT_FAILED);
  EXPECT_EQ(avifImageYUVToRGB(yuv.get(), nullptr), AVIF_RESULT_REFORMAT_FAILED);
  EXPECT_EQ(avifImageRGBToYUV(nullptr, &rgb), AVIF_RESULT_REFORMAT_FAILED);
  EXPECT_EQ(avifImageRGBToYUV(yuv.get(), nullptr), AVIF_RESULT_REFORMAT_FAILED);

  avifRGBImage null_pixels = {};
  avifRGBImageSetDefaults(&null_pixels, yuv.get());
  EXPECT_EQ(avifImageYUVToRGB(yuv.get(), &null_pixels),
            AVIF_RESULT_REFORMAT_FAILED);
  EXPECT_EQ(avifImageRGBToYUV(yuv.get(), &null_pixels),
            AVIF_RESULT_REFORMAT_FAILED);

  // alphaPlane != nullptr with alphaRowBytes == 0 must not trigger alpha
  // premultiplication reads on a stride-0 plane.
  uint8_t dummy_alpha[4] = {0, 0, 0, 0};
  yuv->alphaPlane = dummy_alpha;
  yuv->alphaRowBytes = 0;
  yuv->imageOwnsAlphaPlane = AVIF_FALSE;
  rgb.alphaPremultiplied = AVIF_TRUE;
  rgb.avoidLibYUV = AVIF_TRUE;
  std::memset(yuv->yuvPlanes[AVIF_CHAN_Y], 128, 4);
  std::memset(yuv->yuvPlanes[AVIF_CHAN_U], 128, 4);
  std::memset(yuv->yuvPlanes[AVIF_CHAN_V], 128, 4);
  EXPECT_EQ(avifImageYUVToRGB(yuv.get(), &rgb), AVIF_RESULT_OK);
  EXPECT_EQ(rgb.pixels[3], 255u);
  yuv->alphaPlane = nullptr;
}

TEST(ReformatHardeningTest, LibYUVToF16AndEnumBoundsHardening) {
  EXPECT_EQ(avifRGBImageToF16LibYUV(nullptr), AVIF_RESULT_NOT_IMPLEMENTED);
  EXPECT_EQ(avifRGBImagePremultiplyAlphaLibYUV(nullptr),
            AVIF_RESULT_NOT_IMPLEMENTED);
  EXPECT_EQ(avifRGBImageUnpremultiplyAlphaLibYUV(nullptr),
            AVIF_RESULT_NOT_IMPLEMENTED);

  // Small 8-byte buffer (1 pixel of 16-bit RGBA or 4 bytes of 8-bit RGBA).
  std::vector<uint8_t> buf(8, 0x42);

  // Width * channelCount wraps uint32_t to 4 (0x40000001u * 4 == 4) and
  // overflows signed int (0x20000001u * 4 < 0).
  for (uint32_t bad_width : {0x20000001u, 0x40000001u}) {
    avifRGBImage rgb = {};
    rgb.width = bad_width;
    rgb.height = 1;
    rgb.depth = 16;
    rgb.format = AVIF_RGB_FORMAT_RGBA;
    rgb.pixels = buf.data();
    rgb.rowBytes = 8;
    EXPECT_EQ(avifRGBImageToF16LibYUV(&rgb), AVIF_RESULT_NOT_IMPLEMENTED);
    // Buffer must remain completely untouched.
    EXPECT_EQ(buf[0], 0x42u);
  }

  // Invalid depths (0 = div-by-zero, 8 = 2x heap OOB, 32 = shift UB).
  for (uint32_t bad_depth : {0u, 8u, 32u}) {
    std::vector<uint8_t> small_buf(4, 0x33);
    avifRGBImage rgb = {};
    rgb.width = 1;
    rgb.height = 1;
    rgb.depth = bad_depth;
    rgb.format = AVIF_RGB_FORMAT_RGBA;
    rgb.pixels = small_buf.data();
    rgb.rowBytes = 4;
    EXPECT_EQ(avifRGBImageToF16LibYUV(&rgb), AVIF_RESULT_NOT_IMPLEMENTED);
    EXPECT_EQ(small_buf[0], 0x33u);
  }

  // Invalid / unsupported formats for HalfFloatPlane (RGB_565, COUNT).
  for (avifRGBFormat bad_fmt :
       {AVIF_RGB_FORMAT_RGB_565, AVIF_RGB_FORMAT_COUNT}) {
    avifRGBImage rgb = {};
    rgb.width = 1;
    rgb.height = 1;
    rgb.depth = 16;
    rgb.format = bad_fmt;
    rgb.pixels = buf.data();
    rgb.rowBytes = 8;
    EXPECT_EQ(avifRGBImageToF16LibYUV(&rgb), AVIF_RESULT_NOT_IMPLEMENTED);
  }

  // Undersized rowBytes (4 pixels of 16-bit RGBA require 32 bytes, not 8):
  // HalfFloatPlane must not be called and canary bytes [8..31] must stay
  // intact.
  {
    std::vector<uint8_t> canary_buf(32, 0x5A);
    avifRGBImage rgb = {};
    rgb.width = 4;
    rgb.height = 1;
    rgb.depth = 16;
    rgb.format = AVIF_RGB_FORMAT_RGBA;
    rgb.pixels = canary_buf.data();
    rgb.rowBytes = 8;
    EXPECT_EQ(avifRGBImageToF16LibYUV(&rgb), AVIF_RESULT_NOT_IMPLEMENTED);
    for (size_t i = 0; i < canary_buf.size(); ++i) {
      EXPECT_EQ(canary_buf[i], 0x5Au);
    }
  }

  // Odd rowBytes (1 pixel of 16-bit RGBA fits in 9 bytes, but HalfFloatPlane
  // requires an even byte stride so subsequent rows stay 16-bit aligned).
  {
    std::vector<uint8_t> odd_buf(18, 0x6B);
    avifRGBImage rgb = {};
    rgb.width = 1;
    rgb.height = 2;
    rgb.depth = 16;
    rgb.format = AVIF_RGB_FORMAT_RGBA;
    rgb.pixels = odd_buf.data();
    rgb.rowBytes = 9;
    EXPECT_EQ(avifRGBImageToF16LibYUV(&rgb), AVIF_RESULT_NOT_IMPLEMENTED);
    for (size_t i = 0; i < odd_buf.size(); ++i) {
      EXPECT_EQ(odd_buf[i], 0x6Bu);
    }
  }

  // NULL pixels.
  {
    avifRGBImage rgb = {};
    rgb.width = 1;
    rgb.height = 1;
    rgb.depth = 16;
    rgb.format = AVIF_RGB_FORMAT_RGBA;
    EXPECT_EQ(avifRGBImageToF16LibYUV(&rgb), AVIF_RESULT_NOT_IMPLEMENTED);
  }

  // NULL and out-of-range enum checks for libyuv YUV<->RGB entry points.
  ImagePtr yuv =
      testutil::CreateImage(2, 2, 8, AVIF_PIXEL_FORMAT_YUV420, AVIF_PLANES_YUV);
  ASSERT_NE(yuv, nullptr);
  yuv->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_BT601;
  testutil::AvifRgbImage rgb(yuv.get(), 8, AVIF_RGB_FORMAT_RGBA);
  avifBool alpha_reformatted = AVIF_TRUE;

  EXPECT_EQ(avifImageYUVToRGBLibYUV(yuv.get(), &rgb, AVIF_FALSE, nullptr),
            AVIF_RESULT_NOT_IMPLEMENTED);
  EXPECT_EQ(
      avifImageYUVToRGBLibYUV(nullptr, &rgb, AVIF_FALSE, &alpha_reformatted),
      AVIF_RESULT_NOT_IMPLEMENTED);
  EXPECT_EQ(avifImageYUVToRGBLibYUV(yuv.get(), nullptr, AVIF_FALSE,
                                    &alpha_reformatted),
            AVIF_RESULT_NOT_IMPLEMENTED);
  EXPECT_EQ(avifImageRGBToYUVLibYUV(nullptr, &rgb),
            AVIF_RESULT_NOT_IMPLEMENTED);
  EXPECT_EQ(avifImageRGBToYUVLibYUV(yuv.get(), nullptr),
            AVIF_RESULT_NOT_IMPLEMENTED);

  // Out-of-range yuvRange, rgb->format, and image->yuvFormat must not read
  // past LUT bounds.
  yuv->yuvRange = static_cast<avifRange>(99);
  EXPECT_EQ(avifImageRGBToYUVLibYUV(yuv.get(), &rgb),
            AVIF_RESULT_NOT_IMPLEMENTED);
  EXPECT_EQ(
      avifImageYUVToRGBLibYUV(yuv.get(), &rgb, AVIF_FALSE, &alpha_reformatted),
      AVIF_RESULT_NOT_IMPLEMENTED);
  yuv->yuvRange = AVIF_RANGE_FULL;

  rgb.format = AVIF_RGB_FORMAT_COUNT;
  EXPECT_EQ(avifImageRGBToYUVLibYUV(yuv.get(), &rgb),
            AVIF_RESULT_NOT_IMPLEMENTED);
  EXPECT_EQ(
      avifImageYUVToRGBLibYUV(yuv.get(), &rgb, AVIF_FALSE, &alpha_reformatted),
      AVIF_RESULT_NOT_IMPLEMENTED);
  rgb.format = AVIF_RGB_FORMAT_RGBA;

  yuv->yuvFormat = AVIF_PIXEL_FORMAT_COUNT;
  EXPECT_EQ(avifImageRGBToYUVLibYUV(yuv.get(), &rgb),
            AVIF_RESULT_NOT_IMPLEMENTED);
  EXPECT_EQ(
      avifImageYUVToRGBLibYUV(yuv.get(), &rgb, AVIF_FALSE, &alpha_reformatted),
      AVIF_RESULT_NOT_IMPLEMENTED);
  yuv->yuvFormat = AVIF_PIXEL_FORMAT_YUV420;

  // Missing chroma stride on non-YUV400 images must be rejected consistently
  // by both RGB->YUV and YUV->RGB libyuv entry points.
  {
    const uint32_t saved_u_stride = yuv->yuvRowBytes[AVIF_CHAN_U];
    yuv->yuvRowBytes[AVIF_CHAN_U] = 0;
    EXPECT_EQ(avifImageRGBToYUVLibYUV(yuv.get(), &rgb),
              AVIF_RESULT_NOT_IMPLEMENTED);
    EXPECT_EQ(avifImageYUVToRGBLibYUV(yuv.get(), &rgb, AVIF_FALSE,
                                      &alpha_reformatted),
              AVIF_RESULT_NOT_IMPLEMENTED);
    yuv->yuvRowBytes[AVIF_CHAN_U] = saved_u_stride;
  }
}

TEST(ReformatHardeningTest, LibYUVReorderMultiStripRGBToYUV) {
  // Exercises avifReorderARGBThenConvertToYUV() multi-strip loop (width=128 ->
  // stride=512, height=65 -> 33280 > soft_allocation_limit 16384) and the
  // static const LUTs in avifImageRGBToYUVLibYUV8bpc() across odd/even heights.
  const avifRGBFormat kFormats[] = {
      AVIF_RGB_FORMAT_RGB, AVIF_RGB_FORMAT_RGBA, AVIF_RGB_FORMAT_ARGB,
      AVIF_RGB_FORMAT_BGR, AVIF_RGB_FORMAT_ABGR,
  };
  for (avifRGBFormat fmt : kFormats) {
    for (avifPixelFormat yuv_fmt :
         {AVIF_PIXEL_FORMAT_YUV444, AVIF_PIXEL_FORMAT_YUV422,
          AVIF_PIXEL_FORMAT_YUV420}) {
      for (uint32_t h : {1u, 3u, 65u}) {
        ImagePtr yuv_libyuv(avifImageCreate(128, h, 8, yuv_fmt));
        ImagePtr yuv_builtin(avifImageCreate(128, h, 8, yuv_fmt));
        ASSERT_NE(yuv_libyuv, nullptr);
        ASSERT_NE(yuv_builtin, nullptr);
        yuv_libyuv->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_BT601;
        yuv_libyuv->yuvRange = AVIF_RANGE_LIMITED;
        yuv_builtin->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_BT601;
        yuv_builtin->yuvRange = AVIF_RANGE_LIMITED;

        testutil::AvifRgbImage rgb(yuv_libyuv.get(), 8, fmt);
        for (uint32_t y = 0; y < h; ++y) {
          for (uint32_t x = 0; x < rgb.rowBytes; ++x) {
            rgb.pixels[y * rgb.rowBytes + x] =
                static_cast<uint8_t>((x * 7 + y * 13) & 0xFF);
          }
        }
        rgb.avoidLibYUV = AVIF_FALSE;
        ASSERT_EQ(avifImageRGBToYUV(yuv_libyuv.get(), &rgb), AVIF_RESULT_OK);
        rgb.avoidLibYUV = AVIF_TRUE;
        ASSERT_EQ(avifImageRGBToYUV(yuv_builtin.get(), &rgb), AVIF_RESULT_OK);

        // Verify Y plane agrees closely between libyuv multi-strip and builtin.
        for (uint32_t y = 0; y < h; ++y) {
          for (uint32_t x = 0; x < 128; ++x) {
            const int diff =
                static_cast<int>(
                    yuv_libyuv
                        ->yuvPlanes[AVIF_CHAN_Y]
                                   [y * yuv_libyuv->yuvRowBytes[AVIF_CHAN_Y] +
                                    x]) -
                static_cast<int>(
                    yuv_builtin
                        ->yuvPlanes[AVIF_CHAN_Y]
                                   [y * yuv_builtin->yuvRowBytes[AVIF_CHAN_Y] +
                                    x]);
            EXPECT_LE(std::abs(diff), 2);
          }
        }
      }
    }
  }
}

}  // namespace
}  // namespace avif
