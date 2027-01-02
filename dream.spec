# Works as it is with a tarball from linux/make-srpm.sh, which also sets Version.
# The options are the same as in debian/rules: change both.

Name:           dream
Version:        2.4.0~pre0
Release:        1%{?dist}
Summary:        Software radio for AM and Digital Radio Mondiale (DRM)
# Dream is GPL-2.0-or-later, the codecs in libs/fdk-aac are linked in statically
License:        GPL-2.0-or-later AND FDK-AAC
URL:            https://github.com/Drm-tools/dream
# Not the archive that GitHub makes: that one has no libs/fdk-aac
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake >= 3.18
BuildRequires:  gcc
BuildRequires:  gcc-c++
BuildRequires:  make
BuildRequires:  cmake(Qt6Network) >= 6.4
BuildRequires:  cmake(Qt6Test) >= 6.4
BuildRequires:  cmake(Qt6WebEngineWidgets) >= 6.4
BuildRequires:  cmake(Qt6Widgets) >= 6.4
BuildRequires:  cmake(Qt6Xml) >= 6.4
BuildRequires:  pkgconfig(alsa)
BuildRequires:  pkgconfig(fftw3)
BuildRequires:  pkgconfig(hamlib)
BuildRequires:  pkgconfig(jack)
BuildRequires:  pkgconfig(libgps)
BuildRequires:  pkgconfig(libpcap)
BuildRequires:  pkgconfig(libpulse)
BuildRequires:  pkgconfig(opus)
BuildRequires:  pkgconfig(sndfile)
BuildRequires:  pkgconfig(SoapySDR)
BuildRequires:  pkgconfig(soxr)
BuildRequires:  pkgconfig(speexdsp)
BuildRequires:  pkgconfig(zlib)

%description
Digital Radio Mondiale (DRM) is the digital radio standard for
the long, medium and short wave ranges.

Dream is an open source software implementation of a DRM receiver, dream_rx,
and a DRM transmitter, dream_tx.


%prep
%autosetup
cp -p libs/fdk-aac/NOTICE NOTICE.fdk-aac

%build
# The hardening flags come from the distribution
%cmake \
    -DENABLE_HARDENING=OFF \
    -DENABLE_VENDORED_FDK=ON -DENABLE_CODEC_TESTS=ON -DENABLE_PLOT_TESTS=ON -DENABLE_BWS=ON \
    -DENABLE_OPUS=ON -DENABLE_SNDFILE=ON -DENABLE_SPEEXDSP=ON \
    -DENABLE_HAMLIB=ON -DENABLE_GPS=ON -DENABLE_LIBPCAP=ON \
    -DENABLE_ALSA=ON -DENABLE_PULSEAUDIO=ON -DENABLE_JACK=ON \
    -DENABLE_SOAPYSDR=ON -DENABLE_SDR_TX=ON
%cmake_build

%install
%cmake_install

%check
%ctest

%files
%license COPYING NOTICE.fdk-aac
%doc AUTHORS ChangeLog.md README.md docs/TRANSMIT-AAC.md
%{_bindir}/dream_rx
%{_bindir}/dream_tx
%{_mandir}/man1/dream_rx.1*
%{_mandir}/man1/dream_tx.1*

