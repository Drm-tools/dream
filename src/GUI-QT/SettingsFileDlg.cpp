/******************************************************************************\
 * Dream, editor for the settings file (Dream.ini). See SettingsFileDlg.h.
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later
 * version.
\******************************************************************************/

#include "SettingsFileDlg.h"
#include "../DrmTransceiver.h"
#include "../util/Settings.h"
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolTip>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <iterator>
#include <string>
#include <vector>

#define TR(s) QT_TRANSLATE_NOOP("SettingsFileDlg", s)

namespace {

enum EKind { Text, Integer, Real, Choice, InputDevice, OutputDevice };

struct SOption
{
    const char* section;
    const char* key;
    const char* label;
    EKind kind;
    /* Choice: "value=label|value=label". Text: a pattern, or empty for any text */
    const char* format;
    double min, max;
    const char* def;    /* used by Dream when the entry is missing or empty */
    const char* option; /* the same on the command line */
    const char* help;
};

struct SSection
{
    const char* name;
    const char* title;
    bool bReceiver, bTransmitter; /* open when the dialog is started from there */
};

const char OnOff[] = TR("0=Off|1=On");
const char InputChannels[] = TR("0=Left channel|1=Right channel|2=Mix both channels|3=Subtract right from left|4=I/Q positive|"
        "5=I/Q negative|6=I/Q positive (0 Hz IF)|7=I/Q negative (0 Hz IF)|8=I/Q positive split|9=I/Q negative split");
const char SampleRates[] = "24000=24000 Hz|48000=48000 Hz|96000=96000 Hz|192000=192000 Hz";
const char Profiles[] = "A=A|B=B|C=C|D=D|Q=Q|M=M";

const SSection sections[] = {
    {"Receiver", TR("Receiver"), true, false},
    {"Transmitter", TR("Transmitter"), false, true},
    {"Transmitter Service 1", TR("Transmitter service"), false, true},
    {"Startup", TR("Files, MDI and RSCI (used at every start)"), true, true},
    {"AM Demodulation", TR("AM demodulation"), false, false},
    {"Logfile", TR("Log file"), false, false},
    {"GPS", TR("Position and GPS"), false, false},
    {"FrontEnd", TR("Front end"), false, false},
#ifdef HAVE_LIBHAMLIB
    {"Hamlib", TR("Radio control (Hamlib)"), false, false},
#endif
    {"Dialog", TR("Display"), false, false},
    {"Stations Dialog", TR("Stations"), false, false},
};

const SOption options[] = {
    {"Receiver", "mode", TR("Start in mode"), Choice, TR("0=DRM|1=AM|2=FM"), 0, 0, "0", "--rxmode",
     TR("The receiver mode at the start.")},
    {"Receiver", "frequency", TR("Frequency (kHz)"), Integer, "", 0, MAX_RF_FREQ, "0", "-r, --frequency",
     TR("The tuned frequency, also written to the log file.")},
    {"Receiver", "snddevin", TR("Signal input device"), InputDevice, "", 0, 0, "", "-I, --snddevin",
     TR("The sound card or SDR which receives the signal.")},
    {"Receiver", "snddevout", TR("Audio output device"), OutputDevice, "", 0, 0, "", "-O, --snddevout",
     TR("The sound card which plays the audio.")},
    {"Receiver", "sampleratesig", TR("Signal sample rate"), Choice, SampleRates, 0, 0, "48000", "--sigsrate, -R",
     TR("The sample rate of the signal input.")},
    {"Receiver", "samplerateaud", TR("Audio sample rate"), Choice, SampleRates, 0, 0, "48000", "--audsrate, -R",
     TR("The sample rate of the audio output.")},
    {"Receiver", "sigupratio", TR("Signal upscale ratio"), Choice, "1=1|2=2", 0, 0, "1", "-U, --sigupratio", ""},
    {"Receiver", "sigdownratio", TR("Signal downscale ratio"), Choice, "1=1|2=2", 0, 0, "1", "", ""},
    {"Receiver", "inchansel", TR("Input channel"), Choice,
     InputChannels,
     0, 0, "2", "-c, --inchansel", TR("Which channels of the input carry the signal.")},
#ifdef USE_SOAPYSDR
    {"Receiver", "sdrinchansel", TR("SDR input channel"), Choice, InputChannels, 0, 0, "6", "-c, --inchansel",
     TR("For a DRM30 station centred on the SDR frequency, select I/Q positive (0 Hz IF).")},
#endif
    {"Receiver", "outchansel", TR("Output channel"), Choice,
     TR("0=Both channels|1=Left only, right muted|2=Right only, left muted|3=Mix to left, right muted|"
        "4=Mix to right, left muted"), 0, 0, "0", "-u, --outchansel", ""},
    {"Receiver", "flipspectrum", TR("Flip input spectrum"), Choice, OnOff, 0, 0, "0", "-p, --flipspectrum", ""},
    {"Receiver", "muteaudio", TR("Mute audio"), Choice, OnOff, 0, 0, "0", "-m, --muteaudio", ""},
    {"Receiver", "audiogain", TR("Audio gain (dB)"), Integer, "", -24, 24, "0", "", ""},
    {"Receiver", "reverb", TR("Reverberation on drop-out"), Choice, OnOff, 0, 0, "1", "-b, --reverb",
     TR("Fades the audio with reverberation when the reception drops out.")},
    {"Receiver", "filter", TR("Bandpass filter"), Choice, OnOff, 0, 0, "0", "-F, --filter",
     TR("Filters the input during frequency acquisition.")},
    {"Receiver", "modmetric", TR("Modified metrics"), Choice, OnOff, 0, 0, "0", "-D, --modmetric",
     TR("Takes interferers into account in the channel decoder.")},
    {"Receiver", "mlciter", TR("MLC iterations"), Integer, "", 0, MAX_NUM_MLC_IT, "1", "-i, --mlciter",
     TR("More iterations decode weaker signals and use more processor time.")},
    {"Receiver", "freqint", TR("Channel estimation, frequency"), Choice, TR("0=Linear|1=DFT filter|2=Wiener"),
     0, 0, "2", "", ""},
    {"Receiver", "timeint", TR("Channel estimation, time"), Choice, TR("0=Linear|1=Wiener"), 0, 0, "1", "", ""},
    {"Receiver", "timesync", TR("Time synchronisation tracking"), Choice, TR("0=Energy|1=First peak"),
     0, 0, "0", "", ""},
    {"Receiver", "measurepsdalways", TR("Always measure the PSD"), Choice, OnOff, 0, 0, "0", "--enablepsd",
     TR("When off, the power spectral density is only measured while RSCI is in use.")},
    {"Receiver", "serialnumber", TR("Serial number"), Text, "", 0, 0, "", "",
     TR("Part of the receiver ID sent over RSCI. Padded to 6 characters.")},
    {"Receiver", "datafilesdirectory", TR("Data directory"), Text, "", 0, 0, "", "",
     TR("Where received files, logs and recordings are kept.")},

    {"Transmitter", "snddevin", TR("Audio input device"), InputDevice, "", 0, 0, "", "-I, --snddevin", ""},
    {"Transmitter", "snddevout", TR("Signal output device"), OutputDevice, "", 0, 0, "", "-O, --snddevout", ""},
    {"Transmitter", "samplerateaud", TR("Audio sample rate"), Choice, SampleRates, 0, 0, "48000", "--audsrate, -R", ""},
    {"Transmitter", "sampleratesig", TR("Signal sample rate"), Choice, SampleRates, 0, 0, "48000", "--sigsrate, -R", ""},
    {"Transmitter", "robustness", TR("Robustness mode"), Choice,
     "RM_ROBUSTNESS_MODE_A=A|RM_ROBUSTNESS_MODE_B=B|RM_ROBUSTNESS_MODE_C=C|RM_ROBUSTNESS_MODE_D=D",
     0, 0, "RM_ROBUSTNESS_MODE_B", "", TR("Modes C and D need a bandwidth of 10 or 20 kHz.")},
    {"Transmitter", "spectocc", TR("Bandwidth"), Choice,
     "SO_0=4.5 kHz|SO_1=5 kHz|SO_2=9 kHz|SO_3=10 kHz|SO_4=18 kHz|SO_5=20 kHz", 0, 0, "SO_3", "", ""},
    {"Transmitter", "msc", TR("MSC modulation"), Choice,
     "CS_2_SM=16-QAM|CS_3_SM=64-QAM SM|CS_3_HMSYM=64-QAM HMsym|CS_3_HMMIX=64-QAM HMmix", 0, 0, "CS_3_SM", "", ""},
    {"Transmitter", "protlevel", TR("MSC protection level"), Integer, "", 0, 3, "1", "",
     TR("0 is the weakest protection and gives the highest bit rate. 16-QAM has levels 0 and 1 only.")},
    {"Transmitter", "sdc", TR("SDC modulation"), Choice, "CS_1_SM=4-QAM|CS_2_SM=16-QAM", 0, 0, "CS_2_SM", "", ""},
    {"Transmitter", "interleaver", TR("Interleaver"), Choice, TR("SI_SHORT=Short (400 ms)|SI_LONG=Long (2 s)"),
     0, 0, "SI_LONG", "", ""},
    {"Transmitter", "iffreq", TR("IF frequency (Hz)"), Real, "", -96000, 96000, "6000", "", ""},
    {"Transmitter", "ifformat", TR("Output format"), Choice,
     TR("OF_REAL_VAL=Real valued|OF_IQ_POS=I/Q positive|OF_IQ_NEG=I/Q negative|OF_EP=Envelope and phase"),
     0, 0, "OF_REAL_VAL", "", ""},
    {"Transmitter", "hqiq", TR("High quality I/Q"), Choice, OnOff, 0, 0, "1", "", ""},
    {"Transmitter", "ifamp", TR("Amplified output"), Choice, OnOff, 0, 0, "1", "", ""},
    {"Transmitter", "currenttime", TR("Transmit the current time"), Choice,
     TR("CT_OFF=Off|CT_LOCAL=Local time|CT_UTC=UTC|CT_UTC_OFFSET=UTC with offset"), 0, 0, "CT_OFF", "", ""},
    {"Transmitter", "mdiaddress", TR("Last MDI input"), Text, "", 0, 0, "", "",
     TR("The address offered in the window of the MDI modulator.")},

    {"Transmitter Service 1", "label", TR("Label"), Text, "", 0, 0, "", "", TR("The station name shown by receivers.")},
    {"Transmitter Service 1", "id", TR("Service ID (decimal)"), Integer, "", 0, 16777215, "", "", ""},
    {"Transmitter Service 1", "codec", TR("Audio codec"), Choice, "AAC=AAC|Opus=Opus|xHE-AAC=xHE-AAC", 0, 0, "AAC", "", ""},
    {"Transmitter Service 1", "audiomode", TR("AAC channels"), Choice,
     TR("mono=Mono|stereo=Stereo|pstereo=Parametric stereo"), 0, 0, "mono", "", ""},
    {"Transmitter Service 1", "sbr", TR("AAC SBR"), Choice, OnOff, 0, 0, "1", "", ""},
    {"Transmitter Service 1", "audiosamplerate", TR("AAC sample rate"), Choice, "12000=12000 Hz|24000=24000 Hz",
     0, 0, "24000", "", ""},

    {"Startup", "fileio", TR("Receiver input file"), Text, "", 0, 0, "", "-f, --fileio",
     TR("Receives from this file instead of the sound card. MDI and RSCI recordings work too.")},
    {"Startup", "rsiin", TR("MDI/RSCI input"), Text, "\\S*", 0, 0, "", "--rsiin",
     TR("[[IP:]IP:]port or a file. Replaces the sound card and the input file.")},
    {"Startup", "rsiout", TR("MDI/RSCI output"), Text, "(|[ABCDQM]:\\S+( +[ABCDQM]:\\S+)*)", 0, 0, "",
     "--rsioutprofile, --rsiout",
     TR("profile:address, for example A:127.0.0.1:3002. The profile is A, B, C, D, Q or M. Put a space "
        "between several outputs. A 'p' before the address enables PFT.")},
    {"Startup", "rciin", TR("RSCI control input"), Text, "[^\\s].*|", 0, 0, "", "--rciin",
     TR("[IP:]port. Lets another program control this receiver. Put a space between several inputs.")},
    {"Startup", "rciout", TR("RSCI control output"), Text, "\\S*", 0, 0, "", "--rciout",
     TR("IP:port of the receiver to control.")},
    {"Startup", "writewav", TR("Write audio to WAV file"), Text, "", 0, 0, "", "-w, --writewav",
     TR("The file is overwritten at every start.")},
    {"Startup", "recordiq", TR("Record the input signal"), Choice, OnOff, 0, 0, "0", "--recordiq",
     TR("Records an I/Q file from every start. Such files grow quickly.")},
    {"Startup", "rsirecordprofile", TR("RSCI recording"), Choice, Profiles, 0, 0, "", "--rsirecordprofile",
     TR("Records RSCI with this profile from every start.")},
    {"Startup", "rsirecordtype", TR("RSCI recording file type"), Choice, "raw=raw|ff=ff|pcap=pcap", 0, 0, "",
     "--rsirecordtype", TR("Setting only the type also starts a recording.")},
    {"Startup", "permissive", TR("Decode bad RSCI frames"), Choice, OnOff, 0, 0, "0", "--permissive", ""},
    {"Startup", "schedule", TR("Schedule file"), Text, "", 0, 0, "", "-L, --schedule",
     TR("A schedule in the style of DRMlog.ini.")},
    {"Startup", "fracwinsize", TR("Frequency search window size (Hz)"), Real, "", -1, MAX_FREQ_AQC_SE_WIN_SZ, "-1",
     "-S, --fracwinsize", TR("-1 is half of the sample rate.")},
    {"Startup", "fracwincent", TR("Frequency search window centre (Hz)"), Real, "", -1, MAX_FREQ_AQC_SE_WIN_CT, "-1",
     "-E, --fracwincent", TR("-1 is a quarter of the sample rate.")},
    {"Startup", "statusfile", TR("Console status file"), Text, "", 0, 0, "", "--status-file",
     TR("The console receiver writes its status there as JSON once a second.")},
    {"Startup", "mdiin", TR("Transmitter MDI input"), Text, "", 0, 0, "", "--mdiin",
     TR("The transmitter starts as an MDI modulator with this input: a file, [[interface:]group:]port for "
        "UDP, or - for TCP. Empty for the normal transmitter.")},

    {"AM Demodulation", "demodulation", TR("Demodulation"), Choice, "0=AM|1=LSB|2=USB|3=CW|4=FM", 0, 0, "0", "", ""},
    {"AM Demodulation", "agc", TR("Automatic gain control"), Choice, TR("0=Off|1=Slow|2=Medium|3=Fast"), 0, 0, "0", "", ""},
    {"AM Demodulation", "noisered", TR("Noise reduction"), Choice,
#ifdef HAVE_SPEEX
     TR("0=Off|1=Low|2=Medium|3=High|4=Speex"),
#else
     TR("0=Off|1=Low|2=Medium|3=High"),
#endif
     0, 0, "0", "", ""},
    {"AM Demodulation", "enablepll", TR("PLL"), Choice, OnOff, 0, 0, "0", "", ""},
    {"AM Demodulation", "autofreqacq", TR("Automatic frequency acquisition"), Choice, OnOff, 0, 0, "0", "", ""},
    {"AM Demodulation", "filterbwam", TR("AM filter bandwidth (Hz)"), Integer, "", 1, 96000, "10000", "", ""},
    {"AM Demodulation", "filterbwlsb", TR("LSB filter bandwidth (Hz)"), Integer, "", 1, 96000, "5000", "", ""},
    {"AM Demodulation", "filterbwusb", TR("USB filter bandwidth (Hz)"), Integer, "", 1, 96000, "5000", "", ""},
    {"AM Demodulation", "filterbwcw", TR("CW filter bandwidth (Hz)"), Integer, "", 1, 96000, "150", "", ""},
    {"AM Demodulation", "filterbwfm", TR("FM filter bandwidth (Hz)"), Integer, "", 1, 96000, "6000", "", ""},

    {"Logfile", "enablelog", TR("Write a log file"), Choice, OnOff, 0, 0, "0", "-g, --enablelog", ""},
    {"Logfile", "delay", TR("Start delay (s)"), Integer, "", 0, MAX_SEC_LOG_FI_START, "0", "-l, --logdelay", ""},
    {"Logfile", "enablerxl", TR("Log the signal strength"), Choice, OnOff, 0, 0, "0", "", ""},
    {"Logfile", "enablepositiondata", TR("Log the position"), Choice, OnOff, 0, 0, "0", "", ""},

    {"GPS", "latitude", TR("Latitude (degrees)"), Real, "", -90, 90, "", "", TR("North is positive.")},
    {"GPS", "longitude", TR("Longitude (degrees)"), Real, "", -180, 180, "", "", TR("East is positive.")},
    {"GPS", "usegpsd", TR("Take the position from gpsd"), Choice, OnOff, 0, 0, "0", "", ""},
    {"GPS", "host", TR("gpsd host"), Text, "\\S*", 0, 0, "localhost", "", ""},
    {"GPS", "port", TR("gpsd port"), Integer, "", 1, 65535, "2947", "", ""},

    {"FrontEnd", "smetercorrectiontype", TR("S-meter correction"), Choice,
     TR("0=Calibration factor only|1=AGC only|2=AGC and RSSI"), 0, 0, "0", "", ""},
    {"FrontEnd", "smeterbandwidth", TR("S-meter bandwidth (Hz)"), Integer, "", 0, 192000, "0", "", ""},
    {"FrontEnd", "defaultmeasurementbandwidth", TR("Measurement bandwidth (Hz)"), Integer, "", 0, 192000, "0", "", ""},
    {"FrontEnd", "automeasurementbandwidth", TR("Automatic measurement bandwidth"), Choice, OnOff, 0, 0, "1", "", ""},
    {"FrontEnd", "calfactordrm", TR("DRM calibration factor (dB)"), Integer, "", -MAX_CAL_FACTOR, MAX_CAL_FACTOR, "0", "", ""},
    {"FrontEnd", "calfactoram", TR("AM calibration factor (dB)"), Integer, "", -MAX_CAL_FACTOR, MAX_CAL_FACTOR, "0", "", ""},
    {"FrontEnd", "ifcentrefrequency", TR("IF centre frequency (Hz)"), Integer, "", -96000, 96000, "12000", "", ""},
    {"FrontEnd", "tunerfreqoffset", TR("Tuner frequency offset"), Integer, "", -1000000, 1000000, "0", "", ""},

#ifdef HAVE_LIBHAMLIB
    {"Hamlib", "hamlib-model", TR("Radio model number"), Integer, "", 0, MAX_ID_HAMLIB, "0", "-M, --hamlib-model",
     TR("The model number of Hamlib. 0 is no radio.")},
    {"Hamlib", "hamlib-config", TR("Radio configuration"), Text, "", 0, 0, "", "-C, --hamlib-config",
     TR("For example rig_pathname=/dev/ttyS0,serial_speed=9600.")},
    {"Hamlib", "ensmeter", TR("S-meter"), Choice, OnOff, 0, 0, "0", "-T, --ensmeter", ""},
#endif

    {"Dialog", "plotstyle", TR("Plot style"), Choice, TR("0=Blue-white|1=Green-black|2=Black-grey"), 0, 0, "0",
     "", ""},
    {"Stations Dialog", "DRM URL", TR("DRM schedule address"), Text, "", 0, 0, "", "",
     TR("Where the Stations window downloads the DRM schedule.")},
};

const int ValueRole = Qt::UserRole;       /* column 1: the text of the file */
const int OptionRole = Qt::UserRole + 1;  /* column 1: index in options, or -1 */
const int KeyRole = Qt::UserRole + 2;     /* column 0: section or key name */
const int SavedRole = Qt::UserRole + 3;   /* column 1: the value when the dialog opened */

QString translate(const char* s)
{
    return *s ? QCoreApplication::translate("SettingsFileDlg", s) : QString();
}

/* The STL ini code compares names without case */
bool same(const std::string& a, const char* b)
{
    return QString::fromStdString(a).compare(QLatin1String(b), Qt::CaseInsensitive) == 0;
}

int findOption(const std::string& section, const std::string& key)
{
    for (int i = 0; i < int(std::size(options)); i++)
        if (same(section, options[i].section) && same(key, options[i].key))
            return i;
    return -1;
}

/* Dream writes some whole numbers as "1.0000000" */
bool sameValue(const QString& a, const QString& b)
{
    bool bA, bB;
    const double x = a.toDouble(&bA), y = b.toDouble(&bB);
    return a == b || (bA && bB && x == y);
}

QList<QPair<QString, QString>> choices(const SOption& option)
{
    QList<QPair<QString, QString>> result;
    for (const QString& entry : translate(option.format).split('|'))
        result.append({entry.section('=', 0, 0), entry.section('=', 1)});
    return result;
}

QString displayText(const SOption& option, const QString& value)
{
    if (option.kind == Choice)
        for (const auto& choice : choices(option))
            if (sameValue(choice.first, value))
                return choice.second;
    return value;
}

#ifdef Q_OS_MACOS
// The closed macOS combo label is inset relative to the tree cell. Return
// to the cell's normal rendering on cancellation as well as on selection.
class CChoiceEditor : public QComboBox
{
public:
    CChoiceEditor(QWidget* parent, QAbstractItemDelegate* delegate)
        : QComboBox(parent), delegate(delegate)
    {
        view()->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::Hide && object == view())
        {
            // Let activated() commit a selection before handling cancellation.
            QTimer::singleShot(0, this, [this] {
                if (isVisible() && !view()->isVisible())
                    emit delegate->closeEditor(this);
            });
        }
        return QComboBox::eventFilter(object, event);
    }

private:
    QAbstractItemDelegate* delegate;
};
#endif

