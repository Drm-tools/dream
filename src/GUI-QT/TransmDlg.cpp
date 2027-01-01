/******************************************************************************\
 * Technische Universitaet Darmstadt, Institut fuer Nachrichtentechnik
 * Copyright (c) 2001
 *
 * Author(s):
 *	Volker Fischer
 *
 * Description:
 *
 *
 ******************************************************************************
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program; if not, write to the Free Software Foundation, Inc.,
 * 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA
 *
\******************************************************************************/

#include "TransmDlg.h"
#ifdef HAVE_DRTV_TX
#include "VideoTxPanel.h"
#endif
#include "SoundCardSelMenu.h"
#include <QCloseEvent>
#include <QSignalBlocker>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QSpinBox>
#include <QTreeWidget>
#include <QFileDialog>
#include <QMessageBox>
#include <QStatusBar>
#include <QTextEdit>
#include <QProgressBar>
#include <QHeaderView>
#include <QScrollArea>
#include <QWhatsThis>
#include "../main-Qt/ctx.h"
#ifdef HAVE_SDR_TX
#include "SoapyTxDlg.h"
#include "../sound/SoapyTx.h"
#endif

TransmDialog::TransmDialog(CTx& ntx, QWidget* parent)
	:
    CWindow(parent, *ntx.GetSettings(), "Transmit"),
    tx(ntx),
	vecstrTextMessage(1) /* 1 for new text */,
    pAACCodecDlg(nullptr),pOpusCodecDlg(nullptr), pSysTray(nullptr),
	pActionStartStop(nullptr), bIsStarted(false),
	iIDCurrentText(0), iServiceDescr(0),
	bCloseRequested(false), iButtonCodecState(0)
{
	setupUi(this);
    // Keep service controls reachable on short screens and at high DPI.
    auto *scroll = new QScrollArea(this);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(takeCentralWidget());
    setCentralWidget(scroll);
#if QWT_VERSION < 0x060100
    ProgrInputLevel->setScalePosition(QwtThermo::BottomScale);
    ProgrInputLevelR->setScalePosition(QwtThermo::BottomScale);
#else
    ProgrInputLevel->setScalePosition(QwtThermo::LeadingScale);
    ProgrInputLevelR->setScalePosition(QwtThermo::LeadingScale);
#endif

	/* Load transmitter settings */
    tx.LoadSettings();

	/* Set help text for the controls */
	AddWhatsThisHelp();

	/* Init controls with default settings */
	ButtonStartStop->setText(tr("&Start"));
	OnButtonClearAllText();
	UpdateMSCProtLevCombo();

	/* Init progress bar for input signal level */
#if QWT_VERSION < 0x060100
	ProgrInputLevel->setRange(-50.0, 0.0);
    ProgrInputLevel->setOrientation(Qt::Horizontal, QwtThermo::BottomScale);
	ProgrInputLevelR->setRange(-50.0, 0.0);
    ProgrInputLevelR->setOrientation(Qt::Horizontal, QwtThermo::BottomScale);
#else
	ProgrInputLevel->setScale(-50.0, 0.0);
    ProgrInputLevel->setOrientation(Qt::Horizontal);
    ProgrInputLevel->setScalePosition(QwtThermo::LeadingScale);
	ProgrInputLevelR->setScale(-50.0, 0.0);
    ProgrInputLevelR->setOrientation(Qt::Horizontal);
    ProgrInputLevelR->setScalePosition(QwtThermo::LeadingScale);
#endif
	ProgrInputLevel->setAlarmLevel(-5.0);
	ProgrInputLevelR->setAlarmLevel(-5.0);
#if QWT_VERSION < 0x060000
	ProgrInputLevel->setAlarmColor(QColor(255, 0, 0));
	ProgrInputLevel->setFillColor(QColor(0, 190, 0));
	ProgrInputLevelR->setAlarmColor(QColor(255, 0, 0));
	ProgrInputLevelR->setFillColor(QColor(0, 190, 0));
#else
	QPalette newPalette = palette();
	newPalette.setColor(QPalette::Base, newPalette.color(QPalette::Window));
	newPalette.setColor(QPalette::ButtonText, QColor(0, 190, 0));
	newPalette.setColor(QPalette::Highlight,  QColor(255, 0, 0));
	ProgrInputLevel->setPalette(newPalette);
	ProgrInputLevelR->setPalette(newPalette);
#endif

	/* Init progress bar for current transmitted picture */
	ProgressBarCurPict->setRange(0, 100);
	ProgressBarCurPict->setValue(0);
	TextLabelCurPict->setText("");

	/* Output mode (real valued, I / Q or E / P) */
    switch (tx.GetIQOutput())
	{
	case CTransmitData::OF_REAL_VAL:
		RadioButtonOutReal->setChecked(true);
		break;

	case CTransmitData::OF_IQ_POS:
		RadioButtonOutIQPos->setChecked(true);
		break;

	case CTransmitData::OF_IQ_NEG:
		RadioButtonOutIQNeg->setChecked(true);
		break;

	case CTransmitData::OF_EP:
		RadioButtonOutEP->setChecked(true);
		break;
	}

	/* Output High Quality I/Q */
    CheckBoxHighQualityIQ->setEnabled(tx.GetIQOutput() != CTransmitData::OF_REAL_VAL);
    CheckBoxHighQualityIQ->setChecked(tx.isHighQualityIQ());

	/* Output Amplified */
    CheckBoxAmplifiedOutput->setEnabled(tx.GetIQOutput() != CTransmitData::OF_EP);
    CheckBoxAmplifiedOutput->setChecked(tx.isOutputAmplified());

	/* Don't lock the Parameter object since the working thread is stopped */
    CParameter& Parameters = *tx.GetParameters();

	/* Transmission of current time */
	switch (Parameters.eTransmitCurrentTime)
	{
	case CParameter::CT_OFF:
		RadioButtonCurTimeOff->setChecked(true);
		break;

	case CParameter::CT_LOCAL:
		RadioButtonCurTimeLocal->setChecked(true);
		break;

	case CParameter::CT_UTC:
		RadioButtonCurTimeUTC->setChecked(true);
		break;

	case CParameter::CT_UTC_OFFSET:
		RadioButtonCurTimeUTCOffset->setChecked(true);
	}

	/* Robustness mode */
	switch (Parameters.GetWaveMode())
	{
	case RM_ROBUSTNESS_MODE_A:
		RadioButtonRMA->setChecked(true);
		break;

	case RM_ROBUSTNESS_MODE_B:
		RadioButtonRMB->setChecked(true);
		break;

	case RM_ROBUSTNESS_MODE_C:
		RadioButtonBandwidth45->setEnabled(false);
		RadioButtonBandwidth5->setEnabled(false);
		RadioButtonBandwidth9->setEnabled(false);
		RadioButtonBandwidth18->setEnabled(false);
		RadioButtonRMC->setChecked(true);
		break;

	case RM_ROBUSTNESS_MODE_D:
		RadioButtonBandwidth45->setEnabled(false);
		RadioButtonBandwidth5->setEnabled(false);
		RadioButtonBandwidth9->setEnabled(false);
		RadioButtonBandwidth18->setEnabled(false);
		RadioButtonRMD->setChecked(true);
		break;

    case RM_ROBUSTNESS_MODE_E:
        break;

	case RM_NO_MODE_DETECTED:
		break;
	}

	/* Bandwidth */
	switch (Parameters.GetSpectrumOccup())
	{
	case SO_0:
		RadioButtonBandwidth45->setChecked(true);
		break;

	case SO_1:
		RadioButtonBandwidth5->setChecked(true);
		break;

	case SO_2:
		RadioButtonBandwidth9->setChecked(true);
		break;

	case SO_3:
		RadioButtonBandwidth10->setChecked(true);
		break;

	case SO_4:
		RadioButtonBandwidth18->setChecked(true);
		break;

	case SO_5:
		RadioButtonBandwidth20->setChecked(true);
		break;
	}

	/* MSC interleaver mode */
	ComboBoxMSCInterleaver->insertItem(0, tr("2 s (Long Interleaving)"));
	ComboBoxMSCInterleaver->insertItem(1, tr("400 ms (Short Interleaving)"));

	switch (Parameters.eSymbolInterlMode)
	{
	case CParameter::SI_LONG:
		ComboBoxMSCInterleaver->setCurrentIndex(0);
		break;

	case CParameter::SI_SHORT:
		ComboBoxMSCInterleaver->setCurrentIndex(1);
		break;
	}

	/* MSC Constellation Scheme */
	ComboBoxMSCConstellation->insertItem(0, tr("SM 16-QAM"));
	ComboBoxMSCConstellation->insertItem(1, tr("SM 64-QAM"));

// These modes should not be used right now, TODO
// DF: I reenabled those, because it seems to work, at least with dream
	ComboBoxMSCConstellation->insertItem(2, tr("HMsym 64-QAM"));
	ComboBoxMSCConstellation->insertItem(3, tr("HMmix 64-QAM"));

	switch (Parameters.eMSCCodingScheme)
	{
	case CS_1_SM:
		break;

	case CS_2_SM:
		ComboBoxMSCConstellation->setCurrentIndex(0);
		break;

	case CS_3_SM:
		ComboBoxMSCConstellation->setCurrentIndex(1);
		break;

	case CS_3_HMSYM:
		ComboBoxMSCConstellation->setCurrentIndex(2);
		break;

	case CS_3_HMMIX:
		ComboBoxMSCConstellation->setCurrentIndex(3);
		break;
	}

	/* SDC Constellation Scheme */
	ComboBoxSDCConstellation->insertItem(0, tr("4-QAM"));
	ComboBoxSDCConstellation->insertItem(1, tr("16-QAM"));

	switch (Parameters.eSDCCodingScheme)
	{
	case CS_1_SM:
		ComboBoxSDCConstellation->setCurrentIndex(0);
		break;

	case CS_2_SM:
		ComboBoxSDCConstellation->setCurrentIndex(1);
		break;

	case CS_3_SM:
	case CS_3_HMSYM:
	case CS_3_HMMIX:
		break;
	}


	/* Service parameters --------------------------------------------------- */
	/* Service label */
	CService& Service = Parameters.Service[0]; // TODO
	QString label = QString::fromUtf8(Service.strLabel.c_str());
	LineEditServiceLabel->setText(label);

	/* Service ID */
    LineEditServiceID->setText(QString().setNum(int(Service.iServiceID), 16));


	int i;
	/* Language */
	for (i = 0; i < LEN_TABLE_LANGUAGE_CODE; i++)
		ComboBoxLanguage->insertItem(i, strTableLanguageCode[i].c_str());

	ComboBoxLanguage->setCurrentIndex(Service.iLanguage);

	/* Program type */
	for (i = 0; i < LEN_TABLE_PROG_TYPE_CODE; i++)
		ComboBoxProgramType->insertItem(i, strTableProgTypCod[i].c_str());

	/* Service description */
	iServiceDescr = Service.iServiceDescr;
	ComboBoxProgramType->setCurrentIndex(iServiceDescr);

	/* Sound card IF */
    LineEditSndCrdIF->setText(QString().number(tx.GetCarrierOffset(), 'f', 2));

	/* Clear list box for file names */
	OnButtonClearAllFileNames();

	/* Disable other three services */
	TabWidgetServices->setTabEnabled(1, false);
	TabWidgetServices->setTabEnabled(2, false);
	TabWidgetServices->setTabEnabled(3, false);
	CheckBoxEnableService->setChecked(true);
	CheckBoxEnableService->setEnabled(false);

	/* Setup audio codec check boxes */
	switch (Service.AudioParam.eAudioCoding)
	{
	case CAudioParam::AC_AAC:
		RadioButtonAAC->setChecked(true);
        ShowButtonCodec(true, 1); /* the AAC options: channels, sampling rate, SBR */
		break;

	case CAudioParam::AC_OPUS:
		RadioButtonOPUS->setChecked(true);
		ShowButtonCodec(true, 1);
		break;

	case CAudioParam::AC_xHE_AAC:
		RadioButtonXHEAAC->setChecked(true);
		CheckBoxXHEStereo->setEnabled(true);
		CheckBoxXHEStereo->setChecked(Service.AudioParam.eAudioMode != CAudioParam::AM_MONO);
		ShowButtonCodec(true, 1);
		break;

	default:
        ShowButtonCodec(false, 1);
		break;
	}
    if (!tx.CanEncode(CAudioParam::AC_xHE_AAC)) {
		RadioButtonXHEAAC->setText(tr("No xHE-AAC Codec"));
		RadioButtonXHEAAC->setToolTip(tr("Requires fdk-xhe-aac or FAAC with USAC encoding enabled"));
		RadioButtonXHEAAC->setEnabled(false);
		CheckBoxXHEStereo->setEnabled(false);
	}
    if (!tx.CanEncode(CAudioParam::AC_AAC)) {
		RadioButtonAAC->setText(tr("No DRM capable AAC Codec"));
		RadioButtonAAC->setToolTip(tr("see http://drm.sourceforge.net"));
		RadioButtonAAC->setEnabled(false);
		//RadioButtonAAC->hide();
	}
    if (!tx.CanEncode(CAudioParam::AC_OPUS)) {
		RadioButtonOPUS->setText(tr("No Opus Codec"));
		RadioButtonOPUS->setToolTip(tr("see http://drm.sourceforge.net"));
		RadioButtonOPUS->setEnabled(false);
		//RadioButtonOPUS->hide();
	}
    if (!tx.CanEncode(CAudioParam::AC_AAC)
        && !tx.CanEncode(CAudioParam::AC_xHE_AAC)
        && !tx.CanEncode(CAudioParam::AC_OPUS)) {
		/* Let this service be an data service */
		CheckBoxEnableAudio->setChecked(false);
		CheckBoxEnableAudio->setEnabled(false);
		EnableAudio(false);
		CheckBoxEnableData->setChecked(true);
		EnableData(true);
	}
	else {
		/* Let this service be an audio service for initialization */
		/* Set audio enable check box */
		CheckBoxEnableAudio->setChecked(true);
		EnableAudio(true);
		CheckBoxEnableData->setChecked(false);
		EnableData(false);
	}

	/* Add example text message at startup ---------------------------------- */
	/* Activate text message */
	EnableTextMessage(true);
	CheckBoxEnableTextMessage->setChecked(true);

	/* Add example text in internal container */
	vecstrTextMessage.Add(
		tr("Dream DRM Transmitter\x0B\x0AThis is a test transmission").toUtf8().constData());

	/* Insert item in combo box, display text and set item to our text */
	ComboBoxTextMessage->insertItem(1, QString().setNum(1));
	ComboBoxTextMessage->setCurrentIndex(1);

	/* Update the TextEdit with the default text */
	OnComboBoxTextMessageActivated(1);

	/* Now make sure that the text message flag is activated in global struct */
	Service.AudioParam.bTextflag = true;


	/* Set check box remove path */
	CheckBoxRemovePath->setChecked(true);
	OnToggleCheckBoxRemovePath(true);


	/* Set Menu ***************************************************************/
    CFileMenu* pFileMenu = new CFileMenu(tx, this, menu_Settings);

    soundMenu = new CSoundCardSelMenu(tx, pFileMenu, this);
    menu_Settings->addMenu(soundMenu);
#ifdef HAVE_SDR_TX
    sdrButton = new SoapyTxButton(tx, this);
    statusBar()->addPermanentWidget(sdrButton->levelControls(), 1);
    statusBar()->addPermanentWidget(sdrButton);

    // Route all entry points through the same dialog and TX interlock.
    auto sdrAction = menu_Settings->addAction(tr("SDR output…"));
    menu_Settings->addAction(tr("TX spectrum…"), sdrButton, &SoapyTxButton::showSpectrum);
    connect(sdrAction, &QAction::triggered, sdrButton, &QPushButton::click);
    connect(menu_Settings, &QMenu::aboutToShow, this, [this, sdrAction] {
        sdrAction->setEnabled(!tx.isRunning());
    });
    auto outputRow = new QHBoxLayout;
    outputLabel = new QLabel(tabOutput);
    outputLabel->setTextFormat(Qt::PlainText);
    outputLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto configure = new QPushButton(tr("SDR output…"), tabOutput);
    connect(configure, &QPushButton::clicked, sdrButton, &QPushButton::click);
    outputRow->addWidget(outputLabel, 1);
    outputRow->addWidget(configure);
    verticalLayout_3->insertLayout(0, outputRow);

    connect(sdrButton,&QPushButton::clicked,this,&TransmDialog::updateOutput);
#endif

	connect(actionAbout_Dream, &QAction::triggered, &AboutDlg, &QDialog::show);
	connect(actionWhats_This, &QAction::triggered, this, &TransmDialog::OnWhatsThis);

	/* Connections ---------------------------------------------------------- */
	/* Push buttons */
	connect(ButtonStartStop, &QPushButton::clicked,
			this, &TransmDialog::OnButtonStartStop);

	connect(ButtonCodec, &QPushButton::clicked,
			this, &TransmDialog::OnButtonCodec);

	connect(PushButtonAddText, &QPushButton::clicked,
			this, &TransmDialog::OnPushButtonAddText);

	connect(PushButtonClearAllText, &QPushButton::clicked,
			this, &TransmDialog::OnButtonClearAllText);

	connect(PushButtonAddFile, &QPushButton::clicked,
			this, &TransmDialog::OnPushButtonAddFileName);

	connect(PushButtonClearAllFileNames, &QPushButton::clicked,
			this, &TransmDialog::OnButtonClearAllFileNames);

	/* Check boxes */
	connect(CheckBoxXHEStereo, &QCheckBox::toggled,
			this, &TransmDialog::OnCheckBoxXHEStereo);

	connect(CheckBoxHighQualityIQ, &QCheckBox::toggled,
			this, &TransmDialog::OnToggleCheckBoxHighQualityIQ);

	connect(CheckBoxAmplifiedOutput, &QCheckBox::toggled,
			this, &TransmDialog::OnToggleCheckBoxAmplifiedOutput);

	connect(CheckBoxEnableTextMessage, &QCheckBox::toggled,
			this, &TransmDialog::OnToggleCheckBoxEnableTextMessage);

	connect(CheckBoxEnableAudio, &QCheckBox::toggled,
			this, &TransmDialog::OnToggleCheckBoxEnableAudio);

	connect(CheckBoxEnableData, &QCheckBox::toggled,
			this, &TransmDialog::OnToggleCheckBoxEnableData);

	connect(CheckBoxRemovePath, &QCheckBox::toggled,
			this, &TransmDialog::OnToggleCheckBoxRemovePath);


	/* Combo boxes */
	connect(ComboBoxMSCInterleaver, &QComboBox::activated,
			this, &TransmDialog::OnComboBoxMSCInterleaverActivated);

	connect(ComboBoxMSCConstellation, &QComboBox::activated,
			this, &TransmDialog::OnComboBoxMSCConstellationActivated);

	connect(ComboBoxSDCConstellation, &QComboBox::activated,
			this, &TransmDialog::OnComboBoxSDCConstellationActivated);

	connect(ComboBoxLanguage, &QComboBox::activated,
			this, &TransmDialog::OnComboBoxLanguageActivated);

	connect(ComboBoxProgramType, &QComboBox::activated,
			this, &TransmDialog::OnComboBoxProgramTypeActivated);

	connect(ComboBoxTextMessage, &QComboBox::activated,
			this, &TransmDialog::OnComboBoxTextMessageActivated);

	connect(ComboBoxMSCProtLev, &QComboBox::activated,
			this, &TransmDialog::OnComboBoxMSCProtLevActivated);


	/* Button groups */
	connect(ButtonGroupRobustnessMode, &QButtonGroup::idClicked,
			this, &TransmDialog::OnRadioRobustnessMode);
	connect(ButtonGroupBandwidth, &QButtonGroup::idClicked,
			this, &TransmDialog::OnRadioBandwidth);
	connect(ButtonGroupOutput, &QButtonGroup::idClicked,
			this, &TransmDialog::OnRadioOutput);
	connect(ButtonGroupCodec, &QButtonGroup::idClicked,
			this, &TransmDialog::OnRadioCodec);
	connect(ButtonGroupCurrentTime, &QButtonGroup::idClicked,
			this, &TransmDialog::OnRadioCurrentTime);

	/* Line edits */
    connect(LineEditServiceLabel, &QLineEdit::textChanged,
            this, &TransmDialog::OnTextChangedServiceLabel);

    connect(LineEditServiceID, &QLineEdit::textChanged,
            this, &TransmDialog::OnTextChangedServiceID);

    connect(LineEditSndCrdIF, &QLineEdit::textChanged,
            this, &TransmDialog::OnTextChangedSndCrdIF);


	/* Timers */
    connect(&Timer, &QTimer::timeout, this, &TransmDialog::OnTimer);
    connect(&TimerStop, &QTimer::timeout, this, &TransmDialog::OnTimerStop);

    /* System tray setup */
    pSysTray = CSysTray::Create(reinterpret_cast<QWidget*>(this),
        SLOT(OnSysTrayActivated(QSystemTrayIcon::ActivationReason)),
        nullptr, ":/icons/MainIconTx.svg");
	pActionStartStop = CSysTray::AddAction(pSysTray,
        ButtonStartStop->text(), reinterpret_cast<QObject*>(this), SLOT(OnButtonStartStop()));
	CSysTray::AddSeparator(pSysTray);
    CSysTray::AddAction(pSysTray, tr("&Exit"), reinterpret_cast<QObject*>(this), SLOT(close()));
	CSysTray::SetToolTip(pSysTray, QString(), tr("Stopped"));

	/* Set timer for real-time controls */
	Timer.start(GUI_CONTROL_UPDATE_TIME);
    TimerStop.setSingleShot(true);
    initModeE();
    EnableAllControlsForSet();
}

