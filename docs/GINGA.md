# Ginga interactive radio

For service signalling and application transport, see
[A Ginga-enabled Digital Radio Mondiale Broadcasting chain](https://arxiv.org/abs/1811.04193)
by Rafael Diniz, Alan L. V. Guedes and Sergio Colcher (arXiv:1811.04193).
See the [Ginga and DRTV proposal](GINGA-VIDEO.md) for HTML support,
identifier requests and video overlays.

Dream receives the experimental Ginga-NCL service developed at PUC-Rio.
The Qt receiver assembles a complete application from a MOT directory.
An external Ginga player handles NCL presentation and NCLua scripts.
Dream does not need Ginga headers, a Lua runtime or an embedded browser to build.

## Receive

1. Install [GingaF](https://github.com/ginga-org-br/gingaf/releases) or
   TeleMidia Ginga with NCLua support. Dream looks for `gingaf` first on
   PATH, then `ginga`. Check the player with a trusted local application,
   for example `gingaf /absolute/path/to/main.ncl`.
2. Tune the service and select **Ginga (NCL)**. For a programme with an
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

Dream passes an absolute NCL filename as one argument, with the working
directory set to the document's parent. Relative paths in the application
must match the transmitted files. Dream stages at most 1,024 files and
32 MiB of payload per application, using a fresh temporary directory.
A missing object, duplicate name or invalid path prevents launch.

## Transmit from WSCS

Use the Ginga example in [WSCS](https://github.com/Drm-tools/wscs).
From its `examples` directory, point `mdigen.conf` at
`services-ginga.xml`. For a short test, set `max_frames` to 49 under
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

This preserves the radio prototype's transport convention. It makes no
claim of an assigned DRM application identifier or full H.761 conformance.

| Field | Value |
|---|---|
| SDC type 5 | Packet mode, data units, DRM domain 0 |
| Application data | Two bytes, `00 01` |
| MOT | Directory mode, DirectoryIndex parameter 34, profile 1 |
| Entry point | Relative path to an NCL document, usually `main.ncl` |

DAB domain 1 has a separate identifier space. WSCS can repeat the
directory every carousel with `repeat_directory` enabled, which helps
listeners who tune in late. Use fresh transport IDs for changed files.

The original Dream SVN work spans r997, r998, r999 (2015) and r1017
(2018). Current TeleMidia Ginga rejects old CSS-style alignment strings
in the NCL `fontStyle` property. Update old applications at the source.
Dream preserves received bytes.
