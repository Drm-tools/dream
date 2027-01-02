#ifndef CTX_H
#define CTX_H

#include "ctrx.h"
#include "../modee/TxSession.h"
#include <QObject>
#include <atomic>

class CDRMTransmitter;
struct SoapyTxConfig;

class CTx : public CTRx
{
    Q_OBJECT
public:
    explicit CTx(CDRMTransmitter& nRx, CTRx *parent = nullptr);
    virtual ~CTx() override;
    void run() override;
#ifdef HAVE_SDR_TX
    SoapyTxConfig& sdrConfig();
    unsigned sdrUnderruns() const;
#endif
    bool isRunning() { return eRunState != STOPPED; }
    /* With the window the transmitter thread stays alive and waits for Restart() (the
       Start button) instead of transmitting as soon as the program starts */
    void SetWaitForStart(bool b) { bWaitForStart = b; }
    /* MDI input (modulator mode) */
    void SetMDIInput(const std::string& s);
    std::string GetMDIInput();
    std::string MDIStatus();
    std::string MDIChannel();
    std::string GetLastError();
    /* audio from a file instead of a live input */
    bool IsAudioFileInput() const;
    void SetAudioFileLoop(bool b);
    bool GetAudioFileLoop() const;
    /* ask the thread to end (also when it waits for a start) */
    void Quit() { bQuit = true; modeEControl.stop = true; }
    bool mdiStarted() const { return modeEControl.mdiFrames != 0; }
    bool isModeE() const { return modeE; }
    void setModeE(bool enabled) { modeE = enabled; }
    modee::TxOptions& modeEOptions() { return wideband; }

    virtual std::string GetInputDevice();
    virtual std::string GetOutputDevice();
    virtual void EnumerateInputs(std::vector<std::string>& names, std::vector<std::string>& descriptions, std::string& defaultInput);
    virtual void EnumerateOutputs(std::vector<std::string>& names, std::vector<std::string>& descriptions, std::string& defaultOutput);
    virtual CSettings* GetSettings() override;
    virtual CParameter*	GetParameters() override;
    virtual bool IsReceiver() const override { return false;}
    virtual bool IsTransmitter() const override { return true;}
    virtual int GetIQOutput();
    virtual bool isHighQualityIQ();
    virtual bool isOutputAmplified();
    virtual bool CanEncode(int);
    virtual _REAL GetCarrierOffset();
    virtual int GetLevelMeter();
    int GetLevelMeterLeft();
    int GetLevelMeterRight();
    virtual bool GetTransmissionStatus(std::string, _REAL);
    virtual int GetFrequency() override;

public slots:
    virtual void LoadSettings() override;
    virtual void SaveSettings() override;
    virtual void SetInputDevice(std::string) override;
    virtual void SetOutputDevice(std::string) override;
    virtual void SetInputDevice(QString);
    virtual void SetOutputDevice(QString);
    virtual void Restart();
    virtual void Stop();
    virtual void SetSettings(CSettings* pNewSettings) override;
    virtual void SetTextMessage(std::string);
    virtual void ClearTextMessage();
    virtual void SetPicFileName(std::string, std::string);
    virtual void SetPathRemoval(bool);
    virtual void ClearPicFileNames();
    virtual void SetHighQualityIQ(bool);
    virtual void SetOutputAmplified(bool);
    virtual void SetCarrierOffset(_REAL);
    virtual void SetIQOutput(int);
    virtual void SetFrequency(int) override;
private:
    CDRMTransmitter& tx;
    std::atomic<ERunState> eRunState;
    std::atomic<bool> bWaitForStart;
    std::atomic<bool> bQuit;
    bool modeE = false;
    modee::TxOptions wideband;
    modee::TxControl modeEControl;
signals:
    void InputDeviceChanged(QString);
    void OutputDeviceChanged(QString);
};


#endif // CTX_H
