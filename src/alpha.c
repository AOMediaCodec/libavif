// Copyright 2020 Joe Drago. All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause

#include "avif/internal.h"

#include <assert.h>
#include <string.h>

void avifFillAlpha(const avifAlphaParams * params)
{
    if (params->dstDepth > 8) {
        const uint16_t maxChannel = (uint16_t)((1 << params->dstDepth) - 1);
        uint8_t * dstRow = &params->dstPlane[params->dstOffsetBytes];
        for (uint32_t j = 0; j < params->height; ++j) {
            uint8_t * dstPixel = dstRow;
            for (uint32_t i = 0; i < params->width; ++i) {
                *((uint16_t *)dstPixel) = maxChannel;
                dstPixel += params->dstPixelBytes;
            }
            dstRow += params->dstRowBytes;
        }
    } else {
        // In this case, (1 << params->dstDepth) - 1 is always equal to 255.
        const uint8_t maxChannel = 255;
        uint8_t * dstRow = &params->dstPlane[params->dstOffsetBytes];
        for (uint32_t j = 0; j < params->height; ++j) {
            uint8_t * dstPixel = dstRow;
            for (uint32_t i = 0; i < params->width; ++i) {
                *dstPixel = maxChannel;
                dstPixel += params->dstPixelBytes;
            }
            dstRow += params->dstRowBytes;
        }
    }
}

