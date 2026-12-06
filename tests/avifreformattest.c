// Copyright 2026 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include "avif/avif.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int testThreadedYUVToRGBParity(void)
{
    const avifPixelFormat formats[] = {
        AVIF_PIXEL_FORMAT_YUV444,
        AVIF_PIXEL_FORMAT_YUV420,
        AVIF_PIXEL_FORMAT_YUV400,
    };
    const uint32_t depths[] = { 8, 10 };
    const uint32_t heights[] = { 5, 6, 7, 10, 14, 15, 19, 25 };
    const int threadCounts[] = { 2, 3, 4, 8 };

    for (size_t f = 0; f < sizeof(formats) / sizeof(formats[0]); ++f) {
        for (size_t d = 0; d < sizeof(depths) / sizeof(depths[0]); ++d) {
            for (size_t h = 0; h < sizeof(heights) / sizeof(heights[0]); ++h) {
                const uint32_t width = 6;
                const uint32_t height = heights[h];
                avifImage * image = avifImageCreate(width, height, depths[d], formats[f]);
                if (!image) {
                    fprintf(stderr, "FAIL: avifImageCreate failed\n");
                    return 1;
                }
                image->yuvRange = AVIF_RANGE_FULL;
                if (avifImageAllocatePlanes(image, AVIF_PLANES_YUV) != AVIF_RESULT_OK) {
                    fprintf(stderr, "FAIL: avifImageAllocatePlanes failed\n");
                    avifImageDestroy(image);
                    return 1;
                }

                // Fill deterministic pattern into Y (and U/V if present).
                const uint32_t maxVal = (1u << depths[d]) - 1u;
                for (uint32_t j = 0; j < height; ++j) {
                    for (uint32_t i = 0; i < width; ++i) {
                        const uint32_t val = (i * 37u + j * 53u) & maxVal;
                        if (depths[d] > 8) {
                            uint16_t * row = (uint16_t *)&image->yuvPlanes[AVIF_CHAN_Y][(size_t)j * image->yuvRowBytes[AVIF_CHAN_Y]];
                            row[i] = (uint16_t)val;
                        } else {
                            image->yuvPlanes[AVIF_CHAN_Y][(size_t)j * image->yuvRowBytes[AVIF_CHAN_Y] + i] = (uint8_t)val;
                        }
                    }
                }
                if (formats[f] != AVIF_PIXEL_FORMAT_YUV400) {
                    const uint32_t uvW = (formats[f] == AVIF_PIXEL_FORMAT_YUV420) ? ((width + 1) / 2) : width;
                    const uint32_t uvH = (formats[f] == AVIF_PIXEL_FORMAT_YUV420) ? ((height + 1) / 2) : height;
                    for (int c = AVIF_CHAN_U; c <= AVIF_CHAN_V; ++c) {
                        for (uint32_t j = 0; j < uvH; ++j) {
                            for (uint32_t i = 0; i < uvW; ++i) {
                                const uint32_t val = (i * 29u + j * 41u + (uint32_t)c * 17u) & maxVal;
                                if (depths[d] > 8) {
                                    uint16_t * row = (uint16_t *)&image->yuvPlanes[c][(size_t)j * image->yuvRowBytes[c]];
                                    row[i] = (uint16_t)val;
                                } else {
                                    image->yuvPlanes[c][(size_t)j * image->yuvRowBytes[c] + i] = (uint8_t)val;
                                }
                            }
                        }
                    }
                }

                avifRGBImage refRgb;
                avifRGBImageSetDefaults(&refRgb, image);
                refRgb.format = AVIF_RGB_FORMAT_RGBA;
                refRgb.depth = depths[d];
                refRgb.chromaUpsampling = AVIF_CHROMA_UPSAMPLING_NEAREST;
                refRgb.maxThreads = 1;
                refRgb.avoidLibYUV = AVIF_TRUE;
                if (avifRGBImageAllocatePixels(&refRgb) != AVIF_RESULT_OK) {
                    fprintf(stderr, "FAIL: avifRGBImageAllocatePixels(ref) failed\n");
                    avifImageDestroy(image);
                    return 1;
                }
                if (avifImageYUVToRGB(image, &refRgb) != AVIF_RESULT_OK) {
                    fprintf(stderr, "FAIL: single-threaded avifImageYUVToRGB failed\n");
                    avifRGBImageFreePixels(&refRgb);
                    avifImageDestroy(image);
                    return 1;
                }

                const size_t totalBytes = (size_t)refRgb.rowBytes * refRgb.height;
                for (size_t t = 0; t < sizeof(threadCounts) / sizeof(threadCounts[0]); ++t) {
                    avifRGBImage mtRgb;
                    avifRGBImageSetDefaults(&mtRgb, image);
                    mtRgb.format = AVIF_RGB_FORMAT_RGBA;
                    mtRgb.depth = depths[d];
                    mtRgb.chromaUpsampling = AVIF_CHROMA_UPSAMPLING_NEAREST;
                    mtRgb.maxThreads = threadCounts[t];
                    mtRgb.avoidLibYUV = AVIF_TRUE;
                    if (avifRGBImageAllocatePixels(&mtRgb) != AVIF_RESULT_OK) {
                        fprintf(stderr, "FAIL: avifRGBImageAllocatePixels(mt) failed\n");
                        avifRGBImageFreePixels(&refRgb);
                        avifImageDestroy(image);
                        return 1;
                    }
                    if (avifImageYUVToRGB(image, &mtRgb) != AVIF_RESULT_OK) {
                        fprintf(stderr, "FAIL: multithreaded avifImageYUVToRGB failed (threads=%d, h=%u)\n", threadCounts[t], height);
                        avifRGBImageFreePixels(&mtRgb);
                        avifRGBImageFreePixels(&refRgb);
                        avifImageDestroy(image);
                        return 1;
                    }
                    if (memcmp(refRgb.pixels, mtRgb.pixels, totalBytes) != 0) {
                        fprintf(stderr, "FAIL: multithreaded output mismatch (threads=%d, h=%u)\n", threadCounts[t], height);
                        avifRGBImageFreePixels(&mtRgb);
                        avifRGBImageFreePixels(&refRgb);
                        avifImageDestroy(image);
                        return 1;
                    }
                    avifRGBImageFreePixels(&mtRgb);
                }

                avifRGBImageFreePixels(&refRgb);
                avifImageDestroy(image);
            }
        }
    }
    return 0;
}

