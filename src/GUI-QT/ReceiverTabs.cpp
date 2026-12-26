/******************************************************************************\
 * Input and output tabs of the receiver window.
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later
 * version.
\******************************************************************************/

#include "ReceiverTabs.h"
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>
#include <qwt_thermo.h>
#include "DialogUtil.h"
#include "SoundCardSelMenu.h"
#include "../util/Settings.h"
#ifdef HAVE_LIBHAMLIB
# include "RigPanel.h"
#endif

/* Definitions ****************************************************************/

struct SChannel { const char* name; int id; };

static const SChannel InputChannels[] =
{
    { QT_TRANSLATE_NOOP("CInputTab", "Left Channel"),  CS_LEFT_CHAN    },
    { QT_TRANSLATE_NOOP("CInputTab", "Right Channel"), CS_RIGHT_CHAN   },
    { QT_TRANSLATE_NOOP("CInputTab", "L + R"),         CS_MIX_CHAN     },
    { QT_TRANSLATE_NOOP("CInputTab", "L - R"),         CS_SUB_CHAN     },
    { QT_TRANSLATE_NOOP("CInputTab", "I/Q Pos"),       CS_IQ_POS       },
    { QT_TRANSLATE_NOOP("CInputTab", "I/Q Neg"),       CS_IQ_NEG       },
    { QT_TRANSLATE_NOOP("CInputTab", "I/Q Pos Zero"),  CS_IQ_POS_ZERO  },
    { QT_TRANSLATE_NOOP("CInputTab", "I/Q Neg Zero"),  CS_IQ_NEG_ZERO  },
    { QT_TRANSLATE_NOOP("CInputTab", "I/Q Pos Split"), CS_IQ_POS_SPLIT },
    { QT_TRANSLATE_NOOP("CInputTab", "I/Q Neg Split"), CS_IQ_NEG_SPLIT }
};

static const SChannel OutputChannels[] =
{
    { QT_TRANSLATE_NOOP("COutputTab", "Both Channels"),              CS_BOTH_BOTH   },
    { QT_TRANSLATE_NOOP("COutputTab", "Left -> Left, Right Muted"),  CS_LEFT_LEFT   },
    { QT_TRANSLATE_NOOP("COutputTab", "Right -> Right, Left Muted"), CS_RIGHT_RIGHT },
    { QT_TRANSLATE_NOOP("COutputTab", "L + R -> Left, Right Muted"), CS_LEFT_MIX    },
    { QT_TRANSLATE_NOOP("COutputTab", "L + R -> Right, Left Muted"), CS_RIGHT_MIX   }
};

static const int InputSampleRates[] = { 24000, 48000, 96000, 192000 };
static const int OutputSampleRates[] = { 11025, 22050, 24000, 44100, 48000, 96000, 192000 };

/* the names given by CSoapySDRIn::Enumerate() */
#define SOAPY_DEVICE_NAME "SoapySDR device #"

/* Helpers ********************************************************************/

static QString deviceText(const QString& name, const QString& description)
{
    const QString text = name.isEmpty() ? QObject::tr("[default]") : name;
    return description.isEmpty() ? text : text + " [" + description + "]";
}

/* Shows the item with this data, without telling the receiver */
static void selectData(QComboBox* pBox, const QVariant& data, const QString& textIfMissing)
{
    const QSignalBlocker blocker(pBox);
    int i = pBox->findData(data);
    if (i < 0)
    {
        pBox->addItem(textIfMissing, data);
        i = pBox->count() - 1;
    }
    pBox->setCurrentIndex(i);
}

static QString sampleRateText(int iSampleRate)
{
    return QString::number(iSampleRate) + QObject::tr(" Hz");
}

/* Long device descriptions must not make the window wider */
static QComboBox* newDeviceBox()
{
    QComboBox* pBox = new QComboBox;
    pBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    pBox->setMinimumContentsLength(24);
    pBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return pBox;
}

/* Input tab ******************************************************************/