void avifReformatAlpha(const avifAlphaParams * params)
{
    const int srcMaxChannel = (1 << params->srcDepth) - 1;
    const int dstMaxChannel = (1 << params->dstDepth) - 1;
    const float srcMaxChannelF = (float)srcMaxChannel;
    const float dstMaxChannelF = (float)dstMaxChannel;

    if (params->srcDepth == params->dstDepth) {
        // no depth rescale

        if (params->srcDepth > 8) {
            // no depth rescale, uint16_t -> uint16_t

            const uint8_t * srcRow = &params->srcPlane[params->srcOffsetBytes];
            uint8_t * dstRow = &params->dstPlane[params->dstOffsetBytes];
            for (uint32_t j = 0; j < params->height; ++j) {
                const uint8_t * srcPixel = srcRow;
                uint8_t * dstPixel = dstRow;
                for (uint32_t i = 0; i < params->width; ++i) {
                    *((uint16_t *)dstPixel) = *((const uint16_t *)srcPixel);
                    srcPixel += params->srcPixelBytes;
                    dstPixel += params->dstPixelBytes;
                }
                srcRow += params->srcRowBytes;
                dstRow += params->dstRowBytes;
            }
        } else {
            // no depth rescale, uint8_t -> uint8_t

            const uint8_t * srcRow = &params->srcPlane[params->srcOffsetBytes];
            uint8_t * dstRow = &params->dstPlane[params->dstOffsetBytes];
            for (uint32_t j = 0; j < params->height; ++j) {
                const uint8_t * srcPixel = srcRow;
                uint8_t * dstPixel = dstRow;
                for (uint32_t i = 0; i < params->width; ++i) {
                    *dstPixel = *srcPixel;
                    srcPixel += params->srcPixelBytes;
                    dstPixel += params->dstPixelBytes;
                }
                srcRow += params->srcRowBytes;
                dstRow += params->dstRowBytes;
            }
        }
    } else {
        // depth rescale

        if (params->srcDepth > 8) {
            if (params->dstDepth > 8) {
                // depth rescale, uint16_t -> uint16_t

                const uint8_t * srcRow = &params->srcPlane[params->srcOffsetBytes];
                uint8_t * dstRow = &params->dstPlane[params->dstOffsetBytes];
                for (uint32_t j = 0; j < params->height; ++j) {
                    const uint8_t * srcPixel = srcRow;
                    uint8_t * dstPixel = dstRow;
                    for (uint32_t i = 0; i < params->width; ++i) {
                        int srcAlpha = *((const uint16_t *)srcPixel);
                        float alphaF = (float)srcAlpha / srcMaxChannelF;
                        int dstAlpha = (int)(0.5f + (alphaF * dstMaxChannelF));
                        dstAlpha = AVIF_CLAMP(dstAlpha, 0, dstMaxChannel);
                        *((uint16_t *)dstPixel) = (uint16_t)dstAlpha;
                        srcPixel += params->srcPixelBytes;
                        dstPixel += params->dstPixelBytes;
                    }
                    srcRow += params->srcRowBytes;
                    dstRow += params->dstRowBytes;
                }
            } else {
                // depth rescale, uint16_t -> uint8_t

                const uint8_t * srcRow = &params->srcPlane[params->srcOffsetBytes];
                uint8_t * dstRow = &params->dstPlane[params->dstOffsetBytes];
                for (uint32_t j = 0; j < params->height; ++j) {
                    const uint8_t * srcPixel = srcRow;
                    uint8_t * dstPixel = dstRow;
                    for (uint32_t i = 0; i < params->width; ++i) {
                        int srcAlpha = *((const uint16_t *)srcPixel);
                        float alphaF = (float)srcAlpha / srcMaxChannelF;
                        int dstAlpha = (int)(0.5f + (alphaF * dstMaxChannelF));
                        dstAlpha = AVIF_CLAMP(dstAlpha, 0, dstMaxChannel);
                        *dstPixel = (uint8_t)dstAlpha;
                        srcPixel += params->srcPixelBytes;
                        dstPixel += params->dstPixelBytes;
                    }
                    srcRow += params->srcRowBytes;
                    dstRow += params->dstRowBytes;
                }
            }
        } else {
            // If (srcDepth == 8), dstDepth must be >8 otherwise we'd be in the (params->srcDepth == params->dstDepth) block above.
            assert(params->dstDepth > 8);

            // depth rescale, uint8_t -> uint16_t
            const uint8_t * srcRow = &params->srcPlane[params->srcOffsetBytes];
            uint8_t * dstRow = &params->dstPlane[params->dstOffsetBytes];
            for (uint32_t j = 0; j < params->height; ++j) {
                const uint8_t * srcPixel = srcRow;
                uint8_t * dstPixel = dstRow;
                for (uint32_t i = 0; i < params->width; ++i) {
                    int srcAlpha = *srcPixel;
                    float alphaF = (float)srcAlpha / srcMaxChannelF;
                    int dstAlpha = (int)(0.5f + (alphaF * dstMaxChannelF));
                    dstAlpha = AVIF_CLAMP(dstAlpha, 0, dstMaxChannel);
                    *((uint16_t *)dstPixel) = (uint16_t)dstAlpha;
                    srcPixel += params->srcPixelBytes;
                    dstPixel += params->dstPixelBytes;
                }
                srcRow += params->srcRowBytes;
                dstRow += params->dstRowBytes;
            }
        }
    }
}

// Exact 8-bit premultiplication: floor((2 * c * a + 255) / 510), matching
// avifRoundf((float)c * (float)a / 255.0f) for all 65,536 (c, a) in [0..255]^2,
// including a == 0 (0) and a == 255 (c).
// Derivation: 1/255 = (1/256) * (1 + 1/256 + 1/256^2 + ...); truncating at two
// terms gives t = c * a + 128, out = (t + (t >> 8)) >> 8.
// Bounds: max(t) = 255 * 255 + 128 = 65153 <= UINT16_MAX;
// max(t + (t >> 8)) = 65153 + 254 = 65407 <= UINT16_MAX.
static inline uint8_t avifPremultiply8(uint8_t c, uint8_t a)
{
    uint16_t t = (uint16_t)((uint16_t)c * (uint16_t)a + 128u);
    return (uint8_t)((uint16_t)(t + (t >> 8)) >> 8);
}

