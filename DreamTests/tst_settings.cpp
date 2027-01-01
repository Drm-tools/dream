// SPDX-License-Identifier: GPL-2.0-or-later
/* dream_rx and dream_tx share Dream.ini and can run at the same time. Neither
   may put back old values over what the other one has saved. Writes Dream.ini
   in a new directory below the current one. */
#include "../src/util/Settings.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#ifdef _WIN32
# include <direct.h>
# define make_directory(s) _mkdir(s)
# define change_directory(s) _chdir(s)
#else
# include <sys/stat.h>
# include <unistd.h>
# define make_directory(s) mkdir(s, 0700)
# define change_directory(s) chdir(s)
#endif

using namespace std;

static void Check(const string& actual, const string& expected, const char* what)
{
    if (actual == expected)
        return;
    fprintf(stderr, "%s: expected '%s', found '%s'\n", what, expected.c_str(), actual.c_str());
    exit(1);
}

static string Saved(const char* section, const char* key)
{
    CIniFile file;
    file.LoadIni(DREAM_INIT_FILE_NAME);
    return file.GetIniSetting(section, key, "(none)");
}

static void Write(const char* text)
{
    ofstream file(DREAM_INIT_FILE_NAME);
    file << text;
}

static void Start(CSettings& settings, initializer_list<const char*> options = {})
{
    char* argv[10] = { const_cast<char*>("dream") };
    int argc = 1;
    for (const char* option : options)
        argv[argc++] = const_cast<char*>(option);
    settings.Load(argc, argv);
}

int main()
{
    (void)make_directory("settings-test");
    if (change_directory("settings-test") != 0)
        return 1;
    Write("[Receiver]\nfrequency=6000\nvolume=1\n[Transmitter]\nsdc=old\nmsc=old\n");

    CSettings rx(CSettings::RECEIVER), tx(CSettings::TRANSMITTER);
    Start(rx, {"-r", "7000", "-R", "96000"});
    Start(tx, {"-R", "24000"});

    /* Both change their own settings, the receiver ends last */
    tx.Put("Transmitter", "sdc", string("new"));
    if (!tx.Save())
        return 1;
    rx.Put("Receiver", "reverb", string("1"));
    if (!rx.Save())
        return 1;
    Check(Saved("Transmitter", "sdc"), "new", "changed by the transmitter");
    Check(Saved("Transmitter", "sampleratesig"), "24000", "transmitter option");
    Check(Saved("Transmitter", "msc"), "old", "changed by nobody");
    Check(Saved("Receiver", "frequency"), "7000", "receiver option");
    Check(Saved("Receiver", "sampleratesig"), "96000", "receiver sample rate");
    Check(Saved("Receiver", "reverb"), "1", "changed by the receiver");
    Check(Saved("command", "mode"), "(none)", "options of this run");

    /* The transmitter saves again, and must keep what the receiver wrote */
    tx.Put("Transmitter", "msc", string("new"));
    tx.Save();
    Check(Saved("Receiver", "frequency"), "7000", "receiver after the transmitter");
    Check(Saved("Transmitter", "msc"), "new", "second change");

    /* A change is written once: later changes by others win over it */
    Write("[Transmitter]\nsdc=edited\n");
    tx.Save();
    Check(Saved("Transmitter", "sdc"), "edited", "edited after the last save");
    Check(Saved("Transmitter", "msc"), "new", "entry missing in the file");

    /* Edits of the settings file dialog win over all */
    tx.PutForNextStart("Transmitter", "sdc", "dialog");
    tx.Put("Transmitter", "sdc", string("running"));
    tx.Save();
    Check(Saved("Transmitter", "sdc"), "dialog", "settings file dialog");

    /* Without a file the running settings are written in full */
    remove(DREAM_INIT_FILE_NAME);
    rx.Save();
    Check(Saved("Receiver", "frequency"), "7000", "file was deleted");

    /* [Startup] gives each program its own options only */
    Write("[Startup]\nmdiin=9998\nrsiin=9999\n");
    CSettings rx2(CSettings::RECEIVER), tx2(CSettings::TRANSMITTER);
    Start(rx2);
    Start(tx2);
    Check(rx2.Get("command", "rsiin", string()) + "/" + rx2.Get("command", "mdiin", string()), "9999/", "receiver start");
    Check(tx2.Get("command", "rsiin", string()) + "/" + tx2.Get("command", "mdiin", string()), "/9998", "transmitter start");

    remove(DREAM_INIT_FILE_NAME);
    puts("Settings OK");
    return 0;
}
