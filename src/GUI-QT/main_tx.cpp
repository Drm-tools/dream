/******************************************************************************\
 * Technische Universitaet Darmstadt, Institut fuer Nachrichtentechnik
 * Copyright (c) 2004
 *
 * Author(s):
 *	Volker Fischer, Stephane Fillod
 *
 * Description: dream_tx, the transmitter and MDI modulator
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

#include <QCoreApplication>
#include <cstdlib>
#include <string>
#include "../GlobalDefinitions.h"
#include "../DrmTransmitter.h"
#include "main.h"
#include "TransmDlg.h"
#include "MDITxDlg.h"
#include "../main-Qt/ctx.h"

using namespace std;

const CSettings::EProgram program = CSettings::TRANSMITTER;

void Prepare(const CSettings& Settings, bool& bGui) {
#if defined(__unix__) && !defined(__APPLE__)
  /* no display (a server, a ssh session): the MDI modulator needs no window, use the console */
  if (bGui && !Settings.Get("command", "mdiin", string()).empty() &&
      getenv("DISPLAY") == nullptr && getenv("WAYLAND_DISPLAY") == nullptr)
    bGui = false;
#else
  (void)Settings;
  (void)bGui;
#endif
}

bool Run(CSettings& Settings, QCoreApplication& app, bool gui)
{
  CDRMTransmitter DRMTransmitter(&Settings);
  CTRx* trx = new CTx(DRMTransmitter);
  Worker worker(trx);
  QObject::connect(&worker, SIGNAL(finished()), &app, SLOT(quit()), Qt::QueuedConnection);
  if (gui && !Settings.Get("command", "mdiin", string()).empty()) {
    /* MDI input (--mdiin): the transmitter has nothing to set up, a simple window */
    dynamic_cast<CTx*>(trx)->SetWaitForStart(true);
    trx->LoadSettings();
    MDITxDialog *pMdiDlg = new MDITxDialog(*dynamic_cast<CTx*>(trx));
    pMdiDlg->show();
  } else if (gui) {
    dynamic_cast<CTx*>(trx)->SetWaitForStart(true); // transmit only after the Start button
    TransmDialog *pMainDlg = new TransmDialog(*dynamic_cast<CTx*>(trx));
    trx->LoadSettings(); // load settings after GUI initialised so LoadSettings
                       // signals get captured
    pMainDlg->show();
  } else {
    trx->LoadSettings();
  }
  worker.start();
  app.exec();
  if (gui) {
    dynamic_cast<CTx*>(trx)->Quit();
    worker.wait();
  }
  trx->SaveSettings();
  return DRMTransmitter.GetLastError().empty();
}