static inline void avifPremultiplyAlpha8FourChannel(avifRGBImage * rgb, uint32_t alphaOffset)
{
    uint8_t * row = rgb->pixels;
    for (uint32_t j = 0; j < rgb->height; ++j) {
        uint8_t * pixel = row;
        uint32_t i = 0;
        for (; rgb->width - i >= 16u; i += 16u) {
            uint8_t aAnd = 255u;
            uint8_t aOr = 0u;
            for (uint32_t k = 0; k < 16u; ++k) {
                uint8_t a = pixel[k * 4u + alphaOffset];
                aAnd &= a;
                aOr |= a;
            }
            if (aAnd == 255u) {
                pixel += 64u;
                continue;
            }
            if (aOr == 0u) {
                memset(pixel, 0, 64u);
                pixel += 64u;
                continue;
            }
            uint16_t mult[64];
            for (uint32_t px = 0; px < 16u; ++px) {
                uint16_t a = pixel[px * 4u + alphaOffset];
                mult[px * 4u + 0u] = a;
                mult[px * 4u + 1u] = a;
                mult[px * 4u + 2u] = a;
                mult[px * 4u + 3u] = a;
                mult[px * 4u + alphaOffset] = 255u;
            }
            for (uint32_t k = 0; k < 64u; ++k) {
                uint16_t t = (uint16_t)((uint16_t)pixel[k] * mult[k] + 128u);
                pixel[k] = (uint8_t)((uint16_t)(t + (t >> 8)) >> 8);
            }
            pixel += 64u;
        }
        for (; i < rgb->width; ++i) {
            uint8_t a = pixel[alphaOffset];
            pixel[0] = avifPremultiply8(pixel[0], a);
            pixel[1] = avifPremultiply8(pixel[1], a);
            pixel[2] = avifPremultiply8(pixel[2], a);
            pixel[3] = avifPremultiply8(pixel[3], a);
            pixel[alphaOffset] = a;
            pixel += 4u;
        }
        row += rgb->rowBytes;
    }
}

static inline void avifPremultiplyAlpha8TwoChannel(avifRGBImage * rgb, uint32_t alphaOffset)
{
    const uint32_t colorOffset = 1u - alphaOffset;
    uint8_t * row = rgb->pixels;
    for (uint32_t j = 0; j < rgb->height; ++j) {
        uint8_t * pixel = row;
        uint32_t i = 0;
        for (; rgb->width - i >= 16u; i += 16u) {
            uint8_t aAnd = 255u;
            uint8_t aOr = 0u;
            for (uint32_t k = 0; k < 16u; ++k) {
                uint8_t a = pixel[k * 2u + alphaOffset];
                aAnd &= a;
                aOr |= a;
            }
            if (aAnd == 255u) {
                pixel += 32u;
                continue;
            }
            if (aOr == 0u) {
                memset(pixel, 0, 32u);
                pixel += 32u;
                continue;
            }
            uint16_t mult[32];
            for (uint32_t px = 0; px < 16u; ++px) {
                mult[px * 2u + colorOffset] = pixel[px * 2u + alphaOffset];
                mult[px * 2u + alphaOffset] = 255u;
            }
            for (uint32_t k = 0; k < 32u; ++k) {
                uint16_t t = (uint16_t)((uint16_t)pixel[k] * mult[k] + 128u);
                pixel[k] = (uint8_t)((uint16_t)(t + (t >> 8)) >> 8);
            }
            pixel += 32u;
        }
        for (; i < rgb->width; ++i) {
            pixel[colorOffset] = avifPremultiply8(pixel[colorOffset], pixel[alphaOffset]);
            pixel += 2u;
        }
        row += rgb->rowBytes;
    }
}

