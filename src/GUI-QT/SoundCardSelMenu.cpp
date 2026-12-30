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
# define SND_FILES "*.aif* *.au *.flac *.ogg *.rf64 *.snd *.wav"
#else
# define SND_FILES "*.if* *.iq* *.pcm* *.txt"
#endif
#define SND_FILE1 SND_FILES " "
#define SND_FILE2 "Sound Files (" SND_FILES ");;"
#define RSCI_FILES "*.rsA *.rsB *.rsC *.rsD *.rsQ *.rsM" PCAP_FILES
#define RSCI_FILE1 RSCI_FILES " "
#define RSCI_FILE2 "MDI/RSCI Files (" RSCI_FILES ");;"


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

CSoundCardSelMenu::CSoundCardSelMenu(CTRx& ntrx, QWidget* parent) : QMenu(parent),
    trx(ntrx), menuInputDev(nullptr), menuOutputDev(nullptr)
{
    setTitle(tr("Sound Card"));

    QMenu* menuAudio = addMenu(tr("Audio Input"));
    menuInputDev = menuAudio->addMenu(tr("Device"));
    connect(menuInputDev, SIGNAL(triggered(QAction*)), this, SLOT(OnSoundInDevice(QAction*)));

    QMenu* menuSignal = addMenu(tr("Signal Output"));
    menuOutputDev = menuSignal->addMenu(tr("Device"));
    connect(menuOutputDev, SIGNAL(triggered(QAction*)), this, SLOT(OnSoundOutDevice(QAction*)));

    connect(InitSampleRate(menuAudio, tr("Sample Rate"), AudioSampleRateTable), SIGNAL(triggered(QAction*)), this, SLOT(OnSoundInputSampleRate(QAction*)));
    connect(InitSampleRate(menuSignal, tr("Sample Rate"), SignalSampleRateTable), SIGNAL(triggered(QAction*)), this, SLOT(OnSoundOutputSampleRate(QAction*)));

    connect(this, SIGNAL(soundInDeviceChanged(QString)), &trx, SLOT(SetInputDevice(QString)));
    connect(&trx, SIGNAL(InputDeviceChanged(QString)), this, SLOT(OnSoundInDeviceChanged(QString)));
    connect(this, SIGNAL(soundOutDeviceChanged(QString)), &trx, SLOT(SetOutputDevice(QString)));
    connect(&trx, SIGNAL(OutputDeviceChanged(QString)), this, SLOT(OnSoundOutDeviceChanged(QString)));

    /* the transmitter loaded its settings before this menu existed: fill the device menus now */
    OnSoundInDeviceChanged(QString::fromStdString(trx.GetInputDevice()));
    OnSoundOutDeviceChanged(QString::fromStdString(trx.GetOutputDevice()));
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

void CSoundCardSelMenu::OnSoundInputSampleRate(QAction* action)
{
    emit soundInSampleRateChanged(EOutChanSel(action->data().toInt()));
}

void CSoundCardSelMenu::OnSoundOutputSampleRate(QAction* action)
{
    emit soundOutSampleRateChanged(EOutChanSel(action->data().toInt()));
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

/* CFileMenu ******************************************************************/
// TODO DRMTransmitter

CFileMenu::CFileMenu(CTRx& ntrx, QMainWindow* parent,
    QMenu* menuInsertBefore)
    : QMenu(parent), trx(ntrx)
{
    setTitle(tr("&File"));
    if (trx.IsReceiver())
    {
        QString openFile(tr("&Open File..."));
        QString closeFile(tr("&Close File"));

        // Create actions
        actionOpenFile = addAction(openFile);
        actionCloseFile = addAction(closeFile);

        // Set shortcuts
        actionOpenFile->setShortcut(QKeySequence(tr("Alt+O")));
        actionCloseFile->setShortcut(QKeySequence(tr("Alt+C")));

        // Connect signals
        connect(actionOpenFile, &QAction::triggered, this, &CFileMenu::OnOpenFile);
        connect(actionCloseFile, &QAction::triggered, this, &CFileMenu::OnCloseFile);

        addSeparator();
    }
    QAction *exitAction = addAction(tr("&Exit"));
    exitAction->setShortcut(QKeySequence(tr("Alt+X")));
    connect(exitAction, &QAction::triggered, parent, &QWidget::close);

    parent->menuBar()->insertMenu(menuInsertBefore->menuAction(), this);

}


void CFileMenu::OnOpenFile()
{
#define FILE_FILTER \
	"Supported Files (" \
	SND_FILE1 \
	RSCI_FILE1 \
	");;" \
	SND_FILE2 \
	RSCI_FILE2 \
	"All Files (*)"
    QString filename = QFileDialog::getOpenFileName(this, tr("Open File"), "", tr(FILE_FILTER));
    /* Check if user hit the cancel button */
    if (!filename.isEmpty())
    {
        emit soundFileChanged(filename);
        actionCloseFile->setEnabled(true);
    }
}

void CFileMenu::OpenSoundFile()
{
    const QString filename = QFileDialog::getOpenFileName(this, tr("Open Sound File"), "",
        tr(SND_FILE2 "All Files (*)"));
    if (!filename.isEmpty())
    {
        emit soundFileChanged(filename);
        actionCloseFile->setEnabled(true);
    }
}

void CFileMenu::OpenPacketFile(const QString& suffix)
{
    const QString filename = QFileDialog::getOpenFileName(this, tr("Open MDI/RSCI File"), "",
        tr(RSCI_FILE2 "All Files (*)"));
    if (!filename.isEmpty())
    {
        emit soundFileChanged(filename + suffix);
        actionCloseFile->setEnabled(true);
    }
}

void CFileMenu::OnCloseFile()
{
    emit soundFileChanged("");
    actionCloseFile->setEnabled(false);
}
