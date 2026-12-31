#include "crx.h"
#include "../modee/Evaluation.h"
#include <QFileInfo>
#include "qeventloop.h"
#include <QThread>
#ifdef USE_CONSOLEIO
# include "../linux/ConsoleIO.h"
#endif

#include "../DrmReceiver.h"
#include "../util/Settings.h"
#ifdef USE_SOAPYSDR
#include "../sound/drm_soapySDR.h"

CSoapySDRIn* CRx::GetSdrInput()
{
    return dynamic_cast<CSoapySDRIn*>(rx.GetReceiveData()->GetSoundInterface());
}
#endif

CRx::CRx(CDRMReceiver& nRx, CTRx *trx): CTRx(trx), rx(nRx), eRunState(STOPPED)
{
}

CRx::~CRx()
{
}

void
CRx::run()
{
    QEventLoop eventLoop;
    qDebug("Working thread started");
    try
    {
        const int startupKhz = rx.GetFrequency();
        const bool direct = !narrowbandIdle() && !inputIsRSCI() && rx.InputIsTuner();
        const bool remote = !narrowbandIdle() && rx.GetRSIIn()->GetOutEnabled();
        if (startupKhz != -1) {
            if (direct)
                rx.SetFrequency(startupKhz); // Also forwards to RSCI, if enabled.
            else if (remote)
                rx.GetRSIIn()->SetFrequency(startupKhz);
        }
        // A remote receiver owns its frequency. Do not replace it with a
        // local CAT readback or send a tuning command to an external rig.
        bool syncRig = !narrowbandIdle() && !direct && !remote && !inputIsRSCI();

#ifdef USE_CONSOLEIO
        if (rx.GetSettings() != nullptr)
            CConsoleIO::SetStatusFile(rx.GetSettings()->Get("command", "statusfile", string()));
        CConsoleIO::Enter(&rx);
#endif
        // emit any initial state needed by UI and not otherwise set
        emit InputChannelChanged(int(rx.GetReceiveData()->GetInChanSel()));
        emit OutputChannelChanged(int(rx.GetWriteData()->GetOutChanSel()));

        do
        {
            // Release the selected device before acknowledging Stop or a
            // mode switch. Both input paths use this worker while idle.
            if (narrowbandIdle()) {
                if (rx.IsIQRecording()) SetIQRecording(false);
                rx.CloseSoundInterfaces();
                auto previous = InputPath::Running;
                while (narrowbandIdle() && !quitting) {
                    const auto current = path.load();
                    if (current != previous) {
                        previous = current;
                        emit inputReady();
                    }
                    eventLoop.processEvents();
                    QThread::msleep(20);
                }
                if (quitting) break;
                // Stop detaches the sound interface. Restarting with a new
                // source already reattached it. Otherwise reopen the previous
                // sound device or file when returning from DRM+.
                if (!rx.GetReceiveData()->GetSoundInterface() && !inputIsRSCI())
                    rx.SetInputDevice(rx.GetInputDevice());
                if (previous == InputPath::ModeE) rx.SetReceiverMode(RM_DRM);
            }
            rx.InitReceiverMode();
            rx.SetInStartMode();

            ERecMode rxMode = rx.GetReceiverMode();
            switch(rx.GetReceiverMode()) {
            case RM_DRM: emit drmModeStarted(); break;
            case RM_AM: emit amModeStarted(); break;
            case RM_FM: emit fmModeStarted(); break;
            case RM_NONE:;
            }

            // The DRM-specific Hamlib offset is known after InitReceiverMode.
            if (syncRig) {
                syncRig = false;
                int tunedKhz = -1;
                rx.GetTunedFrequency(tunedKhz, rxMode == RM_DRM);
                if (tunedKhz > 0)
                    rx.FreqChanged(tunedKhz);
            }

            /* Set run flag so that the thread can work */
            eRunState = RUNNING;
            do
            {
#ifdef USE_SOAPYSDR
                if (auto* input = GetSdrInput())
                    input->ApplyControls([this](int khz) { SetFrequency(khz); });
#endif
                rx.updatePosition();
                rx.process();
                if (recording && !rx.IsIQRecording())
                    emit receiverFileError(tr("Cannot write the I/Q recording. Check the data directory and free space."));
                if (recording || rx.IsIQRecording()) ReportIQRecording();
                eventLoop.processEvents();
		if (rx.GetNewReceiverMode() != rxMode && rx.GetNewReceiverMode() != RM_NONE)
		  eRunState = RESTART;

#ifdef USE_CONSOLEIO
                eRunState = CConsoleIO::Update();
#endif
            }
            while (eRunState == RUNNING && !narrowbandIdle() && !quitting);

            /* Restore some parameter previously set by SetInput() */
        }
        while ((eRunState == RESTART || narrowbandIdle()) && !quitting);

        if (rx.IsIQRecording()) rx.SetIQRecording(false);
        rx.CloseSoundInterfaces();

#ifdef USE_CONSOLEIO
        CConsoleIO::Leave();
#endif

        eRunState = STOPPED;
    }
    catch (CGenErr GenErr)
    {
        qDebug("%s", GenErr.strError.c_str());
    }
    catch (string strError)
    {
        qDebug("%s", strError.c_str());
    }
    qDebug("Receiver working thread complete");
    emit finished();
}

