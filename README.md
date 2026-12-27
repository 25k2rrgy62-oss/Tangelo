<p align="center">
  <img src="assets/tangelo-logo.svg" alt="Tangelo" width="96" height="96">
</p>

<h1 align="center">Tangelo</h1>

<p align="center">
  Run unmodified iOS natively on the Poco X6 Pro, inside an ordinary app.<br>
  An unofficial fork of <a href="https://github.com/tiann/iDroid">iDroid</a>, tuned for the phone's Mali GPU.<br>
  No flashing. No root. No CPU emulation.
</p>

<p align="center">
  <a href="https://github.com/25k2rrgy62-oss/Tangelo/releases/latest">Download APK</a> ·
  <a href="#what-is-different-from-idroid">What Is Different</a> ·
  <a href="KNOWN-ISSUES.md">Known Issues</a> ·
  <a href="https://github.com/tiann/iDroid">iDroid</a>
</p>

---

Tangelo runs an unmodified iOS system on an Android phone, up to the Home Screen and apps,
natively on its arm64 CPU. A small program, `ikernel`, stands in for Apple's XNU kernel, and iOS's
Metal graphics are drawn by the phone's GPU through Vulkan.

Nearly all of this code is the work of iDroid's authors. Tangelo is a separate project: they do not
make, test or support it, so please do not report its problems to them.

> **Work in progress.** Tangelo is tested on one Poco X6 Pro. Scrolling is smoother than it was,
> but not yet smooth everywhere: opening apps can still stutter. It contains no Apple software: the app downloads the firmware directly from
> Apple's servers onto your phone.

## What is different from iDroid

| Change | Why | Measured on a Poco X6 Pro |
| --- | --- | --- |
| A compute shader that the GPU driver refuses is remembered | The Mali driver can crash while it compiles one. iDroid asks it again at each use, and each time it crashes again. | Not yet |
| Shader compiling gives way to drawing | Both want the phone's few fast cores when an app opens. The idea is from iDroid pull request 1676. | Not yet |
| A picture that iOS lets go of is kept for a while, not copied back at once | While scrolling and switching apps, iOS lets go of full-screen pictures all the time, and each was copied back to memory nobody read. | In the busiest minute of two test sessions, 491 copies (5.8 GB) before and 83 (0.3 GB) after. The sessions were not identical. |
| An app of its own: name, icon, boot picture and package name (`app.tangelo.panel`) | It installs beside iDroid and does not touch its data. | |

Rendering stays at 3x and up to 120 Hz: nothing is turned down or left out to gain speed.

## The phone

| | |
| --- | --- |
| **Phone** | Poco X6 Pro |
| **Chip** | MediaTek Dimensity 8300 Ultra (MT6897) |
| **GPU** | Mali-G615 MC6, with the phone's own driver |

Tangelo is not locked to it. Other phones that iDroid supports should run it as well, but
iDroid is the better choice there.

## Requirements

The setup guide in the app checks your phone.

| Requirement | Details |
| --- | --- |
| **Free storage** | About 50 GB, even if iDroid is installed: Tangelo has an iOS of its own |
| **Memory** | 8 GB recommended |
| **Firmware** | iOS 27.2.1 for iPhone 14, about 11 GB, downloaded from Apple's servers during setup (Apple's software, under Apple's license; complying with that license is up to you) |

## Getting started

1. Download the APK from the
   [latest release](https://github.com/25k2rrgy62-oss/Tangelo/releases/latest) and install it.
2. If iDroid is running, shut it down first.
3. Open Tangelo and follow the setup guide: it checks the phone, lifts Android's limit on child
   processes, downloads the firmware and prepares it.
4. Boot. The first boot of iOS takes a few minutes, later ones under a minute.

Long-press Tangelo's icon for its settings. What the app can do, its other systems, keyboards, mice
and controllers are as in iDroid: see [its README](https://github.com/tiann/iDroid#readme).

## If something goes wrong

Right after the problem, before you open the app again, long-press Tangelo's icon →
**Share logs**, and press **Share logs** on the page that opens. The ZIP can contain personal
information, so look through it before you share it.

## Building

A new version number in `app/fork/fork.json` on `main` is built and released
([app/fork/README.md](app/fork/README.md)). For a test build of a branch, which is not released, use
**Actions → APK → Run workflow**. To build on a computer, see [docs/building.md](docs/building.md).

| Document | Contents |
| --- | --- |
| [app/fork/README.md](app/fork/README.md) | How the fork's name, icon and package name are put in |
| [docs/architecture.md](docs/architecture.md) | How it works inside |
| [gpu/README.md](gpu/README.md) | Hardware rendering, its patches and its tests |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Licensing rules and sign-off |

The documents under `docs/` and `gpu/` are iDroid's and use its name.

## Legal

Tangelo is an independent project, not affiliated with or endorsed by iDroid, Xiaomi, MediaTek,
Arm, Apple or Google. iOS and iPhone are trademarks of Apple Inc.; Android is a trademark of
Google LLC. This repository contains no firmware and no code of Apple's.

The name iDroid and its picture are the iDroid project's ([TRADEMARKS.md](TRADEMARKS.md)). The
picture is still in this repository. Its Android robot is
reproduced or modified from work created and shared by Google and used according to terms
described in the [Creative Commons 3.0 Attribution License](https://creativecommons.org/licenses/by/3.0/).

## License

Copyright (C) 2026 the iDroid authors and Tangelo's (each commit's author, in the git history).

Tangelo is free software, as iDroid is: you can redistribute it and/or modify it under the terms of
the GNU General Public License as published by the Free Software Foundation, either version 3 of
the License, or (at your option) any later version ([LICENSE](LICENSE)). It is distributed in the
hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. Each source file names its license on its
first line (`SPDX-License-Identifier`).

Other people's work in the repository and in the app stays under its own license:

- `gpu/patches/` holds changes to `reims-vgpu` and `metal2vulkan`, which are their authors'
  under the GNU GPL (version 2 or later) or LGPL (version 3 or later); the patches, and
  `gpu/bundle/compat/` that the bundle's build uses, carry those licenses
  (`GPL-2.0-or-later OR LGPL-3.0-or-later`). The app carries the two built from their
  sources at the commits `gpu/sources.lock` pins, with these patches.
- `tools/fwprep/aea/` is blacktop's, under the MIT license
  ([its LICENSE](tools/fwprep/aea/LICENSE)).

Contributions are under the license of the files they change, signed off under the
Developer Certificate of Origin: [CONTRIBUTING.md](CONTRIBUTING.md).
