# Third-Party Notices

This repository includes third-party code needed to build the TESID firmware.
Keep upstream copyright notices, license headers, and import records intact
when publishing source or firmware images.

## reSID

- Project: `reSID`, a MOS6581 SID emulator engine
- Author/copyright holder: Dag Lem and reSID contributors, as identified in
  the upstream source headers
- License: GNU General Public License, version 2 or later
- License text: `LICENSE` and `ThirdParty/reSID/COPYING`
- Active linked source: `ThirdParty/reSID/classic_0_16/`
- Active provenance: Debian `goattracker` source package `2.70-1`, subtree
  `src/resid/`
- Active source URL:
  `https://sources.debian.org/src/goattracker/2.70-1/src/resid/`
- Local import record and modification log:
  `ThirdParty/reSID/README.import`

The active TESID firmware image links the classic reSID 0.16-style source under
`ThirdParty/reSID/classic_0_16/`. Local changes are documented in
`ThirdParty/reSID/README.import`; update that file whenever the vendored reSID
source is changed.

## reSID Reference Snapshot

- Project: `reSID`
- Location: `ThirdParty/reSID/upstream/`
- Upstream URL: `https://github.com/daglem/resid.git`
- Imported commit: `ef7873fc8c8379dc14cef8d9ccf9b3d34d0cc439`
- License: GNU General Public License, version 2 or later

This snapshot is vendored for reference and comparison. It is excluded from the
current PlatformIO build and is not linked into the present firmware image.

