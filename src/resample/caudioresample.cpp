#include "caudioresample.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>

namespace
{
/* Taps per phase at a ratio of 1 or more. Together with KAISER_BETA this gives
   80 dB stop-band attenuation, and a flat pass-band up to 89 % of half the lower
   sample rate. When the rate is reduced, the filter gets longer by the ratio */
const int NUM_TAPS = 96;
const _REAL KAISER_BETA = 7.86;
/* Centre of the transition band, which ends at half the lower sample rate */
const _REAL CUT_OFF = 0.947;
/* More phases than this are interpolated */
const int MAX_NUM_PHASES = 512;

const _REAL PI = 3.14159265358979323846;

/* Modified Bessel function of the first kind, order 0 */
_REAL BesselI0(const _REAL x)
{
    _REAL sum = 1, term = 1;
    for (int k = 1; term > sum * 1e-17; k++)
    {
        term *= (x / (2 * k)) * (x / (2 * k));
        sum += term;
    }
    return sum;
}

/* iNumTaps is a multiple of 4. Four sums let the compiler use SIMD without
   -ffast-math */
_REAL Convolve(const _REAL* a, const _REAL* b, const int iNumTaps)
{
    _REAL s0 = 0, s1 = 0, s2 = 0, s3 = 0;
    for (int i = 0; i < iNumTaps; i += 4)
    {
        s0 += a[i] * b[i];
        s1 += a[i + 1] * b[i + 1];
        s2 += a[i + 2] * b[i + 2];
        s3 += a[i + 3] * b[i + 3];
    }
    return (s0 + s1) + (s2 + s3);
}
}

void CAudioResample::Init(int iNewInputBlockSize, _REAL rNewRatio)
{
    /* The ratio is not a number that can be used while the decoder does not know
       its sample rate. The small value is for products like 1279.9999999 */
    const int iOutput = iNewInputBlockSize > 0 && std::isfinite(rNewRatio) && rNewRatio > 0
        ? int(iNewInputBlockSize * rNewRatio + 1e-6) : 0;
    Design(iNewInputBlockSize, iOutput);
    iOutputBlockSize = iOutput;
    Reset();
}

void CAudioResample::Init(int iNewOutputBlockSize, int iInputSamplerate, int iOutputSamplerate)
{
    Design(iInputSamplerate, iOutputSamplerate);
    iOutputBlockSize = iNewOutputBlockSize;
    Reset();
}

void CAudioResample::Design(int iInput, int iOutput)
{
    iNumTaps = 0;
    vecrTaps.clear();
    iStepIn = iStepOut = iNumPhases = 1;
    if (iInput <= 0 || iOutput <= 0)
        return;

    const int iDivisor = std::gcd(iInput, iOutput);
    iStepIn = iInput / iDivisor;
    iStepOut = iOutput / iDivisor;
    if (iStepIn == iStepOut)
        return; /* Same rate, samples are only copied */

    const _REAL rLowest = std::min(_REAL(1), _REAL(iStepOut) / iStepIn);
    iNumPhases = std::min(iStepOut, MAX_NUM_PHASES);
    iNumTaps = (int(std::ceil(NUM_TAPS / rLowest)) + 3) / 4 * 4;
    vecrTaps.resize(size_t(iNumPhases + 1) * iNumTaps);

    /* Windowed sinc, each phase with a gain of 1 */
    for (int p = 0; p <= iNumPhases; p++)
    {
        _REAL* h = &vecrTaps[size_t(p) * iNumTaps];
        _REAL sum = 0;
        for (int i = 0; i < iNumTaps; i++)
        {
            const _REAL t = i - (iNumTaps / 2 - 1) - _REAL(p) / iNumPhases;
            const _REAL w = 2 * t / iNumTaps;
            const _REAL x = PI * CUT_OFF * rLowest * t;
            h[i] = BesselI0(KAISER_BETA * std::sqrt(std::max(_REAL(0), 1 - w * w))) *
                (std::fabs(x) < 1e-9 ? 1 : std::sin(x) / x);
            sum += h[i];
        }
        for (int i = 0; i < iNumTaps; i++)
            h[i] /= sum;
    }
}

void CAudioResample::Resample(CVector<_REAL>& rInput, CVector<_REAL>& rOutput)
{
    const int iInputBlockSize = GetFreeInputSize();

    if (iNumTaps == 0)
    {
        /* If ratio is 1, no resampling is needed, just copy vector */
        std::copy_n(rInput.begin(), iInputBlockSize, rOutput.begin());
        return;
    }

    std::copy_n(rInput.begin(), iInputBlockSize, vecrBuffer.begin() + iNumTaps);

    int iIn = 0;
    for (int j = 0; j < iOutputBlockSize; j++)
    {
        const int64_t iPhase = int64_t(iPosition) * iNumPhases;
        const _REAL* h = &vecrTaps[size_t(iPhase / iStepOut) * iNumTaps];
        const int iRest = int(iPhase % iStepOut);

        _REAL r = Convolve(h, &vecrBuffer[iIn], iNumTaps);
        if (iRest != 0)
            r += (Convolve(h + iNumTaps, &vecrBuffer[iIn], iNumTaps) - r) * iRest / iStepOut;
        rOutput[j] = r;

        iPosition += iStepIn;
        iIn += iPosition / iStepOut;
        iPosition %= iStepOut;
    }

    /* Keep the newest samples for the next block */
    std::copy_n(vecrBuffer.begin() + iInputBlockSize, iNumTaps, vecrBuffer.begin());
}

int CAudioResample::GetFreeInputSize() const
{
    return int((iPosition + int64_t(iOutputBlockSize) * iStepIn) / iStepOut);
}

int CAudioResample::GetMaxInputSize() const
{
    return int((iStepOut - 1 + int64_t(iOutputBlockSize) * iStepIn) / iStepOut);
}

void CAudioResample::Reset()
{
    /* Allocate memory for internal buffer, clear sample history */
    iPosition = 0;
    vecrBuffer.assign(size_t(iNumTaps) + GetMaxInputSize(), _REAL(0));
}
