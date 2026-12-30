/******************************************************************************\
 * Technische Universitaet Darmstadt, Institut fuer Nachrichtentechnik
 * Copyright (c) 2001
 *
 * Original Author(s):
 *	Volker Fischer
 *
 * Qwt 5-6 conversion Author(s):
 *  David Flamand
 *
 * Description:
 *	Charts of the receiver, displayed with CGraphWidget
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

#include "DRMPlot.h"
#include "../PlotManager.h"
#include <cmath>
#include <algorithm>
#include "../matlib/MatlibSigProToolbox.h"
#include "../modee/Evaluation.h"

/* Implementation *************************************************************/
CDRMPlot::CDRMPlot(QWidget* parent, CGraphWidget* SuppliedPlot) :
	SuppliedPlot(SuppliedPlot), DialogPlot(nullptr), bActive(false),
	CurCharType(NONE_OLD), InitCharType(NONE_OLD),
	eLastSDCCodingScheme((ECodScheme)-1), eLastMSCCodingScheme((ECodScheme)-1),
	bLastAudioDecoder(false), pDRMRec(nullptr),
	iAudSampleRate(0), iSigSampleRate(0),
	iLastXoredSampleRate(0), iLastChanMode(-1)
{
	/* Create new plot if none is supplied */
	if (SuppliedPlot == nullptr)
	{
		DialogPlot = new CPlotDialog(parent);
		plot = DialogPlot->GetPlot();
	}
	else
		plot = SuppliedPlot;

	/* Set default style */
	SetPlotStyle(0);

	/* Connections */
	connect(&TimerChart, SIGNAL(timeout()), this, SLOT(OnTimerChart()));
	connect(plot, SIGNAL(selected(const QPointF &)),
		this, SLOT(OnSelected(const QPointF &)));
	if (DialogPlot != nullptr)
	{
		connect(DialogPlot, SIGNAL(activate()), this, SLOT(activate()));
		connect(DialogPlot, SIGNAL(deactivate()), this, SLOT(deactivate()));
	}
}

CDRMPlot::~CDRMPlot()
{
	deactivate();
	/* Delete DialogPlot if exist */
	if (DialogPlot != nullptr)
		delete DialogPlot;
}

void CDRMPlot::UpdateAnalogBWMarker()
{
	if (CurCharType == INPUT_SIG_PSD_ANALOG)
	{
		_REAL rCenterFreq, rBandwidth;
		/* Get data and parameters from modules */
        pDRMRec->GetAMBWParameters(rCenterFreq, rBandwidth);
		/* Prepare graph and set data */
        SetDCCarrier(pDRMRec->GetAMMixerFrequencyOffset());
		SetBWMarker(rCenterFreq, rBandwidth);
	}
}

bool CDRMPlot::supportsModeE(ECharType type)
{
    switch (type) {
    case INPUT_SIG_PSD:
    case INPUTSPECTRUM_NO_AV:
    case INP_SPEC_WATERF:
    case AUDIO_SPECTRUM:
    case SNR_SPECTRUM:
    case FAC_CONSTELLATION:
    case SDC_CONSTELLATION:
    case MSC_CONSTELLATION:
    case ALL_CONSTELLATION:
        return true;
    default:
        return false;
    }
}

void CDRMPlot::SetupInputAxis()
{
    if (pDRMRec->isModeE()) {
        const double half = modee::SampleRate / 2000.;
        plot->SetAxisScale(CGraphWidget::X_BOTTOM, -half, half);
        plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Frequency offset [kHz]"));
    } else {
        plot->SetAxisScale(CGraphWidget::X_BOTTOM, pDRMRec->ConvertFrequency(0)/1000.,
                           pDRMRec->ConvertFrequency(iSigSampleRate/2.)/1000.);
    }
}

