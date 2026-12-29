#include "aacsuperframe.h"

AACSuperFrame::AACSuperFrame():AudioSuperFrame (),
    lengthPartA(0),lengthPartB(0),superFrameDurationMilliseconds(0),headerBytes(0),aacCRC()
{
}

void AACSuperFrame::init(const CAudioParam &audioParam, const ERobMode eRobMode, const unsigned int lengthPartA, const unsigned int lengthPartB)
{
    size_t numFrames = 1;
    switch(eRobMode) {
    case ERobMode::RM_ROBUSTNESS_MODE_A:
    case ERobMode::RM_ROBUSTNESS_MODE_B:
    case ERobMode::RM_ROBUSTNESS_MODE_C:
    case ERobMode::RM_ROBUSTNESS_MODE_D:
        switch(audioParam.eAudioSamplRate) {
        case CAudioParam::AS_12KHZ:
            numFrames = 5;
            break;
        case CAudioParam::AS_24KHZ:
            numFrames = 10;
            break;
        default:
            break;
        }
        this->superFrameDurationMilliseconds = 400;
        break;
    case ERobMode::RM_ROBUSTNESS_MODE_E:
        switch(audioParam.eAudioSamplRate) {
        case CAudioParam::AS_24KHZ:
            numFrames = 5;
            break;
        case CAudioParam::AS_48KHZ:
            numFrames = 10;
            break;
        default:
            break;
        }
        this->superFrameDurationMilliseconds = 200;
        break;
    case ERobMode::RM_NO_MODE_DETECTED:
        break;
    }
    // Dream's experimental Opus framing uses twenty 20 ms packets. Unlike
    // AAC it signals the last border too, so any trailing padding is ignored.
    explicitLastBorder = audioParam.eAudioCoding == CAudioParam::AC_OPUS;
    if (explicitLastBorder)
        numFrames = 20;
    audioFrame.resize(numFrames);
    aacCRC.resize(numFrames);
    this->lengthPartA = lengthPartA;
    this->lengthPartB = lengthPartB;
}

bool AACSuperFrame::header(CVectorEx<_BINARY>& header)
{
    const unsigned numBorders = unsigned(audioFrame.size()) - (explicitLastBorder ? 0 : 1);
    headerBytes = (12 * numBorders + 7) / 8;
    const size_t total = size_t(lengthPartA) + lengthPartB;
    const size_t overhead = headerBytes + aacCRC.size();
    if (total < overhead || total > size_t(header.Size() / 8))
        return false;
    const size_t payload = total - overhead;
    size_t previous = 0;
    for (unsigned n = 0; n < numBorders; ++n) {
        size_t border = header.Separate(12);
        if (border < previous) border += 4096; // Table 11 Note 2
        if (border < previous || border > payload || (!explicitLastBorder && border == payload))
            return false;
        audioFrame[n].resize(border - previous);
        previous = border;
    }
    if (numBorders % 2)
        header.Separate(4);
    if (!explicitLastBorder)
        audioFrame.back().resize(payload - previous);
    return true;
}

bool AACSuperFrame::parse(CVectorEx<_BINARY>& asf)
{
    unsigned numFrames = audioFrame.size();
    bool ok = header(asf);
    if(!ok) {
        return false;
    }
    // higher protected part
    unsigned higherProtectedBytes = 0;
    if (lengthPartA > headerBytes + aacCRC.size()) {
        higherProtectedBytes =  (lengthPartA-headerBytes-aacCRC.size())/numFrames;
    }
    for(size_t f=0; f<numFrames; f++) {
        if (higherProtectedBytes > audioFrame[f].size()) return false;
        for (size_t b = 0; b < higherProtectedBytes; b++) {
            audioFrame[f][b] = asf.Separate(8);
        }
        aacCRC[f] = asf.Separate(8);
    }
    // lower protected part
    for(size_t f=0; f<numFrames; f++) {
        unsigned lowerProtectedBytes = audioFrame[f].size() - higherProtectedBytes;
        //cerr << "frame " << f << " of " << numFrames << " size " << audioFrame[f].size() << " lower " << lowerProtectedBytes << endl;
        for (size_t b = 0; b < lowerProtectedBytes; b++) {
            audioFrame[f][higherProtectedBytes+b] = asf.Separate(8);
        }
    }
    return true; // TODO return false if errors
}
