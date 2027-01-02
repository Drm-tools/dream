// SPDX-License-Identifier: GPL-2.0-or-later
/* dream_rx and dream_tx have a settings file each, and take their settings from
   Dream.ini when it does not exist. Writes the files in a new directory below
   the current one. */
#include "../src/util/Settings.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#ifdef _WIN32
# include <direct.h>
# define make_directory(s) _mkdir(s)
# define change_directory(s) _chdir(s)
#else
# include <sys/stat.h>
# include <sys/wait.h>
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

static string Saved(const char* name, const char* section, const char* key)
{
    CIniFile file;
    file.LoadIni(name);
    return file.GetIniSetting(section, key, "(none)");
}

static void Write(const char* name, const char* text)
{
    ofstream file(name);
    file << text;
}

static string Read(const char* name)
{
    ifstream file(name);
    return string(istreambuf_iterator<char>(file), istreambuf_iterator<char>());
}

static void Start(CSettings& settings, initializer_list<const char*> options = {})
{
    char* argv[10] = { const_cast<char*>("dream") };
    int argc = 1;
    for (const char* option : options)
        argv[argc++] = const_cast<char*>(option);
    settings.Load(argc, argv);
}

#ifndef _WIN32
/* Both programs save at the same moment: neither change may be lost */
static void SaveTogether()
{
    for (int i = 0; i < 100; i++)
    {
        remove("dream_rx.ini");
        remove("dream_tx.ini");
        Write("Dream.ini", "[Receiver]\nfrequency=6000\n[Transmitter]\nsdc=old\n");
        int ready[2], go[2];
        if (pipe(ready) != 0 || pipe(go) != 0)
            exit(1);
        pid_t child[2];
        for (int k = 0; k < 2; k++)
        {
            child[k] = fork();
            if (child[k] != 0)
                continue;
            close(go[1]);
            CSettings settings(k == 0 ? CSettings::RECEIVER : CSettings::TRANSMITTER);
            Start(settings);
            if (k == 0)
                settings.Put("Receiver", "frequency", string("7000"));
            else
                settings.Put("Transmitter", "sdc", string("new"));
            char c = 0;
            /* read() returns when the parent closes the pipe */
            const bool bReleased = write(ready[1], &c, 1) == 1 && read(go[0], &c, 1) == 0;
            _exit(bReleased && settings.Save() ? 0 : 1);
        }
        close(ready[1]);
        close(go[0]);
        char c;
        for (int k = 0; k < 2; k++)
            if (child[k] < 0 || read(ready[0], &c, 1) != 1)
                exit(1);
        close(go[1]);
        close(ready[0]);
        for (const pid_t pid : child)
        {
            int status = 1;
            waitpid(pid, &status, 0);
            Check(to_string(status), "0", "saving together");
        }
        Check(Saved("dream_rx.ini", "Receiver", "frequency"), "7000", "receiver, saving together");
        Check(Saved("dream_tx.ini", "Transmitter", "sdc"), "new", "transmitter, saving together");
    }
}
#endif

int main()
{
    (void)make_directory("settings-test");
    if (change_directory("settings-test") != 0)
        return 1;
    const char* const RX = "dream_rx.ini";
    const char* const TX = "dream_tx.ini";
    const char* const OLD = "Dream.ini";
    const auto removeAll = [&] { remove(RX); remove(TX); remove(OLD); };
    removeAll();

    /* First start: each program takes its own settings from Dream.ini */
    const char* const old =
        "[Receiver]\nfrequency=6000\n[FrontEnd]\nsdr-config=driver=x\n[DRM Dialog]\nx=1\n"
        "[Transmitter]\nsdc=old\n[transmitter service 1]\nlabel=Test\n[Transmit Dialog]\nx=2\n"
        "[Codec Dialog]\nx=3\n[Startup]\nmdiin=9998\nrsiin=9999\n";
    Write(OLD, old);
    {
        CSettings rx(CSettings::RECEIVER), tx(CSettings::TRANSMITTER);
        Start(rx, {"-R", "96000"});
        Start(tx, {"-R", "24000"});
        Check(rx.Get("command", "rsiin", string()) + "/" + rx.Get("command", "mdiin", string()), "9999/", "receiver start");
        Check(tx.Get("command", "rsiin", string()) + "/" + tx.Get("command", "mdiin", string()), "/9998", "transmitter start");
        if (!rx.Save() || !tx.Save())
            return 1;
    }
    Check(Read(RX), "[DRM Dialog]\nx=1\n\n[FrontEnd]\nsdr-config=driver=x\n\n"
        "[Receiver]\nfrequency=6000\nsamplerateaud=96000\nsampleratesig=96000\n\n[Startup]\nrsiin=9999\n", "receiver file");
    Check(Read(TX), "[Codec Dialog]\nx=3\n\n[Startup]\nmdiin=9998\n\n[Transmit Dialog]\nx=2\n\n"
        "[Transmitter]\nsamplerateaud=24000\nsampleratesig=24000\nsdc=old\n\n[transmitter service 1]\nlabel=Test\n", "transmitter file");
    Check(Read(OLD), old, "Dream.ini is not changed");

    /* Later starts: Dream.ini is not read, not even for a missing entry */
    Write(TX, "[Transmitter]\nmsc=new\n");
    CSettings tx(CSettings::TRANSMITTER);
    Start(tx);
    Check(tx.Get("Transmitter", "msc", string()), "new", "own file");
    Check(tx.Get("Transmitter", "sdc", string("(none)")), "(none)", "entry of Dream.ini");

    /* Edits of the settings file dialog win over the running settings */
    tx.PutForNextStart("Transmitter", "sdc", "dialog");
    tx.Put("Transmitter", "sdc", string("running"));
    tx.Save();
    Check(Saved(TX, "Transmitter", "sdc"), "dialog", "settings file dialog");
    Check(Saved(TX, "command", "mode"), "(none)", "options of this run");

    /* No file at all */
    removeAll();
    CSettings rx(CSettings::RECEIVER);
    Start(rx, {"-r", "7000"});
    rx.Save();
    Check(Saved(RX, "Receiver", "frequency"), "7000", "new file");

#ifndef _WIN32
    SaveTogether();
#endif

    removeAll();
    puts("Settings OK");
    return 0;
}