%changelog
* Wed Dec 30 2026 Dream developers <https://github.com/Drm-tools/dream> - 2.4.0~pre0-1
 - Moved to GitHub from SourceForge
 - The receiver and the transmitter are separate programs: dream is now
   dream_rx, and dream -t is now dream_tx. Each has only its own command line
   options. Each has its own settings file,
   dream_rx.ini and dream_tx.ini. They start with the settings of Dream.ini.
 - Transmitter
   - AAC, HE-AAC, HE-AAC v2 and xHE-AAC encoders, using the DRM fork of fdk-aac (#54)
   - optional AAC encoder and decoder from FAAC and FAAD3 (#100)
   - loudness and mono/stereo settings for xHE-AAC (#102)
   - MDI input from a content server, with --mdiin (#54)
   - direct transmission with SoapySDR radios, for audio and MDI input (#69)
   - live I/Q gain, peak level and clock correction for SDR transmission (#69)
   - separate IF gain and RF amplifier controls for the HackRF (#102)
   - TX spectrum window (#77)
   - audio from a file can be selected in the transmitter window (#85)
   - transmission begins with the Start button, not with the program (#54)
   - separate level bars for the left and right input (#54)
   - fix the bit rate passed to FAAC in stereo (#59)
   - fix a freeze when changing the codec back to AAC (#65)
 - Receiver
   - SoapySDR input (#28), with tuning and gain in the DRM window (#102)
   - Ginga-NCL applications, shown by an external player (#117)
   - broadcast website viewer works again, with Qt WebEngine (#64)
   - xHE-AAC: check the CRCs, fix lost audio (#54)
   - fix the fade-out and muting of bad audio blocks (#54)
   - audio output gain in the evaluation dialog (#54)
   - stations dialog: station name filter, frequency sync with the receiver,
     DRM tuning offset (#54)
   - live schedule: apply the preview setting at once (#94)
   - EPG: read the guide from the right directory and service (#92)
   - fix decoding of AMSS, Opus and EPG recordings (#83)
   - text messages: remove the end of an older, longer message (#63)
   - fix audio stalls, buzz after closing a file and a crash when going
     back to live input (#80)
   - fix tuning of the front-end at start (#95, #109)
   - audio codec added to the log file
 - MDI/RSCI
   - fix crashes with .pcap files and files of an unknown type (#54, #63)
   - make the data directory for recordings, report files which can not
     be written (#54)
 - Console
   - transmitter reads audio from stdin and writes the signal to stdout (#54)
   - --status-file writes the receiver status as JSON, Linux only (#54)
 - User interface
   - moved to Qt 6 (#76)
   - plots and gauges drawn with Qt Widgets, Qwt is not needed any more (#124)
   - dialog to edit Dream.ini (#96)
   - fix restoring minimized windows on macOS (#125)
 - Sound
   - several sound systems can be used in one build (#28)
   - PortAudio works again, JACK is skipped when no server is running (#54)
 - Build and packages
   - CMake replaces qmake and autoconf (#76)
   - automatic builds for Windows x64, Ubuntu 26.04 amd64, Debian 13 amd64
     and arm64 (#54, #66, #76)
 - Below chenges between the previous RPM version and the current one from older code versions
 - fix xHE-AAC reception, including a fix from KiwiSDR
 - Debian package uses fdk-aac instead of FAAD2
 - support for modern compilers
 - support for fdk-aac v2 for HE-AACv2
 - Tickets #170, #183, #184, #155, #177, #178
 - added 2X upsampler
 - added console terminal user interface
 - proper handling of frequencies for analog demod
 - set the default mlc iteration to one
 - transmitter now correctly transmits audio in console mode
 - Add support for running a schedule. Not finished - needs to turn logging off during idle schedule periodsZ
 - GUI changes
 - added RSCI file menu options
 - added "Open Sound File" in menu
 - Broadcast Website viewer enhancements
 - Slideshow viewer enhancements
 - Stations Dialog enhancements
 - stations can be sorted by online/offline
 - add a message box if the schedule file can't be found.
 - AM Main Window Enhancements
 - fixed bandwidth slide bar not updating on sample rate change.
 - Evaluation Dialog now updates on logging change
 - Command line enhancements
 - fileio fixes
 - pulseaudio: added reporting of recording overrun error, support for stdin/stdout sound device
 - Transmitter enhancements - transmit current time, added high quality I/Q output, added +14dB amplified output
 - Windows mmsystem sound updates, simplified process priority

* Sat Nov 17 2012 Julian Cable <jcable@sf.net> - 1.16
- Fully implemented Qt4 and others

* Tue Oct 23 2012 Julian Cable <jcable@sf.net> - 1.15
- Qt4 and others

* Sun Apr 24 2005 Alexander Kurpiers <kurpiers@sf.net>
- add libjournaline and hamlib

* Wed Dec 17 2003 Alexander Kurpiers <kurpiers@sf.net>
- some changes for RedHat

* Sun Nov 30 2003 Tomi Manninen <oh2bns@sral.fi>
- First try