class CValueDelegate : public QStyledItemDelegate
{
public:
    CValueDelegate(CDRMTransceiverInterface& trx, QObject* parent) : QStyledItemDelegate(parent), trx(trx) {}

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex& index) const override
    {
        if (index.column() != 1 || !index.parent().isValid())
            return nullptr;
        const int i = index.data(OptionRole).toInt();
        const EKind kind = i < 0 ? Text : options[i].kind;

        if (kind == Choice || kind == InputDevice || kind == OutputDevice)
        {
            CValueDelegate* self = const_cast<CValueDelegate*>(this);
#ifdef Q_OS_MACOS
            QComboBox* combo = kind == Choice ? new CChoiceEditor(parent, self) : new QComboBox(parent);
            // Cover the tree's display text under the translucent native editor.
            combo->setAutoFillBackground(true);
#else
            QComboBox* combo = new QComboBox(parent);
#endif
            if (kind == Choice)
            {
                for (const auto& choice : choices(options[i]))
                    combo->addItem(choice.second, choice.first);
                QTimer::singleShot(0, combo, &QComboBox::showPopup);
            }
            else
            {
                addDevices(combo, kind == InputDevice);
                /* names which are not listed are allowed, like - for stdout */
                combo->setEditable(true);
            }
            connect(combo, QOverload<int>::of(&QComboBox::activated), self, [self, combo] {
                emit self->commitData(combo);
                emit self->closeEditor(combo);
            });
            return combo;
        }
        if (kind == Integer || kind == Real)
        {
            QDoubleSpinBox* spin = new QDoubleSpinBox(parent);
            spin->setDecimals(kind == Real ? 6 : 0);
            spin->setRange(options[i].min, options[i].max);
            spin->setGroupSeparatorShown(false);
            return spin;
        }
        QLineEdit* edit = new QLineEdit(parent);
        if (i >= 0 && *options[i].format)
            edit->setValidator(new QRegularExpressionValidator(
                QRegularExpression(QLatin1String(options[i].format)), edit));
        return edit;
    }

    void setEditorData(QWidget* editor, const QModelIndex& index) const override
    {
        const int i = index.data(OptionRole).toInt();
        QString value = index.data(ValueRole).toString();
        if (value.isEmpty() && i >= 0)
            value = QLatin1String(options[i].def);

        if (QComboBox* combo = qobject_cast<QComboBox*>(editor))
        {
            int current = -1;
            for (int n = 0; n < combo->count() && current < 0; n++)
                if (sameValue(combo->itemData(n).toString(), value))
                    current = n;
            combo->setCurrentIndex(current);
            if (combo->isEditable() && current < 0)
                combo->setEditText(value);
        }
        else if (QDoubleSpinBox* spin = qobject_cast<QDoubleSpinBox*>(editor))
            spin->setValue(value.toDouble());
        else if (QLineEdit* edit = qobject_cast<QLineEdit*>(editor))
            edit->setText(value);
    }

    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override
    {
        QString value;
        if (QComboBox* combo = qobject_cast<QComboBox*>(editor))
        {
            const int n = combo->isEditable() ? combo->findText(combo->currentText()) : combo->currentIndex();
            if (n < 0 && !combo->isEditable())
                return;
            value = n >= 0 ? combo->itemData(n).toString() : combo->currentText().trimmed();
        }
        else if (QDoubleSpinBox* spin = qobject_cast<QDoubleSpinBox*>(editor))
        {
            spin->interpretText();
            value = QString::number(spin->value(), 'f', spin->decimals());
            if (value.contains('.'))
            {
                while (value.endsWith('0'))
                    value.chop(1);
                if (value.endsWith('.'))
                    value.chop(1);
            }
        }
        else if (QLineEdit* edit = qobject_cast<QLineEdit*>(editor))
        {
            if (!edit->hasAcceptableInput())
            {
                QToolTip::showText(edit->mapToGlobal(QPoint(0, edit->height())),
                                   translate(TR("Not a valid value, the entry was not changed")));
                return;
            }
            value = edit->text().trimmed();
        }

        /* Opening an entry and leaving it again is no edit */
        const int i = index.data(OptionRole).toInt();
        const QString old = index.data(ValueRole).toString();
        if (sameValue(old, value) || (old.isEmpty() && i >= 0 && sameValue(value, options[i].def)))
            return;
        model->setData(index, value, ValueRole);
    }

