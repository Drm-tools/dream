/******************************************************************************\
 * Technische Universitaet Darmstadt, Institut fuer Nachrichtentechnik
 * Copyright (c) 2004
 *
 * Author(s):
 *	Volker Fischer, Stephane Fillod, Julian Cable
 *
 * Description: dream_rx, the receiver, console mode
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

#ifdef USE_CONSOLEIO
#include "linux/ConsoleIO.h"
#endif
#include "GlobalDefinitions.h"
#include "DrmReceiver.h"
#include "DrmSimulation.h"
#include "main.h"

using namespace std;

const CSettings::EProgram program = CSettings::RECEIVER;

int Run(CSettings& Settings) {
  CDRMSimulation DRMSimulation;
  CDRMReceiver DRMReceiver(&Settings);

  DRMSimulation.SimScript();
  DRMReceiver.LoadSettings();

#ifdef _WIN32
  WSADATA wsaData;
  (void)WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif
  try {
    // set the frequency from the command line or ini file
    int iFreqkHz = DRMReceiver.GetParameters()->GetFrequency();
    if (iFreqkHz != -1)
      DRMReceiver.SetFrequency(iFreqkHz);

#ifdef USE_CONSOLEIO
    CConsoleIO::SetStatusFile(Settings.Get("command", "statusfile", string()));
    CConsoleIO::Enter(&DRMReceiver);
#endif
    ERunState eRunState = RESTART;
    do {
      DRMReceiver.InitReceiverMode();
      DRMReceiver.SetInStartMode();
      eRunState = RUNNING;
      do {
        DRMReceiver.updatePosition();
        DRMReceiver.process();
#ifdef USE_CONSOLEIO
        eRunState = CConsoleIO::Update();
#endif
      } while (eRunState == RUNNING);
    } while (eRunState == RESTART);
    DRMReceiver.CloseSoundInterfaces();
#ifdef USE_CONSOLEIO
    CConsoleIO::Leave();
#endif
  } catch (CGenErr GenErr) {
    perror(GenErr.strError.c_str());
  } catch (string strError) {
    perror(strError.c_str());
  }
  return 0;
}