void CRx::LoadSettings()
{
    rx.LoadSettings();
    QString s = QString::fromStdString(rx.GetInputDevice());
    emit InputDeviceChanged(s);
    emit soundFileChanged(QFileInfo(s).isFile() ? s : QString());
    s = QString::fromStdString(rx.GetOutputDevice());
    emit OutputDeviceChanged(s);
    emit inputSampleRateChanged(rx.GetParameters()->GetSigSampleRate());
    emit outputSampleRateChanged(rx.GetParameters()->GetAudSampleRate());
    emit soundUpscaleRatioChanged(rx.GetParameters()->GetSigUpscaleRatio());
}

void CRx::SaveSettings()
{
    restoreInput();
    rx.SaveSettings();
}

// These slots run between receiver iterations on the worker thread.
void CRx::ReportIQRecording()
{
    const auto path = QString::fromStdString(rx.IQRecordingPath());
    if (recording == rx.IsIQRecording() && path == recordingPath) return;
    recording = rx.IsIQRecording();
    recordingPath = path;
    emit recordingChanged(recording,path);
}

void CRx::SetIQRecording(bool enabled)
{
    if (enabled && inputIsRSCI()) {
        emit receiverFileError(tr("I/Q recording needs a signal input."));
        return;
    }
    if (rx.IsIQRecording() != enabled) rx.SetIQRecording(enabled);
    ReportIQRecording();
}

void CRx::OpenReceiverFile(QString path)
{
    try {
        SetInputDevice(path);
    } catch (const CGenErr& error) {
        emit receiverFileError(QString::fromStdString(error.strError));
        SetInputDevice(QString());
    }
}

void CRx::SetInputDevice(QString s)
{
    SetInputDevice(s.toStdString());
}

void CRx::restoreInput()
{
    if (previousInputChannel < 0) return;
    auto* params = rx.GetParameters();
    params->SetNewSigUpscaleRatio(previousUpscale);
    params->SetNewSigDownscaleRatio(previousDownscale);
    params->SetNewSoundcardSigSampleRate(previousRate);
    params->FetchNewSampleRate();
    onSoundInChannelChanged(previousInputChannel);
    emit inputSampleRateChanged(previousRate);
    emit soundUpscaleRatioChanged(previousUpscale);
    previousInputChannel = -1;
}

