// Copyright 2023 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include "avif/internal.h"

#include <float.h>
#include <math.h>
#include <string.h>

static const double epsilon = 1e-12;

typedef struct avifMat3
{
    double m[3][3];
} avifMat3;

static avifBool avifMatIsFinite(const avifMat3 * M)
{
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            if (!isfinite(M->m[i][j])) {
                return AVIF_FALSE;
            }
        }
    }
    return AVIF_TRUE;
}

static avifBool avifXyToXYZ(const float xy[2], double XYZ[3])
{
    const double x = (double)xy[0];
    const double y = (double)xy[1];
    if (!isfinite(x) || !isfinite(y) || !(fabs(y) >= epsilon)) {
        return AVIF_FALSE;
    }

    const double factor = 1.0 / y;
    XYZ[0] = x * factor;
    XYZ[1] = 1.0;
    XYZ[2] = (1.0 - x - y) * factor;

    return isfinite(XYZ[0]) && isfinite(XYZ[2]);
}

// Computes I = M^-1. Returns false if M is singular or non-finite. Safe when I aliases M.
static avifBool avifMatInv(const avifMat3 * M, avifMat3 * I)
{
    const double det = M->m[0][0] * (M->m[1][1] * M->m[2][2] - M->m[2][1] * M->m[1][2]) -
                       M->m[0][1] * (M->m[1][0] * M->m[2][2] - M->m[1][2] * M->m[2][0]) +
                       M->m[0][2] * (M->m[1][0] * M->m[2][1] - M->m[1][1] * M->m[2][0]);
    if (!isfinite(det) || !(fabs(det) >= epsilon)) {
        return AVIF_FALSE;
    }
    const double invDet = 1.0 / det;

    avifMat3 out;
    out.m[0][0] = (M->m[1][1] * M->m[2][2] - M->m[2][1] * M->m[1][2]) * invDet;
    out.m[0][1] = (M->m[0][2] * M->m[2][1] - M->m[0][1] * M->m[2][2]) * invDet;
    out.m[0][2] = (M->m[0][1] * M->m[1][2] - M->m[0][2] * M->m[1][1]) * invDet;
    out.m[1][0] = (M->m[1][2] * M->m[2][0] - M->m[1][0] * M->m[2][2]) * invDet;
    out.m[1][1] = (M->m[0][0] * M->m[2][2] - M->m[0][2] * M->m[2][0]) * invDet;
    out.m[1][2] = (M->m[1][0] * M->m[0][2] - M->m[0][0] * M->m[1][2]) * invDet;
    out.m[2][0] = (M->m[1][0] * M->m[2][1] - M->m[2][0] * M->m[1][1]) * invDet;
    out.m[2][1] = (M->m[2][0] * M->m[0][1] - M->m[0][0] * M->m[2][1]) * invDet;
    out.m[2][2] = (M->m[0][0] * M->m[1][1] - M->m[1][0] * M->m[0][1]) * invDet;

    AVIF_CHECK(avifMatIsFinite(&out));
    *I = out;
    return AVIF_TRUE;
}

// Computes C = A*B. Safe when C aliases A or B.
static void avifMatMul(const avifMat3 * A, const avifMat3 * B, avifMat3 * C)
{
    avifMat3 out;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            out.m[i][j] = A->m[i][0] * B->m[0][j] + A->m[i][1] * B->m[1][j] + A->m[i][2] * B->m[2][j];
        }
    }
    *C = out;
}

// Set M to have values of d on the leading diagonal, and zero elsewhere.
static void avifMatDiag(const double d[3], avifMat3 * M)
{
    memset(M, 0, sizeof(*M));
    M->m[0][0] = d[0];
    M->m[1][1] = d[1];
    M->m[2][2] = d[2];
}

// Computes y = M.x. Safe when y aliases x.
static void avifVecMul(const avifMat3 * M, const double x[3], double y[3])
{
    const double y0 = M->m[0][0] * x[0] + M->m[0][1] * x[1] + M->m[0][2] * x[2];
    const double y1 = M->m[1][0] * x[0] + M->m[1][1] * x[1] + M->m[1][2] * x[2];
    const double y2 = M->m[2][0] * x[0] + M->m[2][1] * x[1] + M->m[2][2] * x[2];
    y[0] = y0;
    y[1] = y1;
    y[2] = y2;
}

// Bradford chromatic adaptation matrix
// from https://www.researchgate.net/publication/253799640_A_uniform_colour_space_based_upon_CIECAM97s
static const avifMat3 avifBradford = { {
    { 0.8951, 0.2664, -0.1614 },
    { -0.7502, 1.7135, 0.0367 },
    { 0.0389, -0.0685, 1.0296 },
} };

// LMS values for D50 whitepoint
static const double avifLmsD50[3] = { 0.996284, 1.02043, 0.818644 };