TransmDialog::~TransmDialog()
{
	/* Destroy codec dialog if exist */
    if (pAACCodecDlg)
        delete pAACCodecDlg;
    if (pOpusCodecDlg)
        delete pOpusCodecDlg;
}

void TransmDialog::closeEvent(QCloseEvent* ce)
{
	bCloseRequested = true;
	if (bIsStarted)
	{
		OnButtonStartStop();
		ce->ignore();
	}
	else {
		CSysTray::Destroy(&pSysTray);

		/* Stop transmitter */
		if (bIsStarted)
            tx.Stop();

		/* Restore the service description, may
		   have been reset by data service */
        CParameter& Parameters = *tx.GetParameters();
		Parameters.Lock();
		CService& Service = Parameters.Service[0]; // TODO
		Service.iServiceDescr = iServiceDescr;

		/* Save transmitter settings */
        tx.SaveSettings();
		Parameters.Unlock();

		ce->accept();
	}
}

void TransmDialog::OnWhatsThis()
{
	QWhatsThis::enterWhatsThisMode();
}

void TransmDialog::OnSysTrayActivated(QSystemTrayIcon::ActivationReason reason)
{
	if (reason == QSystemTrayIcon::Trigger
#if QT_VERSION < 0x050000
		|| reason == QSystemTrayIcon::DoubleClick
#endif
	)
	{
		const Qt::WindowStates ws = windowState();
		if (ws & Qt::WindowMinimized)
			setWindowState((ws & ~Qt::WindowMinimized) | Qt::WindowActive);
		else
			toggleVisibility();
	}
}