CInputTab::CInputTab(CRx& nrx, CSettings& Settings, CFileMenu* pFileMenu, QWidget* parent) :
    QWidget(parent), rx(nrx), Settings(Settings), pFileMenu(pFileMenu), pRigPanel(nullptr)
{
    /* Source */
    QGroupBox* pSourceBox = new QGroupBox(tr("Signal Source"));
    QHBoxLayout* pSourceLayout = new QHBoxLayout(pSourceBox);
    pSource = new QButtonGroup(this);
    const QString sources[] = { tr("Sound card"), tr("SoapySDR"), tr("File") };
    for (int i = SRC_SOUND; i <= SRC_FILE; i++)
    {
        QRadioButton* pButton = new QRadioButton(sources[i]);
        pSource->addButton(pButton, i);
        pSourceLayout->addWidget(pButton);
#ifndef USE_SOAPYSDR
        if (i == SRC_SOAPY)
            pButton->hide();
#endif
    }
    pSourceLayout->addStretch(1);
    pSource->button(SRC_SOUND)->setChecked(true);

    /* Settings of the source */
    pDeviceBox = new QGroupBox;
    QGridLayout* pGrid = new QGridLayout(pDeviceBox);
    pGrid->setColumnStretch(1, 1);

    pDeviceLabel = new QLabel(tr("Device"));
    pDevice = newDeviceBox();
    pRefresh = new QPushButton(tr("Refresh"));
    pRefresh->setToolTip(tr("Look for devices again"));
    pGrid->addWidget(pDeviceLabel, 0, 0);
    pGrid->addWidget(pDevice, 0, 1);
    pGrid->addWidget(pRefresh, 0, 2);

    pNoDevice = new QLabel(tr("No device found. Connect one and press Refresh."));
    pGrid->addWidget(pNoDevice, 1, 1, 1, 2);

    pFileLabel = new QLabel(tr("File"));
    pFileName = new QLabel;
    pFileName->setTextInteractionFlags(Qt::TextSelectableByMouse);
    pFileName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    pOpenFile = new QPushButton(tr("Open File..."));
    pCloseFile = new QPushButton(tr("Close File"));
    pGrid->addWidget(pFileLabel, 2, 0);
    pGrid->addWidget(pFileName, 2, 1);
    QHBoxLayout* pFileButtons = new QHBoxLayout;
    pFileButtons->addWidget(pOpenFile);
    pFileButtons->addWidget(pCloseFile);
    pGrid->addLayout(pFileButtons, 2, 2);

    pChannel = new QComboBox;
    for (const SChannel& c : InputChannels)
        pChannel->addItem(tr(c.name), c.id);
    pGrid->addWidget(new QLabel(tr("Channel")), 3, 0);
    pGrid->addWidget(pChannel, 3, 1);

    pSampleRateLabel = new QLabel(tr("Sample Rate"));
    pSampleRate = new QComboBox;
    for (int iSampleRate : InputSampleRates)
        pSampleRate->addItem(sampleRateText(iSampleRate), iSampleRate);
    pUpscale = new QCheckBox(tr("2:1 upscale"));
    pGrid->addWidget(pSampleRateLabel, 4, 0);
    pGrid->addWidget(pSampleRate, 4, 1);
    pGrid->addWidget(pUpscale, 4, 2);

    pDriverLabel = new QLabel(tr("Driver Settings"));
    pDriver = new QLineEdit;
    pDriver->setPlaceholderText("name=value,name=value");
    pApplyDriver = new QPushButton(tr("Apply"));
    const QString strDriver = tr("<b>Driver Settings:</b> Settings of the SoapySDR "
        "driver, as name=value separated by commas. SoapySDRUtil --probe lists the "
        "names for a device. The device is opened again with these settings.");
    pDriver->setWhatsThis(strDriver);
    pDriver->setToolTip(strDriver);
    pGrid->addWidget(pDriverLabel, 5, 0);
    pGrid->addWidget(pDriver, 5, 1);
    pGrid->addWidget(pApplyDriver, 5, 2);

    /* What the receiver uses now, and its level */
    pInUse = new QLabel;
    pInUse->setTextInteractionFlags(Qt::TextSelectableByMouse);
    pInUse->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    pLevel = new QwtThermo;
    pLevel->setOrientation(Qt::Horizontal);
    pLevel->setScalePosition(QwtThermo::TrailingScale);
    pLevel->setScale(-50.0, 0.0);
    pLevel->setAlarmEnabled(true);
    pLevel->setAlarmLevel(-12.5);
    QPalette newPalette = palette();
    newPalette.setColor(QPalette::Base, newPalette.color(QPalette::Window));
    newPalette.setColor(QPalette::ButtonText, QColor(0, 190, 0));
    newPalette.setColor(QPalette::Highlight, QColor(255, 0, 0));
    pLevel->setPalette(newPalette);
    QGridLayout* pStatus = new QGridLayout;
    pStatus->setColumnStretch(1, 1);
    pStatus->addWidget(new QLabel(tr("In use:")), 0, 0);
    pStatus->addWidget(pInUse, 0, 1);
    pStatus->addWidget(new QLabel(tr("Level [dB]")), 1, 0);
    pStatus->addWidget(pLevel, 1, 1);

    QVBoxLayout* pLayout = new QVBoxLayout(this);
    pLayout->addWidget(pSourceBox);
    pLayout->addWidget(pDeviceBox);
    pLayout->addLayout(pStatus);
    pLayout->addStretch(1);

    /* From the user */
    connect(pSource, &QButtonGroup::idClicked, this, &CInputTab::OnSource);
    connect(pDevice, SIGNAL(activated(int)), this, SLOT(OnDevice(int)));
    connect(pRefresh, &QPushButton::clicked, this, &CInputTab::OnRefresh);
    connect(pOpenFile, &QPushButton::clicked, pFileMenu, &CFileMenu::OnOpenFile);
    connect(pCloseFile, &QPushButton::clicked, pFileMenu, &CFileMenu::OnCloseFile);
    connect(pDriver, &QLineEdit::returnPressed, this, &CInputTab::OnApplyDriver);
    connect(pApplyDriver, &QPushButton::clicked, this, &CInputTab::OnApplyDriver);
    connect(pChannel, QOverload<int>::of(&QComboBox::activated), this,
        [this](int i) { emit channelSelected(pChannel->itemData(i).toInt()); });
    connect(pSampleRate, QOverload<int>::of(&QComboBox::activated), this,
        [this](int i) { emit sampleRateSelected(pSampleRate->itemData(i).toInt()); });
    connect(pUpscale, &QCheckBox::clicked, this,
        [this](bool b) { emit upscaleSelected(b ? 2 : 1); });

    /* To the receiver, which runs in the working thread */
    connect(pFileMenu, SIGNAL(soundFileChanged(QString)), &rx, SLOT(SetInputDevice(QString)));
    connect(this, SIGNAL(inputSelected(QString)), &rx, SLOT(SetInputDevice(QString)));
    connect(this, SIGNAL(channelSelected(int)), &rx, SLOT(onSoundInChannelChanged(int)));
    connect(this, SIGNAL(sampleRateSelected(int)), &rx, SLOT(onSoundInSampleRateChanged(int)));
    connect(this, SIGNAL(upscaleSelected(int)), &rx, SLOT(SetSoundSignalUpscale(int)));

    /* From the receiver */
    connect(&rx, SIGNAL(InputDeviceChanged(QString)), this, SLOT(OnInputDeviceChanged(QString)));
    connect(&rx, SIGNAL(InputChannelChanged(int)), this, SLOT(OnInputChannelChanged(int)));
    connect(&rx, SIGNAL(inputSampleRateChanged(int)), this, SLOT(OnInputSampleRateChanged(int)));
    connect(&rx, SIGNAL(soundUpscaleRatioChanged(int)), this, SLOT(OnUpscaleRatioChanged(int)));

    connect(&Timer, &QTimer::timeout, this, &CInputTab::OnTimer);

    ShowSource(SRC_SOUND);
}

