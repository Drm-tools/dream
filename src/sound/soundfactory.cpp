/******************************************************************************\
 * British Broadcasting Corporation
 * Copyright (c) 2007-2024
 *
 * Author(s):
 *	Julian Cable
 *
 * Decription:
 * sound device enumeratiion and selection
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
#include <algorithm>
#include "soundfactory.h"
#include <iostream>
#include <cstdio>

#ifdef _WIN32
/* mmsystem sound interface */
#include "../windows/Sound.h"
#endif

#ifdef USE_ALSA
#include "../linux/alsain.h"
#include "../linux/alsaout.h"
#endif

#ifdef USE_JACK
#include "../linux/jack.h"
#endif

#ifdef USE_PULSEAUDIO
#include "drm_pulseaudio.h"
#endif

#ifdef USE_PORTAUDIO
#include "drm_portaudio.h"
#endif

#ifdef USE_OPENSL
#include "../android/soundin.h"
#include "../android/soundout.h"
#endif

#ifdef USE_SOAPYSDR
#include "drm_soapySDR.h"
#endif

#include "audiofilein.h"
#include "soundnull.h"
#include "soundstdio.h"


template <typename T>
CSoundFactory<T>::CSoundFactory()
    : currentDevice(), drivers(), currentDriver(0) {}

template <typename T> CSoundFactory<T>::~CSoundFactory() {
  for (size_t i = 0; i < drivers.size(); i++)
    delete drivers[i];
}

template <typename T>
void CSoundFactory<T>::Enumerate(std::vector<std::string> &names,
                                 std::vector<std::string> &descriptions,
                                 std::string &defaultDevice) {
  names.clear();
  descriptions.clear();
  defaultDevice.clear();
  for (size_t i = 0; i < drivers.size(); i++) {
    std::vector<std::string> n, d;
    std::string dd;
    drivers[i]->Enumerate(n, d, dd);
    names.insert(names.end(), n.begin(), n.end());
    descriptions.insert(descriptions.end(), d.begin(), d.end());
    if (defaultDevice.empty() && !dd.empty())
      defaultDevice = dd;
  }
}

template <typename T>
std::string CSoundFactory<T>::GetItemName()
{
  return currentDevice;
}

template <typename T>
void CSoundFactory<T>::SetItem(std::string sNewDevice)
{
  currentDevice = sNewDevice;
  if (drivers.size() == 0)
    return;
  auto pDevice = drivers[currentDriver];
  std::vector<std::string> n, d;
  std::string dd;
  // The file driver accepts any name. Check it last even during playback.
  const bool preferCurrent = pDevice && !dynamic_cast<CAudioFileIn*>(pDevice);
  if (preferCurrent) {
    dd = sNewDevice; // allows Enumerate to know what we are looking for
    pDevice->Enumerate(n, d, dd);
    if (std::find(n.begin(), n.end(), sNewDevice) != n.end()) {
      pDevice->SetItem(sNewDevice);
      return;
    }
  }
  if (pDevice)
    pDevice->Close();
  for (size_t i = 0; i < drivers.size(); i++) {
    if (!preferCurrent || i != currentDriver) {
      dd = sNewDevice; // allows Enumerate to know what we are looking for
      drivers[i]->Enumerate(n, d, dd);
      if (std::find(n.begin(), n.end(), sNewDevice) != n.end()) {
        currentDriver = i;
        drivers[i]->SetItem(sNewDevice);
        return;
      }
    }
  }
}

void CSoundFactoryIn::SetItem(std::string name)
{
    // Older TX settings could name a receiver. Don't treat it as a file
    // or silently transmit from the default microphone instead.
    invalidAudioInput = mode == Mode::Transmitter && name.find("SoapySDR device #") == 0;
    if (invalidAudioInput) {
        currentDevice = name;
        return;
    }
    if (mode == Mode::Transmitter && name.empty() && IsFile() && soundCards > 0) {
        /* from a file back to the default sound card, which has no name in the lists */
        audioFile->Close();
        currentDevice = name;
        currentDriver = 0;
        drivers[currentDriver]->SetItem(name);
        return;
    }
    CSoundFactory<CSoundInInterface>::SetItem(name);
    if (mode == Mode::Transmitter && IsFile())
        CheckFile();
}