// Ceiling reciprocal table for exact 8-bit unpremultiplication:
//   kUnpremultiplyScale8[0] = 0
//   kUnpremultiplyScale8[a] = ceil(255 * 2^17 / a) = ((255u << 17) + a - 1u) / a   for 1 <= a <= 255
//
// Derivation: for every (c, a) in [0..255]^2, let ce = min(c, a).
// - When a == 0, ce == 0 and scale == 0, so (0 + 65536) >> 17 == 0.
// - When c >= a >= 1, ce == a and 255 * 2^17 <= a * scale <= 255 * 2^17 + (a - 1),
//   so (a * scale + 65536) >> 17 == 255 (exact saturation, no post-shift clamp needed).
// - When c < a <= 255, the ceiling reciprocal error satisfies
//   2 * c * (a - 1) <= 2 * 254 * 254 = 129,032 < 131,072 = 2^17, so
//   (ce * scale + 65536) >> 17 == floor((2 * c * 255 + a) / (2 * a)),
//   matching avifRoundf((float)c * 255.0f / (float)a) for all 65,536 (c, a) pairs.
// Bounds: max(ce * scale + 65536) = 33,489,142 << UINT32_MAX; output <= 255.
static const uint32_t kUnpremultiplyScale8[256] = {
    0u,       33423360u, 16711680u, 11141120u, 8355840u, 6684672u, 5570560u, 4774766u, 4177920u, 3713707u, 3342336u, 3038488u,
    2785280u, 2571028u,  2387383u,  2228224u,  2088960u, 1966080u, 1856854u, 1759125u, 1671168u, 1591589u, 1519244u, 1453190u,
    1392640u, 1336935u,  1285514u,  1237903u,  1193692u, 1152530u, 1114112u, 1078173u, 1044480u, 1012830u, 983040u,  954954u,
    928427u,  903335u,   879563u,   857010u,   835584u,  815204u,  795795u,  777288u,  759622u,  742742u,  726595u,  711136u,
    696320u,  682110u,   668468u,   655360u,   642757u,  630630u,  618952u,  607698u,  596846u,  586375u,  576265u,  566498u,
    557056u,  547924u,   539087u,   530530u,   522240u,  514206u,  506415u,  498857u,  491520u,  484397u,  477477u,  470752u,
    464214u,  457855u,   451668u,   445645u,   439782u,  434070u,  428505u,  423081u,  417792u,  412635u,  407602u,  402692u,
    397898u,  393216u,   388644u,   384177u,   379811u,  375544u,  371371u,  367290u,  363298u,  359391u,  355568u,  351825u,
    348160u,  344571u,   341055u,   337610u,   334234u,  330925u,  327680u,  324499u,  321379u,  318318u,  315315u,  312368u,
    309476u,  306637u,   303849u,   301112u,   298423u,  295782u,  293188u,  290638u,  288133u,  285670u,  283249u,  280869u,
    278528u,  276227u,   273962u,   271735u,   269544u,  267387u,  265265u,  263177u,  261120u,  259096u,  257103u,  255141u,
    253208u,  251304u,   249429u,   247581u,   245760u,  243967u,  242199u,  240456u,  238739u,  237046u,  235376u,  233730u,
    232107u,  230506u,   228928u,   227370u,   225834u,  224318u,  222823u,  221347u,  219891u,  218454u,  217035u,  215635u,
    214253u,  212888u,   211541u,   210210u,   208896u,  207599u,  206318u,  205052u,  203801u,  202566u,  201346u,  200140u,
    198949u,  197772u,   196608u,   195459u,   194322u,  193199u,  192089u,  190991u,  189906u,  188833u,  187772u,  186723u,
    185686u,  184660u,   183645u,   182642u,   181649u,  180667u,  179696u,  178735u,  177784u,  176844u,  175913u,  174992u,
    174080u,  173179u,   172286u,   171402u,   170528u,  169662u,  168805u,  167957u,  167117u,  166286u,  165463u,  164648u,
    163840u,  163041u,   162250u,   161466u,   160690u,  159921u,  159159u,  158405u,  157658u,  156918u,  156184u,  155458u,
    154738u,  154025u,   153319u,   152619u,   151925u,  151237u,  150556u,  149881u,  149212u,  148549u,  147891u,  147240u,
    146594u,  145954u,   145319u,   144690u,   144067u,  143448u,  142835u,  142228u,  141625u,  141027u,  140435u,  139847u,
    139264u,  138687u,   138114u,   137545u,   136981u,  136422u,  135868u,  135318u,  134772u,  134231u,  133694u,  133161u,
    132633u,  132109u,   131589u,   131072u,
};