void CDRMPlot::OnTimerChart()
{
	CParameter& Parameters = *pDRMRec->GetParameters();

	/* CHART ******************************************************************/
	CVector<_REAL>	vecrData;
	CVector<_REAL>	vecrData2;
	CVector<_COMPLEX>	veccData1, veccData2, veccData3;
	CVector<_REAL>	vecrScale;
	_REAL		rLowerBound, rHigherBound;
	_REAL		rStartGuard, rEndGuard;
	_REAL		rPDSBegin, rPDSEnd;
	_REAL		rFreqAcquVal;
	_REAL		rCenterFreq, rBandwidth;

    _REAL rDCFrequency;
    ECodScheme eSDCCodingScheme, eMSCCodingScheme;
    bool bAudioDecoder;
    int iChanMode;
    const bool wide = pDRMRec->isModeE();
    const auto& progress = pDRMRec->modeEProgress;
    if (wide) {
        iSigSampleRate = modee::SampleRate;
        iAudSampleRate = progress.rate;
        iChanMode = -2; // complex, centred baseband
        bAudioDecoder = progress.selected >= 0 && progress.rate > 0;
        rDCFrequency = progress.status.offsetHz;
        eSDCCodingScheme = CS_1_SM;
        eMSCCodingScheme = progress.mux.qam16 ? CS_2_SM : CS_1_SM;
    } else {
        Parameters.Lock();
        rDCFrequency = Parameters.GetDCFrequency();
        eSDCCodingScheme = Parameters.eSDCCodingScheme;
        eMSCCodingScheme = Parameters.eMSCCodingScheme;
        bAudioDecoder = !Parameters.audiodecoder.empty();
        iAudSampleRate = Parameters.GetAudSampleRate();
        iSigSampleRate = Parameters.GetSigSampleRate();
        iChanMode = pDRMRec->GetInChanSel();
        Parameters.Unlock();
    }
    // A detached chart may have been opened before the input changed.
    const auto type = wide && !supportsModeE(CurCharType) ? INPUT_SIG_PSD : CurCharType;

	/* Needed to detect sample rate change */
	const int iXoredSampleRate = iAudSampleRate ^ iSigSampleRate;

	CPlotManager& PlotManager = *pDRMRec->GetPlotManager();

	/* First check if plot must be set up */
	bool change = false;
	if (InitCharType != type ||
		iLastXoredSampleRate != iXoredSampleRate ||
		iLastChanMode != iChanMode)
	{
		InitCharType = type;
		iLastXoredSampleRate = iXoredSampleRate;
		iLastChanMode = iChanMode;
		change = true;
		PlotDefaults();
	}
	switch (type)
	{
	case AVERAGED_IR:
		/* Get data from module */
		PlotManager.GetAvPoDeSp(vecrData, vecrScale, rLowerBound, rHigherBound,
			rStartGuard, rEndGuard, rPDSBegin, rPDSEnd);

		if (vecrScale.Size() != 0)
		{
			if (change) SetupAvIR();
			SetVerticalBounds(rStartGuard, rEndGuard, rPDSBegin, rPDSEnd);
			SetHorizontalBounds(vecrScale[0], vecrScale[vecrScale.Size() - 1], rLowerBound, rHigherBound);
			SetData(vecrData, vecrScale);
        }
		else
		{
			/* No input data, clear plot (by resetting it) */
			SetupAvIR();
		}
		break;

	case TRANSFERFUNCTION:
		/* Get data from module */
		PlotManager.GetTransferFunction(vecrData, vecrData2, vecrScale);

		if (change) SetupTranFct();
		/* Prepare graph and set data */
		plot->SetAxisScale(CGraphWidget::X_BOTTOM, (double) 0.0, (double) vecrScale.Size());
		SetData(vecrData, vecrData2, vecrScale);
		break;

    case POWER_SPEC_DENSITY: // "Shifted PSD" - works for file input, displaced on sound card input
		/* Get data from module */
        pDRMRec->GetPowDenSpec(vecrData, vecrScale);

		if (change) SetupPSD();
		/* Set data */
		SetData(vecrData, vecrScale);
		break;

    case SNR_SPECTRUM: // "SNR Spectrum"
		/* Get data from module */
        if (wide) {
            const auto& e = progress.status.evaluation;
            if (e && progress.status.frame >= 0) {
                vecrData.Init(modee::Carriers);
                vecrScale.Init(modee::Carriers);
                for (int i = 0; i < modee::Carriers; ++i) {
                    vecrData[i] = std::isfinite(e->carrierMER[i]) ? e->carrierMER[i] : 0.;
                    vecrScale[i] = i-modee::Edge;
                }
            }
        } else PlotManager.GetSNRProfile(vecrData, vecrScale);

		if (change) SetupSNRSpectrum();
		/* Prepare graph and set data */
		AutoScale3(vecrData, vecrScale);
        if (wide) plot->SetAxisScale(CGraphWidget::X_BOTTOM,-modee::Edge,modee::Edge);
		SetData(vecrData, vecrScale);
		break;

    case INPUTSPECTRUM_NO_AV:
		/* Get data from module */
        pDRMRec->GetInputSpec(vecrData, vecrScale);

		if (change) {
            SetupInpSpec();
            if (wide) plot->SetAxisTitle(CGraphWidget::Y_LEFT,tr("Input spectrum [dBFS]"));
        }
		/* Prepare graph and set data */
		SetDCCarrier(rDCFrequency);
		SetData(vecrData, vecrScale);
		break;

    case INP_SPEC_WATERF: // "Waterfall"
		/* Get data from module */
        pDRMRec->GetInputSpec(vecrData, vecrScale);

		if (change) SetupInpSpecWaterf();
        if (vecrData.Size()) SetInpSpecWaterf(vecrData, vecrScale);
        else if (wide) {
            // Discard the previous signal's waterfall while awaiting fresh I/Q.
            plot->SetWaterfallVisible(false);
            InitCharType = NONE_OLD;
        }
		break;

    case INPUT_SIG_PSD:
		/* Get data from module */
        if (wide) pDRMRec->GetInputPSD(vecrData,vecrScale);
        else PlotManager.GetInputPSD(vecrData, vecrScale);

        if (change) {
            SetupInpPSD();
            if (wide) {
                plot->SetAxisTitle(CGraphWidget::Y_LEFT,tr("Input PSD [dBFS/Hz]"));
                plot->SetAxisScale(CGraphWidget::Y_LEFT,-150.,-30.);
            }
        }
		/* Prepare graph and set data */
		SetDCCarrier(rDCFrequency);
		SetData(vecrData, vecrScale);
		break;

	case INPUT_SIG_PSD_ANALOG:
		/* Get data and parameters from modules */
        pDRMRec->GetInputPSD(vecrData, vecrScale);
        pDRMRec->GetAMBWParameters(rCenterFreq, rBandwidth);

		if (change) SetupInpPSD();
		/* Prepare graph and set data */
        SetDCCarrier(pDRMRec->GetAMMixerFrequencyOffset());
		SetBWMarker(rCenterFreq, rBandwidth);
		SetData(vecrData, vecrScale);
		break;

	case AUDIO_SPECTRUM:
		/* Get data from module */
        pDRMRec->GetAudioSpec(vecrData, vecrScale);

		if (change || bLastAudioDecoder != bAudioDecoder)
		{
			bLastAudioDecoder = bAudioDecoder;
			SetupAudioSpec(bAudioDecoder);
		}
		/* Set data */
		if (bAudioDecoder)
			SetData(vecrData, vecrScale);
		break;

	case FREQ_SAM_OFFS_HIST:
		/* Get data from module */
		PlotManager.GetFreqSamOffsHist(vecrData, vecrData2, vecrScale, rFreqAcquVal);

		if (change) SetupFreqSamOffsHist();
		/* Prepare graph and set data */
		plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("Freq. Offset [Hz] rel. to ")
            + QString().setNum(pDRMRec->ConvertFrequency(rFreqAcquVal))
			+ " Hz");
		AutoScale(vecrData, vecrData2, vecrScale);
		SetData(vecrData, vecrData2, vecrScale);
		break;

	case DOPPLER_DELAY_HIST:
		/* Get data from module */
		PlotManager.GetDopplerDelHist(vecrData, vecrData2, vecrScale);

		if (change) SetupDopplerDelayHist();
		/* Prepare graph and set data */
		plot->SetAxisScale(CGraphWidget::X_BOTTOM, (double) vecrScale[0], (double) 0.0);
		SetData(vecrData, vecrData2, vecrScale);
		break;

	case SNR_AUDIO_HIST:
		/* Get data from module */
		PlotManager.GetSNRHist(vecrData, vecrData2, vecrScale);

		if (change) SetupSNRAudHist();
		/* Prepare graph and set data */
		AutoScale2(vecrData, vecrData2, vecrScale);
		SetData(vecrData, vecrData2, vecrScale);
		break;

	case FAC_CONSTELLATION:
		/* Get data vector */
        pDRMRec->GetFACMLCVectorSpace(veccData1);

		if (change) SetupFACConst();
		/* Set data */
		SetData(veccData1);
		break;

	case SDC_CONSTELLATION:
		/* Get data vector */
        pDRMRec->GetSDCMLCVectorSpace(veccData1);

		if (change || eLastSDCCodingScheme != eSDCCodingScheme)
		{
			eLastSDCCodingScheme = eSDCCodingScheme;
			SetupSDCConst(eSDCCodingScheme);
		}
		/* Set data */
		SetData(veccData1);
		break;

	case MSC_CONSTELLATION:
		/* Get data vector */
        pDRMRec->GetMSCMLCVectorSpace(veccData1);

		if (change || eLastMSCCodingScheme != eMSCCodingScheme)
		{
			eLastMSCCodingScheme = eMSCCodingScheme;
			SetupMSCConst(eMSCCodingScheme);
		}
		/* Set data */
		SetData(veccData1);
		break;

	case ALL_CONSTELLATION:
		/* Get data vectors */
        pDRMRec->GetMSCMLCVectorSpace(veccData1);
        pDRMRec->GetSDCMLCVectorSpace(veccData2);
        pDRMRec->GetFACMLCVectorSpace(veccData3);

		if (change) SetupAllConst();
		/* Set data */
		SetData(veccData1, veccData2, veccData3);
		break;

	case NONE_OLD:
		break;
	}
}