void TransmDialog::OnTimer()
{
#ifdef HAVE_SDR_TX
    sdrButton->refresh();
#endif
    if (bIsStarted && !TimerStop.isActive() && !tx.isRunning()) {
        const auto error = tx.GetLastError();
        OnTimerStop();
        if (!error.empty())
            QMessageBox::warning(this, tr("Transmitter stopped"), QString::fromStdString(error));
        else if (tx.isModeE() && !tx.modeEOptions().iqFile.empty())
            statusBar()->showMessage(tr("Saved %1").arg(iqPath->text()),8000);
        return;
    }
	/* Set value for input level meter (only in "start" mode) */
	if (bIsStarted)
	{
		ProgrInputLevel->setValue(tx.GetLevelMeterLeft());
		ProgrInputLevelR->setValue(tx.GetLevelMeterRight());

		string strCPictureName;
        _REAL rCPercent = 0.0;

		/* Activate progress bar for slide show pictures only if current state
		   can be queried and if data service is active
		   (check box is checked) */
#ifdef HAVE_DRTV_TX
        if (tx.modeEOptions().video.enabled()) {
            videoPanel->refresh(tx.modeEOptions().video);
            return;
        }
#endif
        if (tx.isModeE()) return;
        if (tx.GetTransmissionStatus(strCPictureName, rCPercent) && CheckBoxEnableData->isChecked())
		{
			/* Enable controls */
			ProgressBarCurPict->setEnabled(true);
			TextLabelCurPict->setEnabled(true);

			/* We want to file name, not the complete path -> "QFileInfo" */
			QFileInfo FileInfo(strCPictureName.c_str());

			/* Show current file name and percentage */
			TextLabelCurPict->setText(FileInfo.fileName());
			ProgressBarCurPict->setValue((int) (rCPercent * 100)); /* % */
		}
		else
		{
			/* Disable controls */
			ProgressBarCurPict->setEnabled(false);
			TextLabelCurPict->setEnabled(false);
		}
	}
}

void TransmDialog::OnTimerStop()
{
    if (tx.isRunning())
	{
        cerr << "transmitter thread is running on timer stop - retrying" << endl;
        /* Request a transmitter stop */
        tx.Stop();

        /* Start the timer for polling the thread state */
        TimerStop.start(50);
        return;
    }

    bIsStarted = false;
    soundMenu->setEnabled(true);

    if (bCloseRequested)
    {
        close();
        return;
    }

    ButtonStartStop->setText(tr("&Start"));
    if (pActionStartStop) {
        pActionStartStop->setText(ButtonStartStop->text());
    }
    CSysTray::SetToolTip(pSysTray, QString(), tr("Stopped"));

    EnableAllControlsForSet();
#ifdef HAVE_DRTV_TX
    videoPanel->reset();
    updateVideoControls();
#endif
    updateOutput();
}

