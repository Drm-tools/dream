/******************************************************************************\
 * Technische Universitaet Darmstadt, Institut fuer Nachrichtentechnik
 * Copyright (c) 2004
 *
 * Author(s):
 *	Volker Fischer, Stephane Fillod
 *
 * Description: What main.cpp shares with main_rx.cpp and main_tx.cpp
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

#ifndef DREAM_MAIN_H
#define DREAM_MAIN_H

#include <QThread>
#include "../main-Qt/ctrx.h"
#include "../util/Settings.h"

class QCoreApplication;

/* main.cpp is the same for dream_rx and dream_tx. main_rx.cpp and main_tx.cpp
   give it the following. */
extern const CSettings::EProgram program;
/* Before the application object is made. May change bGui. */
void Prepare(const CSettings& Settings, bool& bGui);
/* The application itself, until it ends. False: it ended with an error. */
bool Run(CSettings& Settings, QCoreApplication& app, bool bGui);

class Worker: public QThread
{
    public:
    Worker(CTRx* ntrx):trx(ntrx) {
      trx->moveToThread(this);
    }
    void run() override { trx->run(); }
    private:
    CTRx* trx;
};

#endif // DREAM_MAIN_H