private:
    void addDevices(QComboBox* combo, bool bInput) const
    {
        std::vector<std::string> names, descriptions;
        std::string def;
        try
        {
            if (bInput)
                trx.EnumerateInputs(names, descriptions, def);
            else
                trx.EnumerateOutputs(names, descriptions, def);
        }
        catch (const std::string& error)
        {
            qWarning("%s", error.c_str());
        }
        for (size_t n = 0; n < names.size(); n++)
        {
            const QString name = QString::fromStdString(names[n]);
            const QString description = n < descriptions.size() ? QString::fromStdString(descriptions[n]) : QString();
            QString text = name.isEmpty() ? translate(TR("[default]")) : name;
            if (!description.isEmpty())
                text += " [" + description + "]";
            combo->addItem(text, name);
        }
    }

    CDRMTransceiverInterface& trx;
};

} // namespace

QAction* SettingsFileDlg::addToMenu(QMenu* menu, CDRMTransceiverInterface& trx, CSettings& Settings, QWidget* parent)
{
    QAction* action = menu->addAction(tr("Settings &File..."));
    connect(action, &QAction::triggered, parent, [&trx, &Settings, parent] {
        SettingsFileDlg(trx, Settings, parent).exec();
    });
    return action;
}

SettingsFileDlg::SettingsFileDlg(CDRMTransceiverInterface& trx, CSettings& NSettings, QWidget* parent)
    : QDialog(parent), Settings(NSettings), edits(), pTree(new QTreeWidget(this)), pFilter(new QLineEdit(this)),
      pShowAll(new QCheckBox(tr("Show &all entries"), this)), pHelp(new QLabel(this)),
      pDefault(new QPushButton(tr("Restore &Default"), this)), pSave(nullptr)
{
    setWindowTitle(tr("Settings File"));

    QLabel* file = new QLabel(QDir::toNativeSeparators(QFileInfo(DREAM_INIT_FILE_NAME).absoluteFilePath()), this);
    file->setTextFormat(Qt::PlainText);
    file->setTextInteractionFlags(Qt::TextSelectableByMouse);
    file->setWordWrap(true);

    pFilter->setPlaceholderText(tr("Search"));
    pFilter->setClearButtonEnabled(true);
    pShowAll->setToolTip(tr("Also shows window positions and other entries which Dream keeps for itself"));
    QHBoxLayout* top = new QHBoxLayout;
    top->addWidget(pFilter, 1);
    top->addWidget(pShowAll);

    pTree->setHeaderLabels({tr("Setting"), tr("Value")});
    pTree->setItemDelegate(new CValueDelegate(trx, pTree));
    pTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    pTree->setAlternatingRowColors(true);

    pHelp->setTextFormat(Qt::PlainText);
    pHelp->setWordWrap(true);
    pHelp->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    pHelp->setMinimumHeight(5 * fontMetrics().lineSpacing());
    pDefault->setAutoDefault(false);
    QHBoxLayout* bottom = new QHBoxLayout;
    bottom->addWidget(pHelp, 1);
    bottom->addWidget(pDefault, 0, Qt::AlignTop);

    QLabel* note = new QLabel(tr("Changes are used the next time Dream starts. "
                                 "Command line arguments override them."), this);
    note->setWordWrap(true);

    QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    pSave = buttons->button(QDialogButtonBox::Save);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addWidget(file);
    layout->addLayout(top);
    layout->addWidget(pTree, 1);
    layout->addLayout(bottom);
    layout->addWidget(note);
    layout->addWidget(buttons);

    /* Bring the settings up to date with what is set in the other windows */
    trx.SaveSettings();
    fill(trx.IsTransmitter());

    const auto edit = [this](QTreeWidgetItem* item) {
        if (item->parent() != nullptr && !pTree->isPersistentEditorOpen(item, 1))
            pTree->editItem(item, 1);
    };
    connect(pTree, &QTreeWidget::itemClicked, this, edit);
    connect(pTree, &QTreeWidget::itemActivated, this, edit);
    QShortcut* editKey = new QShortcut(Qt::Key_F2, pTree);
    editKey->setContext(Qt::WidgetShortcut);
    connect(editKey, &QShortcut::activated, this, [this, edit] {
        if (pTree->currentItem() != nullptr)
            edit(pTree->currentItem());
    });
    connect(pTree, &QTreeWidget::currentItemChanged, this, &SettingsFileDlg::onCurrentItemChanged);
    connect(pTree, &QTreeWidget::itemChanged, this, &SettingsFileDlg::onItemChanged);
    connect(pDefault, &QPushButton::clicked, this, &SettingsFileDlg::restoreDefault);
    connect(pFilter, &QLineEdit::textChanged, this, &SettingsFileDlg::updateFilter);
    connect(pShowAll, &QCheckBox::toggled, this, &SettingsFileDlg::updateFilter);
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsFileDlg::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &SettingsFileDlg::reject);

    updateFilter();
    onCurrentItemChanged();
    pSave->setEnabled(false);
    resize(680, 620);
    pTree->setColumnWidth(0, 330);
}

