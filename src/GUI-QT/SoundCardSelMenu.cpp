/******************************************************************************\
 * British Broadcasting Corporation
 * Copyright (c) 2012
 *
 * Author(s):
 *      Julian Cable, David Flamand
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
#include "../Parameter.h"
#include "../DataIO.h"
#include "../DrmReceiver.h"
#include "../DrmTransmitter.h"
#include "SoundCardSelMenu.h"
#include "DialogUtil.h"
#include <QFileDialog>
#include <QApplication>
#include <QLabel>
#include <QMessageBox>
#include <QStyle>
#include <QTimer>
#include <QToolBar>
#include "../util-QT/Util.h"
#include "../util/FileTyper.h"
#include "../main-Qt/crx.h"

#ifdef QT_MULTIMEDIA_LIB
# include <QAudioDeviceInfo>
#endif

#ifdef HAVE_LIBPCAP
# define PCAP_FILES " *.pcap"
#else
# define PCAP_FILES ""
#endif
#ifdef HAVE_LIBSNDFILE
# define SND_FILES "*.iq* *.IQ* *.if* *.aif* *.au *.flac *.ogg *.rf64 *.snd *.wav"
#else
# define SND_FILES "*.if* *.iq* *.IQ* *.pcm* *.txt"
#endif
#define SND_FILE1 SND_FILES " "
#define SND_FILE2 "Sound Files (" SND_FILES ");;"
#define RSCI_FILES "*.rsA *.rsB *.rsC *.rsD *.rsQ *.rsM" PCAP_FILES
#define RSCI_FILE1 RSCI_FILES " "
#define RSCI_FILE2 "MDI/RSCI Files (" RSCI_FILES ");;"


static const CHANSEL InputChannelTable[] =
{
    { "Left Channel",  CS_LEFT_CHAN    },
    { "Right Channel", CS_RIGHT_CHAN   },
    { "L + R",         CS_MIX_CHAN     },
    { "L - R",         CS_SUB_CHAN     },
    { "I/Q Pos",       CS_IQ_POS       },
    { "I/Q Neg",       CS_IQ_NEG       },
    { "I/Q Pos Zero",  CS_IQ_POS_ZERO  },
    { "I/Q Neg Zero",  CS_IQ_NEG_ZERO  },
    { "I/Q Pos Split", CS_IQ_POS_SPLIT },
    { "I/Q Neg Split", CS_IQ_NEG_SPLIT },
    { nullptr, 0 } /* end of list */
};

static const CHANSEL OutputChannelTable[] =
{
    { "Both Channels",              CS_BOTH_BOTH   },
    { "Left -> Left, Right Muted",  CS_LEFT_LEFT   },
    { "Right -> Right, Left Muted", CS_RIGHT_RIGHT },
    { "L + R -> Left, Right Muted", CS_LEFT_MIX    },
    { "L + R -> Right, Left Muted", CS_RIGHT_MIX   },
    { nullptr, 0 } /* end of list */
};

static const int AudioSampleRateTable[] =
{
    11025, 22050, 24000, 44100, 48000, 96000, 192000, 0
};

static const int SignalSampleRateTable[] =
{
    24000, 48000, 96000, 192000, 0
};


/* Implementation *************************************************************/

/* CSoundCardSelMenu **********************************************************/

