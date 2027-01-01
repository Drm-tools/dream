#ifndef CAUDIOREVERB_H
#define CAUDIOREVERB_H

#include "../matlib/Matlib.h"
#include "../util/FIR.hpp"
#include <array>

class CAudioReverb
{
public:
    CAudioReverb();
    void Init(CReal rT60, int iSampleRate);
    void Clear();
    CReal ProcessSample(const CReal rLInput, const CReal rRInput);

protected:
    void setT60(const CReal rT60, int iSampleRate);
    bool isPrime(const size_t number);

    std::array<fir::dynamic_delay_line<int>, 3> allpassDelays_;
    std::array<fir::dynamic_delay_line<int>, 4> combDelays_;
    CReal		allpassCoefficient_;
    CReal		combCoefficient_[4];
};

#endif // CAUDIOREVERB_H