void SettingsFileDlg::fill(bool bTransmitter)
{
    INIFile ini = Settings.NextStart();
    const auto addSection = [this](const QString& name, const QString& title) {
        QTreeWidgetItem* item = new QTreeWidgetItem(pTree, {title});
        item->setData(0, KeyRole, name);
        item->setFlags(Qt::ItemIsEnabled);
        item->setFirstColumnSpanned(true);
        QFont bold = item->font(0);
        bold.setBold(true);
        item->setFont(0, bold);
        return item;
    };

    /* The described sections, first those which matter here */
    for (const bool bFirst : {true, false})
        for (const SSection& section : sections)
        {
            const bool bOpen = bTransmitter ? section.bTransmitter : section.bReceiver;
            if (bOpen != bFirst)
                continue;
            QTreeWidgetItem* parent = addSection(section.name, translate(section.title));
            INISection& entries = ini[section.name];
            for (int i = 0; i < int(std::size(options)); i++)
                if (same(section.name, options[i].section))
                    addItem(parent, options[i].key, QString::fromStdString(entries[options[i].key]).trimmed(), i);
            for (const auto& entry : entries)
                if (findOption(section.name, entry.first) < 0)
                    addItem(parent, QString::fromStdString(entry.first), QString::fromStdString(entry.second).trimmed(), -1);
            parent->setExpanded(bOpen);
            ini.erase(section.name);
        }

    /* The rest of the file as it is */
    for (const auto& section : ini)
    {
        const QString name = QString::fromStdString(section.first);
        QTreeWidgetItem* parent = addSection(name, name);
        for (const auto& entry : section.second)
            addItem(parent, QString::fromStdString(entry.first), QString::fromStdString(entry.second).trimmed(), -1);
    }
}