CSoundCardSelMenu::CSoundCardSelMenu(CTRx& ntrx,
    CFileMenu* pFileMenu, QWidget* parent) : QMenu(parent),
    trx(ntrx),
    menuSigInput(nullptr), menuInputDev(nullptr),
    menuInputSampleRate(nullptr),menuOutputSampleRate(nullptr),
    menuOutputDev(nullptr),
    bReceiver(trx.IsReceiver())
{
    setTitle(tr("Sound Card"));


    if (bReceiver)
    {   /* Receiver */
        menuSigInput = addMenu(tr("Signal Input"));
        menuInputDev = menuSigInput->addMenu(tr("Device"));
        connect(menuInputDev, SIGNAL(triggered(QAction*)), this, SLOT(OnSoundInDevice(QAction*)));

        QMenu* menuAudOutput = addMenu(tr("Audio Output"));
        menuOutputDev = menuAudOutput->addMenu(tr("Device"));

        menuInputChannel = InitChannel(menuSigInput, tr("Channel"), InputChannelTable);
        menuOutputChannel = InitChannel(menuAudOutput, tr("Channel"), OutputChannelTable);
        menuInputSampleRate = InitSampleRate(menuSigInput, tr("Sample Rate"), SignalSampleRateTable);

        connect(menuInputChannel, SIGNAL(triggered(QAction*)), this, SLOT(OnSoundInChannel(QAction*)));
        connect(menuOutputChannel, SIGNAL(triggered(QAction*)), this, SLOT(OnSoundOutChannel(QAction*)));
        connect(menuInputSampleRate, SIGNAL(triggered(QAction*)), this, SLOT(OnSoundInputSampleRate(QAction*)));
        menuOutputSampleRate = InitSampleRate(menuAudOutput, tr("Sample Rate"), AudioSampleRateTable);
        connect(menuOutputSampleRate, SIGNAL(triggered(QAction*)), this, SLOT(OnSoundOutputSampleRate(QAction*)));
        actionUpscale = menuSigInput->addAction(tr("2:1 upscale"));
        connect(actionUpscale, SIGNAL(toggled(bool)), this, SLOT(OnSoundSignalUpscale(bool)));
        connect(this, SIGNAL(soundInDeviceChanged(QString)), &trx, SLOT(SetInputDevice(QString)));
        connect(this, SIGNAL(soundInSampleRateChanged(int)), &trx, SLOT(onSoundInSampleRateChanged(int)));
        connect(this, SIGNAL(soundOutSampleRateChanged(int)), &trx, SLOT(onSoundOutSampleRateChanged(int)));
        //connect(this, SIGNAL(soundInDeviceChanged(QString)), &trx, SLOT(SetInputDevice(QString)));
        connect(this, SIGNAL(soundInChannelChanged(int)), &trx, SLOT(onSoundInChannelChanged(int)));
        connect(this, SIGNAL(soundOutChannelChanged(EOutChanSel)), &trx, SLOT(onSoundOutChannelChanged(EOutChanSel)));
        connect(this, SIGNAL(soundSignalUpscaleChanged(int)), &trx, SLOT(SetSoundSignalUpscale(int)));

        connect(reinterpret_cast<CRx*>(&trx), SIGNAL(InputChannelChanged(int)), this, SLOT(OnSoundInChannelChanged(int)));
        connect(reinterpret_cast<CRx*>(&trx), SIGNAL(OutputChannelChanged(int)), this, SLOT(OnSoundOutChannelChanged(int)));

        connect(&trx, SIGNAL(InputDeviceChanged(QString)), this, SLOT(OnSoundInDeviceChanged(QString)));

        connect(&trx, SIGNAL(inputSampleRateChanged(int)), this, SLOT(OnSoundInSampleRateChanged(int)));
        connect(&trx, SIGNAL(outputSampleRateChanged(int)), this, SLOT(OnSoundOutSampleRateChanged(int)));

        connect(&trx, SIGNAL(soundUpscaleRatioChanged(int)), this, SLOT(OnSoundUpscaleRatioChanged(int)));

        if (pFileMenu != nullptr) {
            connect(pFileMenu, SIGNAL(soundFileChanged(QString)), this, SLOT(OnSoundFileChanged(QString)));
        }
    }
    else
    {   /* Transmitter */    
        QMenu* menuAudio = addMenu(tr("Audio Input"));
        menuInputDev = menuAudio->addMenu(tr("Device"));
        connect(menuInputDev, SIGNAL(triggered(QAction*)), this, SLOT(OnSoundInDevice(QAction*)));

        QMenu* menuSignal = addMenu(tr("Signal Output"));
        menuOutputDev = menuSignal->addMenu(tr("Device"));

        connect(InitSampleRate(menuAudio, tr("Sample Rate"), AudioSampleRateTable), SIGNAL(triggered(QAction*)), this, SLOT(OnSoundInputSampleRate(QAction*)));
        connect(InitSampleRate(menuSignal, tr("Sample Rate"), SignalSampleRateTable), SIGNAL(triggered(QAction*)), this, SLOT(OnSoundOutputSampleRate(QAction*)));

        /* choosing an input device, and filling the input device menu when the transmitter reports it */
        connect(this, SIGNAL(soundInDeviceChanged(QString)), &trx, SLOT(SetInputDevice(QString)));
        connect(&trx, SIGNAL(InputDeviceChanged(QString)), this, SLOT(OnSoundInDeviceChanged(QString)));
    }

    connect(menuOutputDev, SIGNAL(triggered(QAction*)), this, SLOT(OnSoundOutDevice(QAction*)));
    connect(this, SIGNAL(soundOutDeviceChanged(QString)), &trx, SLOT(SetOutputDevice(QString)));
    connect(&trx, SIGNAL(OutputDeviceChanged(QString)), this, SLOT(OnSoundOutDeviceChanged(QString)));

    if (!bReceiver)
    {   /* the transmitter loaded its settings before this menu existed: fill the device menus now */
        OnSoundInDeviceChanged(QString::fromStdString(trx.GetInputDevice()));
        OnSoundOutDeviceChanged(QString::fromStdString(trx.GetOutputDevice()));
    }
}

