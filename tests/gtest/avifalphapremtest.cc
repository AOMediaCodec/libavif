// Copyright 2022 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <string.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "avif/avif.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

uint8_t ExactPremultiply8(uint8_t c, uint8_t a) {
  return static_cast<uint8_t>((2u * c * a + 255u) / 510u);
}

uint8_t ExactUnpremultiply8(uint8_t c, uint8_t a) {
  if (a == 0u) {
    return 0u;
  }
  const uint32_t v = (2u * c * 255u + a) / (2u * a);
  return static_cast<uint8_t>(std::min(v, 255u));
}

bool FormatUsesLibYUV8(avifRGBFormat format) {
  return avifLibYUVVersion() != 0 &&
         (format == AVIF_RGB_FORMAT_RGBA || format == AVIF_RGB_FORMAT_BGRA);
}

uint32_t AlphaChannelIndex(avifRGBFormat format) {
  if (format == AVIF_RGB_FORMAT_ARGB || format == AVIF_RGB_FORMAT_ABGR ||
      format == AVIF_RGB_FORMAT_AGRAY) {
    return 0u;
  }
  return avifRGBFormatChannelCount(format) - 1u;
}

void CheckBuiltIn8BitExhaustive(bool unpremultiply) {
  constexpr avifRGBFormat kFormats[] = {
      AVIF_RGB_FORMAT_RGBA, AVIF_RGB_FORMAT_BGRA,  AVIF_RGB_FORMAT_ARGB,
      AVIF_RGB_FORMAT_ABGR, AVIF_RGB_FORMAT_GRAYA, AVIF_RGB_FORMAT_AGRAY,
  };
  constexpr uint32_t kWidth = 256u;
  constexpr uint32_t kHeight = 256u;
  constexpr uint32_t kPadBytes = 13u;
  constexpr uint8_t kSentinel = 0xA5u;

  for (avifRGBFormat format : kFormats) {
    if (FormatUsesLibYUV8(format)) {
      continue;
    }
    const uint32_t ch = avifRGBFormatChannelCount(format);
    const uint32_t alpha_idx = AlphaChannelIndex(format);
    const uint32_t row_bytes = kWidth * ch + kPadBytes;
    std::vector<uint8_t> pixels(static_cast<size_t>(row_bytes) * kHeight,
                                kSentinel);

    for (uint32_t a = 0; a < kHeight; ++a) {
      uint8_t* row = pixels.data() + static_cast<size_t>(a) * row_bytes;
      for (uint32_t c = 0; c < kWidth; ++c) {
        for (uint32_t k = 0; k < ch; ++k) {
          if (k == alpha_idx) {
            row[c * ch + k] = static_cast<uint8_t>(a);
          } else {
            row[c * ch + k] = static_cast<uint8_t>((c + k * 73u) & 255u);
          }
        }
      }
    }

    avifRGBImage rgb;
    memset(&rgb, 0, sizeof(rgb));
    rgb.width = kWidth;
    rgb.height = kHeight;
    rgb.depth = 8;
    rgb.format = format;
    rgb.pixels = pixels.data();
    rgb.rowBytes = row_bytes;

    ASSERT_EQ(unpremultiply ? avifRGBImageUnpremultiplyAlpha(&rgb)
                            : avifRGBImagePremultiplyAlpha(&rgb),
              AVIF_RESULT_OK);

    for (uint32_t a = 0; a < kHeight; ++a) {
      const uint8_t* row = pixels.data() + static_cast<size_t>(a) * row_bytes;
      for (uint32_t c = 0; c < kWidth; ++c) {
        for (uint32_t k = 0; k < ch; ++k) {
          uint8_t expected;
          if (k == alpha_idx) {
            expected = static_cast<uint8_t>(a);
          } else {
            const uint8_t cin = static_cast<uint8_t>((c + k * 73u) & 255u);
            expected = unpremultiply
                           ? ExactUnpremultiply8(cin, static_cast<uint8_t>(a))
                           : ExactPremultiply8(cin, static_cast<uint8_t>(a));
          }
          ASSERT_EQ(row[c * ch + k], expected)
              << "format=" << format << " unpremul=" << unpremultiply
              << " a=" << a << " c=" << c << " k=" << k;
        }
      }
      for (uint32_t b = kWidth * ch; b < row_bytes; ++b) {
        ASSERT_EQ(row[b], kSentinel) << "padding overwritten at row " << a;
      }
    }
  }
}

