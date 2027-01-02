#include "drm_soapySDR.h"
#ifdef HAVE_SOXR_RX
#include <soxr.h>
#endif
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

// Keep the receiver's exact block size even when the radio returns short
// transfers or libsoxr only consumes part of a transfer.
struct CSoapySDRIn::Converter {
#ifdef HAVE_SOXR_RX
    soxr_t handle;
    std::vector<short> input;
    size_t pos = 0, count = 0;

    Converter(double rate, int output) : input(2 * 16384)
    {
        const auto io = soxr_io_spec(SOXR_INT16_I, SOXR_INT16_I);
        const auto runtime = soxr_runtime_spec(1);
        soxr_error_t error = nullptr;
        handle = soxr_create(rate, output, 2, &error, &io, nullptr, &runtime);
        if (!handle || error) {
            if (handle) soxr_delete(handle);
            throw std::runtime_error(soxr_strerror(error));
        }
    }
    ~Converter() { soxr_delete(handle); }

    bool read(CSoapySDRIn& radio, short* output, size_t needed)
    {
        while (needed) {
            if (pos == count) {
                const int n = radio.readTransfer(input.data(), input.size()/2);
                if (n <= 0) return false;
                pos = 0;
                count = size_t(n);
            }
            size_t used = 0, produced = 0;
            auto error = soxr_process(handle, input.data()+2*pos, count-pos, &used,
                                      output, needed, &produced);
            if (error || (!used && !produced))
                throw std::runtime_error(error ? error : "SDR RX resampler stalled");
            pos += used;
            output += 2*produced;
            needed -= produced;
        }
        return true;
    }
#endif
};

CSoapySDRIn::CSoapySDRIn(SoapyRxControls* shared) :
  CSoundInInterface(), CTuner(), controls(shared ? *shared : localControls),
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
        rtlSdr = pDevice->getDriverKey() == "rtlsdr";
        rates = {};
#ifdef HAVE_SOXR_RX
        rates = SoapyRxControls::sampleRates(*pDevice, iSampleRate);
#endif
        if (rates.presets.empty()) rates.presets.push_back(iSampleRate);
        int rate = rates.presets.front();
        // The lowest RTL-SDR rates can take longer than a read timeout to
        // fill a USB buffer. Use a standard rate when the driver supports it.
        if (rates.accepts(preferredRate, iSampleRate))
            rate = preferredRate;
        else if (rtlSdr && rates.accepts(1000000, iSampleRate))
            rate = 1000000;
        startStream(rate);
        controls.open(*pDevice, actualRate, iSampleRate, rates);
    } catch (const std::exception& e) {
        std::cerr << "SoapySDR RX: " << currentDev << ": " << e.what() << std::endl;
        Close();
    }
    return true;
}

void CSoapySDRIn::startStream(int rate)
{
    pDevice->setSampleRate(SOAPY_SDR_RX, 0, rate);
    if (iFrequency > 0)
        pDevice->setFrequency(SOAPY_SDR_RX, 0, iFrequency);
    if (!actualRate) ApplyConfigString();
    const double actual = pDevice->getSampleRate(SOAPY_SDR_RX, 0);
    if (!std::isfinite(actual) || actual < iSampleRate - 0.5 || actual > 2147483647)
        throw std::runtime_error("Invalid SDR rate or insufficient bandwidth for the receiver");
    actualRate = int(std::round(actual));
    if (actualRate != iSampleRate) {
#ifdef HAVE_SOXR_RX
        converter.reset(new Converter(actual, iSampleRate));
#else
        throw std::runtime_error("SDR rate differs from signal rate. Build with libsoxr for conversion.");
#endif
    }
    pStream = pDevice->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
    if (!pStream || pDevice->activateStream(pStream) != 0)
        throw std::runtime_error("Could not activate receiver stream");
    firstTransfer = true;
    std::cerr << "SoapySDR RX: " << currentDev << " at " << iFrequency
              << " Hz, " << actualRate << " S/s, receiver " << iSampleRate << " S/s" << std::endl;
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

int CSoapySDRIn::readTransfer(short* destination, size_t count)
{
    // An HF+ can take about 450 ms to deliver the first samples after
    // activation. Keep the usual short timeout during steady reception.
    // Some RTL drivers deliver up to 256 KiB of 8-bit I/Q per transfer.
    // Allow time for a complete buffer even at 225.001 kS/s.
    const long timeoutUs = firstTransfer || (rtlSdr && actualRate < 600000) ? 750000 : 250000;
    firstTransfer = false;
    void* buffers[] = {destination};
    int flags = 0;
    long long timeNs = 0;
    return pDevice->readStream(pStream, buffers, count, flags, timeNs, timeoutUs);
}

bool CSoapySDRIn::readBlock(CVector<short>& psData, CParameter &Parameter, bool& discontinuity)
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
        const int requested = controls.takeRate();
        if (requested && requested != actualRate) {
            const int previous = actualRate;
            stopStream();
            std::string error;
            try {
                startStream(requested);
                preferredRate = requested;
            } catch (const std::exception& e) {
                error = e.what();
                stopStream();
                startStream(previous);
            }
            controls.open(*pDevice, actualRate, iSampleRate, rates, error);
            discontinuity = true;
        }
        int remaining = iBufferSize / 2;
#ifdef HAVE_SOXR_RX
        if (converter) {
            if (!converter->read(*this, psData.data(), remaining)) return true;
            remaining = 0;
        }
#endif
        while (remaining > 0) {
            const int count = readTransfer(&psData[iBufferSize - 2 * remaining], remaining);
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

void CSoapySDRIn::stopStream()
{
    converter.reset();
    if (pStream) {
        try { pDevice->deactivateStream(pStream); } catch (...) {}
        try { pDevice->closeStream(pStream); } catch (...) {}
        pStream = nullptr;
    }
}

void CSoapySDRIn::Close()
{
    std::lock_guard<std::recursive_mutex> lock(deviceMutex);
    controls.close();
    stopStream();
    actualRate = 0;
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
    if (args != selected) {
        Close();
        preferredRate = 0;
    }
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
#ifdef HAVE_SOXR_RX
    if (converter && hz != iFrequency) {
        converter->count = converter->pos = 0;
        soxr_clear(converter->handle);
    }
#endif
    iFrequency = hz;
    fprintf(stderr, "CSoapySDRIn::SetFrequency(%lld)\n", iFrequency);
}