void CSoundCardSelMenu::OnSoundInDevice(QAction* action)
{
    emit soundInDeviceChanged(action->data().toString());
}

void CSoundCardSelMenu::OnSoundOutDevice(QAction* action)
{
    QString dev = action->data().toString();
    cerr << "OnSoundOutDevice " << dev.toStdString() << endl;
    emit soundOutDeviceChanged(dev);
}

void CSoundCardSelMenu::OnSoundInChannel(QAction* action)
{
    emit soundInChannelChanged(action->data().toInt());
}

void CSoundCardSelMenu::OnSoundOutChannel(QAction* action)
{
    emit soundOutChannelChanged(EOutChanSel(action->data().toInt()));
}

void CSoundCardSelMenu::OnSoundInputSampleRate(QAction* action)
{
    emit soundInSampleRateChanged(EOutChanSel(action->data().toInt()));
}

void CSoundCardSelMenu::OnSoundOutputSampleRate(QAction* action)
{
    emit soundOutSampleRateChanged(EOutChanSel(action->data().toInt()));
}

void CSoundCardSelMenu::OnSoundSignalUpscale(bool bChecked)
{
    emit soundSignalUpscaleChanged(bChecked ? 2 : 1);
}

void CSoundCardSelMenu::OnSoundInDeviceChanged(QString s)
{
    vector<string> names;
    vector<string> descriptions;
    string def;
    trx.EnumerateInputs(names, descriptions, def);
    cerr << "input device changed in trx " << s.toStdString() << " soundcard default is " << def << endl;
    UpdateDeviceMenu(menuInputDev, names, descriptions, s.toStdString());
}

void CSoundCardSelMenu::OnSoundOutDeviceChanged(QString s)
{
    cerr << "CSoundCardSelMenu::OnSoundOutDeviceChanged " << s.toStdString() << endl;
    vector<string> names;
    vector<string> descriptions;
    string def;
    trx.EnumerateOutputs(names, descriptions, def);
    cerr << "output device changed in trx " << s.toStdString() << " soundcard default is " << def << endl;
    UpdateDeviceMenu(menuOutputDev, names, descriptions, s.toStdString());
}

