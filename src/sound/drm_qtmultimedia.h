/******************************************************************************\
 * Description:
 *	Qt Multimedia audio output for the receiver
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

#ifndef DRM_QTMULTIMEDIA_H
#define DRM_QTMULTIMEDIA_H

#include "soundinterface.h"
#include <memory>

class CQtAudioThread;

/* The QAudioSink lives in a thread of its own and pulls the samples out of a FIFO: a QAudioSink
   must be used in one thread only, while the receiver opens its output in the GUI thread and
   writes to it in the working thread, which also blocks for long on the signal input. */
class CSoundOutQt : public CSoundOutInterface
{
public:
    CSoundOutQt();
    virtual ~CSoundOutQt();

    void Enumerate(std::vector<std::string>& names, std::vector<std::string>& descriptions, std::string& defaultDevice) override;
    std::string GetItemName() override { return sDevice; }
    void SetItem(std::string sNewDevice) override { sDevice = sNewDevice; }

    bool Init(int iNewSampleRate, int iNewBufferSize, bool bNewBlocking) override;
    bool Write(CVector<short>& psData) override;
    void Close() override;
    std::string GetVersion() override;
    CSoundOutInterface* GetItem() override { return this; }

private:
    std::string sDevice;     /* selected, empty for the default device */
    std::string sOpenDevice; /* the one the thread plays on */
    int iSampleRate;
    int iBufferSize;         /* samples of both channels in one block */
    bool bBlocking;
    std::unique_ptr<CQtAudioThread> pThread;
};

#endif