void SettingsFileDlg::addItem(QTreeWidgetItem* section, const QString& key, const QString& value, int option)
{
    QTreeWidgetItem* item = new QTreeWidgetItem(section, {option < 0 ? key : translate(options[option].label)});
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
    item->setData(0, KeyRole, key);
    item->setData(1, ValueRole, value);
    item->setData(1, SavedRole, value);
    item->setData(1, OptionRole, option);
    showValue(item);
}

void SettingsFileDlg::showValue(QTreeWidgetItem* item)
{
    const QString value = item->data(1, ValueRole).toString();
    const int i = item->data(1, OptionRole).toInt();
    QString text = value;
    if (i >= 0)
    {
        const SOption& option = options[i];
        if (!value.isEmpty())
            text = displayText(option, value);
        else if (*option.def)
            text = tr("%1 (default)").arg(displayText(option, QLatin1String(option.def)));
        else if (option.kind == InputDevice || option.kind == OutputDevice)
            text = tr("Default device");
        else
            text = tr("Not set");
    }
    item->setText(1, text);
    item->setData(1, Qt::ForegroundRole,
                  value.isEmpty() ? QVariant(palette().brush(QPalette::Disabled, QPalette::Text)) : QVariant());
    QFont font = pTree->font();
    font.setBold(value != item->data(1, SavedRole).toString());
    item->setFont(0, font);
    item->setFont(1, font);
}

