#include "drm_soapySDR.h"
#include <cstdio>	//standard output
#include <chrono>
#include <stdexcept>
#include <thread>

#include <SoapySDR/Device.hpp>
#include <SoapySDR/Types.hpp>
#include <SoapySDR/Formats.hpp>

#include <string>	// std::string
#include <vector>	// std::vector<...>
#include <map>		// std::map< ... , ... >

#include <iostream>

#include "../Parameter.h"
#include "../util/Settings.h"

// Constructor(s)
CSoapySDRIn::CSoapySDRIn() :
  CSoundInInterface(), CTuner(),
  currentDev(""), iSampleRate(96000), iBufferSize(0), iFrequency(0), pDevice(nullptr), pStream(nullptr)
{
}

CSoapySDRIn::~CSoapySDRIn()
{
    Close();
}

// CSoundInInterface methods
bool CSoapySDRIn::Init(int iNewSampleRate, int iNewBufferSize, bool)
{
    std::lock_guard<std::recursive_mutex> lock(deviceMutex);
    iBufferSize = iNewBufferSize;
    if (pStream && iNewSampleRate == iSampleRate)
        return false;

    Close();
    try {
        if (selected.empty())
            throw std::runtime_error("No receiver selected");
        pDevice = SoapySDR::Device::make(selected);
        if (!pDevice)
            throw std::runtime_error("Could not open receiver");
        iSampleRate = iNewSampleRate;
        pDevice->setSampleRate(SOAPY_SDR_RX, 0, iSampleRate);
        if (iFrequency > 0)
            pDevice->setFrequency(SOAPY_SDR_RX, 0, iFrequency);
        ApplyConfigString();
        pStream = pDevice->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
        if (!pStream || pDevice->activateStream(pStream) != 0)
            throw std::runtime_error("Could not activate receiver stream");
        controls.open(*pDevice);
        std::cerr << "SoapySDR RX: " << currentDev << " at " << iFrequency
                  << " Hz, " << iSampleRate << " S/s" << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "SoapySDR RX: " << currentDev << ": " << e.what() << std::endl;
        Close();
    }
    return true;
}

void CSoapySDRIn::LoadSettings(CSettings& settings)
{
    strSDRConfig= settings.Get("FrontEnd", "sdr-config");
}

void CSoapySDRIn::ApplyConfigString()
{
    if (strSDRConfig != "")
    {
        istringstream params(strSDRConfig);
        while (!params.eof())
        {
            string name, value;
            getline(params, name, '=');
            getline(params, value, ',');
            cerr<<"setting " << name << "to" <<value <<endl;

            pDevice->writeSetting(name, value);
        }
    }

    if (!pDevice)
    {
        return;
    }
    SoapySDR::ArgInfoList argInfoList = pDevice->getSettingInfo();
    std::string strJoiner="";
    std::stringstream ssConfig;

    for (const SoapySDR::ArgInfo &info : argInfoList) {
        ssConfig <<strJoiner<<info.key << "=" <<pDevice->readSetting(info.key);
        strJoiner = ",";
    }

    strSDRConfig = ssConfig.str();
    cerr<< "strSDRConfig = "<<strSDRConfig<<endl;

}

void CSoapySDRIn::SaveSettings(CSettings& settings)
{
    // Leave untouched.
    // TODO: read current/default settings from the SDR
    settings.Put("FrontEnd", "sdr-config", strSDRConfig);
}

bool CSoapySDRIn::Read(CVector<short>& psData, CParameter &Parameter)
{
    std::unique_lock<std::recursive_mutex> lock(deviceMutex);
    if (!pStream) {
        lock.unlock();
        // Keep the receiver responsive for another input selection after a failed open.
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        return true;
    }
    _REAL r;
    try {
        int remaining = iBufferSize / 2;
        while (remaining > 0) {
            void* buffs[] = {&psData[iBufferSize - 2 * remaining]};
            int flags = 0;
            long long timeNs = 0;
            const int count = pDevice->readStream(pStream, buffs, remaining, flags, timeNs, 250000);
            if (count <= 0)
                return true; // timeout or stream error, never advance by a negative count
            remaining -= count;
        }
        r = -pDevice->getGain(SOAPY_SDR_RX, 0);
    } catch (const std::exception& e) {
        std::cerr << "SoapySDR RX read: " << e.what() << std::endl;
        Close();
        return true;
    }
    lock.unlock();
    Parameter.Lock();
    r += Parameter.rSigStrengthCorrection;
    Parameter.SigStrstat.addSample(r);
    Parameter.Unlock();
    //emit sigstr(r);

    return false; // false=OK, true=bad
}

void CSoapySDRIn::Close()
{
    std::lock_guard<std::recursive_mutex> lock(deviceMutex);
    controls.close();
    if (pStream) {
        try { pDevice->deactivateStream(pStream); } catch (...) {}
        try { pDevice->closeStream(pStream); } catch (...) {}
        pStream = nullptr;
    }
    if (pDevice) {
        try { SoapySDR::Device::unmake(pDevice); } catch (...) {}
        pDevice = nullptr;
    }
}

std::string	CSoapySDRIn::GetVersion()
{
    return "SoapySDR";
}

// CSelectionInterface methods
void CSoapySDRIn::Enumerate(std::vector<std::string>& names, std::vector<std::string>& descriptions, std::string& defaultDevice)
{
    names.clear();
    descriptions.clear();
    devices.clear();
    const auto results = SoapySDR::Device::enumerate();
    for (const auto& args : results) {
        const auto name = "SoapySDR device #" + std::to_string(names.size());
        names.push_back(name);
        descriptions.push_back(SoapySDR::KwargsToString(args));
        devices.emplace(name, args);
    }
    if (!names.empty())
        defaultDevice = names.front();
}

std::string	CSoapySDRIn::GetItemName()
{
    return currentDev;

}

void CSoapySDRIn::SetItem(std::string sNewDev)
{
    std::lock_guard<std::recursive_mutex> lock(deviceMutex);
    // Retain the selected radio across stream restarts and later enumerations.
    const auto it = devices.find(sNewDev);
    const auto args = it == devices.end() ? SoapySDR::Kwargs() : it->second;
    if (args != selected)
        Close();
    selected = args;
    currentDev = sNewDev;
}

void CSoapySDRIn::GetTunedFrequency(int &freq, bool)
{
    std::lock_guard<std::recursive_mutex> lock(deviceMutex);
    if (pDevice)
        freq = int(pDevice->getFrequency(SOAPY_SDR_RX, 0) / 1000.0);
    else
        freq = iFrequency / 1000;
}

void CSoapySDRIn::SetFrequency(int freq, bool)
{
    std::lock_guard<std::recursive_mutex> lock(deviceMutex);
    const long long hz = freq * 1000LL;
    if (pDevice)
        pDevice->setFrequency(SOAPY_SDR_RX, 0, hz);
    iFrequency = hz;
    fprintf(stderr, "CSoapySDRIn::SetFrequency(%lld)\n", iFrequency);
}
