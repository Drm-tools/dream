/******************************************************************************\
 * Input and output tabs of the receiver window.
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later
 * version.
\******************************************************************************/

#ifndef RECEIVERTABS_H
#define RECEIVERTABS_H

#include <QWidget>
#include <QString>
#include <QTimer>
#include <vector>
#include "../main-Qt/crx.h"

class QTabBar;
class QVBoxLayout;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class CLevelMeter;
class CFileMenu;
class CRig;
class CSettings;

/* Input tab: where the signal comes from, with a tab for each kind of source.
   All changes take effect at once. Selecting the sound card or SoapySDR tab
   uses that input, the others wait for a file or an address. */
class CInputTab : public QWidget
{
    Q_OBJECT

public:
    CInputTab(CRx&, CSettings&, CFileMenu*, QWidget* parent = nullptr);
#ifdef HAVE_LIBHAMLIB
    /* The rig is what feeds the sound card: only shown with that source */
    void AddRig(CRig&);
#endif

protected:
    enum ESource { SRC_SOUND, SRC_SOAPY, SRC_SOUND_FILE, SRC_PACKET_FILE, SRC_MDI };
    struct SDevice { QString name, description; ESource source; };

    CRx&                rx;
    CSettings&          Settings;
    CFileMenu*          pFileMenu;
    QTimer              Timer;
    std::vector<SDevice> devices;
    QString             defaultInput;
    QString             currentInput;
    ESource             currentSource;
    QString             lastDevice[2]; /* last used sound card and SDR */

    QTabBar*            pSource;
    QVBoxLayout*        pSourceLayout;
    QLabel*             pDeviceLabel;
    QComboBox*          pDevice;
    QPushButton*        pRefresh;
    QLabel*             pFileLabel;
    QLabel*             pFileName;
    QPushButton*        pOpenFile;
    QPushButton*        pCloseFile;
    QLabel*             pPortLabel;
    QLineEdit*          pPort; /* one of the streams in a pcap file */
    QLabel*             pNoPcap;
    QLabel*             pAddressLabel;
    QLineEdit*          pAddress;
    QPushButton*        pConnect;
    QPushButton*        pDisconnect;
    QLabel*             pAddressHelp;
    QLabel*             pChannelLabel;
    QComboBox*          pChannel;
    QLabel*             pSampleRateLabel;
    QComboBox*          pSampleRate;
    QCheckBox*          pUpscale;
    QLabel*             pDriverLabel;
    QLineEdit*          pDriver;
    QPushButton*        pApplyDriver;
    QLabel*             pNoDevice;
    QWidget*            pRigPanel;
    QLabel*             pInUse;
    QLabel*             pLevelLabel;
    CLevelMeter*          pLevel;
    QLabel*             pPackets;

    ESource SourceOf(const QString& name) const;
    QString PortSuffix() const;
    void Enumerate();
    void ShowSource(ESource);
    void FillDevices(ESource);
    virtual void showEvent(QShowEvent*);
    virtual void hideEvent(QHideEvent*);

protected slots:
    void OnTimer();
    void OnSource(int);
    void OnDevice(int);
    void OnRefresh();
    void OnApplyDriver();
    void OnOpenFile();
    void OnPort();
    void OnConnect();
    void OnDisconnect();
    void OnInputDeviceChanged(QString);
    void OnInputChannelChanged(int);
    void OnInputSampleRateChanged(int);
    void OnUpscaleRatioChanged(int);

signals:
    /* to the working thread */
    void inputSelected(QString);
    void channelSelected(int);
    void sampleRateSelected(int);
    void upscaleSelected(int);
};

/* Output tab: where the audio goes to, volume and recording */
class COutputTab : public QWidget
{
    Q_OBJECT

public:
    COutputTab(CRx&, QWidget* parent = nullptr);
    virtual ~COutputTab();

protected:
    CRx&                rx;
    QComboBox*          pDevice;
    QComboBox*          pChannel;
    QComboBox*          pSampleRate;
    QSlider*            pVolume;
    QLabel*             pVolumeValue;
    QCheckBox*          pMute;
    QCheckBox*          pReverb;
    QCheckBox*          pSaveWave;

    virtual void showEvent(QShowEvent*);

protected slots:
    void OnRefresh();
    void OnOutputDeviceChanged(QString);
    void OnOutputChannelChanged(int);
    void OnOutputSampleRateChanged(int);
    void OnVolume(int);
    void OnSaveWave(bool);

signals:
    /* to the working thread */
    void outputSelected(QString);
    void channelSelected(EOutChanSel);
    void sampleRateSelected(int);
};

#endif