void TransmDialog::initModeE()
{
    auto& options = tx.modeEOptions();
    const auto& service = options.service;
    // Keep each mode's selections when switching, including a partially edited ID.
    auto alternatives = [this](QComboBox* box, QStringList items, int index) {
        connect(RadioButtonRME, &QRadioButton::toggled, this,
                [box, items, index](bool) mutable {
            QStringList old;
            for (int i = 0; i < box->count(); ++i) old.append(box->itemText(i));
            const int previous = box->currentIndex();
            box->clear();
            box->addItems(items);
            box->setCurrentIndex(index);
            items = old;
            index = previous;
        });
    };
    ComboBoxSDCConstellation->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    ComboBoxMSCInterleaver->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    alternatives(ComboBoxMSCConstellation, {"4-QAM", "16-QAM"}, service.qam16);
    alternatives(ComboBoxMSCProtLev, {"0", "1", "2", "3"}, service.protection);
    alternatives(ComboBoxSDCConstellation, {"4-QAM  1/2", "4-QAM  1/4"}, service.robustSDC);
    alternatives(ComboBoxMSCInterleaver, {tr("600 ms")}, 0);
    auto swapText = [this](QLineEdit* field, QString text) {
        connect(RadioButtonRME, &QRadioButton::toggled, this, [field, text](bool) mutable {
            const QSignalBlocker block(field);
            const auto previous = field->text();
            field->setText(text);
            text = previous;
        });
    };
    swapText(LineEditServiceLabel, QString::fromStdString(service.label));
    swapText(LineEditServiceID, QString::number(service.serviceId,16));

    TextLabelServiceID->setText(tr("Service ID (hex)"));
    auto bandwidth = new QLabel(tr("100 kHz   ·   192 kS/s I/Q   ·   Zero IF"));
    GroupBoxBandwidth->layout()->addWidget(bandwidth);
    auto audio = new QGroupBox(tr("Audio and data"));
    horizontalLayout_5->addWidget(audio,1);
#ifdef HAVE_DRTV_TX
    modeEAudioBox = audio;
    serviceType = new QComboBox;
    serviceType->setObjectName("serviceType");
    serviceType->setAccessibleName(tr("Service content"));
    serviceType->addItems({tr("Audio / data"),tr("Audio + Video")});
    verticalLayout_6->insertWidget(1,serviceType);
    videoPanel = new VideoTxPanel(options.video);
    horizontalLayout_5->addWidget(videoPanel,1);
    serviceType->setCurrentIndex(options.video.enabled() ? 1 : 0);
    connect(serviceType,&QComboBox::currentIndexChanged,this,&TransmDialog::updateVideoControls);
#endif
    auto form = new QFormLayout(audio);
    modeEInput = new QComboBox;
    modeEInput->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    modeEInput->setMinimumContentsLength(18);
    auto inputRow = new QHBoxLayout;
    inputRow->addWidget(modeEInput,1);
    form->addRow(tr("Audio input"),inputRow);
#ifdef HAVE_LIBSNDFILE
    auto browse = new QPushButton(tr("Open file…"));
    inputRow->addWidget(browse);
    connect(browse,&QPushButton::clicked,this,[this] {
        const auto path = QFileDialog::getOpenFileName(this,tr("Open mono or stereo audio"));
        if (!path.isEmpty()) selectAudioFile(path);
    });
#endif
#if defined(QT_NETWORK_LIB) && defined(HAVE_LIBFDK_AAC)
    icecast = new QCheckBox(tr("Icecast AAC"));
    audioStream = new QLineEdit(QString::fromStdString(options.audioStream));
    audioStream->setPlaceholderText(tr("https://server/live.aac"));
    audioStream->setToolTip(tr("HTTP or HTTPS AAC stream (ADTS or LOAS)"));
    audioStream->setClearButtonEnabled(true);
    verticalLayout_6->insertWidget(2,icecast);
    verticalLayout_6->insertWidget(3,audioStream);
    connect(icecast,&QCheckBox::toggled,modeEInput,&QWidget::setDisabled);
#ifdef HAVE_LIBSNDFILE
    connect(icecast,&QCheckBox::toggled,browse,&QWidget::setDisabled);
#endif
    connect(icecast,&QCheckBox::toggled,audioStream,&QWidget::setVisible);
    audioStream->hide();
    icecast->setChecked(!options.audioStream.empty());
#endif
    modeESlide = new QLineEdit(QString::fromStdString(options.slide));
    modeESlide->setPlaceholderText(tr("Optional PNG or JPEG"));
    modeESlide->setClearButtonEnabled(true);
    auto slideRow = new QHBoxLayout;
    slideRow->addWidget(modeESlide,1);
    auto chooseSlide = new QPushButton(tr("Choose image…"));
    slideRow->addWidget(chooseSlide);
    form->addRow(tr("MOT slideshow"),slideRow);
    connect(chooseSlide,&QPushButton::clicked,this,[this] {
        const auto path = QFileDialog::getOpenFileName(this,tr("MOT slideshow"),QString(),
                                                       tr("Images (*.png *.jpg *.jpeg *.PNG *.JPG *.JPEG)"));
        if (!path.isEmpty()) modeESlide->setText(path);
    });
    connect(modeESlide,&QLineEdit::textChanged,this,&TransmDialog::updateModeEProfile);
    auto codecRow = new QHBoxLayout;
    modeECodec = new QComboBox;
    modeECodec->setAccessibleName(tr("Audio codec"));
    const auto supported = AACCodecParams::capabilities();
    aacStereo = supported.stereo;
    if (tx.CanEncode(CAudioParam::AC_AAC)) {
        if (supported.sbr) modeECodec->addItem(tr("Automatic"),int(modee::Profile::Auto));
        modeECodec->addItem(tr("AAC · 48 kHz"),int(modee::Profile::AAC48));
        modeECodec->addItem(tr("AAC · 24 kHz"),int(modee::Profile::AAC24));
        if (supported.sbr) modeECodec->addItem(tr("HE-AAC · SBR"),int(modee::Profile::HE));
        if (supported.ps) modeECodec->addItem(tr("HE-AAC v2 · PS"),int(modee::Profile::HEv2));
    }
    if (tx.CanEncode(CAudioParam::AC_xHE_AAC))
        modeECodec->addItem(tr("xHE-AAC"),int(modee::Profile::XHE));
    const int selected = modeECodec->findData(int(options.audio.codec));
    if (selected >= 0) modeECodec->setCurrentIndex(selected);
    modeEChannels = new QComboBox;
    modeEChannels->setAccessibleName(tr("Audio channels"));
    modeEChannels->addItems({tr("Mono"),tr("Stereo")});
    modeEChannels->setCurrentIndex(options.audio.channels-1);
    codecRow->addWidget(modeECodec,2);
    codecRow->addWidget(modeEChannels,1);
    form->addRow(tr("Audio codec"),codecRow);
    auto rateRow = new QHBoxLayout;
    modeEBitrate = new QSpinBox;
    modeEBitrate->setAccessibleName(tr("Audio bitrate"));
    modeEBitrate->setRange(0,186);
    modeEBitrate->setSpecialValueText(tr("Automatic"));
    modeEBitrate->setSuffix(tr(" kbit/s"));
    modeEBitrate->setValue(options.audio.kbps);
    modeEBitrate->setToolTip(tr("Set to zero for automatic bitrate. xHE-AAC uses 2 kbit/s steps."));
    rateRow->addWidget(modeEBitrate);
    profile = new QLabel;
    rateRow->addWidget(profile,1);
    form->addRow(tr("Target bitrate"),rateRow);
    capacity = new QLabel;
    form->addRow(tr("MSC capacity"),capacity);
    connect(modeECodec,&QComboBox::currentIndexChanged,this,&TransmDialog::updateModeEProfile);
    connect(modeEChannels,&QComboBox::currentIndexChanged,this,&TransmDialog::updateModeEProfile);
    connect(modeEBitrate,&QSpinBox::valueChanged,this,&TransmDialog::updateModeEProfile);
    // Keep the destination and the action together, independent of the
    // selected parameter tab. The radio config remains the source of truth.
    auto destinations = new QHBoxLayout;
    horizontalLayout_8->insertLayout(0,destinations);
    horizontalLayout_8->setStretchFactor(ButtonStartStop,1);
#ifdef HAVE_SDR_TX
    destination = new QComboBox;
    auto label = new QLabel(tr("&Output"));
    label->setBuddy(destination);
    destinations->addWidget(label);
    destinations->addWidget(destination);
    destination->addItems({tr("Sound card"),tr("SDR only (no recording)")});
    connect(destination,qOverload<int>(&QComboBox::activated),this,[this](int index) {
        const bool radio = index == 1;
        const bool current = !tx.sdrConfig().device.empty();
        if (!bIsStarted && radio != current) sdrButton->selectRadio(radio);
        updateOutput(); // Also restore the selector when setup was cancelled.
    });
#endif
    fileOutput = new QWidget;
    auto output = new QHBoxLayout(fileOutput);
    output->setContentsMargins(0,0,0,0);
    iqPath = new QLineEdit(QString::fromStdString(options.iqFile));
    iqPath->setPlaceholderText(tr("Output file (*.iq192)"));
    auto save = new QPushButton(tr("Save as…"));
    output->addWidget(iqPath);
    output->addWidget(save);
    connect(save,&QPushButton::clicked,this,&TransmDialog::chooseIQFile);
    destinations->addWidget(fileOutput,1);
    auto showMode = [this, bandwidth, audio, normalHeight = height()](bool enabled) mutable {
        tx.setModeE(enabled);
        for (auto button : ButtonGroupBandwidth->buttons()) button->setVisible(!enabled);
        bandwidth->setVisible(enabled);
        ComboBoxMSCInterleaver->setEnabled(!enabled);
        TabWidgetParam->setTabVisible(TabWidgetParam->indexOf(tabMiscellaneous),!enabled);
        TabWidgetParam->setTabVisible(TabWidgetParam->indexOf(tabOutput),!enabled);
        ButtonGroupIF->setVisible(!enabled);
        GroupBoxOutput->setVisible(!enabled);
        GroupBoxOutputOption->setVisible(!enabled);
        soundMenu->menuAction()->setVisible(!enabled);
        GroupBoxData->setVisible(!enabled);
        GroupBoxAudio->setVisible(!enabled);
        TextLabelCurPict->setVisible(!enabled);
        ProgressBarCurPict->setVisible(!enabled);
        TextLabelServiceLanguage->setVisible(!enabled);
        ComboBoxLanguage->setVisible(!enabled);
        audio->setVisible(enabled);
        ButtonCodec->setVisible(enabled || iButtonCodecState == 0);
        ButtonCodec->setEnabled(!enabled || modeECodec->count());
        if (pAACCodecDlg) pAACCodecDlg->hide();
        if (enabled) {
            if (pOpusCodecDlg) pOpusCodecDlg->hide();
            if (!modeEInput->count()) {
                std::vector<std::string> names, descriptions;
                std::string defaultInput;
                tx.EnumerateInputs(names, descriptions, defaultInput);
                auto selected = tx.GetInputDevice();
                if (selected.empty()) selected = defaultInput;
                for (size_t i = 0; i < names.size(); ++i) {
                    const auto& name = names[i];
                    if (name == "-" || name == "-mono" ||
                        (i < descriptions.size() && descriptions[i] == "file")) continue;
                    auto device = QString::fromStdString(name);
                    modeEInput->addItem(device.isEmpty() ? tr("Default sound card") : tr("Live · %1").arg(device),device);
                    if (name == selected) modeEInput->setCurrentIndex(modeEInput->count()-1);
                }
                const auto& file = tx.modeEOptions().file;
                if (!file.empty()) selectAudioFile(QString::fromStdString(file));
            }
            updateModeEProfile();
        }
#ifdef HAVE_DRTV_TX
        updateVideoControls();
#endif
        updateOutput();
        if (!isMaximized() && !isFullScreen()) {
            if (enabled) {
                normalHeight = height();
                // Wait for the hidden slideshow and text controls to leave
                // the layout before measuring the remaining service rows.
                QTimer::singleShot(0,this,[this] {
                    if (!tx.isModeE() || isMaximized() || isFullScreen()) return;
                    const int compact = centralwidget->minimumSizeHint().height() +
                        menuBar()->height() + statusBar()->height() + 12;
                    if (height() > compact) resize(width(),compact);
                });
            } else {
                resize(width(),normalHeight);
            }
        }
    };
    connect(RadioButtonRME,&QRadioButton::toggled,this,showMode);
    showMode(false);
    if (tx.GetSettings()->Get("command","mode-e",false)) RadioButtonRME->setChecked(true);
}

void TransmDialog::selectAudioFile(const QString& path)
{
    const int previous = modeEInput->findData(path);
    if (previous >= 0) modeEInput->removeItem(previous);
    modeEInput->insertItem(0,tr("File · %1").arg(QFileInfo(path).fileName()),path);
    modeEInput->setItemData(0,true,Qt::UserRole+1);
    modeEInput->setItemData(0,path,Qt::ToolTipRole);
    modeEInput->setCurrentIndex(0);
}

modee::AudioOptions TransmDialog::modeEAudio() const
{
    return {modee::Profile(modeECodec->currentData().toInt()),
            modeEChannels->currentIndex()+1,modeEBitrate->value(),tx.modeEOptions().audio.loudness};
}

#ifdef HAVE_DRTV_TX
void TransmDialog::updateVideoControls()
{
    const bool video = serviceType->currentIndex()==1;
    const bool wide = tx.isModeE();
    GroupBoxAudio->setVisible(!wide && !video);
    GroupBoxData->setVisible(!wide && !video);
    modeEAudioBox->setVisible(wide && !video);
    videoPanel->setVisible(video);
#if defined(QT_NETWORK_LIB) && defined(HAVE_LIBFDK_AAC)
    icecast->setVisible(!video);
    audioStream->setVisible(!video && icecast->isChecked());
#endif
    videoPanel->setMode(wide);
    ButtonCodec->setVisible(!video && (wide || iButtonCodecState == 0));
    soundMenu->menuAction()->setVisible(!wide);
    TextLabelCurPict->setVisible(!wide && !video);
    ProgressBarCurPict->setVisible(!wide && !video);
    if (video) {
        if (pAACCodecDlg) pAACCodecDlg->hide();
        if (pOpusCodecDlg) pOpusCodecDlg->hide();
    }
}
#endif

void TransmDialog::updateModeEProfile()
{
    if (!tx.isModeE()) return;
    modee::Programme service;
    service.qam16 = ComboBoxMSCConstellation->currentIndex() == 1;
    service.protection = ComboBoxMSCProtLev->currentIndex();
    service.slideshow = !modeESlide->text().isEmpty();
    if (!modeECodec->count()) {
        profile->setText(tr("No DRM audio encoder available"));
        return;
    }
    const auto codec = modeEAudio().codec;
    const bool ps = codec == modee::Profile::HEv2;
    const bool monoOnly = !aacStereo && codec != modee::Profile::XHE;
    if (ps || monoOnly) {
        QSignalBlocker block(modeEChannels);
        modeEChannels->setCurrentIndex(ps ? 1 : 0);
    }
    modeEChannels->setEnabled(!ps && !monoOnly);
    const auto audio = modeEAudio();
    const auto plan = modee::planAudio(service,audio);
    if (pAACCodecDlg) {
        if (plan.codec == modee::Profile::XHE) pAACCodecDlg->hide();
        else pAACCodecDlg->Refresh(audio.parameters(service.qam16),true);
    }
    // From an odd value inherited from AAC, the next click must reach an even rate.
    const bool paired = plan.codec == modee::Profile::XHE && modeEBitrate->value()%2 == 0;
    modeEBitrate->setSingleStep(paired ? 2 : 1);
    QString name;
    switch (plan.codec) {
    case modee::Profile::HE: name = tr("HE-AAC · 24 kHz + SBR"); break;
    case modee::Profile::HEv2: name = tr("24 kHz + SBR · parametric stereo"); break;
    case modee::Profile::XHE: name = tr("xHE-AAC · 48 kHz"); break;
    case modee::Profile::AAC24: name = tr("AAC · 24 kHz"); break;
    default: name = tr("AAC · 48 kHz"); break;
    }
    profile->setText(plan.error.empty() ? name : QString::fromStdString(plan.error));
    const int bytes = modee::muxBytes(service.qam16,service.protection);
    QString status = tr("%1 kbit/s").arg(bytes*0.08,0,'f',2);
    if (service.slideshow) status += tr(" · %1 MOT").arg(modee::Programme::SlideBytes*0.08,0,'f',2);
    status += tr(" · Up to %1 kbit/s before codec limits").arg(plan.maximum);
    capacity->setText(status);
}

