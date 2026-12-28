#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes this fork's app sources from app/ and app/fork/ (app/fork/README.md).

  scripts/stage-fork.py OUT    writes OUT/AndroidManifest.xml, OUT/res and OUT/src
  scripts/stage-fork.py --id   prints the package name

app/ stays as it is upstream. Each change below says how often it applies: a different count
means that upstream changed the place, and the build stops rather than make an app that is
half iDroid, or that asks for a provider's name iDroid already has.
"""
import json
import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
APP, FORK = ROOT / "app", ROOT / "app/fork"
UPSTREAM_ID, UPSTREAM_REPO = "dev.idroid.panel", "tiann/iDroid"
JAVA = "src/dev/idroid/panel/"

# The string that goes on saying iDroid: whose the name is.
KEEP = {"about_trademark"}


def change(path, count, pattern, new):
    text, n = re.subn(pattern, lambda _: new, path.read_text(encoding="utf-8"))
    if n != count:
        sys.exit(f"stage-fork.py: {path}: {pattern!r} is there {n} times, not {count}: "
                 "upstream changed it, see to the fork's change (scripts/stage-fork.py)")
    path.write_text(text, encoding="utf-8")


def strings(res, name):
    """The app's name in its texts, in every language."""
    entry = re.compile(r'(<(string|plurals|string-array)\s[^>]*?name="([^"]+)"[^>]*>)(.*?)(</\2>)', re.S)
    files = [f for f in sorted(res.glob("values*/*.xml")) if "iDroid" in f.read_text(encoding="utf-8")]
    for f in files:
        f.write_text(entry.sub(lambda m: m[0] if m[3] in KEEP else m[1] + m[4].replace("iDroid", name) + m[5],
                               f.read_text(encoding="utf-8")), encoding="utf-8")


