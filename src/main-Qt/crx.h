#ifndef CRX_H
#define CRX_H

#include "ctrx.h"
#include "../modee/Session.h"
#ifdef USE_SOAPYSDR
#include "../sound/SoapyRxControls.h"
#endif
#include <QObject>
#include "../Parameter.h"

class CDRMReceiver;
class CSoapySDRIn;
class CPlotManager;
class CDataDecoder;

class CRx : public CTRx
{
    Q_OBJECT
public:
    explicit CRx(CDRMReceiver& nRx, CTRx *parent = nullptr);
    virtual ~CRx() override;
    void run() override;
    void setModeE(bool enabled);
    void runModeE(modee::Options options);
    bool isModeE() const { return path == InputPath::ModeE; }
    bool narrowbandIdle() const { return path != InputPath::Running; }
    void pauseInput() { path = InputPath::Paused; }
    modee::Control modeEControl;
    // Only updated and read on the Qt GUI thread, including detached plots.
    modee::Progress modeEProgress;
    ETypeRxStatus modeEMSC = NOT_PRESENT;
#ifdef USE_SOAPYSDR
    CSoapySDRIn* GetSdrInput();
    SoapyRxControls modeESdr;
#endif

    virtual void    GetInputPSD(CVector<_REAL>& vecrData, CVector<_REAL>& vecrScale);
    virtual void    GetPowDenSpec(CVector<_REAL>& vecrData, CVector<_REAL>& vecrScale);
    virtual void    GetInputSpec(CVector<_REAL>& vecrData, CVector<_REAL>& vecrScale);
    virtual void    GetAudioSpec(CVector<_REAL>& vecrData, CVector<_REAL>& vecrScale);
    virtual void    GetAMBWParameters(double& rCenterFreq, double& rBW);
    virtual int     GetAMNoiseReductionLevel();
    virtual ENoiRedType GetAMNoiseReductionType();
    virtual EDemodType  GetAMDemodulationType();
    virtual EAmAgcType GetAMAGCType();
    virtual int GetAMFilterBW();
    virtual double GetAMMixerFrequencyOffset() const;
    virtual bool GetAMPLLPhase(_REAL&);

    virtual ERecMode GetReceiverMode();
    virtual int GetInChanSel();
    virtual int GetMSCMLInitNumIterations();
    virtual CPlotManager* GetPlotManager();
    _REAL ConvertFrequency(_REAL rFrequency, bool bInvert=false) const;
    virtual void GetMSCMLCVectorSpace(CVector<_COMPLEX>&);
    virtual void GetSDCMLCVectorSpace(CVector<_COMPLEX>&);
    virtual void GetFACMLCVectorSpace(CVector<_COMPLEX>&);

    virtual bool inputIsRSCI();
    virtual bool isWriteWaveFile();
    virtual bool isAudioMuted();
    virtual bool isIntefererConsiderationEnabled();
    virtual bool isFrequencySyncAcquisitionFilterEnabled() const;
    virtual bool isSpectrumFlipped();
    virtual bool isAMAutoFrequencyAcquisitionEnabled();
    virtual bool isAMPLLEnabled();
    virtual bool GetAMSSPLLPhase(_REAL&);
    virtual int GetAMSSPercentageDataEntityGroupComplete();
    virtual char* GetAMSSDataEntityGroupStatus();
    virtual int GetAMSSCurrentBlock();
    virtual char* GetAMSSCurrentBlockBits();
    virtual bool GetAMSSBlock1Status();
    virtual EAMSSBlockLockStat GetAMSSLockStatus();

    virtual bool CanDecode(int);

    virtual ETypeIntTime GetTimeInterpolationAlgorithm() const;
    virtual ETypeIntFreq GetFrequencyInterpolationAlgorithm() const;
    virtual ETypeTiSyncTrac GetTimeSyncTrackingType();