void TransmDialog::updateOutput()
{
    bool rf = false;
#ifdef HAVE_SDR_TX
    const auto device = QString::fromStdString(tx.sdrConfig().device);
    rf = !device.isEmpty();
    destination->setItemText(0,tx.isModeE() ? tr("I/Q file only (no RF)") : tr("Sound card"));
    destination->setCurrentIndex(rf ? 1 : 0);
    destination->setToolTip(rf ? device : QString());
    outputLabel->setText(rf ? tr("Output: %1").arg(device) :
                         tx.isModeE() ? tr("Output: I/Q file") : tr("Output: Sound card"));
    outputLabel->setToolTip(device);
    GroupBoxOutput->setEnabled(!rf);
    GroupBoxOutputOption->setEnabled(!rf);
#endif
    const bool file = tx.isModeE() && !rf;
    fileOutput->setVisible(file);
    horizontalLayout_8->setStretch(0,file ? 3 : 0);
    if (!bIsStarted) {
        ButtonStartStop->setText(rf ? tr("&Transmit RF") : tx.isModeE() ? tr("&Save I/Q file") : tr("&Start"));
        if (pActionStartStop) pActionStartStop->setText(ButtonStartStop->text());
    }
}

void TransmDialog::chooseIQFile()
{
    auto path = QFileDialog::getSaveFileName(this,tr("I/Q output"),iqPath->text(),
        tr("Dream I/Q (*.iq192)"),nullptr,QFileDialog::DontConfirmOverwrite);
    if (path.isEmpty()) return;
    if (!path.endsWith(".iq192")) path += ".iq192";
    iqPath->setText(path);
}

bool TransmDialog::prepareModeE()
{
    auto& options = tx.modeEOptions();
    auto& service = options.service;
    service.label = LineEditServiceLabel->text().toStdString();
    bool valid;
    service.serviceId = LineEditServiceID->text().toUInt(&valid,16);
    if (!valid || service.serviceId < 1 || service.serviceId > 0xffffff) {
        QMessageBox::warning(this,tr("Service ID"),tr("Enter a hexadecimal ID from 1 to FFFFFF."));
        return false;
    }
    service.qam16 = ComboBoxMSCConstellation->currentIndex() == 1;
    service.protection = ComboBoxMSCProtLev->currentIndex();
    service.robustSDC = ComboBoxSDCConstellation->currentIndex() == 1;
#ifdef HAVE_DRTV_TX
    if (options.video.enabled()) {
        options.file.clear();
        options.input.clear();
        options.slide.clear();
        options.audio = {};
        service.slideshow = false;
    } else
#endif
    {
        if (!modeECodec->count()) {
            QMessageBox::warning(this,tr("Audio codec"),tr("No DRM audio encoder available"));
            return false;
        }
        if (options.audioStream.empty() && modeEInput->currentIndex() < 0) {
            QMessageBox::warning(this,tr("Audio input"),tr("Select a live input or an audio file."));
            return false;
        }
        const bool file = options.audioStream.empty() && modeEInput->currentData(Qt::UserRole+1).toBool();
        const auto source = modeEInput->currentData().toString().toStdString();
        options.file = file ? source : "";
        options.input = file || !options.audioStream.empty() ? "" : source;
        options.slide = modeESlide->text().toStdString();
        options.audio = modeEAudio();
        service.slideshow = !options.slide.empty();
        const auto plan = modee::planAudio(service,options.audio);
        if (!plan.error.empty()) {
            QMessageBox::warning(this,tr("Audio bitrate"),QString::fromStdString(plan.error));
            return false;
        }
    }
    options.iqFile.clear();
#ifdef HAVE_SDR_TX
    if (!tx.sdrConfig().device.empty()) return true;
#endif
    if (iqPath->text().isEmpty()) chooseIQFile();
    if (iqPath->text().isEmpty()) return false;
    if (QFileInfo::exists(iqPath->text()) && QMessageBox::question(this,tr("Replace file"),
            tr("Replace %1?").arg(iqPath->text())) != QMessageBox::Yes) return false;
    options.iqFile = iqPath->text().toStdString();
    return true;
}

void TransmDialog::prepareNarrowband()
{
    int i;
    /* Set text message */
    tx.ClearTextMessage();

    for (i = 1; i < vecstrTextMessage.Size(); i++)
        tx.SetTextMessage(vecstrTextMessage[i]);

    /* Set file names for data application */
    tx.ClearPicFileNames();

    /* Iteration through table widget items */
    int count = TreeWidgetFileNames->topLevelItemCount();

    for (i = 0; i <count; i++)
    {
        /* Complete file path is in third column */
        QTreeWidgetItem* item = TreeWidgetFileNames->topLevelItem(i);
        if (item)
        {
            /* Get the file path  */
            const QString strFileName = item->text(2);

            /* Extract format string */
            QFileInfo FileInfo(strFileName);
            const QString strFormat = FileInfo.suffix();

            tx.SetPicFileName(strFileName.toStdString(), strFormat.toStdString());
        }
    }
}

void TransmDialog::OnButtonStartStop()
{
	if (!TimerStop.isActive())
	{
		if (bIsStarted)
		{
			ButtonStartStop->setText(tr("Stopping..."));
			if (pActionStartStop)
				pActionStartStop->setText(ButtonStartStop->text());
			CSysTray::SetToolTip(pSysTray, QString(), ButtonStartStop->text());

			/* Request a transmitter stop */
            tx.Stop();

			/* Start the timer for polling the thread state */
			TimerStop.start(50);
		}
		else
		{
#ifdef HAVE_DRTV_TX
            auto& video = tx.modeEOptions().video;
            video = {};
            if (serviceType->currentIndex()==1 && !videoPanel->prepare(video)) return;
#endif
#if defined(QT_NETWORK_LIB) && defined(HAVE_LIBFDK_AAC)
            auto& stream = tx.modeEOptions().audioStream;
            stream.clear();
            if (!icecast->isHidden() && icecast->isChecked()) {
                stream = audioStream->text().trimmed().toStdString();
                if (stream.empty() || (!tx.isModeE() && !CheckBoxEnableAudio->isChecked())) {
                    QMessageBox::warning(this,tr("Icecast AAC"),tr("Enable audio and enter an AAC mount URL."));
                    return;
                }
            }
#endif
            if (tx.isModeE()) {
                if (!prepareModeE()) return;
            } else {
#ifdef HAVE_DRTV_TX
                if (!video.enabled())
#endif
                    prepareNarrowband();
            }

            /* Start transmitter */
            statusBar()->clearMessage();
            tx.Restart();

			ButtonStartStop->setText(tr("&Stop"));
			if (pActionStartStop)
				pActionStartStop->setText(ButtonStartStop->text());
			CSysTray::SetToolTip(pSysTray, QString(), tx.isModeE() && !tx.modeEOptions().iqFile.empty()
                ? tr("Saving I/Q file") : tr("Transmitting"));

			DisableAllControlsForSet();

			bIsStarted = true;
		}
	}
}

void TransmDialog::OnToggleCheckBoxHighQualityIQ(bool bState)
{
    tx.SetHighQualityIQ(bState);
}

void TransmDialog::OnToggleCheckBoxAmplifiedOutput(bool bState)
{
    tx.SetOutputAmplified(bState);
}

void TransmDialog::OnToggleCheckBoxEnableTextMessage(bool bState)
{
	EnableTextMessage(bState);
}

void TransmDialog::EnableTextMessage(const bool bFlag)
{
    CParameter& Parameters = *tx.GetParameters();

	Parameters.Lock();

	if (bFlag)
	{
		/* Enable text message controls */
		ComboBoxTextMessage->setEnabled(true);
		MultiLineEditTextMessage->setEnabled(true);
		PushButtonAddText->setEnabled(true);
		PushButtonClearAllText->setEnabled(true);

		/* Set text message flag in global struct */
		Parameters.Service[0].AudioParam.bTextflag = true;
	}
	else
	{
		/* Disable text message controls */
		ComboBoxTextMessage->setEnabled(false);
		MultiLineEditTextMessage->setEnabled(false);
		PushButtonAddText->setEnabled(false);
		PushButtonClearAllText->setEnabled(false);

		/* Set text message flag in global struct */
		Parameters.Service[0].AudioParam.bTextflag = false;
	}

	Parameters.Unlock();
}

void TransmDialog::OnToggleCheckBoxEnableAudio(bool bState)
{
	EnableAudio(bState);

	if (bState)
	{
		/* Set audio enable check box */
		CheckBoxEnableData->setChecked(false);
		EnableData(false);
		ShowButtonCodec(true, 2);
	}
	else
	{
		/* Set audio enable check box */
		CheckBoxEnableData->setChecked(true);
		EnableData(true);
        ShowButtonCodec(true, 2);
	}
}

void TransmDialog::EnableAudio(const bool bFlag)
{
	if (bFlag)
	{
		/* Enable audio controls */
		GroupBoxCodec->setEnabled(true);
		GroupBoxTextMessage->setEnabled(true);
		ComboBoxProgramType->setEnabled(true);

        CParameter& Parameters = *tx.GetParameters();

		Parameters.Lock();

		/* Only one audio service */
		Parameters.iNumAudioService = 1;
		Parameters.iNumDataService = 0;

		/* Audio flag of this service */
		Parameters.Service[0].eAudDataFlag = CService::SF_AUDIO;

		/* Always use stream number 0 right now, TODO */
		Parameters.Service[0].AudioParam.iStreamID = 0;

		/* Programme Type code */
		Parameters.Service[0].iServiceDescr = iServiceDescr;

		Parameters.Unlock();
	}
	else
	{
		/* Disable audio controls */
		GroupBoxCodec->setEnabled(false);
		GroupBoxTextMessage->setEnabled(false);
		ComboBoxProgramType->setEnabled(false);
	}
}

void TransmDialog::OnToggleCheckBoxEnableData(bool bState)
{
	EnableData(bState);

	if (bState)
	{
		/* Set audio enable check box */
		CheckBoxEnableAudio->setChecked(false);
		EnableAudio(false);
	}
	else
	{
		/* Set audio enable check box */
		CheckBoxEnableAudio->setChecked(true);
		EnableAudio(true);
	}
}