void CRx::SetInputDevice(string s)
{
    if (rx.IsIQRecording()) SetIQRecording(false);
    const QFileInfo file(QString::fromStdString(s));
    const bool iq = file.isFile() && file.suffix().startsWith("iq", Qt::CaseInsensitive);
    // Restore the sound-card channel before switching back to a live SDR.
    if (!iq) restoreInput();
    rx.SetInputDevice(s);
    if (iq) {
        auto* params = rx.GetParameters();
        if (previousInputChannel < 0) {
            previousInputChannel = GetInChanSel();
            previousRate = params->GetSoundCardSigSampleRate();
            previousUpscale = params->GetSigUpscaleRatio();
            previousDownscale = params->GetSigDownscaleRatio();
        }
        // The recorder moves Fs/4 to zero. Split mode reverses that shift
        // at the recorded rate, independent of the previous live source.
        const int khz = file.suffix().mid(2).toInt();
        const int rate = (khz == 24 || khz == 48 || khz == 96 || khz == 192)
                       ? khz*1000 : previousRate;
        params->SetNewSigUpscaleRatio(1);
        params->SetNewSigDownscaleRatio(1);
        params->SetNewSoundcardSigSampleRate(rate);
        params->FetchNewSampleRate();
        onSoundInChannelChanged(CS_IQ_POS_SPLIT);
        emit inputSampleRateChanged(rate);
        emit soundUpscaleRatioChanged(1);
    }
    emit InputChannelChanged(int(rx.GetReceiveData()->GetInChanSel()));
    if (path == InputPath::Paused) path = InputPath::Running;
    eRunState = RESTART;
    QString id = QString::fromStdString(s.empty() ? rx.GetInputDevice() : s);
    emit InputDeviceChanged(id);
    emit soundFileChanged(file.isFile() ? file.filePath() : QString());
}

std::string CRx::GetInputDevice() {
    return rx.GetInputDevice();
};

void CRx::SetOutputDevice(QString s)
{
    SetOutputDevice(s.toStdString());
}

std::string CRx::GetOutputDevice() {
    return rx.GetOutputDevice();
};

void CRx::SetOutputDevice(string s)
{
    rx.SetOutputDevice(s);
    emit OutputDeviceChanged(QString::fromStdString(rx.GetOutputDevice()));
}

void CRx::EnumerateInputs(vector<string>& names, vector<string>& descriptions, string& defaultInput)
{
    rx.EnumerateInputs(names, descriptions, defaultInput);
}

void CRx::EnumerateOutputs(vector<string>& names, vector<string>& descriptions, string& defaultOutput)
{
    rx.EnumerateOutputs(names, descriptions, defaultOutput);
}

void CRx::Start()
{
    if (eRunState == RUNNING)
        eRunState = RESTART;
}

void CRx::Restart()
{
    Start();
}

void CRx::setModeE(bool enabled)
{
    if (!enabled) modeEControl.stop = true;
    path = enabled ? InputPath::ModeE : InputPath::Running;
}

void CRx::runModeE(modee::Options options)
{
    // Called via a queued invocation on the same worker as DRM, AM and FM.
    if (!isModeE() || quitting) return;
#ifdef USE_SOAPYSDR
    options.sdrControls = &modeESdr;
#endif
    options.playback = rx.GetWriteData();
    options.parameters = rx.GetParameters();
    options.decoder = rx.GetDataDecoder();
    try {
        const int result = modee::run(options, modeEControl);
        emit modeEFinished(modeEControl.stop ? tr("Stopped") :
            result ? tr("No Mode E signal found") : tr("End of recording"));
    } catch (const std::exception& e) {
        emit modeEFinished(QString::fromLocal8Bit(e.what()));
    }
}

void CRx::Stop()
{
    quitting = true;
    modeEControl.stop = true;
    eRunState = STOP_REQUESTED;
}

CSettings* CRx::GetSettings()
{
    return rx.GetSettings();
}

void CRx::SetSettings(CSettings* s)
{
    rx.SetSettings(s);
}

