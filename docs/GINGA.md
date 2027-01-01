# Ginga interactive radio

For service signalling and application transport, see
[A Ginga-enabled Digital Radio Mondiale Broadcasting chain](https://arxiv.org/abs/1811.04193)
by Rafael Diniz, Alan L. V. Guedes and Sergio Colcher (arXiv:1811.04193).
See [Ginga and DRTV](GINGA-VIDEO.md) for signalling and the proposed overlay.

Dream receives self-contained NCL and HTML5 applications over a DRM
packet stream. It collects the MOT directory and files, then hands the
entry document to a separate player on request.

## Brazilian TV 3.0 application formats

[ABNT NBR 25608:2025](https://forumsbtvd.org.br/normas-e-guias-operacionais-da-tv-3-0/)
and the [SBTVD application coding guidelines, annexes A and B](https://forumsbtvd.org.br/wp-content/uploads/2026/10/SBTVD-TV3.0-OG-08-Application-Coding.pdf)
describe Ginga-NCL with NCL 4.0 and Ginga-HTML5. The DRM profile reuses
these presentation formats. Its MOT signalling is a radio proposal.
Dream provides neither the TV 3.0 application lifecycle nor TV WebServices.
The selected player determines which language features are available.
Audio reception continues independently.

Use one profile 1 entry in the MOT DirectoryIndex. The filename selects
the runtime. A `.ncl` entry can use NCL 4.0, earlier NCL or NCLua resources.
A `.html` entry designates Ginga-HTML5. Include every resource in the
carousel. The player receives the document without conversion.

## Receive

1. Install [GingaF](https://github.com/ginga-org-br/gingaf/releases).
   Dream looks for `gingaf` on PATH for both formats. Only NCL falls
   back to `ginga`. Check playback with a trusted local document, for
   example `gingaf /absolute/path/to/index.html`.
2. Tune the service and select **Ginga**. For a programme with an
   associated data component, use the multimedia button.
3. Wait for the entry document and all the files in the current directory.
   Use **Choose player…** to override the detected player or select one
   outside PATH. On Windows, extract the complete GingaF archive and
   select `gingaf.exe` in the extracted folder.
4. Select **Open in GingaF** or **Open in Ginga** only if you trust the
   broadcaster. A broadcast can contain executable scripts and external
   references. The player runs with your permissions. A separate process
   and temporary files do not provide a sandbox.
5. **Stop** or close the viewer to end playback. A new carousel never starts
   a player automatically. Reopen the application to use updated files.

Dream passes an absolute entry filename as one argument, with the working
directory set to the document's parent. Player selection is separate for each format. Relative paths in the application
must match the transmitted files. Dream stages at most 1,024 files and
32 MiB of payload per application, using a fresh temporary directory.
A missing object, duplicate name or invalid path prevents launch.

## Transmit from WSCS

Use the [WSCS Ginga examples](https://github.com/Drm-tools/wscs/tree/ginga-mot/examples).
Try `services-ginga-notice.xml` for NCL 4.0 or `services-ginga-html.xml`
for HTML5. Both use a local 48 kHz mono `audio.wav` alongside the application.
For a data-only NCLua example, point `mdigen.conf` at
`services-ginga.xml` from the `examples` directory. For a short test, set `max_frames` to 49 under
`drm`. Run `../mdigen/mdigen mdigen.conf` and open `dump.mdi` as
the MDI input in Dream's transmitter. For live input, select a UDP
destination in WSCS, remove the frame limit and use the matching port
in Dream. The content server builds the carousel, SDC and MSC. Dream
modulates that multiplex. No Ginga installation is needed for transmission.

The data-only example uses Mode B at 10 kHz, protection 1/1, 1,048 bytes
per frame and a packet payload of 128 bytes. On builds supporting Mode E
MDI at both ends, set robustness mode 4, spectrum occupancy 0, MSC mode 3,
SDC mode 1, 621 bytes per frame and packet payload 204. To make and play
a local DRM+ recording, use the following commands.

```sh
dream -n -t --mode-e --mdiin dump.mdi --iq-out ginga.iq192
dream --mode-e -f ginga.iq192
```

## Compatibility

The proposed identifier `0x4749` (ASCII `GI`) is tentative and for
agreed tests pending assignment. The PUC-Rio identifier `0x0001`
remains supported for NCL recordings only.

| Field | Value |
|---|---|
| SDC type 5 | Packet mode, data units, DRM domain 0 |
| Application data | Two bytes, `47 49` |
| MOT | Directory mode, DirectoryIndex parameter 34, profile 1 |
| Entry point | Relative path such as `main.ncl` or `index.html` |

DAB domain 1 has a separate identifier space. WSCS can repeat the
directory every carousel with `repeat_directory` enabled, which helps
listeners who tune in late. Use fresh transport IDs for changed files.

The original Dream SVN work spans r997, r998, r999 (2015) and r1017
(2018). Current TeleMidia Ginga rejects old CSS-style alignment strings
in the NCL `fontStyle` property. Update old applications at the source.
Dream preserves received bytes.