void TransmDialog::EnableData(const bool bFlag)
{
	/* Enable/Disable data controls */
	CheckBoxRemovePath->setEnabled(bFlag);
	TreeWidgetFileNames->setEnabled(bFlag);
	PushButtonClearAllFileNames->setEnabled(bFlag);
	PushButtonAddFile->setEnabled(bFlag);

	if (bFlag)
	{
        CParameter& Parameters = *tx.GetParameters();

		Parameters.Lock();

		/* Only one data service */
		Parameters.iNumAudioService = 0;
		Parameters.iNumDataService = 1;

		/* Data flag for this service */
		Parameters.Service[0].eAudDataFlag = CService::SF_DATA;

		/* Always use stream number 0, TODO */
		Parameters.Service[0].DataParam.iStreamID = 0;

		/* Init SlideShow application */
		Parameters.Service[0].DataParam.iPacketLen = 45; /* TEST */
		Parameters.Service[0].DataParam.eDataUnitInd = CDataParam::DU_DATA_UNITS;
		Parameters.Service[0].DataParam.eAppDomain = CDataParam::AD_DAB_SPEC_APP;

		/* The value 0 indicates that the application details are provided
		   solely by SDC data entity type 5 */
		Parameters.Service[0].iServiceDescr = 0;

		Parameters.Unlock();
	}
}

bool TransmDialog::GetMessageText(const int iID)
{
	bool bTextIsNotEmpty = true;

	/* Check if text control is not empty */
	if (!MultiLineEditTextMessage->toPlainText().isEmpty())
	{
		/* Check size of container. If not enough space, enlarge */
		if (iID == vecstrTextMessage.Size())
			vecstrTextMessage.Enlarge(1);

		/* DF: I did some test on both Qt3 and Qt4, and
		   UTF8 char are well preserved */
		/* Get the text from MultiLineEditTextMessage */
		QString text = MultiLineEditTextMessage->toPlainText();

		/* Each line is already separated by a newline char,
		   so no special processing is further required */

		/* Save the text */
		vecstrTextMessage[iID] = text.toUtf8().constData();

	}
	else
		bTextIsNotEmpty = false;
	return bTextIsNotEmpty;
}

void TransmDialog::OnPushButtonAddText()
{
	if (iIDCurrentText == 0)
	{
		/* Add new message */
		if (GetMessageText(vecstrTextMessage.Size()))
		{
			/* If text was not empty, add new text in combo box */
			const int iNewID = vecstrTextMessage.Size() - 1;
			ComboBoxTextMessage->insertItem(iNewID, QString().setNum(iNewID));
			/* Clear added text */
			MultiLineEditTextMessage->clear();
		}
	}
	else
	{
		/* Text was modified */
		GetMessageText(iIDCurrentText);
	}
}

void TransmDialog::OnButtonClearAllText()
{
	/* Clear container */
	vecstrTextMessage.Init(1);
	iIDCurrentText = 0;

	/* Clear combo box */
	ComboBoxTextMessage->clear();
	ComboBoxTextMessage->insertItem(0, "new");
	/* Clear multi line edit */
	MultiLineEditTextMessage->clear();
}

void TransmDialog::OnToggleCheckBoxRemovePath(bool bState)
{
    tx.SetPathRemoval(bState);
}

void TransmDialog::OnPushButtonAddFileName()
{
	/* Show "open file" dialog. Let the user select more than one file */
	QStringList list = QFileDialog::getOpenFileNames(this, tr("Add Files"), nullptr, tr("Image Files (*.png *.jpg *.jpeg *.jfif)"));

	/* Check if user not hit the cancel button */
	if (!list.isEmpty())
	{
		/* Insert all selected file names */
		for (QStringList::Iterator it = list.begin(); it != list.end(); it++)
		{
			QFileInfo FileInfo((*it));

			/* Insert tree widget item. The objects which is created
			   here will be automatically destroyed by QT when
			   the parent ("TreeWidgetFileNames") is destroyed */
			QTreeWidgetItem* item = new QTreeWidgetItem();
			if (item)
			{
				item->setText(0, FileInfo.fileName());
				item->setText(1, QString().setNum((float) FileInfo.size() / 1000.0, 'f', 2));
				item->setText(2, FileInfo.filePath());
				TreeWidgetFileNames->addTopLevelItem(item);
			}
		}
		/* Resize columns to content */
		for (int i = 0; i < 3; i++)
			TreeWidgetFileNames->resizeColumnToContents(i);
	}
}

void TransmDialog::OnButtonClearAllFileNames()
{
	/* Remove all items */
	TreeWidgetFileNames->clear();
	/* Resize columns */
	for (int i = 0; i < 3; i++)
		TreeWidgetFileNames->resizeColumnToContents(i);
}

void TransmDialog::OnButtonCodec()
{
    const bool wideband = tx.isModeE();
    const bool xhe = wideband ? modeEAudio().codec == modee::Profile::XHE : RadioButtonXHEAAC->isChecked();
    if (!xhe && (wideband || RadioButtonAAC->isChecked())) {
        if (!pAACCodecDlg) {
            pAACCodecDlg = new AACCodecParams(Settings, this);
            connect(pAACCodecDlg, &AACCodecParams::parametersChanged, this, [this](const CAudioParam& ap) {
                if (tx.isModeE()) {
                    auto audio = modeEAudio();
                    audio.setAAC(ap, ComboBoxMSCConstellation->currentIndex() == 1);
                    const QSignalBlocker codecBlock(modeECodec), channelBlock(modeEChannels);
                    modeECodec->setCurrentIndex(modeECodec->findData(int(audio.codec)));
                    modeEChannels->setCurrentIndex(audio.channels-1);
                    updateModeEProfile();
                } else {
                    auto& params = *tx.GetParameters();
                    params.Lock();
                    auto& audio = params.Service[0].AudioParam;
                    audio.eAudioMode = ap.eAudioMode;
                    audio.eAudioSamplRate = ap.eAudioSamplRate;
                    audio.eSBRFlag = ap.eSBRFlag;
                    audio.bParamChanged = true;
                    params.Unlock();
                }
            });
        }
        if (wideband) {
            updateModeEProfile();
        } else {
            auto& params = *tx.GetParameters();
            params.Lock();
            const auto audio = params.Service[0].AudioParam;
            params.Unlock();
            pAACCodecDlg->Refresh(audio, false);
        }
        pAACCodecDlg->Toggle();
    }
    else if (xhe) {
        CParameter& parameters = *tx.GetParameters();
        parameters.Lock();
        const int target = parameters.Service[0].AudioParam.iXheLoudness;
        parameters.Unlock();

        QDialog dialog(this);
        dialog.setWindowTitle(tr("xHE-AAC Codec Parameters"));
        auto* form = new QFormLayout(&dialog);
        auto* channels = new QComboBox(&dialog);
        channels->addItems({tr("Mono"), tr("Stereo")});
        channels->setCurrentIndex(wideband ? modeEChannels->currentIndex() : int(CheckBoxXHEStereo->isChecked()));
        form->addRow(tr("&Channels"), channels);
        auto* loudness = new QSpinBox(&dialog);
        loudness->setRange(CAudioParam::XHE_MIN_LUFS, CAudioParam::XHE_MAX_LUFS);
        loudness->setValue(target);
        loudness->setSuffix(tr(" LUFS"));
        loudness->setToolTip(tr("Target for the live loudness leveler. Dream also signals this value to receivers."));
        form->addRow(tr("&Loudness target"), loudness);
        form->addRow(tr("Sample rate"), new QLabel(tr("48 kHz"), &dialog));
        if (wideband) {
            form->addRow(tr("Bit rate"), new QLabel(modeEBitrate->text(), &dialog));
        } else {
            form->addRow(tr("Bit rate"), new QLabel(tr("Automatic (DRM capacity)"), &dialog));
            auto* help = new QLabel(tr("Dream uses mono if stereo does not fit the available bit rate."), &dialog);
            help->setWordWrap(true);
            form->addRow(help);
        }
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        form->addRow(buttons);
        if (dialog.exec() == QDialog::Accepted) {
            parameters.Lock();
            parameters.Service[0].AudioParam.iXheLoudness = loudness->value();
            parameters.Unlock();
            tx.modeEOptions().audio.loudness = loudness->value();
            if (wideband) modeEChannels->setCurrentIndex(channels->currentIndex());
            else CheckBoxXHEStereo->setChecked(channels->currentIndex() == 1);
        }
    }
    else if (RadioButtonOPUS->isChecked()) {
        if (!pOpusCodecDlg)
        {
            const int iShortID = 0; // TODO
            CParameter& Parameters = *tx.GetParameters();
            pOpusCodecDlg = new OpusCodecParams(Settings, Parameters, iShortID, this);
        }
        /* Toggle the visibility */
        if (pOpusCodecDlg)
            pOpusCodecDlg->Toggle();
    }
}

void TransmDialog::OnComboBoxTextMessageActivated(int iID)
{
	iIDCurrentText = iID;

	/* Set text control with selected message */
	MultiLineEditTextMessage->clear();
	if (iID != 0)
	{
		/* Get the text */
		QString text = QString::fromUtf8(vecstrTextMessage[iID].c_str());

		/* Write stored text in multi line edit control */
		MultiLineEditTextMessage->setText(text);
	}
}

void TransmDialog::OnTextChangedSndCrdIF(const QString& strIF)
{
    tx.SetCarrierOffset(strIF.toFloat());
}

void TransmDialog::OnTextChangedServiceID(const QString& strID)
{
    if (tx.isModeE()) return;
    CParameter& Parameters = *tx.GetParameters();

	if(strID.length()<6)
        return;

	/* Convert hex string to unsigned integer "toUInt()" */
	bool ok;
	uint32_t iServiceID = strID.toUInt(&ok, 16);
	if(ok == false)
        return;

	Parameters.Lock();

	Parameters.Service[0].iServiceID = iServiceID;

	Parameters.Unlock();
}

void TransmDialog::OnTextChangedServiceLabel(const QString& strLabel)
{
    if (tx.isModeE()) return;
    CParameter& Parameters = *tx.GetParameters();

	Parameters.Lock();
	/* Set additional text for log file. */
	Parameters.Service[0].strLabel = strLabel.toUtf8().constData();
	Parameters.Unlock();
}

void TransmDialog::OnComboBoxMSCInterleaverActivated(int iID)
{
    if (tx.isModeE()) return;
    CParameter& Parameters = *tx.GetParameters();

	Parameters.Lock();
	switch (iID)
	{
	case 0:
		Parameters.eSymbolInterlMode = CParameter::SI_LONG;
		break;

	case 1:
		Parameters.eSymbolInterlMode = CParameter::SI_SHORT;
		break;
	}
	Parameters.Unlock();
}

void TransmDialog::OnComboBoxMSCConstellationActivated(int iID)
{
    if (tx.isModeE()) { updateModeEProfile(); return; }
    CParameter& Parameters = *tx.GetParameters();

	Parameters.Lock();
	switch (iID)
	{
	case 0:
		Parameters.eMSCCodingScheme = CS_2_SM;
		break;

	case 1:
		Parameters.eMSCCodingScheme = CS_3_SM;
		break;

	case 2:
		Parameters.eMSCCodingScheme = CS_3_HMSYM;
		break;

	case 3:
		Parameters.eMSCCodingScheme = CS_3_HMMIX;
		break;
	}
	Parameters.Unlock();

	/* Protection level must be re-adjusted when constelletion mode was
	   changed */
	UpdateMSCProtLevCombo();
}

