# Source Distribution Notes

TESID firmware currently links GPL-covered reSID code. When distributing a
TESID firmware binary, publish the corresponding source for that exact binary
at the same time or provide a valid GPL source offer.

For a GitHub release, the preferred practical approach is:

1. Build the firmware from a clean commit.
2. Tag that exact commit.
3. Attach the firmware binary to the release.
4. Make sure the release links back to the tagged source archive.

The corresponding source should include:

- project-local firmware source under `src/`, `App/`, `Config/`, and `Drivers/`
- board, linker, and PlatformIO build files
- build helper scripts under `extra_scripts/`
- the active reSID source under `ThirdParty/reSID/classic_0_16/`
- the reSID import/modification record at `ThirdParty/reSID/README.import`
- the GPL license text and third-party notices

Current production build command:

```sh
pio run -e genericSTM32H7B0RB
```

Current production upload command:

```sh
pio run -e genericSTM32H7B0RB -t upload
```

If a firmware binary is distributed without the full source tree beside it,
include a written source offer that remains valid for at least three years and
identifies how recipients can obtain the complete corresponding source.

