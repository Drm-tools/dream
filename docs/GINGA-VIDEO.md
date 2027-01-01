# Ginga and DRTV on one DRM service

Design proposal for Dream, WSCS and libdrtv. The objective is to let a
listener tune once, hear the radio programme, watch video when available
and optionally open an interactive application over the picture.

## Identifier requests

Request two 16-bit user application identifiers in DRM application domain
0. Both specifications should be public. The following numbers express
preferences for the request. They convey no right to transmit.

| Component | Requested application | Preferred value | Selection within the application |
|---|---|---|---|
| Ginga-NCL, including NCLua | Ginga over MOT | `0x4749` | MOT entry document ending in `.ncl` |
| Ginga-HTML5 | Ginga over MOT | Same `0x4749` | MOT entry document ending in `.html` |
| DRTV video | DRTV | `0x5254` | Synchronous field format, H.265 or H.266 |

[ETSI TS 101 968 V1.4.1, clauses 4 and 5](https://www.etsi.org/deliver/etsi_ts/101900_101999/101968/01.04.01_60/ts_101968v010401p.pdf)
lists both preferences as reserved. The [DRTV request](https://github.com/rafael2k/DRTV/blob/main/docs/application-request.md)
covers the video component. The [Ginga request](https://github.com/rafael2k/DRTV/blob/main/docs/ginga-application-request.md)
covers both runtimes of the radio profile, including the presentation
formats in [ABNT NBR 25608:2025](https://forumsbtvd.org.br/normas-e-guias-operacionais-da-tv-3-0/).
Use `GI` and `RT` only for agreed tests pending assignment. Replay of
old NCL recordings (`0x0001`) and synchronous video recordings (`0xffff`)
remains supported. No standalone FAC value is requested for DRTV.

For comparison, the [Diveemo lab profile](https://github.com/rafael2k/DRTV/blob/main/docs/diveemo.md#wire-assumptions)
uses `0x5456` (ASCII `TV`) in SDC type 5 and FAC application value 27.
Its single synchronous data stream carries both sound and pictures.
Keep `TV` distinct from `RT` when selecting a decoder. The two registration
requests cover only `GI` and `RT`.

The [Ginga radio proposal, Tables 4 and 5](https://arxiv.org/abs/1811.04193)
already selects the runtime by the relative entry path in the MOT
DirectoryIndex parameter (`0x22`). Profile 1 means Ginga Full Receiver.
It does not identify a language. Require one unambiguous entry per
supported profile. Resolve any NCL port fragment separately from the
filename. A receiver must acquire the directory before choosing a runtime.
If receivers must filter by language during SDC acquisition, define a
versioned capability field before registration. Reserve separate IDs only
if the transports diverge. Neither a codec change nor overlay presentation
requires another DRM application ID.

## Multiplex example

Retain the broadcaster's 24-bit service ID and audio programme type in the
FAC. Use the same two-bit Short ID for all three SDC entities. For a
stand-alone Ginga data service use FAC application value 0 (SDC only).
FAC value 4 is assigned to SlideShow in TS 101 968 Table 1, superseding
the earlier paper's suggestion.

| Component | SDC entity | Short ID | Stream ID | Packet ID | Lab type 5 entity, version 0 |
|---|---|---|---|---|---|
| Audio | 9 | 0 | 0 | — | — |
| Video | 5 | 0 | 1 | — | `06 51 00 52 54` |
| Ginga MOT | 5 | 0 | 2 | 0 | `08 52 C0 79 47 49` |

These stream and packet numbers are local choices. Type 0 describes three
streams. Video occupies a dedicated synchronous stream. Ginga uses packet
mode with data units and a 121-byte data field (124 bytes including header
and CRC). Both applications have the enhancement flag cleared. MOT transport
IDs identify individual objects within the carousel.
See [ETSI ES 201 980 V4.3.1, clauses 6.4.3.6, 6.6 and Annex M](https://www.etsi.org/deliver/etsi_es/201900_201999/201980/04.03.01_60/es_201980v040301p.pdf).

## Presentation and timing

1. Offer **Open over video** when a supported, complete Ginga application
   and a DRTV component belong to the selected service. Require user
   activation. Default to the separate application view for legacy content.
   Never start scripts on tuning, directory replacement or reacquisition.
2. Initially support one video and one application. Define an optional
   versioned MOT presentation descriptor for overlay intent and target
   (stream ID, packet ID) before supporting multiple video components.
   A missing or ambiguous target leaves the separate view available.
3. Keep Dream in charge of audio, video and the presentation clock. Place
   a transparent graphics surface over the displayed picture rectangle
   after aspect correction. Map pointer coordinates to that rectangle.
   Give the application focus on request and retain an unconditional exit
   key. Stop the application on service change. Keep audio playing on
   application failure, unsupported runtime or video loss.
4. Prototype a local surface and event bridge with
   [GingaF's transparent overlay mode](https://github.com/ginga-org-br/gingaf/blob/83f6625/USAGE.md).
   Verify alpha, resize, remote keys and frame delivery before choosing
   a desktop embedding API. Dream launches a separate player for NCL and HTML5.
   HTML requires a compatible runtime with isolated storage, restricted
   file access and network access disabled by default.
5. Schedule cues on **audio playout**, including output latency. For timed
   content map a Ginga time-base sample `g0` to the corresponding DRTV
   presentation time `p0`. Use `p = p0 + unwrap33(g - g0) × S / 1000`,
   where `S` is one audio superframe in 90 kHz ticks. This gives 36 ticks
   per unit in modes A/B and 18 in E. The Ginga time-base message uses
   the completing packet and DRTV uses the first logical frame of the video interval.
   Derive the pair from those multiplex positions. Suspend cues on pause
   and reacquire a pair after a discontinuity. Untimed applications need
   no clock signalling. See [DRTV 001, Annex B](https://github.com/rafael2k/DRTV/blob/main/docs/report.tex)
   and Annex A of the Ginga proposal.

## Implementation and verification order

1. **Dream reception.** Replace the single data component in DRM30
   `CService::DataParam` and Mode E `Service::packet` with a collection
   indexed by service, stream and packet ID. Test reversed type 5 order,
   repeated SDC, removal at reconfiguration and independent packet loss.
2. **WSCS and libdrtv.** Build a combined MDI fixture. Reserve carousel
   capacity before video rate control. Each 124-byte MOT packet reserved
   per logical frame reduces the video field by 124 bytes. Check that the
   reduced capacity can still carry an independent picture.
3. **Application playback.** Validate NCL overlay first, then HTML.
   Check tune-in halfway through a carousel, late arrival of video,
   4:3 and 16:9 pictures, focus, application exit, clock wrap, loss and
   reacquisition. Measure cue timing against visible flashes and audio
   beeps. Target error within one displayed frame.
4. **Interoperability.** Publish MDI, packet and I/Q vectors for audio
   alone, audio with each data component and the combined programme.
   Confirm audio-only receivers remain usable. Add the combined programme
   to `dream -t` after the WSCS fixture passes in DRM30 and Mode E.