void TransmDialog::OnComboBoxMSCProtLevActivated(int iID)
{
    if (tx.isModeE()) { updateModeEProfile(); return; }
    CParameter& Parameters = *tx.GetParameters();
	Parameters.Lock();
	Parameters.MSCPrLe.iPartB = iID;
	Parameters.Unlock();
}

void TransmDialog::UpdateMSCProtLevCombo()
{
    CParameter& Parameters = *tx.GetParameters();
	Parameters.Lock();
	if (Parameters.eMSCCodingScheme == CS_2_SM)
	{
		/* Only two protection levels possible in 16 QAM mode */
		ComboBoxMSCProtLev->clear();
		ComboBoxMSCProtLev->insertItem(0, "0");
		ComboBoxMSCProtLev->insertItem(1, "1");
		/* Set protection level to 1 if greater than 1 */
		if (Parameters.MSCPrLe.iPartB > 1)
			Parameters.MSCPrLe.iPartB = 1;
	}
	else
	{
		/* Four protection levels defined */
		ComboBoxMSCProtLev->clear();
		ComboBoxMSCProtLev->insertItem(0, "0");
		ComboBoxMSCProtLev->insertItem(1, "1");
		ComboBoxMSCProtLev->insertItem(2, "2");
		ComboBoxMSCProtLev->insertItem(3, "3");
	}
	Parameters.Unlock();
	ComboBoxMSCProtLev->setCurrentIndex(Parameters.MSCPrLe.iPartB);
}

void TransmDialog::OnComboBoxSDCConstellationActivated(int iID)
{
    if (tx.isModeE()) return;
    CParameter& Parameters = *tx.GetParameters();
	Parameters.Lock();
	switch (iID)
	{
	case 0:
		Parameters.eSDCCodingScheme = CS_1_SM;
		break;

	case 1:
		Parameters.eSDCCodingScheme = CS_2_SM;
		break;
	}
	Parameters.Unlock();
}

void TransmDialog::OnComboBoxLanguageActivated(int iID)
{
    CParameter& Parameters = *tx.GetParameters();
	Parameters.Lock();
	Parameters.Service[0].iLanguage = iID;
	Parameters.Unlock();
}

void TransmDialog::OnComboBoxProgramTypeActivated(int iID)
{
    CParameter& Parameters = *tx.GetParameters();
	Parameters.Lock();
	Parameters.Service[0].iServiceDescr = iID;
	Parameters.Unlock();
	iServiceDescr = iID;
}

void TransmDialog::OnRadioRobustnessMode(int iID)
{
    if (tx.isModeE()) return;
	iID = -iID - 2; // TODO understand why
    CParameter& Parameters = *tx.GetParameters();

	/* Set current bandwidth */
	Parameters.Lock();
	ESpecOcc eCurSpecOcc = Parameters.GetSpectrumOccup();
	Parameters.Unlock();

	/* Set default new robustness mode */
	ERobMode eNewRobMode = RM_ROBUSTNESS_MODE_B;

	/* Check, which bandwith's are possible with this robustness mode */
	switch (iID)
	{
	case 0:
		/* All bandwidth modes are possible */
		RadioButtonBandwidth45->setEnabled(true);
		RadioButtonBandwidth5->setEnabled(true);
		RadioButtonBandwidth9->setEnabled(true);
		RadioButtonBandwidth18->setEnabled(true);
		/* Set new robustness mode */
		eNewRobMode = RM_ROBUSTNESS_MODE_A;
		break;

	case 1:
		/* All bandwidth modes are possible */
		RadioButtonBandwidth45->setEnabled(true);
		RadioButtonBandwidth5->setEnabled(true);
		RadioButtonBandwidth9->setEnabled(true);
		RadioButtonBandwidth18->setEnabled(true);
		/* Set new robustness mode */
		eNewRobMode = RM_ROBUSTNESS_MODE_B;
		break;

	case 2:
		/* Only 10 and 20 kHz possible in robustness mode C */
		RadioButtonBandwidth45->setEnabled(false);
		RadioButtonBandwidth5->setEnabled(false);
		RadioButtonBandwidth9->setEnabled(false);
		RadioButtonBandwidth18->setEnabled(false);
		/* Set check on the nearest bandwidth if "out of range" */
		if (eCurSpecOcc == SO_0 || eCurSpecOcc == SO_1 ||
			eCurSpecOcc == SO_2 || eCurSpecOcc == SO_4)
		{
			if (eCurSpecOcc == SO_4)
				RadioButtonBandwidth20->setChecked(true);
			else
				RadioButtonBandwidth10->setChecked(true);
			OnRadioBandwidth(ButtonGroupBandwidth->checkedId());
		}
		/* Set new robustness mode */
		eNewRobMode = RM_ROBUSTNESS_MODE_C;
		break;

	case 3:
		/* Only 10 and 20 kHz possible in robustness mode D */
		RadioButtonBandwidth45->setEnabled(false);
		RadioButtonBandwidth5->setEnabled(false);
		RadioButtonBandwidth9->setEnabled(false);
		RadioButtonBandwidth18->setEnabled(false);
		/* Set check on the nearest bandwidth if "out of range" */
		if (eCurSpecOcc == SO_0 || eCurSpecOcc == SO_1 ||
			eCurSpecOcc == SO_2 || eCurSpecOcc == SO_4)
		{
			if (eCurSpecOcc == SO_4)
				RadioButtonBandwidth20->setChecked(true);
			else
				RadioButtonBandwidth10->setChecked(true);
			OnRadioBandwidth(ButtonGroupBandwidth->checkedId());
		}
		/* Set new robustness mode */
		eNewRobMode = RM_ROBUSTNESS_MODE_D;
		break;
	}

	/* Set new robustness mode */
	Parameters.Lock();
	Parameters.SetWaveMode(eNewRobMode);
	Parameters.Unlock();
}

void TransmDialog::OnRadioBandwidth(int iID)
{
	iID = -iID - 2; // TODO understand why
	static const int table[6] = {0, 2, 4, 1, 3, 5};
	iID = table[(unsigned int)iID % (unsigned int)6];
	ESpecOcc eNewSpecOcc = SO_0;

	switch (iID)
	{
	case 0:
		eNewSpecOcc = SO_0;
		break;

	case 1:
		eNewSpecOcc = SO_1;
		break;

	case 2:
		eNewSpecOcc = SO_2;
		break;

	case 3:
		eNewSpecOcc = SO_3;
		break;

	case 4:
		eNewSpecOcc = SO_4;
		break;

	case 5:
		eNewSpecOcc = SO_5;
		break;
	}

    CParameter& Parameters = *tx.GetParameters();

	/* Set new spectrum occupancy */
	Parameters.Lock();
	Parameters.SetSpectrumOccup(eNewSpecOcc);
	Parameters.Unlock();
}

void TransmDialog::OnRadioOutput(int iID)
{
	iID = -iID - 2; // TODO understand why
	switch (iID)
	{
	case 0:
		/* Button "Real Valued" */
        tx.SetIQOutput(CTransmitData::OF_REAL_VAL);
		CheckBoxAmplifiedOutput->setEnabled(true);
		CheckBoxHighQualityIQ->setEnabled(false);
		break;

	case 1:
		/* Button "I / Q (pos)" */
        tx.SetIQOutput(CTransmitData::OF_IQ_POS);
		CheckBoxAmplifiedOutput->setEnabled(true);
		CheckBoxHighQualityIQ->setEnabled(true);
		break;

	case 2:
		/* Button "I / Q (neg)" */
        tx.SetIQOutput(CTransmitData::OF_IQ_NEG);
		CheckBoxAmplifiedOutput->setEnabled(true);
		CheckBoxHighQualityIQ->setEnabled(true);
		break;

	case 3:
		/* Button "E / P" */
        tx.SetIQOutput(CTransmitData::OF_EP);
		CheckBoxAmplifiedOutput->setEnabled(false);
		CheckBoxHighQualityIQ->setEnabled(true);
		break;
	}
}

void TransmDialog::OnRadioCurrentTime(int iID)
{
	iID = -iID - 2; // TODO understand why
	CParameter::ECurTime eCurTime = CParameter::CT_OFF;

	switch (iID)
	{
	case 0:
		eCurTime = CParameter::CT_OFF;
		break;

	case 1:
		eCurTime = CParameter::CT_LOCAL;
		break;

	case 2:
		eCurTime = CParameter::CT_UTC;
		break;

	case 3:
		eCurTime = CParameter::CT_UTC_OFFSET;
		break;
	}

    CParameter& Parameters = *tx.GetParameters();

	Parameters.Lock();

	/* Set transmission of current time in global struct */
	Parameters.eTransmitCurrentTime = eCurTime;

	Parameters.Unlock();
}

void TransmDialog::OnRadioCodec(int iID)
{
	iID = -iID - 2; // TODO understand why
	CAudioParam::EAudCod eNewAudioCoding = CAudioParam::AC_AAC;

	switch (iID)
	{
	case 0:
		eNewAudioCoding = CAudioParam::AC_AAC;
        ShowButtonCodec(true, 1); /* the AAC options: channels, sampling rate, SBR */
		break;

	case 1:
		eNewAudioCoding = CAudioParam::AC_OPUS;
		ShowButtonCodec(true, 1);
		break;

	case 2:
		eNewAudioCoding = CAudioParam::AC_xHE_AAC;
		ShowButtonCodec(true, 1);
		break;
	}
	CheckBoxXHEStereo->setEnabled(eNewAudioCoding == CAudioParam::AC_xHE_AAC);

    CParameter& Parameters = *tx.GetParameters();

	Parameters.Lock();

	/* Set new audio codec */
	const CAudioParam::EAudCod ePrevAudioCoding = Parameters.Service[0].AudioParam.eAudioCoding;
	Parameters.Service[0].AudioParam.eAudioCoding = eNewAudioCoding;
	if (eNewAudioCoding == CAudioParam::AC_AAC && ePrevAudioCoding != CAudioParam::AC_AAC)
	{
		/* xHE-AAC and Opus leave the SBR flag cleared and a rate of their own: back to HE-AAC at 24 kHz */
		Parameters.Service[0].AudioParam.eSBRFlag = CAudioParam::SB_USED;
		Parameters.Service[0].AudioParam.eAudioSamplRate = CAudioParam::AS_24KHZ;
		if (Parameters.Service[0].AudioParam.eAudioMode == CAudioParam::AM_RESERVED)
			Parameters.Service[0].AudioParam.eAudioMode = CAudioParam::AM_MONO;
	}
	if (eNewAudioCoding == CAudioParam::AC_xHE_AAC)
		Parameters.Service[0].AudioParam.eAudioMode = CheckBoxXHEStereo->isChecked()
			? CAudioParam::AM_STEREO : CAudioParam::AM_MONO;

	Parameters.Unlock();

    if (pAACCodecDlg) pAACCodecDlg->hide();
    if (pOpusCodecDlg) pOpusCodecDlg->hide();
}