void CSoundCardSelMenu::UpdateDeviceMenu(QMenu* menu, const vector<string>& names, const vector<string>& descriptions, const string& selected)
{
    menu->clear();
    QActionGroup* group = nullptr;
    cerr << "UpdateDeviceMenu " << menu->title().toStdString() << " selected (" << selected << ")" << endl;
    for (int i = 0; i < int(names.size()); i++)
    {
        cerr << "enum " << names[i] << " desc " <<  descriptions[i] << endl;
        QString name(QString::fromStdString(names[i]));
        QString desc(QString::fromStdString(descriptions[i]));
        if(name.size()==0) {
            name = tr("[default]");
        }
        QString t = name;
        if(desc.size()>0) t += " [" + desc + "]";
        QAction* m = menu->addAction(t);
        m->setData(QString::fromStdString(names[i])); /* not the "[default]" which is shown */
        m->setCheckable(true);
        if (names[i] == selected)
            m->setChecked(true);
        if (group == nullptr)
            group = new QActionGroup(m);
        group->addAction(m);
    }
}

QMenu* CSoundCardSelMenu::InitChannel(QMenu* parent, const QString& text, const CHANSEL* ChanSel)
{
    QMenu* menu = parent->addMenu(text);
    QActionGroup* group = new QActionGroup(parent);
    for (int i = 0; ChanSel[i].Name; i++)
    {
        QAction* m = menu->addAction(tr(ChanSel[i].Name));
        int iChanSel = ChanSel[i].iChanSel;
        m->setData(iChanSel);
        m->setCheckable(true);
        group->addAction(m);
    }
    return menu;
}

void CSoundCardSelMenu::OnSoundInChannelChanged(int chan)
{
    QList<QAction*> actions = menuInputChannel->actions();
    for(int i=0; i<actions.size(); i++) {
        int n = actions[i]->data().toInt();
        if(abs(n) == chan)
            actions[i]->setChecked(true);
    }
}

void CSoundCardSelMenu::OnSoundOutChannelChanged(int chan)
{
    QList<QAction*> actions = menuOutputChannel->actions();
    for(int i=0; i<actions.size(); i++) {
        int n = actions[i]->data().toInt();
        if(abs(n) == chan)
            actions[i]->setChecked(true);
    }
}

QMenu* CSoundCardSelMenu::InitSampleRate(QMenu* parent, const QString& text, const int* SampleRate)
{
    QMenu* menu = parent->addMenu(text);
    QActionGroup* group = new QActionGroup(parent);
    for (int i = 0; SampleRate[i]; i++)
    {
        const int iSampleRate = SampleRate[i];
        const int iAbsSampleRate = abs(iSampleRate);
        QAction* m = menu->addAction(QString::number(iAbsSampleRate) + tr(" Hz"));
        m->setData(iSampleRate);
        m->setCheckable(true);
        group->addAction(m);
    }
    return menu;
}

void CSoundCardSelMenu::OnSoundInSampleRateChanged(int sr)
{
    if (bReceiver) {
        QList<QAction*> actions = menuInputSampleRate->actions();
        for(int i=0; i<actions.size(); i++) {
            int n = actions[i]->data().toInt();
            if(abs(n) == sr)
                actions[i]->setChecked(true);
        }
    }
    else {

    }
}

void CSoundCardSelMenu::OnSoundOutSampleRateChanged(int sr)
{
    if (bReceiver) {
        QList<QAction*> actions = menuOutputSampleRate->actions();
        for(int i=0; i<actions.size(); i++) {
            int n = actions[i]->data().toInt();
            if(abs(n) == sr)
                actions[i]->setChecked(true);
        }
    }
    else {

    }
}

void CSoundCardSelMenu::OnSoundUpscaleRatioChanged(int upscaleRatio)
{
    const QSignalBlocker block(actionUpscale);
    actionUpscale->setChecked(upscaleRatio == 2);
}