static inline uint8_t avifUnpremultiply8(uint8_t c, uint8_t a, uint32_t scale)
{
    uint8_t ce = (c < a) ? c : a;
    return (uint8_t)(((uint32_t)ce * scale + 65536u) >> 17);
}

static inline void avifUnpremultiplyAlpha8FourChannel(avifRGBImage * rgb, uint32_t alphaOffset)
{
    const uint32_t c0 = (alphaOffset == 0u) ? 1u : 0u;
    const uint32_t c1 = (alphaOffset == 0u) ? 2u : 1u;
    const uint32_t c2 = (alphaOffset == 0u) ? 3u : 2u;
    uint8_t * row = rgb->pixels;
    for (uint32_t j = 0; j < rgb->height; ++j) {
        uint8_t * pixel = row;
        uint32_t i = 0;
        for (; rgb->width - i >= 16u; i += 16u) {
            uint8_t aAnd = 255u;
            uint8_t aOr = 0u;
            for (uint32_t k = 0; k < 16u; ++k) {
                uint8_t a = pixel[k * 4u + alphaOffset];
                aAnd &= a;
                aOr |= a;
            }
            if (aAnd == 255u) {
                pixel += 64u;
                continue;
            }
            if (aOr == 0u) {
                memset(pixel, 0, 64u);
                pixel += 64u;
                continue;
            }
            for (uint32_t k = 0; k < 16u; ++k) {
                uint8_t * q = pixel + k * 4u;
                uint8_t a = q[alphaOffset];
                uint8_t p0 = q[c0];
                uint8_t p1 = q[c1];
                uint8_t p2 = q[c2];
                uint32_t scale = kUnpremultiplyScale8[a];
                q[c0] = avifUnpremultiply8(p0, a, scale);
                q[c1] = avifUnpremultiply8(p1, a, scale);
                q[c2] = avifUnpremultiply8(p2, a, scale);
            }
            pixel += 64u;
        }
        for (; i < rgb->width; ++i) {
            uint8_t a = pixel[alphaOffset];
            uint32_t scale = kUnpremultiplyScale8[a];
            pixel[c0] = avifUnpremultiply8(pixel[c0], a, scale);
            pixel[c1] = avifUnpremultiply8(pixel[c1], a, scale);
            pixel[c2] = avifUnpremultiply8(pixel[c2], a, scale);
            pixel += 4u;
        }
        row += rgb->rowBytes;
    }
}

static inline void avifUnpremultiplyAlpha8TwoChannel(avifRGBImage * rgb, uint32_t alphaOffset)
{
    const uint32_t colorOffset = 1u - alphaOffset;
    uint8_t * row = rgb->pixels;
    for (uint32_t j = 0; j < rgb->height; ++j) {
        uint8_t * pixel = row;
        uint32_t i = 0;
        for (; rgb->width - i >= 16u; i += 16u) {
            uint8_t aAnd = 255u;
            uint8_t aOr = 0u;
            for (uint32_t k = 0; k < 16u; ++k) {
                uint8_t a = pixel[k * 2u + alphaOffset];
                aAnd &= a;
                aOr |= a;
            }
            if (aAnd == 255u) {
                pixel += 32u;
                continue;
            }
            if (aOr == 0u) {
                memset(pixel, 0, 32u);
                pixel += 32u;
                continue;
            }
            for (uint32_t k = 0; k < 16u; ++k) {
                uint8_t * q = pixel + k * 2u;
                uint8_t a = q[alphaOffset];
                q[colorOffset] = avifUnpremultiply8(q[colorOffset], a, kUnpremultiplyScale8[a]);
            }
            pixel += 32u;
        }
        for (; i < rgb->width; ++i) {
            uint8_t a = pixel[alphaOffset];
            pixel[colorOffset] = avifUnpremultiply8(pixel[colorOffset], a, kUnpremultiplyScale8[a]);
            pixel += 2u;
        }
        row += rgb->rowBytes;
    }
}