CParameter*	CRx::GetParameters()
{
    return rx.GetParameters();
}

namespace {
void modeESpectrum(const modee::Status& status, bool average, CVector<_REAL>& data, CVector<_REAL>& scale)
{
    const auto& e = status.evaluation;
    const int size = e ? modee::N : 0;
    data.Init(size);
    scale.Init(size);
    for (int i = 0; i < size; ++i) {
        data[i] = average ? e->psd[i] : e->spectrum[i];
        scale[i] = (i-size/2)*(modee::SampleRate/1000.)/size;
    }
}

void constellation(const modee::Status& status, std::vector<std::complex<float>> modee::Evaluation::*field,
                   CVector<_COMPLEX>& points)
{
    const auto* e = status.evaluation.get();
    points.Init(e ? int((e->*field).size()) : 0);
    if (e) std::copy((e->*field).begin(),(e->*field).end(),points.begin());
}
}

void    CRx::GetInputPSD(CVector<_REAL>& vecrData, CVector<_REAL>& vecrScale)
{
    if (isModeE()) return modeESpectrum(modeEProgress.status,true,vecrData,vecrScale);
    rx.GetReceiveData()->GetInputPSD(vecrData, vecrScale);
}

void    CRx::GetPowDenSpec(CVector<_REAL>& vecrData, CVector<_REAL>& vecrScale)
{
    rx.GetOFDMDemod()->GetPowDenSpec(vecrData, vecrScale);
}

void    CRx::GetInputSpec(CVector<_REAL>& vecrData, CVector<_REAL>& vecrScale)
{
    if (isModeE()) return modeESpectrum(modeEProgress.status,false,vecrData,vecrScale);
    rx.GetReceiveData()->GetInputSpec(vecrData, vecrScale);
}

void    CRx::GetAudioSpec(CVector<_REAL>& vecrData, CVector<_REAL>& vecrScale)
{
    rx.GetWriteData()->GetAudioSpec(vecrData, vecrScale);
}


ERecMode CRx::GetReceiverMode()
{
    return rx.GetReceiverMode();
}

int CRx::GetInChanSel()
{
    return int(rx.GetReceiveData()->GetInChanSel());
}

int CRx::GetMSCMLInitNumIterations()
{
    return rx.GetMSCMLC()->GetInitNumIterations();
}

CPlotManager* CRx::GetPlotManager()
{
    return rx.GetPlotManager();
}

_REAL CRx::ConvertFrequency(_REAL rFrequency, bool bInvert) const
{
    return rx.GetReceiveData()->ConvertFrequency(rFrequency, bInvert);
}

void CRx::GetMSCMLCVectorSpace(CVector<_COMPLEX>& v)
{
    if (isModeE()) return constellation(modeEProgress.status,&modee::Evaluation::msc,v);
    rx.GetMSCMLC()->GetVectorSpace(v);
}

void CRx::GetSDCMLCVectorSpace(CVector<_COMPLEX>& v)
{
    if (isModeE()) return constellation(modeEProgress.status,&modee::Evaluation::sdc,v);
    rx.GetSDCMLC()->GetVectorSpace(v);
}

void CRx::GetFACMLCVectorSpace(CVector<_COMPLEX>& v)
{
    if (isModeE()) return constellation(modeEProgress.status,&modee::Evaluation::fac,v);
    rx.GetFACMLC()->GetVectorSpace(v);
}

bool CRx::inputIsRSCI()
{
    return rx.GetRSIIn()->GetInEnabled();
}

bool CRx::isWriteWaveFile()
{
    return rx.GetWriteData()->GetIsWriteWaveFile();
}

bool CRx::isAudioMuted()
{
    return rx.GetWriteData()->GetMuteAudio();
}

bool CRx::isIntefererConsiderationEnabled()
{
    return rx.GetIntCons();
}

