/******************************************************************************\
 *
 * Copyright (c) 2012-2013
 *
 * Author(s):
 *  David Flamand
 *
 * Description:
 *  AAC Codec Parameters Dialog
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

#include "AACCodecParams.h"
#include "../sourcedecoders/AudioCodec.h"
#include <QSignalBlocker>

AACCodecParams::Capabilities AACCodecParams::capabilities()
{
    auto* encoder = CAudioCodec::GetEncoder(CAudioParam::AC_AAC, true);
    if (!encoder) return {false, false, false};
    // Ask the selected backend for its fallbacks without opening a stream.
    CAudioParam probe;
    probe.eAudioMode = CAudioParam::AM_P_STEREO;
    probe.eSBRFlag = CAudioParam::SB_USED;
    encoder->EncUpdate(probe);
    const bool sbr = probe.eSBRFlag == CAudioParam::SB_USED;
    return {probe.eAudioMode != CAudioParam::AM_MONO, sbr,
            sbr && probe.eAudioMode == CAudioParam::AM_P_STEREO};
}

AACCodecParams::AACCodecParams(CSettings& settings, QWidget* parent)
    : QDialog(parent), Settings(settings), supported(capabilities()),
      bWasVisible(false), bLastPositionValid(false)
{
    setAttribute(Qt::WA_QuitOnClose, false);
    setupUi(this);

    CWinGeom s;
    Settings.Get("Codec Dialog", s);
    if (s.iXPos && s.iYPos)
        move(s.iXPos, s.iYPos);

    auto* encoder = CAudioCodec::GetEncoder(CAudioParam::AC_AAC, true);
    LabelInfoVersion->setText(encoder ? QString::fromStdString(encoder->EncGetVersion()) : tr("Unavailable"));
    RadioButtonChannelsStereo->setEnabled(supported.stereo);
    RadioButtonChannelsParametricStereo->setEnabled(supported.ps);

    ButtonGroupChannels->addButton(RadioButtonChannelsMono, CAudioParam::AM_MONO);
    ButtonGroupChannels->addButton(RadioButtonChannelsStereo, CAudioParam::AM_STEREO);
    ButtonGroupChannels->addButton(RadioButtonChannelsParametricStereo, CAudioParam::AM_P_STEREO);
    ButtonGroupSampleRate->addButton(RadioButton12kHz, CAudioParam::AS_12KHZ);
    ButtonGroupSampleRate->addButton(RadioButton24kHz, CAudioParam::AS_24KHZ);
    ButtonGroupSampleRate->addButton(RadioButton48kHz, CAudioParam::AS_48KHZ);

    connect(ButtonGroupChannels, &QButtonGroup::idClicked, this, [this](int id) {
        audio.eAudioMode = static_cast<CAudioParam::EAudioMode>(id);
        applyEdit();
    });
    connect(ButtonGroupSampleRate, &QButtonGroup::idClicked, this, [this](int id) {
        audio.eAudioSamplRate = static_cast<CAudioParam::EAudSamRat>(id);
        if (id == CAudioParam::AS_48KHZ) audio.eSBRFlag = CAudioParam::SB_NOT_USED;
        applyEdit();
    });
    connect(CheckBoxSBR, &QCheckBox::toggled, this, [this](bool checked) {
        audio.eSBRFlag = checked ? CAudioParam::SB_USED : CAudioParam::SB_NOT_USED;
        applyEdit();
    });
}

AACCodecParams::~AACCodecParams()
{
	/* Save window position */
	CWinGeom s;
	if (bLastPositionValid)
	{
		s.iXPos = iLastXPosition;
		s.iYPos = iLastYPosition;
	}
	else {
		QRect WinGeom = geometry();
		if (WinGeom.isValid() && !WinGeom.isEmpty() && !WinGeom.isNull()) {
			s.iXPos = WinGeom.x();
			s.iYPos = WinGeom.y();
		}
	}
	Settings.Put("Codec Dialog", s);
}

void AACCodecParams::reject()
{ 
	GetDialogPosition();
	QDialog::reject();
}

void AACCodecParams::applyEdit()
{
    // PS requires SBR. Mode E permits a 48 kHz core only for AAC-LC.
    if (audio.eAudioMode == CAudioParam::AM_P_STEREO)
        audio.eSBRFlag = CAudioParam::SB_USED;
    if ((modeE && audio.eSBRFlag == CAudioParam::SB_USED) ||
        (!modeE && audio.eAudioMode == CAudioParam::AM_STEREO))
        audio.eAudioSamplRate = CAudioParam::AS_24KHZ;
    updateControls();
    emit parametersChanged(audio);
}

void AACCodecParams::Refresh(const CAudioParam& ap, bool wideband)
{
    audio = ap;
    modeE = wideband;
    if (!supported.stereo) audio.eAudioMode = CAudioParam::AM_MONO;
    if (!supported.ps && audio.eAudioMode == CAudioParam::AM_P_STEREO)
        audio.eAudioMode = CAudioParam::AM_STEREO;
    if (!supported.sbr) audio.eSBRFlag = CAudioParam::SB_NOT_USED;
    if (!modeE && audio.eAudioMode == CAudioParam::AM_STEREO)
        audio.eAudioSamplRate = CAudioParam::AS_24KHZ;
    if (ap.eAudioMode != audio.eAudioMode || ap.eAudioSamplRate != audio.eAudioSamplRate ||
        ap.eSBRFlag != audio.eSBRFlag)
        emit parametersChanged(audio);
    updateControls();
}

void AACCodecParams::updateControls()
{
    const bool ps = audio.eAudioMode == CAudioParam::AM_P_STEREO;
    const bool sbr = audio.eSBRFlag == CAudioParam::SB_USED;
    const QSignalBlocker block(CheckBoxSBR);
    if (auto* channel = ButtonGroupChannels->button(audio.eAudioMode)) channel->setChecked(true);
    if (auto* rate = ButtonGroupSampleRate->button(audio.eAudioSamplRate)) rate->setChecked(true);
    RadioButton12kHz->setEnabled(!modeE && audio.eAudioMode != CAudioParam::AM_STEREO);
    RadioButton48kHz->setEnabled(modeE && !ps);
    CheckBoxSBR->setChecked(sbr);
    CheckBoxSBR->setEnabled(supported.sbr && !ps);
    const int core = audio.eAudioSamplRate == CAudioParam::AS_12KHZ ? 12 :
                     audio.eAudioSamplRate == CAudioParam::AS_48KHZ ? 48 : 24;
    LabelPcmRate->setText(tr("%1 kHz").arg(sbr ? core * 2 : core));
    LabelInfoDescription->setText(ps ? tr("HE-AAC v2 (parametric stereo)") :
                                  sbr ? tr("HE-AAC (SBR)") : tr("AAC-LC"));
}

void AACCodecParams::Toggle(void)
{
	bWasVisible = isVisible();
	if (bWasVisible)
	{
		GetDialogPosition();
		hide();
	}
	else
		show();
}

void AACCodecParams::Show(bool bShow)
{
	if (bShow)
	{
		if (bWasVisible)
			show();
	}
	else {
		bWasVisible = isVisible();
		if (bWasVisible)
			GetDialogPosition();
		hide();
	}
}

void AACCodecParams::GetDialogPosition(void)
{
	QRect WinGeom = geometry();
	if (WinGeom.isValid() && !WinGeom.isEmpty() && !WinGeom.isNull())
	{
		iLastXPosition = WinGeom.x();
		iLastYPosition = WinGeom.y();
		bLastPositionValid = true;
	}
}