avifResult avifRGBImagePremultiplyAlpha(avifRGBImage * rgb)
{
    // no data
    if (!rgb->pixels || !rgb->rowBytes) {
        return AVIF_RESULT_REFORMAT_FAILED;
    }

    // no alpha.
    if (!avifRGBFormatHasAlpha(rgb->format)) {
        return AVIF_RESULT_INVALID_ARGUMENT;
    }

    avifResult libyuvResult = avifRGBImagePremultiplyAlphaLibYUV(rgb);
    if (libyuvResult != AVIF_RESULT_NOT_IMPLEMENTED) {
        return libyuvResult;
    }

    assert(rgb->depth >= 8 && rgb->depth <= 16);

    if (rgb->depth > 8) {
        uint32_t max = (1 << rgb->depth) - 1;
        float maxF = (float)max;
        if (rgb->format == AVIF_RGB_FORMAT_RGBA || rgb->format == AVIF_RGB_FORMAT_BGRA) {
            uint8_t * row = rgb->pixels;
            for (uint32_t j = 0; j < rgb->height; ++j) {
                uint16_t * pixel = (uint16_t *)row;
                for (uint32_t i = 0; i < rgb->width; ++i) {
                    uint16_t a = pixel[3];
                    if (a >= max) {
                        // opaque is no-op
                    } else if (a == 0) {
                        // result must be zero
                        pixel[0] = 0;
                        pixel[1] = 0;
                        pixel[2] = 0;
                    } else {
                        // a < maxF is always true now, so we don't need clamp here
                        pixel[0] = (uint16_t)avifRoundf((float)pixel[0] * (float)a / maxF);
                        pixel[1] = (uint16_t)avifRoundf((float)pixel[1] * (float)a / maxF);
                        pixel[2] = (uint16_t)avifRoundf((float)pixel[2] * (float)a / maxF);
                    }
                    pixel += 4;
                }
                row += rgb->rowBytes;
            }
        } else if (rgb->format == AVIF_RGB_FORMAT_ARGB || rgb->format == AVIF_RGB_FORMAT_ABGR) {
            uint8_t * row = rgb->pixels;
            for (uint32_t j = 0; j < rgb->height; ++j) {
                uint16_t * pixel = (uint16_t *)row;
                for (uint32_t i = 0; i < rgb->width; ++i) {
                    uint16_t a = pixel[0];
                    if (a >= max) {
                    } else if (a == 0) {
                        pixel[1] = 0;
                        pixel[2] = 0;
                        pixel[3] = 0;
                    } else {
                        pixel[1] = (uint16_t)avifRoundf((float)pixel[1] * (float)a / maxF);
                        pixel[2] = (uint16_t)avifRoundf((float)pixel[2] * (float)a / maxF);
                        pixel[3] = (uint16_t)avifRoundf((float)pixel[3] * (float)a / maxF);
                    }
                    pixel += 4;
                }
                row += rgb->rowBytes;
            }
        } else if (rgb->format == AVIF_RGB_FORMAT_GRAYA) {
            uint8_t * row = rgb->pixels;
            for (uint32_t j = 0; j < rgb->height; ++j) {
                uint16_t * pixel = (uint16_t *)row;
                for (uint32_t i = 0; i < rgb->width; ++i) {
                    uint16_t a = pixel[1];
                    if (a >= max) {
                        // opaque is no-op
                    } else if (a == 0) {
                        // result must be zero
                        pixel[0] = 0;
                    } else {
                        // a < maxF is always true now, so we don't need clamp here
                        pixel[0] = (uint16_t)avifRoundf((float)pixel[0] * (float)a / maxF);
                    }
                    pixel += 2;
                }
                row += rgb->rowBytes;
            }
        } else if (rgb->format == AVIF_RGB_FORMAT_AGRAY) {
            uint8_t * row = rgb->pixels;
            for (uint32_t j = 0; j < rgb->height; ++j) {
                uint16_t * pixel = (uint16_t *)row;
                for (uint32_t i = 0; i < rgb->width; ++i) {
                    uint16_t a = pixel[0];
                    if (a >= max) {
                    } else if (a == 0) {
                        pixel[1] = 0;
                    } else {
                        pixel[1] = (uint16_t)avifRoundf((float)pixel[1] * (float)a / maxF);
                    }
                    pixel += 2;
                }
                row += rgb->rowBytes;
            }
        } else {
            return AVIF_RESULT_NOT_IMPLEMENTED;
        }
    } else {
        if (rgb->format == AVIF_RGB_FORMAT_RGBA || rgb->format == AVIF_RGB_FORMAT_BGRA) {
            avifPremultiplyAlpha8FourChannel(rgb, /*alphaOffset=*/3u);
        } else if (rgb->format == AVIF_RGB_FORMAT_ARGB || rgb->format == AVIF_RGB_FORMAT_ABGR) {
            avifPremultiplyAlpha8FourChannel(rgb, /*alphaOffset=*/0u);
        } else if (rgb->format == AVIF_RGB_FORMAT_GRAYA) {
            avifPremultiplyAlpha8TwoChannel(rgb, /*alphaOffset=*/1u);
        } else if (rgb->format == AVIF_RGB_FORMAT_AGRAY) {
            avifPremultiplyAlpha8TwoChannel(rgb, /*alphaOffset=*/0u);
        } else {
            return AVIF_RESULT_NOT_IMPLEMENTED;
        }
    }

    return AVIF_RESULT_OK;
}