avifBool avifColorPrimariesComputeRGBToXYZD50Matrix(avifColorPrimaries colorPrimaries, double coeffs[3][3])
{
    if (coeffs == NULL) {
        return AVIF_FALSE;
    }

    float primaries[8];
    avifColorPrimariesGetValues(colorPrimaries, primaries);

    double whitePointXYZ[3];
    AVIF_CHECK(avifXyToXYZ(&primaries[6], whitePointXYZ));

    const avifMat3 rgbPrimaries = { {
        { primaries[0], primaries[2], primaries[4] },
        { primaries[1], primaries[3], primaries[5] },
        { 1.0 - primaries[0] - primaries[1], 1.0 - primaries[2] - primaries[3], 1.0 - primaries[4] - primaries[5] },
    } };

    avifMat3 rgbPrimariesInv;
    AVIF_CHECK(avifMatInv(&rgbPrimaries, &rgbPrimariesInv));

    double rgbCoefficients[3];
    avifVecMul(&rgbPrimariesInv, whitePointXYZ, rgbCoefficients);

    avifMat3 rgbCoefficientsMat;
    avifMatDiag(rgbCoefficients, &rgbCoefficientsMat);

    avifMat3 rgbXYZ;
    avifMatMul(&rgbPrimaries, &rgbCoefficientsMat, &rgbXYZ);

    // ICC stores primaries XYZ under PCS.
    // Adapt using linear bradford transform
    // from https://onlinelibrary.wiley.com/doi/pdf/10.1002/9781119021780.app3
    double lms[3];
    avifVecMul(&avifBradford, whitePointXYZ, lms);
    for (int i = 0; i < 3; ++i) {
        if (!isfinite(lms[i]) || !(fabs(lms[i]) >= epsilon)) {
            return AVIF_FALSE;
        }
        lms[i] = avifLmsD50[i] / lms[i];
    }

    avifMat3 adaptation;
    avifMatDiag(lms, &adaptation);

    avifMat3 tmp;
    avifMatMul(&adaptation, &avifBradford, &tmp);

    avifMat3 bradfordInv;
    if (!avifMatInv(&avifBradford, &bradfordInv)) {
        return AVIF_FALSE;
    }
    avifMatMul(&bradfordInv, &tmp, &adaptation);

    avifMat3 result;
    avifMatMul(&adaptation, &rgbXYZ, &result);
    AVIF_CHECK(avifMatIsFinite(&result));

    memcpy(coeffs, result.m, sizeof(result.m));
    return AVIF_TRUE;
}

avifBool avifColorPrimariesComputeXYZD50ToRGBMatrix(avifColorPrimaries colorPrimaries, double coeffs[3][3])
{
    if (coeffs == NULL) {
        return AVIF_FALSE;
    }
    avifMat3 rgbToXyz;
    AVIF_CHECK(avifColorPrimariesComputeRGBToXYZD50Matrix(colorPrimaries, rgbToXyz.m));
    avifMat3 inv;
    AVIF_CHECK(avifMatInv(&rgbToXyz, &inv));
    memcpy(coeffs, inv.m, sizeof(inv.m));
    return AVIF_TRUE;
}

avifBool avifColorPrimariesComputeRGBToRGBMatrix(avifColorPrimaries srcColorPrimaries,
                                                 avifColorPrimaries dstColorPrimaries,
                                                 double coeffs[3][3])
{
    if (coeffs == NULL) {
        return AVIF_FALSE;
    }
    // Note: no special casing for srcColorPrimaries == dstColorPrimaries to allow
    // testing that the computation actually produces the identity matrix.
    avifMat3 srcRGBToXYZ;
    AVIF_CHECK(avifColorPrimariesComputeRGBToXYZD50Matrix(srcColorPrimaries, srcRGBToXYZ.m));
    avifMat3 xyzToDstRGB;
    AVIF_CHECK(avifColorPrimariesComputeXYZD50ToRGBMatrix(dstColorPrimaries, xyzToDstRGB.m));
    // coeffs = xyzToDstRGB * srcRGBToXYZ
    // i.e. srcRGB -> XYZ -> dstRGB
    avifMat3 result;
    avifMatMul(&xyzToDstRGB, &srcRGBToXYZ, &result);
    AVIF_CHECK(avifMatIsFinite(&result));
    memcpy(coeffs, result.m, sizeof(result.m));
    return AVIF_TRUE;
}

// Clamps finite out-of-range doubles to [-FLT_MAX, FLT_MAX] before narrowing to float
// (C11 6.3.1.5) while preserving NaN/Inf so callers can detect degenerate inputs.
static float avifDoubleToFloatSafe(double v)
{
    if (isfinite(v)) {
        if (v > (double)FLT_MAX) {
            return FLT_MAX;
        }
        if (v < -(double)FLT_MAX) {
            return -FLT_MAX;
        }
    }
    return (float)v;
}

// Converts a linear RGBA pixel to a different color space. This function actually works for gamma encoded
// RGB as well but linear gives better results. Also, for gamma encoded values, it would be
// better to clamp the output to [0, 1]. Linear values don't need clamping because values
// > 1.0 are valid for HDR transfer curves, and the gamma compression function will do the
// clamping as necessary.
void avifLinearRGBConvertColorSpace(float rgb[4], double coeffs[3][3])
{
    if (rgb == NULL || coeffs == NULL) {
        return;
    }
    const double r = rgb[0];
    const double g = rgb[1];
    const double b = rgb[2];
    rgb[0] = avifDoubleToFloatSafe(coeffs[0][0] * r + coeffs[0][1] * g + coeffs[0][2] * b);
    rgb[1] = avifDoubleToFloatSafe(coeffs[1][0] * r + coeffs[1][1] * g + coeffs[1][2] * b);
    rgb[2] = avifDoubleToFloatSafe(coeffs[2][0] * r + coeffs[2][1] * g + coeffs[2][2] * b);
}