void Check8BitChunkEdges(bool unpremultiply) {
  constexpr avifRGBFormat kFormats[] = {
      AVIF_RGB_FORMAT_RGBA, AVIF_RGB_FORMAT_BGRA,  AVIF_RGB_FORMAT_ARGB,
      AVIF_RGB_FORMAT_ABGR, AVIF_RGB_FORMAT_GRAYA, AVIF_RGB_FORMAT_AGRAY,
  };
  constexpr uint32_t kWidths[] = {0u,  1u,  2u,  3u,  4u,  7u,  8u, 15u,
                                  16u, 17u, 31u, 32u, 33u, 48u, 65u};
  constexpr uint32_t kHeight = 8u;
  constexpr uint32_t kPadBytes = 11u;
  constexpr uint8_t kSentinel = 0x5Au;

  for (avifRGBFormat format : kFormats) {
    const bool uses_libyuv = FormatUsesLibYUV8(format);
    const uint32_t ch = avifRGBFormatChannelCount(format);
    const uint32_t alpha_idx = AlphaChannelIndex(format);

    for (uint32_t width : kWidths) {
      if (uses_libyuv && width == 0u) {
        continue;
      }
      const uint32_t row_bytes = width * ch + kPadBytes;
      std::vector<uint8_t> pixels(static_cast<size_t>(row_bytes) * kHeight,
                                  kSentinel);
      std::vector<uint8_t> input(pixels.size());

      for (uint32_t y = 0; y < kHeight; ++y) {
        uint8_t* row = pixels.data() + static_cast<size_t>(y) * row_bytes;
        for (uint32_t x = 0; x < width; ++x) {
          uint8_t a = 255u;
          if (y == 0u) {
            a = 255u;  // All-opaque chunk fast path
          } else if (y == 1u) {
            a = 0u;  // All-transparent chunk fast path
          } else if (y == 2u) {
            // Single non-opaque pixel at end of first chunk (x == 15)
            a = (x == 15u || x == width - 1u) ? 128u : 255u;
          } else if (y == 3u) {
            // Single non-zero pixel at start of first chunk (x == 0)
            a = (x == 0u) ? 1u : 0u;
          } else if (y == 4u) {
            // Single non-zero pixel at last lane of first chunk (x == 15)
            a = (x == 15u) ? 1u : 0u;
          } else if (y == 5u) {
            // Single non-opaque pixel at first lane of second chunk (x == 16)
            a = (x == 16u) ? 254u : 255u;
          } else if (y == 6u) {
            // Mixed boundary alphas including c > a saturation
            constexpr uint8_t kEdgeAlphas[] = {0u,   1u,   2u,  127u,
                                               128u, 254u, 255u};
            a = kEdgeAlphas[x % (sizeof(kEdgeAlphas) / sizeof(kEdgeAlphas[0]))];
          } else {
            a = static_cast<uint8_t>((x * 29u + 13u) & 255u);
          }

          for (uint32_t k = 0; k < ch; ++k) {
            if (k == alpha_idx) {
              row[x * ch + k] = a;
            } else {
              row[x * ch + k] = static_cast<uint8_t>(
                  (x * 37u + y * 53u + k * 97u + 17u) & 255u);
            }
          }
        }
      }
      input = pixels;

      avifRGBImage rgb;
      memset(&rgb, 0, sizeof(rgb));
      rgb.width = width;
      rgb.height = kHeight;
      rgb.depth = 8;
      rgb.format = format;
      rgb.pixels = pixels.data();
      rgb.rowBytes = row_bytes;

      ASSERT_EQ(unpremultiply ? avifRGBImageUnpremultiplyAlpha(&rgb)
                              : avifRGBImagePremultiplyAlpha(&rgb),
                AVIF_RESULT_OK);

      for (uint32_t y = 0; y < kHeight; ++y) {
        const uint8_t* out_row =
            pixels.data() + static_cast<size_t>(y) * row_bytes;
        const uint8_t* in_row =
            input.data() + static_cast<size_t>(y) * row_bytes;
        if (!uses_libyuv) {
          for (uint32_t x = 0; x < width; ++x) {
            const uint8_t a = in_row[x * ch + alpha_idx];
            for (uint32_t k = 0; k < ch; ++k) {
              const uint8_t expected =
                  (k == alpha_idx)
                      ? a
                      : (unpremultiply
                             ? ExactUnpremultiply8(in_row[x * ch + k], a)
                             : ExactPremultiply8(in_row[x * ch + k], a));
              ASSERT_EQ(out_row[x * ch + k], expected)
                  << "format=" << format << " unpremul=" << unpremultiply
                  << " w=" << width << " y=" << y << " x=" << x << " k=" << k;
            }
          }
        }
        for (uint32_t b = width * ch; b < row_bytes; ++b) {
          ASSERT_EQ(out_row[b], kSentinel)
              << "padding overwritten for format=" << format << " w=" << width
              << " y=" << y;
        }
      }
    }
  }
}

//------------------------------------------------------------------------------