#ifdef HAVE_LIBHAMLIB
void CInputTab::AddRig(CRig& rig)
{
    pRigPanel = new CRigPanel(rx, rig);
    /* below the settings of the sound card */
    static_cast<QVBoxLayout*>(layout())->insertWidget(2, pRigPanel);
    pRigPanel->setVisible(pSource->checkedId() == SRC_SOUND);
}
#endif

CInputTab::ESource CInputTab::SourceOf(const QString& name) const
{
    if (name.startsWith(SOAPY_DEVICE_NAME))
        return SRC_SOAPY;
    if (name.isEmpty())
        return SRC_SOUND;
    for (const SDevice& d : devices)
        if (d.name == name)
            return d.source;
    return SRC_FILE; /* also the address of an RSCI or MDI source */
}

void CInputTab::Enumerate()
{
    vector<string> names, descriptions;
    string def;

    QApplication::setOverrideCursor(Qt::WaitCursor);
    rx.EnumerateInputs(names, descriptions, def);
    QApplication::restoreOverrideCursor();

    devices.clear();
    for (size_t i = 0; i < names.size(); i++)
    {
        /* the file driver lists the files used before */
        if (descriptions[i] == "file")
            continue;
        const QString name = QString::fromStdString(names[i]);
        devices.push_back({ name, QString::fromStdString(descriptions[i]),
                            name.startsWith(SOAPY_DEVICE_NAME) ? SRC_SOAPY : SRC_SOUND });
    }
    defaultInput = QString::fromStdString(def);
}