    virtual CDataDecoder* GetDataDecoder();
    virtual bool GetReverbEffect();
    virtual EAcqStat GetAcquisitionState();
    virtual int GetFrequency() override;
    virtual void EnumerateInputs(std::vector<string>& names, std::vector<string>& descriptions, std::string& defaultInput) override;
    virtual void EnumerateOutputs(std::vector<string>& names, std::vector<string>& descriptions, std::string& defaultOutput) override;
    virtual CSettings* GetSettings() override;
    virtual CParameter*	GetParameters() override;
    virtual std::string GetInputDevice() override;
    virtual std::string GetOutputDevice() override;

public slots:
    virtual void LoadSettings() override;
    virtual void SaveSettings() override;
    virtual void SetInputDevice(std::string) override;
    virtual void SetOutputDevice(std::string) override;
    virtual void SetInputDevice(QString);
    void SetIQRecording(bool enabled);
    void OpenReceiverFile(QString path);
    virtual void SetOutputDevice(QString);
    virtual void Start();
    virtual void Stop();
    virtual void Restart();
    virtual void SetSettings(CSettings* pNewSettings) override;
    virtual bool IsReceiver() const override { return true;}
    virtual bool IsTransmitter() const override { return false;}
    virtual void StartWriteWaveFile(std::string);
    virtual void StopWriteWaveFile();
    virtual void SetTimeInterpolationAlgorithm(ETypeIntTime);
    virtual void SetFrequencyInterpolationAlgorithm(ETypeIntFreq);
    virtual void SetTimeSyncTrackingType(ETypeTiSyncTrac);
    virtual void SetNumMSCMLCIterations(int);
    virtual void SetFlipSpectrum(bool);
    virtual void SetFrequencySyncAcquisitionFilter(bool);
    virtual void SetConsiderInterferer(bool);
    virtual void MuteAudio(bool);
    int GetAudioGain();
    void SetAudioGain(int);
    virtual void SetReverberationEffect(bool);
    virtual void SetReceiverMode(ERecMode);
    virtual void SetAMDemodulationType(EDemodType);
    virtual void SetAMFilterBW(int);
    virtual void SetAMAGCType(EAmAgcType);
    virtual void SetAMNoiseReductionType(ENoiRedType);
    virtual void SetAMNoiseReductionLevel(int);
    virtual void SetFrequency(int) override;
    virtual void GetTunedFrequency(int& freq);
    virtual void SetAMDemodAcq(_REAL);
    virtual void EnableAMPLL(bool);
    virtual void EnableAutoFrequenctAcquisition(bool);
    virtual void onSoundInChannelChanged(int);
    virtual void onSoundOutChannelChanged(EOutChanSel);
    virtual void onSoundInSampleRateChanged(int);
    virtual void onSoundOutSampleRateChanged(int);
    virtual void SetSoundSignalUpscale(int) override;

private:
    void ReportIQRecording();
    QString recordingPath;
    bool recording = false;
    void restoreInput();
    int previousInputChannel = -1;
    int previousRate = 0, previousUpscale = 1, previousDownscale = 1;
    CDRMReceiver& rx;
    std::atomic<ERunState> eRunState;
    enum class InputPath { Running, Paused, ModeE };
    std::atomic<InputPath> path{InputPath::Running};
    std::atomic<bool> quitting{false};

signals:
    void inputSampleRateChanged(int);
    void outputSampleRateChanged(int);
    void soundUpscaleRatioChanged(int);
    void soundFileChanged(QString);
    void recordingChanged(bool active, QString path);
    void receiverFileError(QString message);
    void InputDeviceChanged(QString);
    void OutputDeviceChanged(QString);
    void AMBWParametersChanged(double rCenterFreq, double rBW);
    void AMNoiseReductionLevelChanged(int);
    void AMNoiseReductionTypeChanged(ENoiRedType);
    void AMDemodulationTypeChanged(EDemodType);
    void AMAGCTypeChanged(EAmAgcType);
    void AMFilterBWChanged(int);
    void AMMixerFrequencyOffsetChanged(double);
    void AMPLLPhaseChanged(_REAL);
    void ReceiverModeChanged(ERecMode);
    void InputChannelChanged(int);
    void OutputChannelChanged(int);
    void MSCMLInitNumIterationsChanged(int);
    void isInputRSCIChanged(bool);
    void isWriteWaveFileChanged(bool);
    void isAudioMutedChanged(bool);
    void isIntefererConsiderationEnabledChanged(bool);
    void isFrequencySyncAcquisitionFilterEnabledChanged(bool);
    void isSpectrumFlippedChanged(bool);
    void isAMAutoFrequencyAcquisitionEnabledChanged(bool);
    void isAMPLLEnabledChanged(bool);
    void AMSSPLLPhaseChanged(_REAL);
    void AMSSPercentageDataEntityGroupCompleteChanged(int);
    void AMSSDataEntityGroupStatusChanged(QString);
    void AMSSCurrentBlockChanged(int);
    void AMSSCurrentBlockBitsChanged(QString);
    void AMSSBlock1StatusChanged(bool);
    void AMSSLockStatusChanged(EAMSSBlockLockStat);
    void canDecodeChanged(bool);
    void TimeInterpolationAlgorithmChanged(ETypeIntTime);
    void FrequencyInterpolationAlgorithmChanged(ETypeIntFreq);
    void TimeSyncTrackingTypeChanged(ETypeTiSyncTrac);
    void ReverbEffectChanged(bool);
    void AcquisitionStateChanged(EAcqStat);
    void FrequencyChanged(int);
    void drmModeStarted();
    void inputReady();
    void modeEFinished(QString result);
    void amModeStarted();
    void fmModeStarted();
    void finished();
};

#endif // CRX_H