void SettingsFileDlg::onItemChanged(QTreeWidgetItem* item, int column)
{
    if (column != 1 || item->parent() == nullptr)
        return;
    const QSignalBlocker blocker(pTree);
    const QPair<QString, QString> name(item->parent()->data(0, KeyRole).toString(), item->data(0, KeyRole).toString());
    const QString value = item->data(1, ValueRole).toString();
    if (value == item->data(1, SavedRole).toString())
        edits.remove(name);
    else
        edits[name] = value;
    showValue(item);
    pTree->viewport()->update();
    pSave->setEnabled(!edits.isEmpty());
    onCurrentItemChanged();
}

void SettingsFileDlg::onCurrentItemChanged()
{
    const QTreeWidgetItem* item = pTree->currentItem();
    const bool bEntry = item != nullptr && item->parent() != nullptr;
    const int i = bEntry ? item->data(1, OptionRole).toInt() : -1;
    pDefault->setEnabled(i >= 0 && !item->data(1, ValueRole).toString().isEmpty());
    if (!bEntry)
    {
        pHelp->setText(tr("Click a value to change it."));
        return;
    }

    QStringList lines;
    if (i >= 0)
    {
        const SOption& option = options[i];
        if (*option.help)
            lines << translate(option.help);
        if (option.kind == Integer || option.kind == Real)
            lines << tr("Range: %1 to %2").arg(option.min, 0, 'f', 0).arg(option.max, 0, 'f', 0);
        if (*option.option)
            lines << tr("Command line: %1").arg(QLatin1String(option.option));
    }
    lines << tr("In the file: [%1] %2").arg(item->parent()->data(0, KeyRole).toString(), item->data(0, KeyRole).toString());
    pHelp->setText(lines.join('\n'));
}