void CSoundCardSelMenu::OnSoundFileChanged(QString filename)
{
    if(filename == "") {
        menuSigInput->setEnabled(true);
        menuInputDev->setEnabled(true);
        menuInputSampleRate->setEnabled(true);
    }
    else {
        FileTyper::type t = FileTyper::resolve(filename.toStdString());
        switch(t) {
        case FileTyper::unrecognised:
            menuSigInput->setEnabled(true);
            menuInputDev->setEnabled(true);
            menuInputSampleRate->setEnabled(true);
            break;
        case FileTyper::pcap:
        case FileTyper::file_framing:
        case FileTyper::raw_af:
        case FileTyper::raw_pft:
        case FileTyper::pcm:
            // menuSigInput->setEnabled(false);
            // menuInputDev->setEnabled(false);
            menuInputSampleRate->setEnabled(false);
        }
    }
}

/* CFileMenu ******************************************************************/
// TODO DRMTransmitter

CFileMenu::CFileMenu(CTRx& ntrx, QMainWindow* parent,
    QMenu* menuInsertBefore)
    : QMenu(parent), trx(ntrx)
{
    setTitle(tr("&File"));
    if (trx.IsReceiver())
    {
        QString openText(tr("&Open File..."));
        QString closeFile(tr("&Close File"));

        // Create actions
        actionOpenFile = addAction(openText);
        actionCloseFile = addAction(closeFile);

        // Set shortcuts
        actionOpenFile->setShortcut(QKeySequence(tr("Alt+O")));
        actionCloseFile->setShortcut(QKeySequence(tr("Alt+C")));

        // Connect signals
        connect(actionOpenFile, &QAction::triggered, this, &CFileMenu::OnOpenFile);
        connect(actionCloseFile, &QAction::triggered, this, &CFileMenu::OnCloseFile);

        addSeparator();
        auto& receiver = dynamic_cast<CRx&>(trx);
        recordIQ = addAction(tr("Record I/Q"));
        recordIQ->setToolTip(tr("Record I/Q in the receiver data directory"));
        playIQ = addAction(style()->standardIcon(QStyle::SP_MediaPlay), tr("Play I/Q…"));
        playIQ->setToolTip(tr("Play a Dream recording (interleaved 16-bit I/Q)"));
        stopIQ = addAction(style()->standardIcon(QStyle::SP_MediaStop), tr("Stop"));
        stopIQ->setToolTip(tr("Stop recording or return to live input"));
        connect(recordIQ, &QAction::triggered, this, [this] { emit recordRequested(true); });
        connect(playIQ, &QAction::triggered, this, [this] { openFile(true); });
        connect(stopIQ, &QAction::triggered, this, [this] {
            if (recording) emit recordRequested(false);
            else OnCloseFile();
        });
        connect(this, &CFileMenu::selectFile, &receiver, &CRx::OpenReceiverFile);
        connect(this, &CFileMenu::recordRequested, &receiver, &CRx::SetIQRecording);
        connect(&receiver, &CRx::recordingChanged, this, [this](bool active, const QString& path) {
            recording = active;
            capturePath = path;
            elapsed.start();
            updateControls();
        });
        connect(&receiver, &CRx::soundFileChanged, this, [this](const QString& path) {
            inputPath = path;
            elapsed.start();
            updateControls();
            emit soundFileChanged(path);
        });
        connect(&receiver, &CRx::receiverFileError, this, [this](const QString& message) {
            QMessageBox::warning(QApplication::activeWindow(), tr("Receiver file"), message);
        });
        auto* refresh = new QTimer(this);
        connect(refresh, &QTimer::timeout, this, &CFileMenu::updateControls);
        refresh->start(1000);
        addIQControls(parent);
        updateControls();
        addSeparator();
    }
    QAction *exitAction = addAction(tr("&Exit"));
    exitAction->setShortcut(QKeySequence(tr("Alt+X")));
    connect(exitAction, &QAction::triggered, parent, &QWidget::close);

    parent->menuBar()->insertMenu(menuInsertBefore->menuAction(), this);

}