static int testPaddedStrideRoundTrip(void)
{
    const uint32_t width = 7;
    const uint32_t height = 5;
    const uint32_t depths[] = { 8, 12 };

    for (size_t d = 0; d < sizeof(depths) / sizeof(depths[0]); ++d) {
        avifImage * image = avifImageCreate(width, height, depths[d], AVIF_PIXEL_FORMAT_YUV420);
        if (!image) {
            fprintf(stderr, "FAIL: avifImageCreate failed\n");
            return 1;
        }
        image->yuvRange = AVIF_RANGE_FULL;

        avifRGBImage rgb;
        avifRGBImageSetDefaults(&rgb, image);
        rgb.format = AVIF_RGB_FORMAT_RGBA;
        rgb.depth = depths[d];
        rgb.avoidLibYUV = AVIF_TRUE;
        const uint32_t pixelBytes = avifRGBImagePixelSize(&rgb);
        // Use a padded rowBytes larger than width * pixelBytes.
        rgb.rowBytes = width * pixelBytes + 16;
        rgb.pixels = (uint8_t *)calloc(height, rgb.rowBytes);
        if (!rgb.pixels) {
            fprintf(stderr, "FAIL: calloc failed\n");
            avifImageDestroy(image);
            return 1;
        }
        for (uint32_t j = 0; j < height; ++j) {
            memset(&rgb.pixels[(size_t)j * rgb.rowBytes], (int)(0x20u + j * 13u), (size_t)width * pixelBytes);
        }

        if (avifImageRGBToYUV(image, &rgb) != AVIF_RESULT_OK) {
            fprintf(stderr, "FAIL: avifImageRGBToYUV with padded stride failed\n");
            free(rgb.pixels);
            avifImageDestroy(image);
            return 1;
        }
        if (avifImageYUVToRGB(image, &rgb) != AVIF_RESULT_OK) {
            fprintf(stderr, "FAIL: avifImageYUVToRGB with padded stride failed\n");
            free(rgb.pixels);
            avifImageDestroy(image);
            return 1;
        }

        free(rgb.pixels);
        avifImageDestroy(image);
    }
    return 0;
}

int main(void)
{
    if (testThreadedYUVToRGBParity() != 0) {
        return 1;
    }
    if (testPaddedStrideRoundTrip() != 0) {
        return 1;
    }
    return 0;
}
