# openfugaku-mods

Fujimod's camera mods, the shared C libraries they are made of, and the
programs that build them into an SD card and test them in an emulator.

This tree builds releases for these cameras. The camera starts its own firmware
from the SD card with the mods added, and nothing in the camera changes. Read
[fujimod.com/safety](https://fujimod.com/safety) before you use a build.

| Camera | Firmware | ID | Mods | Emulator |
| --- | --- | --- | --- | --- |
| Fujifilm X70 | 1.10 | `x70-110` | Most | Walkthroughs |
| Fujifilm X-E2 | 4.11 | `xe2-411` | Most | Walkthroughs |
| Fujifilm X-E2S | 1.11 | `xe2s-111` | Most | Walkthroughs |
| Fujifilm X100T | 1.11 | `x100t-111` | Over half | Walkthroughs |
| Fujifilm X-T10 | 1.31 | `xt10-131` | Most | Starts |
| Fujifilm X30 | 1.03 | `x30-103` | Over half | Starts |
| Fujifilm X-T20 | 2.11 | `xt20-211` | Most | Starts |
| Fujifilm X-T3 | 5.11 | `xt3-511` | Most | Starts |
| Fujifilm X-T4 | 2.12 | `xt4-212` | Most | Starts |
| Fujifilm X-S10 | 3.11 | `xs10-311` | Most | Starts |
| Fujifilm X-E4 | 2.01 | `xe4-201` | Most | Starts |
| Fujifilm X-E5 | 1.12 | `xe5-112` | A few | Starts |
| Fujifilm X-M5 | 1.30 | `xm5-130` | A few | No |
| Fujifilm X20 | 1.03 | `x20-103` | A few | No |
| Fujifilm XQ1 | 1.21 | `xq1-121` | A few | No |
| Fujifilm XQ2 | 1.01 | `xq2-101` | A few | No |
| Fujifilm X-T1 | 5.52 | `xt1-552` | A few | No |
| Fujifilm X100S | 1.21 | `x100s-121` | A few | No |
| Fujifilm X-M1 | 1.50 | `xm1-150` | A few | No |
| Fujifilm X-A1 | 1.50 | `xa1-150` | A few | No |
| Fujifilm X-A2 | 1.30 | `xa2-130` | A few | No |

**Mods** is how many of the mods for that camera's processor the build
includes. A build leaves out a mod that needs something not yet found in that
camera's firmware; the release's own `README.md` lists each one with the
reason. **Emulator** says how far this tree can test a build: *Walkthroughs*
drive its mods, *Starts* only reaches the shooting screen, and *No* means the
emulator cannot start that camera yet.

Fujifilm's firmware is not here, so a build starts from the update files that
Fujifilm publishes.

**Sharing what you build.** On the X70, X-E2, X-E2S, X100T, X-T10, X30, X20, X-T20,
X-T3, X-T4, X-E4 and X-E5, the files in a release's `sd-card/` hold none of
Fujifilm's code: only ours, and a patch for the firmware already in the camera. If
you share a build, share one of these. Two small things in them do come from the
camera: a few menu icons built from its own, and `ffsys.bin`, a 1 or 2 KB table of
memory settings that it needs to start. On every other camera the files hold the
camera's whole firmware, which is Fujifilm's: use them yourself and do not share
them. The release's own `README.md` says which kind it
is. Never share the update files, a boot ROM or the rest of `out/`.

## Build

You need Linux, Git, Git LFS, [mise](https://mise.jdx.dev) and
[Nix](https://nixos.org/download), which builds the cameras' compilers. We build and
test this tree on ARM64 Linux.

```sh
mise trust
mise run setup
```

Then build your camera's release by its ID:

```sh
mise run build xe2-411
```

The build downloads the updates it reads from Fujifilm: your camera's, the
X70's, which the shared code was first written against and is checked with, the
X100VI's, which supplies the numbers behind the newer film simulations, and for
some cameras a sibling's. It checks their SHA-256 and refuses any other version.
The release is written to `out/firmware/xe2-411/release`.

## Run the tests

```sh
mise run test
```

This runs the C checks and the Python tests of the mods and their libraries. It
needs no camera and no boot ROM: a test that needs a boot ROM you do not have is
skipped. The first run downloads the updates that the tests read, about 1 GB. Tests in `tools/ci/slow_tests.txt` are left out; run one by
its path:

```sh
.venv/bin/python -m pytest decomp/mods/date-stamp
```

Tests that build whole mods are skipped unless you set `X70_TEST_BUILDS=on`.

## Test in the emulator

The emulator starts a build with the camera's own boot ROM, which only your
camera can give you; the X-T3 and X-T4 start without one. The X-E5 starts with an
X100VI's, because nobody has read an X-E5's yet. Put it at
`.tools/boot-roms/SHA-256/bootrom.bin`, where `SHA-256` is the hash of the file:

| Cameras | Size | SHA-256 |
| --- | --- | --- |
| X70, X-E2, X-E2S, X100T, X-T10, X30 | 16 KiB | `4ecedfbfc1910bde488d36abe4380621f8845e6afcfc6cf54a49a33ec0abf9be` |
| X-T20 | 64 KiB | `781bd91b2fd60f659016f9070bc03dec5e0325064d649d00f8016f38ead9c1e6` |
| X-E5 (from an X100VI) | 64 KiB | `41d68e8cf37b5fb6ba14238fe678eb106cf7c471075ec8e71e8d838afab859eb` |
| X-S10, X-E4 | 32 KiB | `2a8b69986dd3fad0b73808c44e0834fa95c7b4e4f84e6c8664d4b0a82f7b24a4` |

Start a build and wait for its shooting screen:

```sh
mise run boot x30-103
```

Add `--picture screen.png` to save what the camera's screen shows.

A walkthrough drives a mod with the camera's own buttons and checks what the
screen shows and what the camera saves. Run them all:

```sh
mise run walkthroughs xe2-411
```

## Make a mod

[Make your first mod](FIRST-MOD.md) takes you from an example to your own picture
on the camera's screen.

## Where things are

| Directory | Contents |
| --- | --- |
| `decomp/mods/` | One directory per mod: C sources, settings, artwork, text and walkthroughs |
| `decomp/mods/lib/` | Shared libraries, including the Focal UI toolkit in `lib/focal/` |
| `decomp/tools/` | The mod builder |
| `catalog/stock-facts/` | Names, addresses, structure layouts and function signatures of the stock firmware that mods use |
| `emulator/`, `tools/walkthroughs/` | Emulator host code and the walkthrough runner |
| `examples/` | The mod that the first-mod guide starts from |
| `firmware/` | Names, versions and hashes of Fujifilm's updates, and the SD card bootloader sources |
| `fujimod/` | [openfugaku-tools](https://github.com/openfugaku/openfugaku-tools): the emulator core, camera catalog and USB tools |

A name in `catalog/stock-facts/` is our own reading of the firmware. Each has a
grade that says how sure we are of it.

## Licenses

Our code is under the GNU General Public License, version 2 or any later
version ([LICENSE](LICENSE), `GPL-2.0-or-later`). Code from other projects keeps its own license, which is
in its directory or at the top of its files. The film border lettering is drawn
from DejaVu Sans Bold, under [its own license](decomp/mods/lib/film-border/LICENSE-DejaVu.txt).
