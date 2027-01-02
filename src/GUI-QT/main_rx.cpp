/******************************************************************************\
 * Technische Universitaet Darmstadt, Institut fuer Nachrichtentechnik
 * Copyright (c) 2004
 *
 * Author(s):
 *	Volker Fischer, Stephane Fillod
 *
 * Description: dream_rx, the receiver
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

#include <QApplication>
#include <string>
#include "../GlobalDefinitions.h"
#include "../DrmReceiver.h"
#include "../DrmSimulation.h"
#include "main.h"
#include "fdrmdialog.h"
#ifdef QT_WEBENGINEWIDGETS_LIB
#include "BWSViewer.h"
#endif
#ifdef HAVE_LIBHAMLIB
#include "../util-QT/Rig.h"
#endif
#include "../main-Qt/crx.h"

using namespace std;

const CSettings::EProgram program = CSettings::RECEIVER;

void Prepare(const CSettings&, bool& bGui) {
#ifdef QT_WEBENGINEWIDGETS_LIB
  if (bGui)
    BWSViewer::RegisterUrlScheme();
#else
  (void)bGui;
#endif
}

static void guirx(CSettings &Settings, QCoreApplication &app) {
  CDRMReceiver DRMReceiver(&Settings);

  /* First, initialize the working thread. This should be done in an extra
     routine since we cannot 100% assume that the working thread is
     ready before the GUI thread */

#ifdef HAVE_LIBHAMLIB
  CRig rig(DRMReceiver.GetParameters());
  rig.LoadSettings(Settings); // must be before DRMReceiver for G313
#endif
  CTRx* trx = new CRx(DRMReceiver);
  Worker worker(trx);

#ifdef HAVE_LIBHAMLIB
  DRMReceiver.SetTuner(&rig);

  if (DRMReceiver.GetDownstreamRSCIOutEnabled()) {
    rig.subscribe();
  }
  FDRMDialog mainDlg(dynamic_cast<CRx*>(trx), Settings, rig);
#else
  FDRMDialog mainDlg(dynamic_cast<CRx*>(trx), Settings);
#endif
  // Destroy child windows (including WebEngine pages) before QApplication exits.
  trx->LoadSettings(); // load settings after GUI initialised so LoadSettings
                     // signals get captured

  /* Start working thread */
  worker.start();

  /* Set main window */
  app.exec();
  static_cast<CRx*>(trx)->Stop();
  worker.wait();

#ifdef HAVE_LIBHAMLIB
  if (DRMReceiver.GetDownstreamRSCIOutEnabled()) {
    rig.unsubscribe();
  }
  rig.SaveSettings(Settings);
#endif
  trx->SaveSettings();
}

static void consolerx(CSettings &Settings, QCoreApplication &app) {

  CDRMSimulation DRMSimulation;
  DRMSimulation.SimScript();

  CDRMReceiver DRMReceiver(&Settings);
  DRMReceiver.LoadSettings();

  CTRx* trx = new CRx(DRMReceiver);
  Worker worker(trx);

  QObject::connect(&worker, SIGNAL(finished()), &app, SLOT(quit()), Qt::QueuedConnection);

  worker.start();
  app.exec(); 
  trx->SaveSettings();
}

bool Run(CSettings& Settings, QCoreApplication& app, bool bGui) {
  if (bGui)
    guirx(Settings, app);
  else
    consolerx(Settings, app);
  return true;
}
