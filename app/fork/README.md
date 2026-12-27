# Tangelo: this fork's identity

This fork of [iDroid](https://github.com/tiann/iDroid) is another app: it has its own package
name, name, icon and boot picture, as [TRADEMARKS.md](../../TRADEMARKS.md) asks of a changed
version, and it installs beside iDroid without touching its data.

| File | What it is |
| --- | --- |
| `fork.json` | the package name, the app's name, the repository its update check asks, the website its About page links to, the iDroid release the version counts from (raise it when a newer one is merged), the icon's background, the app's colours (dark in `values`, light in `values-notnight`) |
| `res/` | put over `app/res`: the launcher icon, the logs shortcut's |
| `src/` | put over `app/src`: the boot animation |

`scripts/stage-fork.py` makes the sources that `scripts/build-apk.sh` builds, in
`build/apk/app`, from `app/` and these files. `app/` itself stays as it is upstream, the Java
package `dev.idroid.panel` too, so that upstream's changes merge without conflicts.

On a computer, `run-as` and `am` take the package name `app.tangelo.panel` and the class names
as they are: `adb shell am start -n app.tangelo.panel/dev.idroid.panel.MainActivity`.
The helper app inside iOS has its name and icon in `guest/share/` itself (`icon/`), which a Mac builds.
The scripts under `scripts/` and `gpu/perf/` still name `dev.idroid.panel`.

A build of `main` puts the APK on the pre-release `tangelo-beta`, which the app's settings offer
where beta builds are turned on. One of another branch, by hand (Actions, APK, Run workflow), is
a test: its APK is with the run and nothing is released.