QString CFileMenu::chooseRecording(const QString& path)
{
#define FILE_FILTER \
	"Supported Files (" \
	SND_FILE1 \
	RSCI_FILE1 \
	");;" \
	SND_FILE2 \
	RSCI_FILE2 \
	"All Files (*)"
    const auto filter = modeE ? tr("192 kS/s I/Q recordings (*.iq192 *.wav *.flac);;All files (*)")
                              : tr(FILE_FILTER);
    return QFileDialog::getOpenFileName(this,tr("Open recording"),path,filter);
}

void CFileMenu::addIQControls(QMainWindow* window)
{
    auto* bar = new QToolBar(tr("I/Q files"), window);
    connect(this, &CFileMenu::showIQControls, bar, &QToolBar::setVisible);
    bar->setMovable(false);
    bar->setIconSize(QSize(16,16));
    bar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    bar->addActions({recordIQ,playIQ,stopIQ});
    auto* status = new QLabel(bar);
    status->setTextFormat(Qt::PlainText);
    status->setMinimumWidth(90);
    status->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
    bar->addWidget(status);
    connect(this, &CFileMenu::statusChanged, status, [status](const QString& text, const QString& path) {
        status->setText(status->fontMetrics().elidedText(text,Qt::ElideMiddle,status->width()));
        status->setToolTip(path);
    });
    window->addToolBar(Qt::BottomToolBarArea,bar);
}

void CFileMenu::updateControls()
{
    const bool playing = !inputPath.isEmpty();
    for (auto action : {recordIQ, playIQ, stopIQ}) action->setVisible(!modeE);
    recordIQ->setEnabled(inputEnabled && !modeE && !playing && !recording);
    playIQ->setEnabled(inputEnabled && !modeE && !recording);
    stopIQ->setEnabled(inputEnabled && !modeE && (playing || recording));
    actionOpenFile->setEnabled(inputEnabled && !recording);
    actionCloseFile->setEnabled(inputEnabled && (modeE || playing) && !recording);
    const QString path = recording ? capturePath : inputPath;
    if (!playing && !recording) {
        emit statusChanged(QString(),QString());
        return;
    }
    const auto seconds = elapsed.elapsed()/1000;
    const auto time = QStringLiteral("%1:%2").arg(seconds/60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0'));
    const auto state = recording ? tr("REC") : tr("Playing");
    emit statusChanged(tr("%1 %2  %3").arg(state,time,QFileInfo(path).fileName()),path);
}

void CFileMenu::OnOpenFile()
{
    if (modeE) {
        const auto filename = chooseRecording({});
        if (!filename.isEmpty()) emit modeEFileChanged(filename);
    } else {
        openFile(false);
    }
}

void CFileMenu::openFile(bool iqOnly)
{
    const QString filter = iqOnly ? tr("Dream I/Q files (*.iq* *.IQ*)") :
        tr("Supported Files (" SND_FILE1 RSCI_FILE1 ");;" SND_FILE2 RSCI_FILE2 "All Files (*)");
    const auto path = QFileDialog::getOpenFileName(QApplication::activeWindow(),
        iqOnly ? tr("Play I/Q") : tr("Open File"), QString(), filter);
    if (path.isEmpty()) return;
    const QFileInfo file(path);
    if (!file.isFile() || !file.isReadable() || !file.size()) {
        QMessageBox::warning(QApplication::activeWindow(),tr("Open File"),tr("Choose a readable, non-empty file."));
        return;
    }
    const QString ext = file.suffix().toLower();
    if (iqOnly || ext.startsWith("iq")) {
        const auto rate = ext.mid(2).toInt();
        if (!ext.startsWith("iq") || file.size()%4 ||
            (ext != "iq" && (rate < 10 || rate > 999 || ext.size() > 5))) {
            QMessageBox::warning(QApplication::activeWindow(),tr("Play I/Q"),
                tr("Choose a 16-bit I/Q recording with the sample rate in kHz, such as .iq48."));
            return;
        }
    }
    emit selectFile(path);
}

void CFileMenu::OnCloseFile()
{
    if (modeE) emit modeEFileChanged({});
    else emit selectFile(QString());
}