void CInputTab::FillDevices(ESource source)
{
    const QSignalBlocker blocker(pDevice);
    pDevice->clear();
    for (const SDevice& d : devices)
        if (d.source == source)
        {
            /* SoapySDR gives all it knows: show the label, the rest as a tooltip */
            const QRegularExpressionMatch label =
                QRegularExpression("(?:^|, *)label=([^,]*)").match(d.description);
            const bool bLabel = source == SRC_SOAPY && label.hasMatch();
            pDevice->addItem(deviceText(d.name, bLabel ? label.captured(1) : d.description), d.name);
            pDevice->setItemData(pDevice->count() - 1, d.description, Qt::ToolTipRole);
        }
    if (SourceOf(currentInput) == source)
        selectData(pDevice, currentInput, deviceText(currentInput, QString()));
    else
        pDevice->setCurrentIndex(-1);
    pDevice->setEnabled(pDevice->count() > 0);
}

void CInputTab::ShowSource(ESource source)
{
    pSource->button(source)->setChecked(true);
    pDeviceBox->setTitle(pSource->button(source)->text());

    const bool bFile = source == SRC_FILE, bSoapy = source == SRC_SOAPY;
    if (!bFile)
        FillDevices(source);
    pDeviceLabel->setVisible(!bFile);
    pDevice->setVisible(!bFile);
    pRefresh->setVisible(!bFile);
    pNoDevice->setVisible(!bFile && pDevice->count() == 0);
    pFileLabel->setVisible(bFile);
    pFileName->setVisible(bFile);
    pOpenFile->setVisible(bFile);
    pCloseFile->setVisible(bFile);
    pSampleRateLabel->setVisible(!bFile); /* a file has its own */
    pSampleRate->setVisible(!bFile);
    pDriverLabel->setVisible(bSoapy);
    pDriver->setVisible(bSoapy);
    pApplyDriver->setVisible(bSoapy);
    if (pRigPanel != nullptr)
        pRigPanel->setVisible(source == SRC_SOUND);
}

void CInputTab::OnSource(int id)
{
    const ESource source = ESource(id);
    ShowSource(source);
    if (source == SRC_FILE || SourceOf(currentInput) == source)
        return; /* a file has to be opened first */

    /* Use the last device of this kind, else the default or the first one */
    int i = pDevice->findData(lastDevice[source]);
    if (i < 0)
        i = pDevice->findData(defaultInput);
    if (i < 0 && pDevice->count() > 0)
        i = 0;
    if (i >= 0)
    {
        pDevice->setCurrentIndex(i);
        OnDevice(i);
    }
}

void CInputTab::OnDevice(int i)
{
    emit inputSelected(pDevice->itemData(i).toString());
}

void CInputTab::OnRefresh()
{
    Enumerate();
    ShowSource(ESource(pSource->checkedId()));
}

void CInputTab::OnApplyDriver()
{
    /* read by the driver when the input is selected */
    Settings.Put("FrontEnd", "sdr-config", pDriver->text().trimmed().toStdString());
    if (SourceOf(currentInput) == SRC_SOAPY)
        emit inputSelected(currentInput);
}

void CInputTab::OnInputDeviceChanged(QString name)
{
    currentInput = name;
    Enumerate();
    const ESource source = SourceOf(name);
    if (source != SRC_FILE)
        lastDevice[source] = name;
    pDriver->setText(QString::fromStdString(Settings.Get("FrontEnd", "sdr-config", string())));
    pFileName->setText(source == SRC_FILE ? name : tr("No file open"));
    pFileName->setToolTip(pFileName->text());
    pCloseFile->setEnabled(source == SRC_FILE);
    pInUse->setText(source == SRC_FILE ? QFileInfo(name).fileName() : deviceText(name, QString()));
    ShowSource(source);
}

void CInputTab::OnInputChannelChanged(int iChannel)
{
    selectData(pChannel, iChannel, QString::number(iChannel));
}