bool CSoundFactoryIn::IsFile() const
{
    return drivers[currentDriver] == audioFile;
}

void CSoundFactoryIn::CheckFile() const
{
    /* nothing took the empty name: there is no sound card */
    if (currentDevice.empty())
        throw CGenErr("There is no live audio input.");
#ifndef HAVE_LIBSNDFILE
    /* everything is read as raw samples then: don't transmit the header of a WAV file */
    std::string magic(4, 0);
    if (FILE* f = fopen(currentDevice.c_str(), "rb")) {
        magic.resize(fread(&magic[0], 1, 4, f));
        fclose(f);
    }
    if (magic == "RIFF" || magic == "RF64" || magic == "FORM" || magic == "fLaC" ||
        magic == "OggS" || magic.substr(0, 3) == "ID3")
        throw CGenErr("This build of Dream has no libsndfile and only reads raw audio: " + currentDevice);
#endif
    if (!audioFile->IsOpen())
        throw CGenErr("Not a mono or stereo audio file which can be read: " + currentDevice);
}

void CSoundFactoryIn::RestartFile(bool bLoop)
{
    if (!IsFile())
        return;
    if (!currentDevice.empty()) {
        audioFile->SetLoop(bLoop);
        audioFile->Open();
    }
    CheckFile();
}

CSoundFactoryIn::CSoundFactoryIn(Mode mode) : mode(mode)
{
#ifdef _WIN32
  drivers.push_back(new CSoundInMMSystem());
#endif

#ifdef USE_ALSA
  drivers.push_back(new CSoundInAlsa());
#endif

#ifdef USE_JACK
    /* the constructor throws when there is no Jack server: skip the driver then
       instead of terminating the program */
    try {
        drivers.push_back(new CSoundInJack());
    } catch (...) {
        std::cerr << "Jack is not available, not using it for input" << std::endl;
    }
#endif

#ifdef USE_PULSEAUDIO
    drivers.push_back(new CSoundInPulse());
#endif

#ifdef USE_PORTAUDIO
    drivers.push_back(new CPaIn());
#endif

#ifdef USE_OPENSL
    drivers.push_back(new COpenSLESIn());
#endif

    // The remaining inputs are pipes, receiver I/Q or files.
    soundCards = drivers.size();
    // Resolve explicit stdin before probing unrelated SDR receivers.
    drivers.push_back(new CSoundInStdin());
#ifdef USE_SOAPYSDR
    if (mode == Mode::Receiver)
        drivers.push_back(new CSoapySDRIn());
#endif
    drivers.push_back(audioFile = new CAudioFileIn());
    // drivers.push_back(new CSoundInNull());
}

CSoundFactoryOut::CSoundFactoryOut():CSoundFactory<CSoundOutInterface>()
{
#ifdef _WIN32
  drivers.push_back(new CSoundOutMMSystem());
#endif

#ifdef USE_ALSA
  drivers.push_back(new CSoundOutAlsa());
#endif

#ifdef USE_JACK
  try {
    drivers.push_back(new CSoundOutJack());
  } catch (...) {
    std::cerr << "Jack is not available, not using it for output" << std::endl;
  }
#endif

#ifdef USE_PULSEAUDIO
  drivers.push_back(new CSoundOutPulse());
#endif

#ifdef USE_PORTAUDIO
  drivers.push_back(new CPaOut());
#endif

#ifdef USE_OPENSL
  drivers.push_back(new COpenSLESOut());
#endif

  drivers.push_back(new CSoundOutStdout());
  drivers.push_back(new CSoundOutNull());
}
