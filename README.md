# HYPERSPACE AFTERDARK

A six-track groovebox for the **M-VAVE FM-1**. Sequence drums and bass, play chords with one key, and turn a live set into a 240 × 240 light show.

**[Read the illustrated screen guide (PDF)](docs/AFTERDARK-Screen-Guide.pdf)** · 16 pages with 56 simulator captures, a clickable index and all 17 SHOW scenes.

[Watch the 45-second performance](https://github.com/jphrased/hyperspace-afterdark/releases/download/v0.1.0/AFTERDARK.mp4) · [Get the experimental firmware](https://github.com/jphrased/hyperspace-afterdark/releases/tag/v0.1.0) · [Controls](docs/controls.md) · [128 presets](docs/presets.txt)

| Event Horizon | Asteroid Belt | Neon Circuit |
|:---:|:---:|:---:|
| ![An illuminated accretion disk](docs/scene0.png) | ![Faceted asteroids](docs/scene1.png) | ![Neon perspective grid](docs/scene3.png) |

These images come from the FM-1 simulator. The video is a desktop performance with the C engine. Neither demonstrates physical hardware operation.

## Play a set

1. Press **PLAY**. A fresh session starts with HYPERSPACE at 136 BPM.
2. Turn **SELECT** to move between drums, sub, bass, chords, lead and cosmos. Turn **PRESET** on a melodic track to audition sounds from 22 synth engines.
3. Press **FX** and hold a white key. Release it to drop the effect. Press **FX** again for the second bank, including Shimmer, Doppler and NOVA.
4. Press **HOME** twice for the show. Step through 17 scenes with HOME. Stop playing and leave the instrument idle for 30 seconds to enter Cosmic Drift.

The sequencer has eight 16-step patterns, eight drum lanes and 12 synth voices. Sounds are synthesized in code. The app includes seven demo arrangements and eight save slots.

## Before installing

**Experimental v0.1.0.** On one physical FM-1, jphrased tested AFTERDARK, switched to another firmware and successfully reinstalled AFTERDARK. The simulator passed the control and scene checks. The exact firmware versions used for switching, USB identity and interrupted-update recovery remain unconfirmed.

Make a whole-flash backup and keep it somewhere safe. Switching firmware may overwrite previous settings, songs or presets. AFTERDARK uses its own storage layout and autosaves. Compatibility with other firmware saves is unverified.

The [release](https://github.com/jphrased/hyperspace-afterdark/releases/tag/v0.1.0) contains one FM-1 firmware package and checksums. Check the model and review the proposed changes in [M-Flasher](https://github.com/jvitkauskas/m-flasher/blob/main/docs/usage.md) before any write. The package identity is **FM-1_93700**. No bootloader change is requested. Leave the device connected through verification. Start with low output volume.

## Build and test

See [the Linux build instructions](docs/build.md). The firmware source is in [app](app). The [catalog metadata](firmware.json) and [Hub card](fmhub.json) describe the FM-1 edition.

## Credits and licensing

AFTERDARK by **jphrased** builds on VOLTGRID and HYPERSPACE X. The application follows the [MIT license](LICENSE). Mutable Instruments Plaits by Émilie Gillet inspired the swarm, particle and phase distortion engines.

The platform uses [fm1-base](https://github.com/charlesvestal/fm1-base/tree/a40f9e8d9f907b8fb741e09f60bc1379c7a21ae1) by Charles Vestal and [felucca-bsp](https://github.com/hugelton/felucca-bsp/tree/5e54988edf17cb2c189de1c1abbfcbbc92541824) by Leo Kuroshita / Hügelton Instruments. Those links provide the corresponding platform sources. See [platform licensing](https://github.com/charlesvestal/fm1-base/blob/a40f9e8d9f907b8fb741e09f60bc1379c7a21ae1/LICENSING.md) and [notices and license texts](LICENSES) for MPL-2.0, Apache-2.0 and the Orbitron, Oxanium and Barlow font licenses.
