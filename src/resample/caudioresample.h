#ifndef CAUDIORESAMPLE_H
#define CAUDIORESAMPLE_H

#include <vector>
#include "../util/Vector.h"

/* Sample rate conversion by a fixed rational ratio, in blocks.

   The low-pass is calculated for the ratio, so nothing folds back when the
   rate is reduced. The position between two input samples is kept as an integer
   from block to block, so there is neither drift nor a step at a block border.

   The input size of a block can change when the output size is given and it does
   not match a whole number of input samples (e.g. 44100 to 48000 Hz with 400
   output samples): ask GetFreeInputSize() before each block. */
class CAudioResample
{
public:
    /* Fixed input size. The output size is iNewInputBlockSize * rNewRatio,
       rounded down; the ratio of the two sizes is the one used */
    void Init(int iNewInputBlockSize, _REAL rNewRatio);
    /* Fixed output size, exact ratio of the sample rates. If one of the rates is
       not known (zero or less), the samples are copied as with equal rates */
    void Init(int iNewOutputBlockSize, int iInputSamplerate, int iOutputSamplerate);
    void Resample(CVector<_REAL>& rInput, CVector<_REAL>& rOutput);
    /* Number of input samples the next call of Resample() takes */
    int GetFreeInputSize() const;
    /* Largest number of input samples one call can take */
    int GetMaxInputSize() const;
    void Reset();

protected:
    void Design(int iInput, int iOutput);

    /* One output sample is iStepIn / iStepOut input samples long */
    int						iStepIn = 1;
    int						iStepOut = 1;
    int						iOutputBlockSize = 0;
    /* Time of the next output sample, in 1 / iStepOut of an input sample */
    int						iPosition = 0;
    int						iNumPhases = 1;
    int						iNumTaps = 0;
    /* iNumPhases + 1 filters, oldest sample first */
    std::vector<_REAL>		vecrTaps;
    /* The last iNumTaps input samples, then the new block */
    std::vector<_REAL>		vecrBuffer;
};

#endif // CAUDIORESAMPLE_H
