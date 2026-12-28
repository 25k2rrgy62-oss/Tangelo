// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.content.res.ColorStateList;
import android.os.Build;
import android.util.Log;
import android.view.Window;
import android.view.WindowManager;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.io.File;
import java.io.IOException;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Set;

/**
 * An update without the browser: the button of UpdateCheck's dialog gets the release's APK here,
 * with a bar of how far it is, sees that it is this app and a later build of it, and gives it to
 * Android's installer, which asks and puts it over this one with its data kept. A release with no
 * APK, and one that does not arrive, has the browser as before.
 */
final class SelfUpdate {
    private SelfUpdate() {}

    static void start(Activity a, UpdateCheck.Release r) {
        if (!r.download.endsWith(".apk")) {
            UpdateCheck.open(a, r.download);
            return;
        }
        int gap = (int) (8 * a.getResources().getDisplayMetrics().density);
        LinearLayout view = new LinearLayout(a);
        view.setOrientation(LinearLayout.VERTICAL);
        ProgressBar bar = new ProgressBar(a, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);
        bar.setIndeterminate(true);
        bar.setProgressTintList(ColorStateList.valueOf(ThemePrefs.accent(a)));
        bar.setIndeterminateTintList(ColorStateList.valueOf(ThemePrefs.accent(a)));
        bar.setProgressBackgroundTintList(ColorStateList.valueOf(ThemePrefs.line(a)));
        view.addView(bar);
        TextView line = new TextView(a);
        line.setText("Connecting…");
        line.setTextSize(14);
        line.setTextColor(ThemePrefs.textSecondary(a));
        line.setPadding(0, gap, 0, gap);
        view.addView(line);

        // The version is a tag's or a title's: only what a file's name may have goes into it.
        File apk = new File(UpdateProvider.dir(a), r.version.replaceAll("[^A-Za-z0-9.-]", "_") + ".apk");
        String name = a.getApplicationInfo().loadLabel(a.getPackageManager()).toString();
        UpdateDownload download = new UpdateDownload(r.download, name + "/" + UpdateCheck.currentVersion(a), apk);
        Runnable cancel = () -> new Thread(download::cancel, "update-cancel").start();
        Dialogs.Modal dialog = Dialogs.builder(a)
                .setTitle("Updating to " + r.version)
                .setMessage("Android asks before it installs. iOS closes then, and what is in it stays.")
                .setView(view)
                .setNegativeButton(android.R.string.cancel, (d, w) -> cancel.run())
                .setOnCancelListener(d -> cancel.run())
                .create();
        dialog.setCanceledOnTouchOutside(false);
        Window window = dialog.getWindow();
        if (window != null) window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        dialog.show();

        new Thread(() -> {
            String error = null;
            try {
                download.get((bytes, total) -> a.runOnUiThread(() -> {
                    if (a.isDestroyed()) cancel.run();  // nobody left to give it to
                    line.setText(UpdateDownload.line(bytes, total));
                    bar.setIndeterminate(total <= 0);
                    if (total > 0) bar.setProgress((int) (bytes * 1000 / total));
                }));
                error = wrong(a, apk);
                if (error != null && !apk.delete()) Log.w("iDroid", "update: " + apk + " stays");
            } catch (UpdateDownload.Cancelled e) {
                return;
            } catch (IOException | RuntimeException e) {
                Log.w("iDroid", "update: not downloaded", e);
                error = "The update did not download (" + (e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName()) + ").";
            }
            String said = error;
            a.runOnUiThread(() -> {
                if (download.cancelled() || a.isFinishing() || a.isDestroyed()) return;
                dialog.dismiss();
                if (said == null && install(a, apk)) return;
                Dialogs.builder(a)
                        .setTitle("Not updated")
                        .setMessage(said != null ? said : "Android's installer did not open.")
                        .setPositiveButton("Try again", (d, w) -> start(a, r))
                        .setNegativeButton(android.R.string.cancel, null)
                        .setNeutralButton("Use the browser", (d, w) -> UpdateCheck.open(a, r.download))
                        .show();
            });
        }, "update-download").start();
    }

    /** Android's installer over the app: it asks for leave to install from here the first time. */
    private static boolean install(Activity a, File apk) {
        try {
            a.startActivity(new Intent(Intent.ACTION_VIEW)
                    .setDataAndType(UpdateProvider.uri(a, apk), UpdateProvider.TYPE)
                    .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK));
            Log.i("iDroid", "update: " + apk.getName() + " is with the installer");
            return true;
        } catch (RuntimeException e) {
            Log.w("iDroid", "update: no installer", e);
            return false;
        }
    }

    /** What Android would refuse the file for, in words, as its installer gives none; or null. */
    private static String wrong(Context c, File apk) {
        PackageManager pm = c.getPackageManager();
        int flags = Build.VERSION.SDK_INT >= 28 ? PackageManager.GET_SIGNING_CERTIFICATES : PackageManager.GET_SIGNATURES;
        PackageInfo next = pm.getPackageArchiveInfo(apk.getPath(), flags), here;
        try {
            here = pm.getPackageInfo(c.getPackageName(), flags);
        } catch (PackageManager.NameNotFoundException e) {
            return null;
        }
        if (next == null) return "The file that arrived is damaged.";
        if (!c.getPackageName().equals(next.packageName)) return "The file that arrived is another app.";
        if (code(next) < code(here)) return "The file that arrived is an older version than this one.";
        Set<Signature> a = signers(here), b = signers(next);
        // Some Androids tell no signers of a file: the installer has the last word anyway.
        if (!a.isEmpty() && !b.isEmpty() && !a.equals(b)) return "The file that arrived is not signed by who made this app.";
        return null;
    }

    private static long code(PackageInfo p) {
        return Build.VERSION.SDK_INT >= 28 ? p.getLongVersionCode() : p.versionCode;
    }

    private static Set<Signature> signers(PackageInfo p) {
        Signature[] all = Build.VERSION.SDK_INT < 28 ? p.signatures
                : p.signingInfo == null ? null : p.signingInfo.getApkContentsSigners();
        return all == null ? new HashSet<>() : new HashSet<>(Arrays.asList(all));
    }
}
