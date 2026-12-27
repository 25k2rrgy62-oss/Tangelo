// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.PowerManager;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileWriter;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Date;
import java.util.Locale;
import java.util.TimeZone;

/**
 * How warm the phone is while iOS is on the screen: a line in heat.log every ten seconds, for
 * the logs' archive (LogShare). The battery's temperature and current; how near Android is to
 * slowing the phone down (its status, and its headroom, where 1.00 is severe throttling); and
 * for each cluster of CPUs the clock, the highest it is allowed and the highest it has, in MHz:
 * an allowed one below that is the phone being held back. Times are UTC, as in gpu-host.log.
 */
final class HeatLog {
    static final String NAME = "heat.log";
    private static final long EVERY_MS = 10_000;  // getThermalHeadroom answers NaN when asked oftener
    private static final long MOST_BYTES = 1L << 20;

    private static HandlerThread thread;

    private HeatLog() {}

    static synchronized void start(Context context) {
        if (thread != null) return;
        Context app = context.getApplicationContext();
        thread = new HandlerThread("heat-log", android.os.Process.THREAD_PRIORITY_BACKGROUND);
        thread.start();
        Handler handler = new Handler(thread.getLooper());
        handler.post(new Runnable() {
            @Override
            public void run() {
                try {
                    append(new File(Kernel.home(app), NAME), line(app));
                } catch (IOException | RuntimeException e) {
                    android.util.Log.w("iDroid", "no line for the heat log", e);
                }
                handler.postDelayed(this, EVERY_MS);
            }
        });
    }

    static synchronized void stop() {
        if (thread != null) thread.quit();
        thread = null;
    }

    private static void append(File file, String line) throws IOException {
        try (FileWriter out = new FileWriter(file, file.length() < MOST_BYTES)) {
            out.write(line);
        }
    }

    private static String line(Context c) {
        SimpleDateFormat time = new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.ROOT);
        time.setTimeZone(TimeZone.getTimeZone("UTC"));
        StringBuilder s = new StringBuilder(time.format(new Date()));
        Intent battery = c.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        if (battery != null) {
            s.append(String.format(Locale.ROOT, " battery %.1f C %d%%%s",
                    battery.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0) / 10f,
                    battery.getIntExtra(BatteryManager.EXTRA_LEVEL, -1),
                    battery.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0 ? " plugged" : ""));
        }
        BatteryManager gauge = c.getSystemService(BatteryManager.class);
        if (gauge != null) {
            int microamps = gauge.getIntProperty(BatteryManager.BATTERY_PROPERTY_CURRENT_NOW);
            if (microamps != Integer.MIN_VALUE) s.append(' ').append(microamps / 1000).append(" mA");
        }
        PowerManager power = c.getSystemService(PowerManager.class);
        if (power != null && Build.VERSION.SDK_INT >= 29) s.append(", status ").append(power.getCurrentThermalStatus());
        if (power != null && Build.VERSION.SDK_INT >= 30) {
            float headroom = power.getThermalHeadroom(0);
            if (!Float.isNaN(headroom)) s.append(String.format(Locale.ROOT, ", headroom %.2f", headroom));
        }
        File[] clusters = new File("/sys/devices/system/cpu/cpufreq").listFiles((dir, name) -> name.matches("policy[0-9]+"));
        if (clusters != null) {
            Arrays.sort(clusters);
            for (File p : clusters) {
                s.append(", cpu").append(p.getName().substring("policy".length())).append(' ')
                        .append(mhz(p, "scaling_cur_freq")).append('/').append(mhz(p, "scaling_max_freq"))
                        .append('/').append(mhz(p, "cpuinfo_max_freq"));
            }
        }
        return s.append('\n').toString();
    }

    private static String mhz(File cluster, String name) {
        try (FileInputStream in = new FileInputStream(new File(cluster, name))) {
            byte[] data = new byte[16];
            int n = in.read(data);
            return n <= 0 ? "?" : Long.toString(Long.parseLong(new String(data, 0, n, StandardCharsets.US_ASCII).trim()) / 1000);
        } catch (IOException | RuntimeException e) {
            return "?";  // a phone may keep an app from these
        }
    }
}