void CInputTab::OnInputSampleRateChanged(int iSampleRate)
{
    selectData(pSampleRate, iSampleRate, sampleRateText(iSampleRate));
}

void CInputTab::OnUpscaleRatioChanged(int iRatio)
{
    pUpscale->setChecked(iRatio == 2);
}

void CInputTab::OnTimer()
{
    CParameter& Parameters = *rx.GetParameters();
    Parameters.Lock();
    const _REAL rLevel = Parameters.GetIFSignalLevel();
    Parameters.Unlock();
    pLevel->setValue(rLevel);
}

void CInputTab::showEvent(QShowEvent*)
{
    OnTimer();
    Timer.start(GUI_CONTROL_UPDATE_TIME);
}

void CInputTab::hideEvent(QHideEvent*)
{
    Timer.stop();
}

/* Output tab *****************************************************************/

COutputTab::COutputTab(CRx& nrx, QWidget* parent) : QWidget(parent), rx(nrx)
{
    /* Device */
    QGroupBox* pDeviceBox = new QGroupBox(tr("Audio Output"));
    QGridLayout* pGrid = new QGridLayout(pDeviceBox);
    pGrid->setColumnStretch(1, 1);
    pDevice = newDeviceBox();
    QPushButton* pRefresh = new QPushButton(tr("Refresh"));
    pRefresh->setToolTip(tr("Look for devices again"));
    pGrid->addWidget(new QLabel(tr("Device")), 0, 0);
    pGrid->addWidget(pDevice, 0, 1);
    pGrid->addWidget(pRefresh, 0, 2);

    pChannel = new QComboBox;
    for (const SChannel& c : OutputChannels)
        pChannel->addItem(tr(c.name), c.id);
    pGrid->addWidget(new QLabel(tr("Channel")), 1, 0);
    pGrid->addWidget(pChannel, 1, 1);

    pSampleRate = new QComboBox;
    for (int iSampleRate : OutputSampleRates)
        pSampleRate->addItem(sampleRateText(iSampleRate), iSampleRate);
    pGrid->addWidget(new QLabel(tr("Sample Rate")), 2, 0);
    pGrid->addWidget(pSampleRate, 2, 1);

    /* Sound */
    QGroupBox* pSoundBox = new QGroupBox(tr("Sound"));
    QGridLayout* pSound = new QGridLayout(pSoundBox);
    pSound->setColumnStretch(1, 1);
    pVolume = new QSlider(Qt::Horizontal);
    pVolume->setRange(0, 24);
    pVolume->setPageStep(3);
    pVolume->setToolTip(tr("Audio output gain (0 to +24 dB)"));
    pVolumeValue = new QLabel;
    pVolumeValue->setMinimumWidth(pVolumeValue->fontMetrics().horizontalAdvance("+24 dB "));
    pSound->addWidget(new QLabel(tr("Volume")), 0, 0);
    pSound->addWidget(pVolume, 0, 1);
    pSound->addWidget(pVolumeValue, 0, 2);
    pMute = new QCheckBox(tr("Mute Audio"));
    pMute->setWhatsThis(
        tr("<b>Mute Audio:</b> The audio can be muted by "
           "checking this box. The reaction of checking or unchecking this box "
           "is delayed by approx. 1 second due to the audio buffers."));
    pReverb = new QCheckBox(tr("Reverberation"));
    pReverb->setWhatsThis(
        tr("<b>Reverberation Effect:</b> If this check box is checked, a "
           "reverberation effect is applied each time an audio drop-out occurs. "
           "With this effect it is possible to mask short drop-outs."));
    pSound->addWidget(pMute, 1, 0, 1, 3);
    pSound->addWidget(pReverb, 2, 0, 1, 3);

    /* Recording */
    QGroupBox* pRecordingBox = new QGroupBox(tr("Recording"));
    QVBoxLayout* pRecording = new QVBoxLayout(pRecordingBox);
    pSaveWave = new QCheckBox(tr("Save Audio as WAV"));
    pSaveWave->setWhatsThis(
        tr("<b>Save Audio as WAV:</b> Save the audio signal "
           "as stereo, 16-bit, 48 kHz sample rate PCM wave file. Checking this "
           "box will let the user choose a file name for the recording."));
    pRecording->addWidget(pSaveWave);

    QVBoxLayout* pLayout = new QVBoxLayout(this);
    pLayout->addWidget(pDeviceBox);
    pLayout->addWidget(pSoundBox);
    pLayout->addWidget(pRecordingBox);
    pLayout->addStretch(1);

    /* From the user */
    connect(pDevice, QOverload<int>::of(&QComboBox::activated), this,
        [this](int i) { emit outputSelected(pDevice->itemData(i).toString()); });
    connect(pRefresh, &QPushButton::clicked, this, &COutputTab::OnRefresh);
    connect(pChannel, QOverload<int>::of(&QComboBox::activated), this,
        [this](int i) { emit channelSelected(EOutChanSel(pChannel->itemData(i).toInt())); });
    connect(pSampleRate, QOverload<int>::of(&QComboBox::activated), this,
        [this](int i) { emit sampleRateSelected(pSampleRate->itemData(i).toInt()); });
    connect(pVolume, &QSlider::valueChanged, this, &COutputTab::OnVolume);
    connect(pMute, &QCheckBox::clicked, this, [this](bool b) { rx.MuteAudio(b); });
    connect(pReverb, &QCheckBox::clicked, this, [this](bool b) { rx.SetReverberationEffect(b); });
    connect(pSaveWave, &QCheckBox::clicked, this, &COutputTab::OnSaveWave);

    /* To the receiver, which runs in the working thread */
    connect(this, SIGNAL(outputSelected(QString)), &rx, SLOT(SetOutputDevice(QString)));
    connect(this, SIGNAL(channelSelected(EOutChanSel)), &rx, SLOT(onSoundOutChannelChanged(EOutChanSel)));
    connect(this, SIGNAL(sampleRateSelected(int)), &rx, SLOT(onSoundOutSampleRateChanged(int)));

    /* From the receiver */
    connect(&rx, SIGNAL(OutputDeviceChanged(QString)), this, SLOT(OnOutputDeviceChanged(QString)));
    connect(&rx, SIGNAL(OutputChannelChanged(int)), this, SLOT(OnOutputChannelChanged(int)));
    connect(&rx, SIGNAL(outputSampleRateChanged(int)), this, SLOT(OnOutputSampleRateChanged(int)));
}