TEST(AlphaMultiplyTest, OpaqueIsNoOp) {
  for (bool premultiplied_input : {false, true}) {
    if (!premultiplied_input) {
      // avifPrepareReformatState() will result in different YUV(A)-to-RGB
      // conversion algorithm choices (built-in or libyuv) depending on the
      // presence of an alpha channel, no matter if it is opaque or not, because
      // it considers that unpremultiplied YUVA samples should be premultiplied
      // before discarding alpha and converting to RGB. Skip the test.
      continue;
    }

    // YUVA.
    ImagePtr opaque_alpha = testutil::CreateImage(
        1024, 1024, /*depth=*/8, AVIF_PIXEL_FORMAT_YUV444, AVIF_PLANES_ALL);
    const uint32_t yuva[] = {255, 255, 255, 255};
    testutil::FillImagePlain(opaque_alpha.get(), yuva);
    opaque_alpha->alphaPremultiplied = premultiplied_input;

    // View on YUV (no alpha), to make sure the color values are identical.
    ImagePtr no_alpha(avifImageCreateEmpty());
    ASSERT_NE(no_alpha, nullptr);
    const avifCropRect rect = {0, 0, opaque_alpha->width, opaque_alpha->height};
    ASSERT_EQ(avifImageSetViewRect(no_alpha.get(), opaque_alpha.get(), &rect),
              AVIF_RESULT_OK);
    avifImageFreePlanes(no_alpha.get(), AVIF_PLANES_A);

    // Decorrelate YUV and Alpha.
    testutil::FillImageGradient(no_alpha.get());

    // Convert to RGB and discard any Alpha.
    testutil::AvifRgbImage opaque_rgb(opaque_alpha.get(), opaque_alpha->depth,
                                      AVIF_RGB_FORMAT_RGB);
    ASSERT_EQ(avifImageYUVToRGB(opaque_alpha.get(), &opaque_rgb),
              AVIF_RESULT_OK);
    testutil::AvifRgbImage no_alpha_rgb(no_alpha.get(), no_alpha->depth,
                                        AVIF_RGB_FORMAT_RGB);
    ASSERT_EQ(avifImageYUVToRGB(no_alpha.get(), &no_alpha_rgb), AVIF_RESULT_OK);

    // YUV samples with opaque alpha and with missing alpha should be converted
    // to the same RGB values.
    EXPECT_TRUE(testutil::AreByteSequencesEqual(
        opaque_rgb.pixels, opaque_rgb.height * opaque_rgb.rowBytes,
        no_alpha_rgb.pixels, no_alpha_rgb.height * no_alpha_rgb.rowBytes));

    // TODO(yguyon): Also compare avifImageYUVToRGB() with ignoreAlpha.
  }
}

TEST(AlphaMultiplyTest, GrayAImagePremultiplyAlpha) {
  avifRGBImage rgb;
  memset(&rgb, 0, sizeof(rgb));
  rgb.width = 6;
  rgb.height = 1;
  rgb.depth = 10;
  rgb.format = AVIF_RGB_FORMAT_GRAYA;  // 2 channels with alpha
  ASSERT_EQ(avifRGBImageAllocatePixels(&rgb), AVIF_RESULT_OK);
  memset(rgb.pixels, 1, (size_t)rgb.rowBytes * rgb.height);
  EXPECT_EQ(avifRGBImagePremultiplyAlpha(&rgb), AVIF_RESULT_OK);
  avifRGBImageFreePixels(&rgb);
}

TEST(AlphaMultiplyTest, AGrayImagePremultiplyAlpha) {
  avifRGBImage rgb;
  memset(&rgb, 0, sizeof(rgb));
  rgb.width = 6;
  rgb.height = 1;
  rgb.depth = 8;
  rgb.format = AVIF_RGB_FORMAT_AGRAY;  // 2 channels with alpha
  ASSERT_EQ(avifRGBImageAllocatePixels(&rgb), AVIF_RESULT_OK);
  memset(rgb.pixels, 1, (size_t)rgb.rowBytes * rgb.height);
  EXPECT_EQ(avifRGBImagePremultiplyAlpha(&rgb), AVIF_RESULT_OK);
  avifRGBImageFreePixels(&rgb);
}

TEST(AlphaMultiplyTest, Premultiply8BitExhaustive) {
  CheckBuiltIn8BitExhaustive(/*unpremultiply=*/false);
}

TEST(AlphaMultiplyTest, Unpremultiply8BitExhaustive) {
  CheckBuiltIn8BitExhaustive(/*unpremultiply=*/true);
}

TEST(AlphaMultiplyTest, PremultiplyAndUnpremultiply8BitChunkEdges) {
  Check8BitChunkEdges(/*unpremultiply=*/false);
  Check8BitChunkEdges(/*unpremultiply=*/true);
}

//------------------------------------------------------------------------------

}  // namespace
}  // namespace avif