bool CRx::isFrequencySyncAcquisitionFilterEnabled() const
{
    return rx.GetFreqSyncAcq()->GetRecFilter();
}

bool CRx::isSpectrumFlipped()
{
    return rx.GetReceiveData()->GetFlippedSpectrum();
}

void CRx::GetAMBWParameters(double& rCenterFreq, double& rBW)
{
    rx.GetAMDemod()->GetBWParameters(rCenterFreq, rBW);
}

double CRx::GetAMMixerFrequencyOffset() const
{
    return rx.GetAMDemod()->GetCurMixFreqOffs();
}

int     CRx::GetAMNoiseReductionLevel()
{
    return rx.GetAMDemod()->GetNoiRedLevel();
}

ENoiRedType CRx::GetAMNoiseReductionType()
{
    return rx.GetAMDemod()->GetNoiRedType();
}

EDemodType  CRx::GetAMDemodulationType()
{
    return rx.GetAMDemod()->GetDemodType();
}

EAmAgcType CRx::GetAMAGCType()
{
    return rx.GetAMDemod()->GetAGCType();
}

int CRx::GetAMFilterBW()
{
    return rx.GetAMDemod()->GetFilterBW();
}

bool CRx::GetAMPLLPhase(_REAL& r)
{
    return rx.GetAMDemod()->GetPLLPhase(r);
}

bool CRx::isAMAutoFrequencyAcquisitionEnabled()
{
    return rx.GetAMDemod()->AutoFreqAcqEnabled();
}

bool CRx::isAMPLLEnabled()
{
    return rx.GetAMDemod()->PLLEnabled();
}

bool CRx::GetAMSSPLLPhase(_REAL& r)
{
    return rx.GetAMSSPhaseDemod()->GetPLLPhase(r);
}

int CRx::GetAMSSPercentageDataEntityGroupComplete()
{
    return rx.GetAMSSDecode()->GetPercentageDataEntityGroupComplete();
}

char* CRx::GetAMSSDataEntityGroupStatus()
{
    return rx.GetAMSSDecode()->GetDataEntityGroupStatus();
}

int CRx::GetAMSSCurrentBlock()
{
    return rx.GetAMSSDecode()->GetCurrentBlock();
}

char* CRx::GetAMSSCurrentBlockBits()
{
    return rx.GetAMSSDecode()->GetCurrentBlockBits();
}

bool CRx::GetAMSSBlock1Status()
{
    return rx.GetAMSSDecode()->GetBlock1Status();
}

EAMSSBlockLockStat CRx::GetAMSSLockStatus()
{
    return rx.GetAMSSDecode()->GetLockStatus();
}

bool CRx::CanDecode(int n)
{
    return rx.GetAudSorceDec()->CanDecode(CAudioParam::EAudCod(n));
}

ETypeIntTime CRx::GetTimeInterpolationAlgorithm() const
{
    return rx.GetTimeInterpolationAlgorithm();
}

ETypeIntFreq CRx::GetFrequencyInterpolationAlgorithm() const
{
    return rx.GetFrequencyInterpolationAlgorithm();
}

ETypeTiSyncTrac CRx::GetTimeSyncTrackingType()
{
    return rx.GetTiSyncTracType();
}

CDataDecoder* CRx::GetDataDecoder()
{
    return rx.GetDataDecoder();
}

bool CRx::GetReverbEffect()
{
    return rx.GetAudSorceDec()->GetReverbEffect();
}

EAcqStat CRx::GetAcquisitionState()
{
    return rx.GetAcquiState();
}

int CRx::GetFrequency()
{
    return rx.GetFrequency();
}

void CRx::StartWriteWaveFile(string s)
{
    rx.GetWriteData()->StartWriteWaveFile(s);
}

void CRx::StopWriteWaveFile()
{
    rx.GetWriteData()->StopWriteWaveFile();
}