void CDRMPlot::SetupChart(const ECharType eNewType)
{
	if (eNewType != NONE_OLD)
	{
		/* Set internal variable */
		CurCharType = eNewType;

		/* Update help text connected with the plot widget */
		AddWhatsThisHelpChar(eNewType);

		/* Update chart */
		if (bActive)
			OnTimerChart();

		/* Set up timer */
		switch (eNewType)
		{
		case INP_SPEC_WATERF:
			/* Very fast update */
			TimerChart.setInterval(GUI_CONTROL_UPDATE_WATERFALL);
			break;

		case AVERAGED_IR:
		case TRANSFERFUNCTION:
		case POWER_SPEC_DENSITY:
		case INPUT_SIG_PSD:
		case INPUT_SIG_PSD_ANALOG:
		case SNR_SPECTRUM:
			/* Fast update */
			TimerChart.setInterval(GUI_CONTROL_UPDATE_TIME_FAST);
			break;

		case FAC_CONSTELLATION:
		case SDC_CONSTELLATION:
		case MSC_CONSTELLATION:
		case ALL_CONSTELLATION:
		case INPUTSPECTRUM_NO_AV:
		case AUDIO_SPECTRUM:
		case FREQ_SAM_OFFS_HIST:
		case DOPPLER_DELAY_HIST:
		case SNR_AUDIO_HIST:
			/* Slow update of plot */
			TimerChart.setInterval(GUI_CONTROL_UPDATE_TIME);
			break;

		case NONE_OLD:
			break;
		}
	}
}

void CDRMPlot::activate()
{
	/* Set active flag */
	bActive = true;

	/* Force re-initialization */
	InitCharType = NONE_OLD;
	SetupChart(CurCharType);

	/* Activate real-time timers when window is shown */
	TimerChart.start();
}

void CDRMPlot::deactivate()
{
	/* Deactivate real-time timers when window is hide to save CPU power */
	TimerChart.stop();

	/* Free some resources */
	PlotDefaults();

	/* Clear active flag */
	bActive = false;
}

void CDRMPlot::SetDisplayColor(const QColor& color)
{
	DisplayColor = color;
	ApplyPlotColors();
}

void CDRMPlot::ApplyPlotColors()
{
	// Only the green-on-black style follows the receiver display colour.
	QColor grid = MainGridColorPlot;
	if (BckgrdColorPlot == GREENBLACK_BCKGRD_COLOR_PLOT && DisplayColor.isValid())
	{
		// Half brightness preserves the original dark red for a red display.
		grid = QColor((DisplayColor.red() + 1) / 2, (DisplayColor.green() + 1) / 2,
		              (DisplayColor.blue() + 1) / 2);
	}
	plot->SetColors(BckgrdColorPlot, grid);
}

void CDRMPlot::SetPlotStyle(const int iNewStyleID)
{
	switch (iNewStyleID)
	{
	case 1:
		MainPenColorPlot = GREENBLACK_MAIN_PEN_COLOR_PLOT;
		MainPenColorConst = GREENBLACK_MAIN_PEN_COLOR_CONSTELLATION;
		BckgrdColorPlot = GREENBLACK_BCKGRD_COLOR_PLOT;
		MainGridColorPlot = GREENBLACK_MAIN_GRID_COLOR_PLOT;
		SpecLine1ColorPlot = GREENBLACK_SPEC_LINE1_COLOR_PLOT;
		SpecLine2ColorPlot = GREENBLACK_SPEC_LINE2_COLOR_PLOT;
		PassBandColorPlot = GREENBLACK_PASS_BAND_COLOR_PLOT;
		break;

	case 2:
		MainPenColorPlot = BLACKGREY_MAIN_PEN_COLOR_PLOT;
		MainPenColorConst = BLACKGREY_MAIN_PEN_COLOR_CONSTELLATION;
		BckgrdColorPlot = BLACKGREY_BCKGRD_COLOR_PLOT;
		MainGridColorPlot = BLACKGREY_MAIN_GRID_COLOR_PLOT;
		SpecLine1ColorPlot = BLACKGREY_SPEC_LINE1_COLOR_PLOT;
		SpecLine2ColorPlot = BLACKGREY_SPEC_LINE2_COLOR_PLOT;
		PassBandColorPlot = BLACKGREY_PASS_BAND_COLOR_PLOT;
		break;

	case 0: /* 0 is default */
	default:
		MainPenColorPlot = BLUEWHITE_MAIN_PEN_COLOR_PLOT;
		MainPenColorConst = BLUEWHITE_MAIN_PEN_COLOR_CONSTELLATION;
		BckgrdColorPlot = BLUEWHITE_BCKGRD_COLOR_PLOT;
		MainGridColorPlot = BLUEWHITE_MAIN_GRID_COLOR_PLOT;
		SpecLine1ColorPlot = BLUEWHITE_SPEC_LINE1_COLOR_PLOT;
		SpecLine2ColorPlot = BLUEWHITE_SPEC_LINE2_COLOR_PLOT;
		PassBandColorPlot = BLUEWHITE_PASS_BAND_COLOR_PLOT;
		break;
	}

	/* Apply colors */
	ApplyPlotColors();

	/* Make sure that plot are being initialized again */
	InitCharType = NONE_OLD;
}