avifResult avifRGBImageUnpremultiplyAlpha(avifRGBImage * rgb)
{
    // no data
    if (!rgb->pixels || !rgb->rowBytes) {
        return AVIF_RESULT_REFORMAT_FAILED;
    }

    // no alpha.
    if (!avifRGBFormatHasAlpha(rgb->format)) {
        return AVIF_RESULT_REFORMAT_FAILED;
    }

    avifResult libyuvResult = avifRGBImageUnpremultiplyAlphaLibYUV(rgb);
    if (libyuvResult != AVIF_RESULT_NOT_IMPLEMENTED) {
        return libyuvResult;
    }

    assert(rgb->depth >= 8 && rgb->depth <= 16);

    if (rgb->depth > 8) {
        uint32_t max = (1 << rgb->depth) - 1;
        float maxF = (float)max;
        if (rgb->format == AVIF_RGB_FORMAT_RGBA || rgb->format == AVIF_RGB_FORMAT_BGRA) {
            uint8_t * row = rgb->pixels;
            for (uint32_t j = 0; j < rgb->height; ++j) {
                uint16_t * pixel = (uint16_t *)row;
                for (uint32_t i = 0; i < rgb->width; ++i) {
                    uint16_t a = pixel[3];
                    if (a >= max) {
                        // opaque is no-op
                    } else if (a == 0) {
                        // prevent division by zero
                        pixel[0] = 0;
                        pixel[1] = 0;
                        pixel[2] = 0;
                    } else {
                        float c1 = avifRoundf((float)pixel[0] * maxF / (float)a);
                        float c2 = avifRoundf((float)pixel[1] * maxF / (float)a);
                        float c3 = avifRoundf((float)pixel[2] * maxF / (float)a);
                        pixel[0] = (uint16_t)AVIF_MIN(c1, maxF);
                        pixel[1] = (uint16_t)AVIF_MIN(c2, maxF);
                        pixel[2] = (uint16_t)AVIF_MIN(c3, maxF);
                    }
                    pixel += 4;
                }
                row += rgb->rowBytes;
            }
        } else if (rgb->format == AVIF_RGB_FORMAT_ARGB || rgb->format == AVIF_RGB_FORMAT_ABGR) {
            uint8_t * row = rgb->pixels;
            for (uint32_t j = 0; j < rgb->height; ++j) {
                uint16_t * pixel = (uint16_t *)row;
                for (uint32_t i = 0; i < rgb->width; ++i) {
                    uint16_t a = pixel[0];
                    if (a >= max) {
                    } else if (a == 0) {
                        pixel[1] = 0;
                        pixel[2] = 0;
                        pixel[3] = 0;
                    } else {
                        float c1 = avifRoundf((float)pixel[1] * maxF / (float)a);
                        float c2 = avifRoundf((float)pixel[2] * maxF / (float)a);
                        float c3 = avifRoundf((float)pixel[3] * maxF / (float)a);
                        pixel[1] = (uint16_t)AVIF_MIN(c1, maxF);
                        pixel[2] = (uint16_t)AVIF_MIN(c2, maxF);
                        pixel[3] = (uint16_t)AVIF_MIN(c3, maxF);
                    }
                    pixel += 4;
                }
                row += rgb->rowBytes;
            }
        } else if (rgb->format == AVIF_RGB_FORMAT_GRAYA) {
            uint8_t * row = rgb->pixels;
            for (uint32_t j = 0; j < rgb->height; ++j) {
                uint16_t * pixel = (uint16_t *)row;
                for (uint32_t i = 0; i < rgb->width; ++i) {
                    uint16_t a = pixel[1];
                    if (a >= max) {
                        // opaque is no-op
                    } else if (a == 0) {
                        // prevent division by zero
                        pixel[0] = 0;
                    } else {
                        float c1 = avifRoundf((float)pixel[0] * maxF / (float)a);
                        pixel[0] = (uint16_t)AVIF_MIN(c1, maxF);
                    }
                    pixel += 2;
                }
                row += rgb->rowBytes;
            }
        } else if (rgb->format == AVIF_RGB_FORMAT_AGRAY) {
            uint8_t * row = rgb->pixels;
            for (uint32_t j = 0; j < rgb->height; ++j) {
                uint16_t * pixel = (uint16_t *)row;
                for (uint32_t i = 0; i < rgb->width; ++i) {
                    uint16_t a = pixel[0];
                    if (a >= max) {
                    } else if (a == 0) {
                        pixel[1] = 0;
                    } else {
                        float c1 = avifRoundf((float)pixel[1] * maxF / (float)a);
                        pixel[1] = (uint16_t)AVIF_MIN(c1, maxF);
                    }
                    pixel += 2;
                }
                row += rgb->rowBytes;
            }
        } else {
            return AVIF_RESULT_NOT_IMPLEMENTED;
        }
    } else {
        if (rgb->format == AVIF_RGB_FORMAT_RGBA || rgb->format == AVIF_RGB_FORMAT_BGRA) {
            avifUnpremultiplyAlpha8FourChannel(rgb, /*alphaOffset=*/3u);
        } else if (rgb->format == AVIF_RGB_FORMAT_ARGB || rgb->format == AVIF_RGB_FORMAT_ABGR) {
            avifUnpremultiplyAlpha8FourChannel(rgb, /*alphaOffset=*/0u);
        } else if (rgb->format == AVIF_RGB_FORMAT_GRAYA) {
            avifUnpremultiplyAlpha8TwoChannel(rgb, /*alphaOffset=*/1u);
        } else if (rgb->format == AVIF_RGB_FORMAT_AGRAY) {
            avifUnpremultiplyAlpha8TwoChannel(rgb, /*alphaOffset=*/0u);
        } else {
            return AVIF_RESULT_NOT_IMPLEMENTED;
        }
    }

    return AVIF_RESULT_OK;
}