COutputTab::~COutputTab()
{
    if (rx.isWriteWaveFile())
        rx.StopWriteWaveFile();
}

void COutputTab::showEvent(QShowEvent*)
{
    {
        const QSignalBlocker blocker(pVolume);
        pVolume->setValue(rx.GetAudioGain());
    }
    pVolumeValue->setText(QString("+%1 dB").arg(rx.GetAudioGain()));
    pMute->setChecked(rx.isAudioMuted());
    pReverb->setChecked(rx.GetReverbEffect());
    pSaveWave->setChecked(rx.isWriteWaveFile());
}

void COutputTab::OnRefresh()
{
    OnOutputDeviceChanged(QString::fromStdString(rx.GetOutputDevice()));
}

void COutputTab::OnOutputDeviceChanged(QString name)
{
    vector<string> names, descriptions;
    string def;
    rx.EnumerateOutputs(names, descriptions, def);

    const QSignalBlocker blocker(pDevice);
    pDevice->clear();
    for (size_t i = 0; i < names.size(); i++)
    {
        const QString n = QString::fromStdString(names[i]);
        pDevice->addItem(deviceText(n, QString::fromStdString(descriptions[i])), n);
    }
    selectData(pDevice, name, deviceText(name, QString()));
}

void COutputTab::OnOutputChannelChanged(int iChannel)
{
    selectData(pChannel, iChannel, QString::number(iChannel));
}

void COutputTab::OnOutputSampleRateChanged(int iSampleRate)
{
    selectData(pSampleRate, iSampleRate, sampleRateText(iSampleRate));
}

void COutputTab::OnVolume(int iDb)
{
    rx.SetAudioGain(iDb);
    pVolumeValue->setText(QString("+%1 dB").arg(iDb));
}

void COutputTab::OnSaveWave(bool bChecked)
{
    if (!bChecked)
    {
        rx.StopWriteWaveFile();
        return;
    }
    const QString strFileName =
        QFileDialog::getSaveFileName(this, tr("Save Audio"), "DreamOut.wav", tr("Wav (*.wav)"));
    if (strFileName.isEmpty())
        pSaveWave->setChecked(false); /* cancelled */
    else
        rx.StartWriteWaveFile(strFileName.toLocal8Bit().constData());
}