static QList<QPointF> ToPoints(const CVector<_REAL>& vecrScale,
                              const CVector<_REAL>& vecrData)
{
	const int iSize = std::min(vecrScale.Size(), vecrData.Size());
	QList<QPointF> Points;
	Points.reserve(iSize);
	for (int i = 0; i < iSize; i++)
	{
		/* The logarithm of an empty bin is not finite */
		if (std::isfinite(vecrData[i]))
			Points.append(QPointF(vecrScale[i], vecrData[i]));
	}
	return Points;
}

void CDRMPlot::SetData(CVector<_REAL>& vecrData, CVector<_REAL>& vecrScale)
{
	plot->SetCurveData(CGraphWidget::CURVE_1, ToPoints(vecrScale, vecrData));
}

void CDRMPlot::SetData(CVector<_REAL>& vecrData1, CVector<_REAL>& vecrData2,
                       CVector<_REAL>& vecrScale)
{
	plot->SetCurveData(CGraphWidget::CURVE_1, ToPoints(vecrScale, vecrData1));
	plot->SetCurveData(CGraphWidget::CURVE_2, ToPoints(vecrScale, vecrData2));
}

void CDRMPlot::SetData(CGraphWidget::ECloud eCloud, CVector<_COMPLEX>& veccData)
{
	const int iSize = veccData.Size();
	QList<QPointF> Points;
	Points.reserve(iSize);
	for (int i = 0; i < iSize; i++)
		Points.append(QPointF(veccData[i].real(), veccData[i].imag()));
	plot->SetCloudData(eCloud, Points);
}

void CDRMPlot::SetData(CVector<_COMPLEX>& veccData)
{
	SetData(CGraphWidget::CLOUD_1, veccData);
}

void CDRMPlot::SetData(CVector<_COMPLEX>& veccMSCConst,
                       CVector<_COMPLEX>& veccSDCConst,
                       CVector<_COMPLEX>& veccFACConst)
{
	SetData(CGraphWidget::CLOUD_1, veccMSCConst);
	SetData(CGraphWidget::CLOUD_2, veccSDCConst);
	SetData(CGraphWidget::CLOUD_3, veccFACConst);
}

void CDRMPlot::PlotDefaults()
{
	/* Set default value of plot items */
	plot->Reset();
	ApplyPlotColors();
}