void TransmDialog::OnCheckBoxXHEStereo(bool bChecked)
{
	CParameter& Parameters = *tx.GetParameters();

	Parameters.Lock();
	if (Parameters.Service[0].AudioParam.eAudioCoding == CAudioParam::AC_xHE_AAC)
		Parameters.Service[0].AudioParam.eAudioMode =
			bChecked ? CAudioParam::AM_STEREO : CAudioParam::AM_MONO;
	Parameters.Unlock();
}

void TransmDialog::DisableAllControlsForSet()
{
    fileOutput->setEnabled(false);
#ifdef HAVE_SDR_TX
    destination->setEnabled(false);
#endif
    soundMenu->setEnabled(false);
    // Mode E and xHE-AAC signalling are fixed at encoder startup.
    if (tx.isModeE() || RadioButtonXHEAAC->isChecked()) {
        ButtonCodec->setEnabled(false);
        if (pAACCodecDlg) pAACCodecDlg->hide();
    }
	TabWidgetEnableTabs(TabWidgetParam, false);
	TabWidgetEnableTabs(TabWidgetServices, false);
#ifdef HAVE_DRTV_TX
    if (tx.modeEOptions().video.enabled()) {
        // Keep the source preview in colour and the live statistics readable.
        TabWidgetServices->widget(0)->setEnabled(true);
        serviceType->setEnabled(false);
        ComboBoxLanguage->setEnabled(false);
        LineEditServiceLabel->setReadOnly(true);
        LineEditServiceID->setReadOnly(true);
        videoPanel->setRunning(true);
    }
#endif

	GroupInput->setEnabled(true); /* For run-mode */
}

void TransmDialog::EnableAllControlsForSet()
{
    fileOutput->setEnabled(true);
#ifdef HAVE_SDR_TX
    destination->setEnabled(true);
#endif
    ButtonCodec->setEnabled(!tx.isModeE() || modeECodec->count());
	TabWidgetEnableTabs(TabWidgetParam, true);
	TabWidgetEnableTabs(TabWidgetServices, true);
#ifdef HAVE_DRTV_TX
    if (!serviceType->isEnabled()) {
        serviceType->setEnabled(true);
        ComboBoxLanguage->setEnabled(true);
        LineEditServiceLabel->setReadOnly(false);
        LineEditServiceID->setReadOnly(false);
        videoPanel->setRunning(false);
    }
#endif

	GroupInput->setEnabled(false); /* For run-mode */

	/* Reset status bars */
	ProgrInputLevel->setValue(RET_VAL_LOG_0);
	ProgrInputLevelR->setValue(RET_VAL_LOG_0);
	ProgressBarCurPict->setValue(0);
	TextLabelCurPict->setText("");
}

void TransmDialog::TabWidgetEnableTabs(QTabWidget *tabWidget, bool enable)
{
	for (int i = 0; i < tabWidget->count(); i++)
		tabWidget->widget(i)->setEnabled(enable);
}

void TransmDialog::ShowButtonCodec(bool bShow, int iKey)
{
	bool bLastShow = iButtonCodecState == 0;
	if (bShow)
		iButtonCodecState &= ~iKey;
	else
		iButtonCodecState |= iKey;
	bShow = iButtonCodecState == 0;
	if (bShow != bLastShow)
	{
		if (bShow)
			ButtonCodec->show();
		else
			ButtonCodec->hide();
        if (pAACCodecDlg)
            pAACCodecDlg->Show(bShow);
	}
}

void TransmDialog::AddWhatsThisHelp()
{
	/* Dream Logo */
	const QString strPixmapLabelDreamLogo =
		tr("<b>Dream Logo:</b> This is the official logo of "
		"the Dream software.");

	PixmapLabelDreamLogo->setWhatsThis(strPixmapLabelDreamLogo);

	/* Input Level */
	const QString strInputLevel =
		tr("<b>Input Level:</b> The input level meter shows "
		"the relative input signal peak level in dB. If the level is too high, "
		"the meter turns from green to red.");

	TextLabelAudioLevel->setWhatsThis(strInputLevel);
	ProgrInputLevel->setWhatsThis(strInputLevel);

	/* Progress Bar */
	const QString strProgressBar =
		tr("<b>Progress Bar:</b> The progress bar shows "
		"the advancement of transmission of current file. "
		"Only meaningful when 'Data (SlideShow Application)' "
		"mode is enabled.");

	ProgressBarCurPict->setWhatsThis(strProgressBar);

	/* DRM Robustness Mode */
	const QString strRobustnessMode =
		tr("<b>DRM Robustness Mode:</b> In a DRM system, "
		"five possible robustness modes are defined to adapt the system to "
		"different channel conditions. According to the DRM standard:"
		"<ul><li><i>Mode A:</i> Gaussian channels, with "
		"minor fading</li><li><i>Mode B:</i> Time "
		"and frequency selective channels, with longer delay spread"
		"</li><li><i>Mode C:</i> As robustness mode B, "
		"but with higher Doppler spread</li><li><i>Mode D:"
		"</i> As robustness mode B, but with severe delay and "
		"Doppler spread</li><li><i>Mode E:</i> DRM+ in a 100 kHz channel</li></ul>");

	GroupBoxRobustnessMode->setWhatsThis(strRobustnessMode);
	RadioButtonRMA->setWhatsThis(strRobustnessMode);
	RadioButtonRMB->setWhatsThis(strRobustnessMode);
	RadioButtonRMC->setWhatsThis(strRobustnessMode);
	RadioButtonRMD->setWhatsThis(strRobustnessMode);
    RadioButtonRME->setWhatsThis(strRobustnessMode);

	/* Bandwidth */
	const QString strBandwidth =
		tr("<b>DRM Bandwidth:</b> The bandwith is the gross "
		"bandwidth of the generated DRM signal. Not all DRM robustness mode / "
		"bandwidth constellations are possible, e.g., DRM robustness mode D "
		"and C are only defined for the bandwidths 10 kHz and 20 kHz.");

	GroupBoxBandwidth->setWhatsThis(strBandwidth);
	RadioButtonBandwidth45->setWhatsThis(strBandwidth);
	RadioButtonBandwidth5->setWhatsThis(strBandwidth);
	RadioButtonBandwidth9->setWhatsThis(strBandwidth);
	RadioButtonBandwidth10->setWhatsThis(strBandwidth);
	RadioButtonBandwidth18->setWhatsThis(strBandwidth);
	RadioButtonBandwidth20->setWhatsThis(strBandwidth);

	/* TODO: ComboBoxMSCConstellation, ComboBoxMSCProtLev,
	         ComboBoxSDCConstellation */

	/* MSC interleaver mode */
	const QString strInterleaver =
		tr("<b>MSC interleaver mode:</b> The symbol "
		"interleaver depth can be either short (approx. 400 ms) or long "
		"(approx. 2 s). The longer the interleaver the better the channel "
		"decoder can correct errors from slow fading signals. But the longer "
		"the interleaver length the longer the delay until (after a "
		"re-synchronization) audio can be heard.");

	TextLabelInterleaver->setWhatsThis(strInterleaver);
	ComboBoxMSCInterleaver->setWhatsThis(strInterleaver);

	/* Output intermediate frequency of DRM signal */
	const QString strOutputIF =
		tr("<b>Output intermediate frequency of DRM signal:</b> "
		"Set the output intermediate frequency (IF) of generated DRM signal "
		"in the 'sound-card pass-band'. In some DRM modes, the IF is located "
		"at the edge of the DRM signal, in other modes it is centered. The IF "
		"should be chosen that the DRM signal lies entirely inside the "
		"sound-card bandwidth.");

	ButtonGroupIF->setWhatsThis(strOutputIF);
	LineEditSndCrdIF->setWhatsThis(strOutputIF);
	TextLabelIFUnit->setWhatsThis(strOutputIF);

	/* Output format */
	const QString strOutputFormat =
		tr("<b>Output format:</b> Since the sound-card "
		"outputs signals in stereo format, it is possible to output the DRM "
		"signal in three formats:<ul><li><b>real valued"
		"</b> output on both, left and right, sound-card "
		"channels</li><li><b>I / Q</b> output "
		"which is the in-phase and quadrature component of the complex "
		"base-band signal at the desired IF. In-phase is output on the "
		"left channel and quadrature on the right channel."
		"</li><li><b>E / P</b> output which is the "
		"envelope and phase on separate channels. This output type cannot "
		"be used if the Dream transmitter is regularly compiled with a "
		"sound-card sample rate of 48 kHz since the spectrum of these "
		"components exceed the bandwidth of 20 kHz.<br>The envelope signal "
		"is output on the left channel and the phase is output on the right "
		"channel.</li></ul>");

	GroupBoxOutput->setWhatsThis(strOutputFormat);
	RadioButtonOutReal->setWhatsThis(strOutputFormat);
	RadioButtonOutIQPos->setWhatsThis(strOutputFormat);
	RadioButtonOutIQNeg->setWhatsThis(strOutputFormat);
	RadioButtonOutEP->setWhatsThis(strOutputFormat);

	/* Current Time Transmission */
	const QString strCurrentTime =
		tr("<b>Current Time Transmission:</b> The current time is transmitted, "
		"four possible modes are defined:"
		"<ul><li><i>Off:</i> No time information is transmitted</li>"
		"<li><i>Local:</i> The local time is transmitted</li>"
		"<li><i>UTC:</i> The Coordinated Universal Time is transmitted</li>"
		"<li><i>UTC+Offset:</i> Same as UTC but with the addition of an offset "
		"in hours from local time</li></ul>");

	GroupBoxCurrentTime->setWhatsThis(strCurrentTime);
	RadioButtonCurTimeOff->setWhatsThis(strCurrentTime);
	RadioButtonCurTimeLocal->setWhatsThis(strCurrentTime);
	RadioButtonCurTimeUTC->setWhatsThis(strCurrentTime);
	RadioButtonCurTimeUTCOffset->setWhatsThis(strCurrentTime);

	/* TODO: Services... */

	/* Data (SlideShow Application) */

	/* Remove path from filename */
	const QString strRemovePath =
		tr("<b>Remove path from filename:</b> Un-checking this box will "
		"transmit the full path of the image location on your computer. "
		"This might not be what you want.");

	CheckBoxRemovePath->setWhatsThis(strRemovePath);
}
