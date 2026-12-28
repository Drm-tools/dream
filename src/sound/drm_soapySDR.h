#ifndef DRM_SOAPYSDR_H
#define DRM_SOAPYSDR_H

#include "soundinterface.h"
#include "SoapyRxControls.h"
#include "soundnull.h"
#include "../tuner.h"
#include <SoapySDR/Types.hpp>

namespace SoapySDR {class Device; class Stream;};

class CSoapySDRIn : public CSoundInInterface, public CTuner
{
public:

    CSoapySDRIn();
    virtual ~CSoapySDRIn();

    // CSoundInInterface methods
    virtual bool Init(int iSampleRate, int iNewBufferSize, bool bNewBlocking);
    virtual bool Read(CVector<short>& psData, CParameter &Parameters);
    virtual void Close();
    virtual std::string	GetVersion();

    // CSelectionInterface methods
    virtual void		Enumerate(std::vector<std::string>& names, std::vector<std::string>& descriptions, std::string& defaultDevice);
    virtual std::string	GetItemName();
    virtual void		SetItem(std::string sNewDev);
    virtual CSoundInInterface* GetItem() { return this; }
    // CTuner methods
    virtual void SetFrequency(int, bool useOffset);
    virtual void GetTunedFrequency(int &freq, bool useOffset);
    virtual void LoadSettings(CSettings&);
    virtual void SaveSettings(CSettings&);

    SoapyRxControls controls;
    template<class Tune> void ApplyControls(Tune tune)
    {
        std::lock_guard<std::recursive_mutex> lock(deviceMutex);
        if (pStream) controls.apply(*pDevice, tune);
    }

protected:

    // An input switch can close the device from the GUI. A queued tune
    // re-enters SetFrequency via the receiver's normal offset handling.
    std::recursive_mutex deviceMutex;
    void ApplyConfigString();
    std::string currentDev;
    int				iSampleRate;
    int				iBufferSize;
    long long       iFrequency;

    SoapySDR::Device *pDevice;
    SoapySDR::Stream *pStream;
    std::string strSDRConfig;

    std::map<std::string, SoapySDR::Kwargs> devices;
    SoapySDR::Kwargs selected;
};

#endif // DRM_SOAPYSDR_H