void CDRMPlot::SetupAvIR()
{
	/* Init chart for averaged impulse response */
	plot->SetTitle(tr("Channel Impulse Response"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, false);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Time [ms]"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("IR [dB]"));

	/* Curves color */
	plot->SetupMarker(CGraphWidget::MARKER_1, Qt::Vertical, SpecLine1ColorPlot);
	plot->SetupMarker(CGraphWidget::MARKER_2, Qt::Vertical, SpecLine1ColorPlot);
	plot->SetupMarker(CGraphWidget::MARKER_3, Qt::Vertical, SpecLine2ColorPlot);
	plot->SetupMarker(CGraphWidget::MARKER_4, Qt::Vertical, SpecLine2ColorPlot);
	plot->SetupMarker(CGraphWidget::MARKER_5, Qt::Horizontal, SpecLine1ColorPlot);
	plot->SetupCurve(CGraphWidget::CURVE_1, MainPenColorPlot, 2);
}


void CDRMPlot::SetVerticalBounds(
	const _REAL rStartGuard, const _REAL rEndGuard,
	const _REAL rBeginIR, const _REAL rEndIR)
{
	/* Fixed scale */
	const double cdAxMinLeft = (double) -20.0;
	const double cdAxMaxLeft = (double) 40.0;
	plot->SetAxisScale(CGraphWidget::Y_LEFT, cdAxMinLeft, cdAxMaxLeft);

	/* These bounds show the beginning and end of the guard-interval */
	plot->SetMarkerPos(CGraphWidget::MARKER_1, rStartGuard);
	plot->SetMarkerPos(CGraphWidget::MARKER_2, rEndGuard);

	/* Estimated begin and end of impulse response */
	plot->SetMarkerPos(CGraphWidget::MARKER_3, rBeginIR);
	plot->SetMarkerPos(CGraphWidget::MARKER_4, rEndIR);
}

void CDRMPlot::SetHorizontalBounds( _REAL rScaleMin, _REAL rScaleMax, _REAL rLowerB, _REAL rHigherB)
{
	/* Adjust scale for x-axis */
	plot->SetAxisScale(CGraphWidget::X_BOTTOM, (double) rScaleMin, (double) rScaleMax);

	/* This bound shows the peak detection bound from timing tracking. Only
	   include highest bound */
	plot->SetMarkerPos(CGraphWidget::MARKER_5, Max(rHigherB, rLowerB));
}

void CDRMPlot::SetupTranFct()
{
	/* Init chart for transfer function */
	plot->SetTitle(tr("Channel Transfer Function / Group Delay"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, true);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Carrier Index"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("TF [dB]"));

	plot->SetAxisTitle(CGraphWidget::Y_RIGHT, tr("Group Delay [ms]"));
	plot->SetAxisScale(CGraphWidget::Y_RIGHT, (double) -50.0, (double) 50.0);

	/* Fixed scale */
	plot->SetAxisScale(CGraphWidget::Y_LEFT, (double) -85.0, (double) -35.0);

	/* Curve colors */
	plot->SetupCurve(CGraphWidget::CURVE_1, MainPenColorPlot, 2, tr("Transf. Fct."));
	plot->SetupCurve(CGraphWidget::CURVE_2, SpecLine2ColorPlot, 1, tr("Group Del."));
}

void CDRMPlot::SetupAudioSpec(bool bAudioDecoder)
{
	/* Init chart for audio spectrum */
	if (bAudioDecoder)
		plot->SetTitle(tr("Audio Spectrum"));
	else
	{
		plot->SetTitle(tr("No audio decoding possible"));
		plot->SetCurveData(CGraphWidget::CURVE_1, QList<QPointF>());
	}
	plot->EnableAxis(CGraphWidget::Y_RIGHT, false);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Frequency [kHz]"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_LEFT, "AS [dB]");

	/* Fixed scale */
	plot->SetAxisScale(CGraphWidget::Y_LEFT, (double) -100.0, (double) -20.0);
	int iMaxAudioFrequency = MAX_SPEC_AUDIO_FREQUENCY;
	if (iAudSampleRate > 0 && iMaxAudioFrequency > iAudSampleRate/2)
		iMaxAudioFrequency = iAudSampleRate/2;
	const double dBandwidth = double(iMaxAudioFrequency) / 1000;
	plot->SetAxisScale(CGraphWidget::X_BOTTOM, (double) 0.0, dBandwidth);

	/* Curve color */
	plot->SetupCurve(CGraphWidget::CURVE_1, MainPenColorPlot, 2);
}

void CDRMPlot::SetupFreqSamOffsHist()
{
	/* Init chart for transfer function. Enable right axis, too */
	plot->SetTitle(tr("Rel. Frequency Offset / Sample Rate Offset History"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, true);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Time [s]"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_RIGHT, tr("Sample Rate Offset [Hz]"));

	/* Curve colors */
	plot->SetupCurve(CGraphWidget::CURVE_1, MainPenColorPlot, 2, tr("Freq."));
	plot->SetupCurve(CGraphWidget::CURVE_2, SpecLine2ColorPlot, 1, tr("Samp."));
}

void CDRMPlot::AutoScale(CVector<_REAL>& vecrData,
                         CVector<_REAL>& vecrData2,
                         CVector<_REAL>& vecrScale)
{
	/* Customized auto-scaling. We adjust the y scale so that it is not larger
	   than rMinScaleRange"  */
	const _REAL rMinScaleRange = (_REAL) 1.0; /* Hz */

	/* Get maximum and minimum values */
	_REAL MaxFreq = -_MAXREAL;
	_REAL MinFreq = _MAXREAL;
	_REAL MaxSam = -_MAXREAL;
	_REAL MinSam = _MAXREAL;

	const int iSize = vecrScale.Size();
	for (int i = 0; i < iSize; i++)
	{
		if (vecrData[i] > MaxFreq)
			MaxFreq = vecrData[i];

		if (vecrData[i] < MinFreq)
			MinFreq = vecrData[i];

		if (vecrData2[i] > MaxSam)
			MaxSam = vecrData2[i];

		if (vecrData2[i] < MinSam)
			MinSam = vecrData2[i];
	}

	/* Apply scale to plot */
	plot->SetAxisScale(CGraphWidget::Y_LEFT, (double) Floor(MinFreq / rMinScaleRange),
		(double) Ceil(MaxFreq / rMinScaleRange));
	plot->SetAxisScale(CGraphWidget::Y_RIGHT, (double) Floor(MinSam / rMinScaleRange),
		(double) Ceil(MaxSam / rMinScaleRange));
	plot->SetAxisScale(CGraphWidget::X_BOTTOM, (double) vecrScale[0], (double) 0.0);
}

void CDRMPlot::SetupDopplerDelayHist()
{
	/* Init chart for transfer function. Enable right axis, too */
	plot->SetTitle(tr("Delay / Doppler History"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, true);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Time [min]"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("Delay [ms]"));
	plot->SetAxisTitle(CGraphWidget::Y_RIGHT, tr("Doppler [Hz]"));

	/* Fixed scale */
	plot->SetAxisScale(CGraphWidget::Y_LEFT, (double) 0.0, (double) 10.0);
	plot->SetAxisScale(CGraphWidget::Y_RIGHT, (double) 0.0, (double) 4.0);

	/* Curve colors */
	plot->SetupCurve(CGraphWidget::CURVE_1, MainPenColorPlot, 2, tr("Delay"));
	plot->SetupCurve(CGraphWidget::CURVE_2, SpecLine2ColorPlot, 1, tr("Doppler"));
}

void CDRMPlot::SetupSNRAudHist()
{
	/* Init chart for transfer function. Enable right axis, too */
	plot->SetTitle(tr("SNR / Correctly Decoded Audio History"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, true);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Time [min]"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("SNR [dB]"));
	plot->SetAxisTitle(CGraphWidget::Y_RIGHT, tr("Corr. Dec. Audio / DRM-Frame"));

	/* Curve colors */
	plot->SetupCurve(CGraphWidget::CURVE_1, MainPenColorPlot, 2, tr("SNR"));
	plot->SetupCurve(CGraphWidget::CURVE_2, SpecLine2ColorPlot, 1, tr("Audio"));
}

void CDRMPlot::AutoScale2(CVector<_REAL>& vecrData,
                          CVector<_REAL>& vecrData2,
                          CVector<_REAL>& vecrScale)
{
	(void)vecrData2;

	/* Customized auto-scaling. We adjust the y scale maximum so that it
	   is not more than "rMaxDisToMax" to the curve */
	const int iMaxDisToMax = 5; /* dB */
	const int iMinValueSNRYScale = 15; /* dB */

	/* Get maximum value */
	_REAL MaxSNR = -_MAXREAL;

	const int iSize = vecrScale.Size();
	for (int i = 0; i < iSize; i++)
	{
		if (vecrData[i] > MaxSNR)
			MaxSNR = vecrData[i];
	}

	/* Quantize scale to a multiple of "iMaxDisToMax" */
	double dMaxYScaleSNR =
		(double) (Ceil(MaxSNR / iMaxDisToMax) * iMaxDisToMax);

	/* Bound at the minimum allowed value */
	if (dMaxYScaleSNR < (double) iMinValueSNRYScale)
		dMaxYScaleSNR = (double) iMinValueSNRYScale;

	/* Ratio between the maximum values for audio and SNR. The ratio should be
	   chosen so that the audio curve is not in the same range as the SNR curve
	   under "normal" conditions to increase readability of curves.
	   Since at very low SNRs, no audio can received anyway so we do not have to
	   check whether the audio y-scale is in range of the curve */
	const _REAL rRatioAudSNR = (double) 1.5;
	const double dMaxYScaleAudio = dMaxYScaleSNR * (double) rRatioAudSNR;

	/* Apply scale to plot */
	plot->SetAxisScale(CGraphWidget::Y_LEFT, (double) 0.0, dMaxYScaleSNR);
	plot->SetAxisScale(CGraphWidget::Y_RIGHT, (double) 0.0, dMaxYScaleAudio);
	plot->SetAxisScale(CGraphWidget::X_BOTTOM, (double) vecrScale[0], (double) 0.0);
}

void CDRMPlot::AutoScale3(CVector<_REAL>& vecrData, CVector<_REAL>& vecrScale)
{
	const int iSize = vecrScale.Size();

	/* Fixed scale for x-axis */
	plot->SetAxisScale(CGraphWidget::X_BOTTOM, (double) 0.0, (double) iSize);

	/* Fixed / variable scale (if SNR is in range, use fixed scale otherwise enlarge scale) */
	/* Get maximum value */
	_REAL rMaxSNR = -_MAXREAL;
	for (int i = 0; i < iSize; i++)
	{
		if (vecrData[i] > rMaxSNR)
			rMaxSNR = vecrData[i];
	}

	double dMaxScaleYAxis = MAX_VAL_SNR_SPEC_Y_AXIS_DB;

	if (rMaxSNR > dMaxScaleYAxis)
	{
		const double rEnlareStep = (double) 10.0; /* dB */
		dMaxScaleYAxis = ceil(rMaxSNR / rEnlareStep) * rEnlareStep;
	}

	/* Set scale */
	plot->SetAxisScale(CGraphWidget::Y_LEFT, MIN_VAL_SNR_SPEC_Y_AXIS_DB, dMaxScaleYAxis);
}

void CDRMPlot::SetupPSD()
{
	/* Init chart for power spectram density estimation */
	plot->SetTitle(tr("Shifted Power Spectral Density of Input Signal"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, false);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Frequency [kHz]"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("PSD [dB]"));

	/* Fixed scale */
	plot->SetAxisScale(CGraphWidget::X_BOTTOM,
		(double) 0.0, (double) iSigSampleRate / 2000);

	plot->SetAxisScale(CGraphWidget::Y_LEFT, MIN_VAL_SHIF_PSD_Y_AXIS_DB,
		MAX_VAL_SHIF_PSD_Y_AXIS_DB);

	/* Insert line for DC carrier */
	plot->SetupMarker(CGraphWidget::MARKER_1, Qt::Vertical, SpecLine1ColorPlot);
	plot->SetMarkerPos(CGraphWidget::MARKER_1, VIRTUAL_INTERMED_FREQ / 1000.0);

	/* Curve color */
	plot->SetupCurve(CGraphWidget::CURVE_1, MainPenColorPlot, 1);
}

void CDRMPlot::SetupSNRSpectrum()
{
	/* Init chart for power spectram density estimation */
	plot->SetTitle(tr("SNR Spectrum (Weighted MER on MSC Cells)"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, false);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Carrier Index"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("WMER [dB]"));

	/* Curve color */
	plot->SetupCurve(CGraphWidget::CURVE_1, MainPenColorPlot, 2);
}

void CDRMPlot::SetupInpSpec()
{
	/* Init chart for power spectram density estimation */
	plot->SetTitle(tr("Input Spectrum"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, false);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Frequency [kHz]"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("Input Spectrum [dB]"));

	/* Fixed scale */
    SetupInputAxis();

	plot->SetAxisScale(CGraphWidget::Y_LEFT, MIN_VAL_INP_SPEC_Y_AXIS_DB,
		MAX_VAL_INP_SPEC_Y_AXIS_DB);

	/* Insert line for DC carrier */
	plot->SetupMarker(CGraphWidget::MARKER_1, Qt::Vertical, SpecLine1ColorPlot);

	/* Curve color */
	plot->SetupCurve(CGraphWidget::CURVE_1, MainPenColorPlot, 1);
}

void CDRMPlot::SetDCCarrier(const _REAL rDCFreq)
{
	/* Insert line for DC carrier */
	plot->SetMarkerPos(CGraphWidget::MARKER_1,
		(pDRMRec->isModeE() ? rDCFreq : pDRMRec->ConvertFrequency(rDCFreq)) / 1000);
}

void CDRMPlot::SetupInpPSD()
{
	/* Init chart for power spectram density estimation */
	plot->SetTitle(tr("Input PSD"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, false);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Frequency [kHz]"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("Input PSD [dB]"));

	/* Fixed scale */
    SetupInputAxis();

    plot->SetAxisScale(CGraphWidget::Y_LEFT, MIN_VAL_INP_SPEC_Y_AXIS_DB, MAX_VAL_INP_SPEC_Y_AXIS_DB);

	/* Insert line for DC carrier */
	plot->SetupMarker(CGraphWidget::MARKER_1, Qt::Vertical, SpecLine1ColorPlot);

	/* Curve color */
	plot->SetupCurve(CGraphWidget::CURVE_1, MainPenColorPlot, 2);
}

void CDRMPlot::SetBWMarker(const _REAL rBWCenter, const _REAL rBWWidth)
{
	/* Insert marker for filter bandwidth if required */
	if (rBWWidth != (_REAL) 0.0)
	{
		QColor Color = PassBandColorPlot;
		Color.setAlpha(125);
		plot->SetBand(
			pDRMRec->ConvertFrequency(
			(rBWCenter - rBWWidth / 2) * (double)iSigSampleRate) / 1000.0,
			pDRMRec->ConvertFrequency(
			(rBWCenter + rBWWidth / 2) * (double)iSigSampleRate) / 1000.0,
			Color);
	}
	else
		plot->ClearBand();
}

void CDRMPlot::SetupInpSpecWaterf()
{
	/* Init chart for waterfall input spectrum */
	plot->SetTitle(tr("Waterfall Input Spectrum"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, false);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Frequency [kHz]"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, false);
	plot->SetGridVisible(false);
	plot->SetWaterfallVisible(true);

	/* Fixed scale */
    SetupInputAxis();
}

void CDRMPlot::SetInpSpecWaterf(CVector<_REAL>& vecrData, CVector<_REAL>&)
{
	/* One value for each pixel of the plot */
	const int scaleWidth = plot->GetPlotWidth();
	if (scaleWidth <= 0 || vecrData.Size() == 0)
		return;
	QList<QRgb> vecLine(scaleWidth);

	/* Resample input data */
	CVector<_REAL> *pvecrResampledData;
	Resample.Resample(&vecrData, &pvecrResampledData, scaleWidth, true);

    if (!pvecrResampledData->Size()) return;
	/* The scaling factor */
	const _REAL rScale = _REAL(pvecrResampledData->Size()) / scaleWidth;

	/* Actual waterfall data */
	QColor color;
	for (int i = 0; i < scaleWidth; i++)
	{
		/* Init some constants */
		const int iMaxHue = 359; /* Range of "Hue" is 0-359 */
		const int iMaxSat = 255; /* Range of saturation is 0-255 */

		/* Stretch width to entire canvas width */
        const int iCurIdx = std::min(pvecrResampledData->Size()-1,
                                     int(Round(_REAL(i) * rScale)));

		/* Translate dB-values in colors */
		const int iCurCol =
			(int) Round(((*pvecrResampledData)[iCurIdx] - MIN_VAL_INP_SPEC_Y_AXIS_DB) /
			(MAX_VAL_INP_SPEC_Y_AXIS_DB - MIN_VAL_INP_SPEC_Y_AXIS_DB) *
			iMaxHue);

		/* Reverse colors and add some offset (to make it look a bit nicer) */
		const int iColOffset = 60;
		int iFinalCol = iMaxHue - iColOffset - iCurCol;
		if (iFinalCol < 0) /* Prevent from out-of-range */
			iFinalCol = 0;

		/* Also change saturation to get dark colors when low level */
		int iCurSat = (int) ((1 - (_REAL) iFinalCol / iMaxHue) * iMaxSat);
		if (iCurSat < 0) /* Prevent from out-of-range */
			iCurSat = 0;

		/* Generate pixel */
		color.setHsv(iFinalCol, iCurSat, iCurSat);
		vecLine[i] = color.rgb();
	}

	plot->AddWaterfallLine(vecLine);
}

void CDRMPlot::SetupFACConst()
{
	/* Init chart for FAC constellation */
	plot->SetTitle(tr("FAC Constellation"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, false);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Real"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("Imaginary"));

	/* Set fixed scale */
	SetQAMGrid(CS_1_SM);

	/* Set marker symbol, same color as in the combined chart */
	plot->SetupCloud(CGraphWidget::CLOUD_1, CGraphWidget::SYM_ELLIPSE,
		FAC_SYMBOL_SIZE, SpecLine2ColorPlot);
}

void CDRMPlot::SetupSDCConst(const ECodScheme eNewCoSc)
{
	/* Init chart for SDC constellation */
	plot->SetTitle(tr("SDC Constellation"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, false);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Real"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("Imaginary"));

	/* Set fixed scale */
	SetQAMGrid(eNewCoSc);

	/* Set marker symbol, same color as in the combined chart */
	plot->SetupCloud(CGraphWidget::CLOUD_1, CGraphWidget::SYM_ELLIPSE,
		SDC_SYMBOL_SIZE, SpecLine1ColorPlot);
}

void CDRMPlot::SetupMSCConst(const ECodScheme eNewCoSc)
{
	/* Init chart for MSC constellation */
	plot->SetTitle(tr("MSC Constellation"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, false);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Real"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("Imaginary"));

	/* Set fixed scale */
	SetQAMGrid(eNewCoSc);

	/* Set marker symbol */
	plot->SetupCloud(CGraphWidget::CLOUD_1, CGraphWidget::SYM_ELLIPSE,
		MSC_SYMBOL_SIZE, MainPenColorConst);
}

void CDRMPlot::SetupAllConst()
{
	/* Init chart for constellation */
	plot->SetTitle(tr("MSC / SDC / FAC Constellation"));
	plot->EnableAxis(CGraphWidget::Y_RIGHT, false);
	plot->SetAxisTitle(CGraphWidget::X_BOTTOM, tr("Real"));
	plot->EnableAxis(CGraphWidget::Y_LEFT, true);
	plot->SetAxisTitle(CGraphWidget::Y_LEFT, tr("Imaginary"));

	/* Set fixed scale */
	SetGrid(1.5, 3, 5);

	/* Set marker symbols */
	plot->SetupCloud(CGraphWidget::CLOUD_1, CGraphWidget::SYM_RECT,
		ALL_MSC_SYMBOL_SIZE, MainPenColorConst, QString("MSC"));
	plot->SetupCloud(CGraphWidget::CLOUD_2, CGraphWidget::SYM_XCROSS,
		ALL_SDC_SYMBOL_SIZE, SpecLine1ColorPlot, QString("SDC"));
	plot->SetupCloud(CGraphWidget::CLOUD_3, CGraphWidget::SYM_ELLIPSE,
		ALL_FAC_SYMBOL_SIZE, SpecLine2ColorPlot, QString("FAC"));
}

void CDRMPlot::SetGrid(double div, int step, int substep)
{
	plot->SetAxisDivisions(CGraphWidget::X_BOTTOM, div, step, substep);
	plot->SetAxisDivisions(CGraphWidget::Y_LEFT, div, step, substep);
}

void CDRMPlot::SetQAMGrid(const ECodScheme eCoSc)
{
	switch (eCoSc)
	{
	case CS_1_SM:
		SetGrid(2.0 / sqrt(2.0), 1, 4); /* QAM4 */
		break;

	case CS_2_SM:
		SetGrid(4.0 / sqrt(10.0), 2, 4); /* QAM16 */
		break;

	default:
		SetGrid(8.0 / sqrt(42.0), 4, 4); /* QAM64 */
		break;
	}
}

void CDRMPlot::OnSelected(const QPointF &pos)
{
	/* Send normalized frequency to receiver */
	const double dMaxxBottom = plot->GetAxisMax(CGraphWidget::X_BOTTOM);

	/* Check if dMaxxBottom is valid */
	if (dMaxxBottom > 0.0)
	{
		/* Get frequency from current cursor position */
		double dFreq = pos.x();

		/* Emit signal containing normalized selected frequency */
		emit xAxisValSet(
            pDRMRec->ConvertFrequency(dFreq * 1000, true) /
            pDRMRec->ConvertFrequency(dMaxxBottom * 1000, true));
	}
}

void CDRMPlot::AddWhatsThisHelpChar(const ECharType NCharType)
{
	QString strCurPlotHelp;

	switch (NCharType)
	{
	case AVERAGED_IR:
		/* Impulse Response */
		strCurPlotHelp =
			tr("<b>Impulse Response:</b> This plot shows "
			   "the estimated Impulse Response (IR) of the channel based on the "
			   "channel estimation. It is the averaged, Hamming Window weighted "
			   "Fourier back transformation of the transfer function. The length "
			   "of PDS estimation and time synchronization tracking is based on "
			   "this function. The two red dashed vertical lines show the "
			   "beginning and the end of the guard-interval. The two black dashed "
			   "vertical lines show the estimated beginning and end of the PDS of "
			   "the channel (derived from the averaged impulse response "
			   "estimation). If the \"First Peak\" timing tracking method is "
			   "chosen, a bound for peak estimation (horizontal dashed red line) "
			   "is shown. Only peaks above this bound are used for timing "
			   "estimation.");
		break;

	case TRANSFERFUNCTION:
		/* Transfer Function */
		strCurPlotHelp =
			tr("<b>Transfer Function / Group Delay:</b> "
			   "This plot shows the squared magnitude and the group delay of "
			   "the estimated channel at each sub-carrier.");
		break;

	case FAC_CONSTELLATION:
	case SDC_CONSTELLATION:
	case MSC_CONSTELLATION:
	case ALL_CONSTELLATION:
		/* Constellations */
		strCurPlotHelp =
			tr("<b>FAC, SDC, MSC:</b> The plots show the "
			   "constellations of the FAC, SDC and MSC logical channel of the DRM "
			   "stream. Depending on the current transmitter settings, the SDC "
			   "and MSC can have 4-QAM, 16-QAM or 64-QAM modulation.");
		break;

	case POWER_SPEC_DENSITY:
		/* Shifted PSD */
		strCurPlotHelp =
			tr("<b>Shifted PSD:</b> This plot shows the "
			   "estimated Power Spectrum Density (PSD) of the input signal. The "
			   "DC frequency (red dashed vertical line) is fixed at 6 kHz. If "
			   "the frequency offset acquisition was successful, the rectangular "
			   "DRM spectrum should show up with a center frequency of 6 kHz. "
			   "This plot represents the frequency synchronized OFDM spectrum. "
			   "If the frequency synchronization was successful, the useful "
			   "signal really shows up only inside the actual DRM bandwidth "
			   "since the side loops have in this case only energy between the "
			   "samples in the frequency domain. On the sample positions outside "
			   "the actual DRM spectrum, the DRM signal has zero crossings "
			   "because of the orthogonality. Therefore this spectrum represents "
			   "NOT the actual spectrum but the \"idealized\" OFDM spectrum.");
			break;

	case SNR_SPECTRUM:
		/* SNR Spectrum (Weighted MER on MSC Cells) */
		strCurPlotHelp =
			tr("<b>SNR Spectrum (Weighted MER on MSC Cells):</b> "
			   "This plot shows the Weighted MER on MSC cells for each carrier "
			   "separately.");
			break;

	case INPUTSPECTRUM_NO_AV:
		/* Input Spectrum */
		strCurPlotHelp =
		tr("<b>Input Spectrum:</b> This plot shows the "
		   "Fast Fourier Transformation (FFT) of the input signal. This plot "
		   "is active in both modes, analog and digital. There is no "
		   "averaging applied. The screen shot of the Evaluation Dialog shows "
		   "the significant shape of a DRM signal (almost rectangular). The "
		   "dashed vertical line shows the estimated DC frequency. This line "
		   "is very important for the analog AM demodulation. Each time a "
		   "new carrier frequency is acquired, the red line shows the "
		   "selected AM spectrum. If more than one AM spectrums are within "
		   "the sound card frequency range, the strongest signal is chosen.");
		break;

    case INPUT_SIG_PSD:
    case INPUT_SIG_PSD_ANALOG:
		/* Input PSD */
		strCurPlotHelp =
			tr("<b>Input PSD:</b> This plot shows the "
			   "estimated power spectral density (PSD) of the input signal. The "
			   "PSD is estimated by averaging some Hamming Window weighted "
			   "Fourier transformed blocks of the input signal samples. The "
			   "dashed vertical line shows the estimated DC frequency.");
		break;

	case AUDIO_SPECTRUM:
		/* Audio Spectrum */
		strCurPlotHelp =
			tr("<b>Audio Spectrum:</b> This plot shows the "
			   "averaged audio spectrum of the currently played audio. With this "
			   "plot the actual audio bandwidth can easily determined. Since a "
			   "linear scale is used for the frequency axis, most of the energy "
			   "of the signal is usually concentrated on the far left side of the "
			   "spectrum.");
		break;

	case FREQ_SAM_OFFS_HIST:
		/* Frequency Offset / Sample Rate Offset History */
		strCurPlotHelp =
			tr("<b>Frequency Offset / Sample Rate Offset History:"
			   "</b> The history "
			   "of the values for frequency offset and sample rate offset "
			   "estimation is shown. If the frequency offset drift is very small, "
			   "this is an indication that the analog front end is of high "
			   "quality.");
		break;

	case DOPPLER_DELAY_HIST:
		/* Doppler / Delay History */
		strCurPlotHelp =
			tr("<b>Doppler / Delay History:</b> "
			   "The history of the values for the "
			   "Doppler and Impulse response length is shown. Large Doppler "
			   "values might be responsable for audio drop-outs.");
		break;

	case SNR_AUDIO_HIST:
		/* SNR History */
		strCurPlotHelp =
			tr("<b>SNR History:</b> "
			   "The history of the values for the "
			   "SNR and correctly decoded audio blocks is shown. The maximum "
			   "achievable number of correctly decoded audio blocks per DRM "
			   "frame is 10 or 5 depending on the audio sample rate (24 kHz "
			   "or 12 kHz AAC core bandwidth).");
		break;

	case INP_SPEC_WATERF:
		/* Waterfall Display of Input Spectrum */
		strCurPlotHelp =
			tr("<b>Waterfall Display of Input Spectrum:</b> "
			   "The input spectrum is displayed as a waterfall type. The "
			   "different colors represent different levels.");
		break;

	case NONE_OLD:
		break;
	}

	/* Main plot */
	plot->setWhatsThis(strCurPlotHelp);
}
