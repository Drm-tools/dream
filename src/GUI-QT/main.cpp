/******************************************************************************\
 * Technische Universitaet Darmstadt, Institut fuer Nachrichtentechnik
 * Copyright (c) 2004
 *
 * Author(s):
 *	Volker Fischer, Stephane Fillod
 *
 * Description: start of dream_rx and dream_tx, see main.h
 *
 * 11/10/2004 Stephane Fillod
 *	- QT translation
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

#include <csignal>
#include <iostream>
#include <QTranslator>
#include <QApplication>
#include <QCoreApplication>
#include <string>
#include "../GlobalDefinitions.h"
#include "../util/Settings.h"
#include "main.h"
#include "DialogUtil.h"

using namespace std;

#ifdef USE_OPENSL
#include <SLES/OpenSLES.h>
SLObjectItf engineObject = nullptr;
#endif

static void platform_init(QCoreApplication &app) {
#ifdef _WIN32
  /* Initialize Winsock */
  WSADATA wsaData;
  (void)WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif
#if defined(__APPLE__)
  /* find plugins on MacOs when deployed in a bundle */
  app.addLibraryPath(app.applicationDirPath() + "../PlugIns");
#endif
#ifdef USE_OPENSL
  (void)slCreateEngine(&engineObject, 0, nullptr, 0, nullptr, nullptr);
  (void)(*engineObject)->Realize(engineObject, SLbool_false);
#endif
#if defined(__unix__) && !defined(__APPLE__)
  /* Prevent signal interaction with popen */
  sigset_t sigset;
  sigemptyset(&sigset);
  sigaddset(&sigset, SIGPIPE);
  sigaddset(&sigset, SIGCHLD);
  pthread_sigmask(SIG_BLOCK, &sigset, nullptr);
#endif
}

int main(int argc, char **argv) {

  /* Load and install multi-language support (if available) */
  QTranslator translator(nullptr);
  CSettings Settings(program);

  try {

    Settings.Load(argc, argv);
    bool gui = (Settings.Get("command", "gui", string()) == "true");
    const bool help = Settings.Get("command", "mode", string()) == "help";

    Prepare(Settings, gui);

    if (gui) {
      QApplication app(argc, argv);
      platform_init(app);

      if (translator.load("dreamtr"))
        app.installTranslator(&translator);

      if (help) {
        CHelpUsage HelpUsage(Settings.UsageArguments().c_str(), argv[0]);
        app.exec();
        exit(0);
      }
      Run(Settings, app, true);
    } else {
      QCoreApplication app(argc, argv);
      platform_init(app);

      if (translator.load("dreamtr"))
        app.installTranslator(&translator);

      if (help) {
        string usage(Settings.UsageArguments());
        for (;;) {
          size_t pos = usage.find("$EXECNAME");
          if (pos == string::npos)
            break;
          usage.replace(pos, sizeof("$EXECNAME") - 1, argv[0]);
        }
        cerr << usage << endl << endl;
        exit(0);
      }
      if (!Run(Settings, app, false))
        return 1;
    }
  }
  catch (CGenErr GenErr) {
    qDebug("%s", GenErr.strError.c_str());
  } catch (string strError) {
    qDebug("%s", strError.c_str());
  } catch (char *Error) {
    qDebug("%s", Error);
  }

  /* Save settings to init-file */
  Settings.Save();

  return 0;
}
