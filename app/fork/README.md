# Tangelo: this fork's identity

This fork of [iDroid](https://github.com/tiann/iDroid) is another app: it has its own package
name, name, icon and boot picture, as [TRADEMARKS.md](../../TRADEMARKS.md) asks of a changed
version, and it installs beside iDroid without touching its data.

| File | What it is |
| --- | --- |
| `fork.json` | the package name, the app's name, the repository its update check asks, its version, the number of the beta before it, the iDroid release a build counts from before the first one of its own, the icon's background, the app's colours (dark in `values`, light in `values-notnight`) |
| `res/` | put over `app/res`: the launcher icon, the logs shortcut's |
| `release-notes.md` | what the release of that version says |
| `beta-notes.md` | what is new in a published beta, by its version |
| `src/` | put over `app/src`: the boot animation, `heat.log`, how warm the phone is while iOS is on the screen, and the automatic test (Help, Automatic test), which uses iOS the same way every time to hold two builds against each other: `auto-test.log`; and the updater, which gets a release and hands it to Android's installer in the app itself |

`scripts/stage-fork.py` makes the sources that `scripts/build-apk.sh` builds, in
`build/apk/app`, from `app/` and these files. `app/` itself stays as it is upstream, the Java
package `dev.idroid.panel` too, so that upstream's changes merge without conflicts.

On a computer, `run-as` and `am` take the package name `app.tangelo.panel` and the class names
as they are: `adb shell am start -n app.tangelo.panel/dev.idroid.panel.MainActivity`.
The helper app inside iOS has its name and icon in `guest/share/` itself (`icon/`), which a Mac builds.
The scripts under `scripts/` and `gpu/perf/` still name `dev.idroid.panel`.

To release, raise `version` in `fork.json`, write `release-notes.md` for it and push to `main`:
the build is released under that number (its tag has no `v`: `v*` is iDroid's), and the app
offers it. Other pushes to `main` are built and not released. A run of the APK workflow on `main`
by hand, once the version is out, goes on the pre-release `tangelo-beta`, which the app's settings
offer where beta builds are turned on. One of another branch, by hand (Actions, APK, Run workflow), is
a test: its APK is with the run and nothing is released, unless `publish_beta` is ticked, which puts
it on `tangelo-beta` too, with `beta-notes.md` above its notes where that names its version.

Until `version` is out, such a build is a beta of it, "2.0.0-beta.9": raise `beta` for each one that
is handed out, and set it to 1 with a new `version`.

## Before each version

Look for new commits in iDroid (`git fetch https://github.com/tiann/iDroid.git main`), read them, and
merge them before a beta or a release is built, without those that are only for other phones.