def main():
    fork = json.loads((FORK / "fork.json").read_text(encoding="utf-8"))
    app_id, name = fork["id"], fork["name"]
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    if sys.argv[1] == "--id":
        print(app_id)
        return
    out = Path(sys.argv[1])
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    shutil.copy(APP / "AndroidManifest.xml", out)
    for part in ("res", "src"):
        shutil.copytree(APP / part, out / part)

    # The manifest's own package stays upstream's, which is what ".MainActivity" and R go by;
    # aapt2 writes the fork's over it (build-apk.sh). Full names are changed here.
    ours = re.escape(UPSTREAM_ID)
    manifest = out / "AndroidManifest.xml"
    change(manifest, 6, rf'(?<=android:authorities="){ours}(?=\.)', app_id)
    change(manifest, 2, rf'(?<=android:taskAffinity="){ours}(?=\.)', app_id)
    change(manifest, 1, r'(?<=android:label=")iDroid(?=")', name)
    change(out / "res/xml/shortcuts.xml", 1, rf'(?<=android:targetPackage="){ours}(?=")', app_id)
    change(out / "res/values/colors.xml", 1, r'(?<=name="ic_launcher_background">)#\w+', fork["icon_background"])
    # The app's own colour in place of iDroid's green, the ticks and the choice that is picked too.
    for folder, colors in fork["colors"].items():
        for color, value in colors.items():
            change(out / f"res/{folder}/colors.xml", 1, rf'(?<=<color name="{color}">)#\w+', value)
    accent = fork["colors"]["values"]["accent"]
    shortcut = out / "res/drawable/ic_shortcut_settings.xml"
    change(shortcut, 1, "#FF3DDC84", accent)
    change(shortcut, 1, "#FF000000", fork["icon_background"])
    change(out / f"{JAVA}MacControls.java", 2, "0xFF3DDC84", "0x" + accent[1:])
    strings(out / "res", name)

    for java, last in (("AirDropProvider", "airdrop"), ("IosFiles", "files"),
                       ("PrivilegeBinderProvider", "privilege"), ("LogProvider", "logs")):
        change(out / f"{JAVA}{java}.java", 1, rf'(?<=AUTHORITY = "){ours}(?=\.{last}")', app_id)
    change(out / f"{JAVA}MacDesktop.java", 1, rf'(?<=PACKAGE_ID = "){ours}(?=")', app_id)
    # Updates, the source and the reports of bugs are the fork's own: an iDroid release is
    # another app, and its bugs are not this one's.
    change(out / f"{JAVA}UpdateSite.java", 1, rf'(?<=REPO = "){re.escape(UPSTREAM_REPO)}(?=")', fork["repo"])
    # The names the workflow gives them (.github/workflows/apk.yml, "tangelo").
    site = out / f"{JAVA}UpdateSite.java"
    slug = name.lower()
    change(site, 1, r'(?<=BETA_TAG = ")beta(?=")', f"{slug}-beta")
    change(site, 1, r'"/iDroid-" \+ tag\.replace\(\'/\', \'-\'\)',
           f'"/{name}-" + (tag.equals(BETA_TAG) ? "beta" : tag.replace(\'/\', \'-\'))')
    # GitHub answers 404 where there are beta builds and no release yet: nothing is newer, no error.
    change(out / f"{JAVA}UpdateCheck.java", 1,
           r'Release latest = fetch\("latest", false, current, chinese\);',
           'Release latest;\n'
           '            try {\n'
           '                latest = fetch("latest", false, current, chinese);\n'
           '            } catch (IOException e) {\n'
           '                if ("HTTP 404".equals(e.getMessage())) return null;\n'
           '                throw e;\n'
           '            }')
    # "Update" gets the release and installs it, with no browser (app/fork/src, SelfUpdate).
    change(out / f"{JAVA}UpdateCheck.java", 2, r"(?<!static void )open\(a, r\.download\)", "SelfUpdate.start(a, r)")
    change(out / f"{JAVA}UpdateCheck.java", 2, r"R\.string\.update_download", '"Update"')
    change(manifest, 1, r"(?=    <uses-permission android:name=\"android\.permission\.INTERNET\" />\n)",
           '    <uses-permission android:name="android.permission.REQUEST_INSTALL_PACKAGES" />\n')
    change(manifest, 1, r"(?=    </application>)", f'''        <!-- The update that was got, to Android's installer (SelfUpdate). -->
        <provider
            android:name=".UpdateProvider"
            android:authorities="{app_id}.update"
            android:exported="false"
            android:grantUriPermissions="true" />
''')
    settings = out / f"{JAVA}SettingsActivity.java"
    change(settings, 1, r'(?<=label\(head, ")iDroid(?=")', name)
    # No website of its own: the source is its page. The row goes, and what the search has of it.
    change(settings, 1, r' *static final String SITE = "https://idroid\.run";\n', "")
    change(settings, 1, r' *row\(g, getString\(R\.string\.about_site\), .*\n', "")
    change(settings, 1, r' *indexSetting\(R\.string\.about_site,\n(?:.*\n){2}', "")
    components = 'g = group(getString(R.string.licenses_components));\n'
    change(settings, 1, re.escape(components), components
           + '        row(g, "iDroid", "GPL-3.0-or-later",\n'
           + f'                v -> UpdateCheck.open(this, "https://github.com/{UPSTREAM_REPO}"));\n')

    for part in ("res", "src"):
        shutil.copytree(FORK / part, out / part, dirs_exist_ok=True)

    # What the app calls itself to GitHub, and in the logs.
    change(out / f"{JAVA}UpdateCheck.java", 2, '(?<="User-Agent", ")iDroid(?=/")', name)
    change(settings, 1, r'(?<=s\.append\("- )iDroid(?=: "\))', name)
    change(out / f"{JAVA}UpdateCheck.java", 1, r'(?<=new Release\(version, ")iDroid(?= ")', name)
    change(out / f"{JAVA}ExitReport.java", 1, r'(?<=return ")iDroid(?= ")', name)
    change(out / f"{JAVA}FirmwareDownload.java", 1, "(?<=lacks members )iDroid(?= needs)", name)
    # A long press on the app's icon has a way to the logs too: it opens the page that has them
    # (upstream's), whose own row collects and shares them.
    shortcuts = out / "res/xml/shortcuts.xml"
    change(shortcuts, 1, "</shortcuts>", f'''    <shortcut
        android:shortcutId="logs"
        android:enabled="true"
        android:icon="@drawable/ic_shortcut_logs"
        android:shortcutShortLabel="@string/settings_logs"
        android:shortcutLongLabel="@string/settings_logs">
        <intent
            android:action="android.intent.action.VIEW"
            android:targetPackage="{app_id}"
            android:targetClass="{UPSTREAM_ID}.SettingsActivity">
            <extra android:name="page" android:value="SUPPORT" />
        </intent>
    </shortcut>
</shortcuts>''')
    change(out / f"{JAVA}LogShare.java", 2, "idroid-logs-", f"{slug}-logs-")

    # "2.0.0-beta.9" comes before 2.0.0, which its phone is offered: upstream reads no more than
    # the numbers before the dash, as it names no build ahead of its release.
    change(out / f"{JAVA}UpdateVersion.java", 1,
           r"        return 0;\n    \}\n\n    private static String release\(String version\) \{\n",
           """        return Long.compare(beta(a), beta(b));
    }

    /** The N of "2.0.0-beta.N", and past them all for no beta. */
    private static long beta(String version) {
        String mark = "-beta.";
        int at = version == null ? -1 : version.indexOf(mark);
        String n = at < 0 ? "" : version.substring(at + mark.length());
        return n.matches("[0-9]{1,18}") ? Long.parseLong(n) : Long.MAX_VALUE;
    }

    private static String release(String version) {
""")
    change(settings, 1, r"(?<=return UpdateCheck\.currentVersion\(this\));", '.replace("-beta.", " beta ");')

    # The heat log (app/fork/src), for as long as the panel is on the screen.
    main = out / f"{JAVA}MainActivity.java"
    change(main, 1, r"(?<=        if \(Build\.VERSION\.SDK_INT >= 29\) registerThermalListener\(\);\n)", "        HeatLog.start(this);\n")
    change(main, 1, r"(?<=        if \(Build\.VERSION\.SDK_INT >= 29\) unregisterThermalListener\(\);\n)", "        HeatLog.stop();\n")
    change(out / f"{JAVA}LogShare.java", 1, r'(?<=LOGS = \{"ikernel\.log", "gpu-host\.log", )', "HeatLog.NAME, ")

    # The automatic test (app/fork/src): its row under Help, its start, the touch that stops it and
    # its log.
    change(settings, 1, r"(?<=getString\(R\.string\.logs_text_detail\), v -> previewLogs\(\)\);\n)",
           """        if (current == Device.PHONE)
            row(g, "Automatic test", "Opens apps and scrolls by itself, and measures it", v ->
                    startActivity(new android.content.Intent(this, MainActivity.class).setAction(AutoTest.ACTION)
                            .addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK
                                    | android.content.Intent.FLAG_ACTIVITY_CLEAR_TOP
                                    | android.content.Intent.FLAG_ACTIVITY_SINGLE_TOP)));
""")
    change(main, 1, r"(?<=    private void handleQuickActions\(android\.content\.Intent intent\) \{\n)",
           "        if (AutoTest.ACTION.equals(intent.getAction())) AutoTest.offer(this, panel);\n")
    change(main, 1, r"(?<=    public boolean dispatchTouchEvent\(android\.view\.MotionEvent e\) \{\n)",
           "        if (AutoTest.touched(e)) return true;\n")
    change(out / f"{JAVA}PanelView.java", 1, r"(?=    /\*\* iOS is on the panel, to take a back gesture\. \*/\n)",
           """    /** Where iOS's screen is in this view. */
    RectF iosScreen() {
        synchronized (lock) {
            return new RectF(screen);
        }
    }

""")
    change(main, 1, r"(?<=        HeatLog\.stop\(\);\n)", "        AutoTest.left();\n")
    change(out / f"{JAVA}LogShare.java", 1, r"(?<=HeatLog\.NAME, )", "AutoTest.NAME, ")

    # The graphics log of the start before stays, as ikernel.log's end does: what froze is in the
    # log that a relaunch would clear.
    change(out / f"{JAVA}Gpu.java", 1, r"            log\.delete\(\);\n",
           '            if (!log.renameTo(new File(home, "gpu-host.previous.log"))) log.delete();\n')
    change(out / f"{JAVA}LogShare.java", 1, r'(?<=LOGS = \{"ikernel\.log", "gpu-host\.log", )', '"gpu-host.previous.log", ')

    # The fork's boot animation goes on for as long as iOS is not there; upstream's stops.
    panel = out / f"{JAVA}PanelView.java"
    change(panel, 1, re.escape("return Math.min(BootAnimation.INTRO, (now - splashStart) / 1000f);"),
           "return (now - splashStart) / 1000f;")
    change(panel, 1, r": it holds still at the end(?=\. Holds lock\.)", "")
    change(panel, 1, re.escape(": splashFade != 0 || up || now - splashStart < (long) (BootAnimation.INTRO * 1000));"),
           ": splashFade != 0 || up || !failed);\n"
           "            pause = splashStart == 0 || splashFade != 0 || up ? 0 : BootAnimation.pause(splashTime(now));")
    change(panel, 1, r"(?<=private void keepMoving\(\) \{\n        boolean moving;)", "\n        long pause;")
    change(panel, 1, r"(?<=        if \(moving && !ticking\) \{\n            ticking = true;\n)"
           + re.escape("            Choreographer.getInstance().postFrameCallback(tick);"),
           "            Choreographer.getInstance().postFrameCallbackDelayed(tick, pause);")

    # A provider or a package name written anew upstream would be iDroid's in this app too.
    left = [f"{f}: {m[0]}" for f in (manifest, *sorted((out / "res").rglob("*.xml")), *sorted((out / "src").rglob("*.java")))
            for m in re.finditer(rf'"(content://)?{ours}(\.(airdrop|files|privilege|logs|watchsettings|shizuku))?"',
                                 f.read_text(encoding="utf-8"))
            if not (f == manifest and m[0] == f'"{UPSTREAM_ID}"')]
    if left:
        sys.exit("stage-fork.py: upstream's package name is left in:\n  " + "\n  ".join(left))


main()