void CRx::SetTimeInterpolationAlgorithm(ETypeIntTime e)
{
    rx.SetTimeInt(e);
}

void CRx::SetFrequencyInterpolationAlgorithm(ETypeIntFreq e)
{
    rx.SetFreqInt(e);
}

void CRx::SetTimeSyncTrackingType(ETypeTiSyncTrac e)
{
    rx.SetTiSyncTracType(e);
}

void CRx::SetNumMSCMLCIterations(int n)
{
    rx.GetMSCMLC()->SetNumIterations(n);
}

void CRx::SetFlipSpectrum(bool b)
{
    rx.GetReceiveData()->SetFlippedSpectrum(b);
}

void CRx::SetFrequencySyncAcquisitionFilter(bool b)
{
    rx.GetFreqSyncAcq()->SetRecFilter(b);
    eRunState = RESTART;
}

void CRx::SetConsiderInterferer(bool b)
{
    rx.SetIntCons(b);
}

void CRx::MuteAudio(bool b)
{
    rx.GetWriteData()->MuteAudio(b);
}

int CRx::GetAudioGain()
{
    return rx.GetWriteData()->GetAudioGainDb();
}

void CRx::SetAudioGain(int iDb)
{
    rx.GetWriteData()->SetAudioGainDb(iDb);
}

void CRx::SetReverberationEffect(bool b)
{
    return rx.GetAudSorceDec()->SetReverbEffect(b);
}

void CRx::SetReceiverMode(ERecMode e)
{
    if (path == InputPath::Paused) path = InputPath::Running;
    rx.SetReceiverMode(e);
    eRunState = RESTART;
}

void CRx::SetAMDemodulationType(EDemodType e)
{
    rx.GetAMDemod()->SetDemodType(e);
}

void CRx::SetAMFilterBW(int n)
{
    rx.GetAMDemod()->SetFilterBW(n);
}

void CRx::SetAMAGCType(EAmAgcType e)
{
    rx.GetAMDemod()->SetAGCType(e);
}

void CRx::SetAMNoiseReductionType(ENoiRedType e)
{
    rx.GetAMDemod()->SetNoiRedType(e);
}

void CRx::SetAMNoiseReductionLevel(int n)
{
    rx.GetAMDemod()->SetNoiRedLevel(n);
}

void CRx::GetTunedFrequency(int& freq)
{
    rx.GetTunedFrequency(freq, rx.GetReceiverMode() == RM_DRM);
}

void CRx::SetFrequency(int n)
{
    rx.SetFrequency(n, rx.GetReceiverMode() == RM_DRM);
}

void CRx::SetAMDemodAcq(_REAL r)
{
    rx.SetAMDemodAcq(r);
}

void CRx::EnableAMPLL(bool b)
{
    rx.GetAMDemod()->EnablePLL(b);
}

void CRx::EnableAutoFrequenctAcquisition(bool b)
{
    rx.GetAMDemod()->EnableAutoFreqAcq(b);
}

void CRx::onSoundInChannelChanged(int e)
{
    rx.GetReceiveData()->SetInChanSel(EInChanSel(e));
    emit InputChannelChanged(e);
}

void CRx::onSoundOutChannelChanged(EOutChanSel e)
{
    rx.GetWriteData()->SetOutChanSel(e);
    emit OutputChannelChanged(int(e));
}

void  CRx::onSoundInSampleRateChanged(int n)
{
    rx.GetParameters()->SetNewSoundcardSigSampleRate(n);
    Restart();
    emit inputSampleRateChanged(n);
}

void  CRx::onSoundOutSampleRateChanged(int n)
{
    rx.GetParameters()->SetNewAudSampleRate(n);
    Restart();
    emit outputSampleRateChanged(n);
}

void CRx::SetSoundSignalUpscale(int n)
{
    rx.GetParameters()->SetNewSigUpscaleRatio(n);
    Restart();
    emit soundUpscaleRatioChanged(n);
}
