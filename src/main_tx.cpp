/******************************************************************************\
 * Technische Universitaet Darmstadt, Institut fuer Nachrichtentechnik
 * Copyright (c) 2004
 *
 * Author(s):
 *	Volker Fischer, Stephane Fillod, Julian Cable
 *
 * Description: dream_tx, the transmitter and MDI modulator,
 *	console mode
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

#include "GlobalDefinitions.h"
#include "DrmTransmitter.h"
#include "main.h"
#include <ctime>
#include <iostream>

using namespace std;

const CSettings::EProgram program = CSettings::TRANSMITTER;

int Run(CSettings& Settings) {
  CDRMTransmitter DRMTransmitter(&Settings);
  DRMTransmitter.LoadSettings();
  try {
    /* Set restart flag */
    ERunState eRunState = RESTART;
    do {
      /* Initialization of the modules */
      DRMTransmitter.Init();

      /* Set run flag */
      eRunState = RUNNING;

      /* Start the transmitter run routine */
      /* A finite input (stdin) ends the transmission: keep going until the
         audio still held in the interleaver has been sent as well */
      int iStopAfterFrame = -1;
      time_t tLastStatus = time(nullptr);
      do {
        DRMTransmitter.process();
        if (DRMTransmitter.IsMDIInput() && time(nullptr) - tLastStatus >= 10) {
          /* no window: say what is going on now and then */
          tLastStatus = time(nullptr);
          cerr << "MDI " << DRMTransmitter.MDIChannel() << ": " << DRMTransmitter.MDIStatus() << endl;
        }
        if (iStopAfterFrame < 0 && DRMTransmitter.GetReadData()->InputEnded())
          iStopAfterFrame = DRMTransmitter.GetTransData()->GetFramesWritten() + 7;
      } while (eRunState == RUNNING && !DRMTransmitter.CanSoftStopExit() &&
               (iStopAfterFrame < 0 ||
                DRMTransmitter.GetTransData()->GetFramesWritten() < iStopAfterFrame));

    } while (eRunState == RESTART);

    /* Closing the sound interfaces */
#ifdef HAVE_SDR_TX
    DRMTransmitter.GetTransData()->DrainSDR();
#endif
    DRMTransmitter.Close();
  } catch (const CGenErr& e) {
    cerr << e.strError << endl;
    return 1;
  } catch (const string& e) {
    cerr << e << endl;
    return 1;
  }
  return 0;
}