void SettingsFileDlg::restoreDefault()
{
    /* Dream uses its default for an entry without a value */
    if (QTreeWidgetItem* item = pTree->currentItem())
        if (item->parent() != nullptr && item->data(1, OptionRole).toInt() >= 0)
            item->setData(1, ValueRole, QString());
}

void SettingsFileDlg::updateFilter()
{
    const QString filter = pFilter->text().trimmed();
    for (int s = 0; s < pTree->topLevelItemCount(); s++)
    {
        QTreeWidgetItem* section = pTree->topLevelItem(s);
        const bool bSection = section->text(0).contains(filter, Qt::CaseInsensitive);
        bool bAny = false;
        for (int n = 0; n < section->childCount(); n++)
        {
            QTreeWidgetItem* item = section->child(n);
            const int i = item->data(1, OptionRole).toInt();
            bool bShow = bSection || item->text(0).contains(filter, Qt::CaseInsensitive)
                         || item->text(1).contains(filter, Qt::CaseInsensitive)
                         || item->data(0, KeyRole).toString().contains(filter, Qt::CaseInsensitive);
            if (i >= 0)
                bShow = bShow || translate(options[i].help).contains(filter, Qt::CaseInsensitive)
                        || QString::fromLatin1(options[i].option).contains(filter, Qt::CaseInsensitive);
            else
                bShow = bShow && pShowAll->isChecked();
            item->setHidden(!bShow);
            bAny = bAny || bShow;
        }
        section->setHidden(!bAny);
        if (!filter.isEmpty() && bAny)
            section->setExpanded(true);
    }
}

void SettingsFileDlg::keyPressEvent(QKeyEvent* event)
{
    /* Enter opens and ends the edit of a value, it must not press Save as well */
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
    {
        if (QPushButton* button = qobject_cast<QPushButton*>(focusWidget()))
            button->click();
        return;
    }
    QDialog::keyPressEvent(event);
}

void SettingsFileDlg::accept()
{
    for (auto it = edits.cbegin(); it != edits.cend(); ++it)
        Settings.PutForNextStart(it.key().first.toStdString(), it.key().second.toStdString(), it.value().toStdString());
    if (!Settings.Save())
    {
        QMessageBox::warning(this, tr("Settings File"),
                             tr("The settings file could not be written:\n%1")
                                 .arg(QDir::toNativeSeparators(QFileInfo(DREAM_INIT_FILE_NAME).absoluteFilePath())));
        return;
    }
    QDialog::accept();
}
