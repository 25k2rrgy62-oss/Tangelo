// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import android.app.Activity;
import android.graphics.RectF;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;
import android.view.InputDevice;
import android.view.MotionEvent;

import java.io.File;
import java.io.FileWriter;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.TimeZone;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

/**
 * The same use of iOS every time, to hold two builds against each other: Apple's apps opened
 * one by one, each closed to the Home Screen with a swipe up from the bottom edge; some of them
 * and the Home Screen's pages scrolled; and the apps opened once more, now that they have run.
 * Nothing in an app is tapped. The swipes are touches given to the window, so they go the way a
 * finger's do, but for the phone's own touch screen and what the phone does for a real touch.
 * The daemon in iOS (guest/installer/auto_test.m) opens the apps and says what is in front.
 *
 * auto-test.log has a line for each step, with its time in UTC as in gpu-host.log, and the
 * sums at the end. Pictures are those the display's layer was given (DisplayLink.frames).
 */
final class AutoTest {
    static final String ACTION = "app.tangelo.panel.AUTO_TEST";
    static final String NAME = "auto-test.log";
    private static final int ROUNDS = 2;
    private static final long MOST_BYTES = 1L << 20;
    private static final long SHOWS_MS = 700;  // an opening's or a closing's animation

    private static final String[] APPS = {
        "Preferences", "mobilecal", "mobileslideshow", "camera", "mobilemail", "mobilenotes", "reminders",
        "mobiletimer", "news", "tv", "podcasts", "AppStore", "Maps", "Health", "Passbook", "weather",
        "stocks", "calculator", "facetime", "MobileSMS", "mobilephone", "MobileAddressBook", "mobilesafari",
        "Music", "iBooks", "shortcuts", "DocumentsApp", "findmy", "Home", "tips", "Translate", "VoiceMemos",
        "compass", "measure", "Magnifier", "Fitness", "freeform", "journal", "Passwords", "Preview", "games",
        "MobileStore", "Bridge",
    };
    // Those with a page to scroll whatever Apple's servers answer: the App Store's and Stocks' are not
    // there in every run, and a run without them is not the same use of iOS.
    private static final String[] SCROLLED = {"Preferences", "weather", "mobilecal", "tips"};

    private static AutoTest running;  // main thread
    private static int offers;        // main thread: the latest is the one that asks
    private static boolean sending;   // main thread: the touch under way is the test's own

    private final MainActivity activity;
    private final PanelView panel;
    private final File home, inbox;
    private final Pictures pictures = new Pictures();
    private final List<Double> opened = new ArrayList<>(), openPauses = new ArrayList<>(), again = new ArrayList<>(),
            againPauses = new ArrayList<>(), closePauses = new ArrayList<>(), answers = new ArrayList<>();
    private volatile String stop;  // why the test ends early
    private int seq, late;
    private double moved;          // ms of scrolling, and what was shown in it
    private int shown, slow, slowest;

    private AutoTest(MainActivity activity, PanelView panel) {
        this.activity = activity;
        this.panel = panel;
        home = Kernel.home(activity);
        inbox = new InstallJobs(home).inbox;
    }

    /**
     * Asks, and begins. Main thread. The settings, where it is started, had the panel off the
     * screen, and its link to iOS with it: the link has a moment to be there again.
     */
    static void offer(MainActivity activity, PanelView panel) {
        if (panel != null) offer(activity, panel, ++offers, SystemClock.elapsedRealtime() + 15_000);
    }

    private static void offer(MainActivity activity, PanelView panel, int mine, long until) {
        if (running != null || mine != offers || activity.isFinishing() || activity.isDestroyed()) return;
        boolean shown = panel.showsIos();
        if (!shown || !HomeReady.isSince(activity, 20_000)) {
            if (SystemClock.elapsedRealtime() < until)
                new Handler(Looper.getMainLooper()).postDelayed(() -> offer(activity, panel, mine, until), 250);
            else
                say(activity, "iOS is not ready", (shown ? "Its Home Screen has not said that it is there."
                        : "Its screen is not connected.") + " Wait a little, then start the test again.", null);
            return;
        }
        Dialogs.builder(activity).setTitle("Automatic test")
                .setMessage("Unlock iOS and go to its Home Screen first.\n\nThe test opens Apple's apps one by one and goes "
                        + "back to the Home Screen after each, scrolls in some of them, and opens them all once more. "
                        + "It takes about ten minutes and taps nothing in the apps.\n\n"
                        + "Leave the phone alone meanwhile. Touching the screen stops it.")
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton("Start", (d, w) -> {
                    if (running != null) return;
                    AutoTest test = new AutoTest(activity, panel);
                    running = test;
                    new Thread(test::run, "auto-test").start();
                })
                .show();
    }

    /** A touch of the window: one that is not the test's stops it, and is not iOS's. Main thread. */
    static boolean touched(MotionEvent e) {
        if (running == null || sending || e.getActionMasked() != MotionEvent.ACTION_DOWN) return false;
        running.stop = "the screen was touched";
        return true;
    }

    /** The panel leaves the screen. */
    static void left() {
        AutoTest test = running;
        if (test != null && test.stop == null) test.stop = "Tangelo left the screen";
    }

    private void run() {
        String result;
        try {
            pictures.start();
            log("begins, Tangelo " + UpdateCheck.currentVersion(activity) + ", " + APPS.length + " apps, " + ROUNDS + " rounds");
            sleep(3000);
            goHome();
            sleep(1000);
            for (int round = 1; round <= ROUNDS && stop == null; round++) {
                int lost = 0;
                for (String app : APPS) {
                    if (stop != null) break;
                    lost = open(app, round, false) ? 0 : lost + 1;
                    if (lost == 5) stop = "iOS opens no apps (is it locked?)";
                }
                if (round > 1) break;
                scrollHome();
                for (String app : SCROLLED) if (stop == null) open(app, round, true);
            }
        } catch (IOException | RuntimeException e) {
            Log.w("iDroid", "the automatic test", e);
            stop = "it failed: " + e;
        } finally {
            pictures.end = true;
        }
        result = sums();
        try {
            log((stop == null ? "ends" : "stopped, " + stop) + "\n" + result);
        } catch (IOException e) {
            Log.w("iDroid", "the automatic test's log", e);
        }
        activity.runOnUiThread(() -> {
            running = null;
            say(activity, stop == null ? "The test is done" : "The test stopped: " + stop, result, this::share);
        });
    }

    /** Opens an app, scrolls in it or lets it be for a moment, and goes home. Whether it was in front. */
    private boolean open(String app, int round, boolean scroll) throws IOException {
        long from = SystemClock.elapsedRealtimeNanos();
        String front = ask("open com.apple." + app, 9000);
        if ("missing".equals(front)) {
            log(app + ": not installed");
            return true;
        }
        if (stop != null) return false;
        if (!isNumber(front)) {
            late++;
            log(app + ": did not open (" + front + ")");
            goHome();
            return false;
        }
        sleep(scroll ? 2500 : Math.max(500, 2500 - Seen.ms(from, SystemClock.elapsedRealtimeNanos())));
        Seen seen = pictures.first(from, SHOWS_MS);
        String line = app + (scroll ? " to scroll" : " " + round) + ": in front after " + front + " ms, "
                + seen.words("the first picture after");
        if (!scroll) {
            (round == 1 ? opened : again).add(Double.parseDouble(front));
            if (seen.count > 1) (round == 1 ? openPauses : againPauses).add(seen.longest);
        }
        log(line);
        if (scroll && stop == null) {
            for (int i = 0; i < 12 && stop == null; i++) {
                boolean up = i % 6 < 4;  // further down than back: long pages have more to load
                scrolled(app, 0.5f, up ? 0.72f : 0.32f, 0.5f, up ? 0.32f : 0.72f);
            }
        }
        goHome();
        return true;
    }

    private void scrollHome() throws IOException {
        for (int i = 0; i < 8 && stop == null; i++) {
            boolean next = i % 2 == 0;
            scrolled("Home Screen", next ? 0.8f : 0.2f, 0.4f, next ? 0.2f : 0.8f, 0.4f);
        }
    }

    /** One swipe, and what was shown from its first move until the page has all but come to rest. */
    private void scrolled(String where, float x0, float y0, float x1, float y1) throws IOException {
        long from = SystemClock.elapsedRealtimeNanos();
        if (!swipe(x0, y0, x1, y1, 220)) return;
        sleep(380);
        Seen seen = pictures.between(from, SystemClock.elapsedRealtimeNanos());
        if (seen.count >= 10) {  // fewer: there was nothing to scroll
            answers.add(seen.first);
            moved += seen.span;
            shown += seen.count - 1;
            slow += seen.slow;
            slowest = Math.max(slowest, (int) Math.round(seen.longest));
        }
        log(where + " scrolled: " + seen.words("the first picture after"));
        sleep(500);
    }

    private void goHome() throws IOException {
        if (stop != null) return;
        long from = SystemClock.elapsedRealtimeNanos();
        if (!swipe(0.5f, 0.998f, 0.5f, 0.45f, 130)) return;
        sleep(SHOWS_MS);
        Seen seen = pictures.first(from, SHOWS_MS);
        String front = ask("home", 4000);
        if (!isNumber(front) && stop == null) {  // the swipe did not take: the button does
            activity.runOnUiThread(panel::home);
            sleep(1200);
            log("home by the button (" + front + "), then " + ask("home", 4000));
        } else if (seen.count > 1) {
            closePauses.add(seen.longest);
            log("home: " + seen.words("the first picture after"));
        }
        sleep(700);
    }

    // ---- iOS ----

    /** What the daemon answers (auto_test.m), "none" if it does not. */
    private String ask(String what, long most) throws IOException {
        if (stop != null) return "stopped";
        int mine = ++seq;
        File part = new File(inbox, ".auto-test.part");
        Files.write(part.toPath(), (mine + " " + what).getBytes(StandardCharsets.UTF_8));
        Files.move(part.toPath(), new File(inbox, ".auto-test").toPath(), StandardCopyOption.ATOMIC_MOVE,
                StandardCopyOption.REPLACE_EXISTING);
        if (!Installer.quickAction(activity, (byte) 'T')) {
            stop = "iOS's helper does not answer";
            return "none";
        }
        long until = SystemClock.elapsedRealtime() + most;
        while (stop == null && SystemClock.elapsedRealtime() < until) {
            String answer;
            try {
                answer = new String(Files.readAllBytes(new File(inbox, ".auto-test-answer").toPath()), StandardCharsets.UTF_8);
            } catch (IOException e) {
                answer = "";  // none yet
            }
            if (answer.startsWith(mine + " ")) return answer.substring(answer.indexOf(' ') + 1);
            sleep(20);
        }
        return stop == null ? "none" : "stopped";
    }

    // ---- touches ----

    /** A finger's way over iOS's screen, from 0 to 1 across and down, in `ms`. False: the test is over. */
    private boolean swipe(float x0, float y0, float x1, float y1, int ms) {
        long down = SystemClock.uptimeMillis();
        if (!touch(down, MotionEvent.ACTION_DOWN, x0, y0)) return false;
        final int every = 4;  // as often as a phone's touch screen has a new place
        for (int t = every; t < ms; t += every) {
            long wait = down + t - SystemClock.uptimeMillis();
            if (wait > 0) sleep(wait);
            float k = (float) t / ms;
            touch(down, MotionEvent.ACTION_MOVE, x0 + (x1 - x0) * k, y0 + (y1 - y0) * k);
        }
        touch(down, MotionEvent.ACTION_UP, x1, y1);  // also when it stops: no finger is left on iOS
        return stop == null;
    }

    private boolean touch(long down, int action, float x, float y) {
        CountDownLatch done = new CountDownLatch(1);
        activity.runOnUiThread(() -> {
            try {
                if (stop == null && action == MotionEvent.ACTION_DOWN && !activity.hasWindowFocus()) stop = "something came in front";
                if (stop != null && action != MotionEvent.ACTION_UP) return;
                RectF screen = panel.iosScreen();
                int[] at = new int[2];
                panel.getLocationInWindow(at);
                MotionEvent e = MotionEvent.obtain(down, SystemClock.uptimeMillis(), action,
                        at[0] + screen.left + x * screen.width(), at[1] + screen.top + y * screen.height(), 0);
                e.setSource(InputDevice.SOURCE_TOUCHSCREEN);
                sending = true;
                try {
                    activity.dispatchTouchEvent(e);
                } finally {
                    sending = false;
                    e.recycle();
                }
            } finally {
                done.countDown();
            }
        });
        try {
            return done.await(5, TimeUnit.SECONDS) && stop == null;
        } catch (InterruptedException e) {
            return false;
        }
    }

    // ---- pictures ----

    /** When each picture went to the layer, to 2 ms: looked at, as nothing tells. */
    private static final class Pictures extends Thread {
        private final long[] at = new long[1 << 13];
        private long told;  // guarded by this: how many `at` was given
        volatile boolean end;

        Pictures() {
            super("auto-test-frames");
        }

        @Override
        public void run() {
            long before = DisplayLink.frames();
            while (!end) {
                long now = DisplayLink.frames();
                if (now != before) {
                    long t = SystemClock.elapsedRealtimeNanos();
                    synchronized (this) {
                        for (long i = Math.min(now - before, 4); i > 0; i--) at[(int) (told++ % at.length)] = t;
                    }
                    before = now;
                }
                SystemClock.sleep(2);
            }
        }

        synchronized Seen between(long from, long to) {
            List<Long> times = new ArrayList<>();
            for (long i = Math.max(0, told - at.length); i < told; i++) {
                long t = at[(int) (i % at.length)];
                if (t >= from && t <= to) times.add(t);
            }
            return Seen.of(from, times);
        }

        /** The first picture after `from`, and those of the `ms` after it. */
        Seen first(long from, long ms) {
            Seen all = between(from, Long.MAX_VALUE);
            return all.count == 0 ? all : between(from, from + (long) (all.first * 1e6) + ms * 1_000_000);
        }
    }

    // ---- what it comes to ----

    private String sums() {
        return row("Apps in front, first time", opened) + row("Apps in front, again", again)
                + row("Longest pause as one opens", openPauses) + row("The same, again", againPauses)
                + row("Longest pause as one closes", closePauses) + row("Swipe to first picture", answers)
                + String.format(Locale.ROOT, "Scrolling: %.0f pictures a second, %d pauses over %.0f ms, the longest %d ms\n",
                        moved > 0 ? shown * 1000 / moved : 0, slow, 2.5 * Seen.REFRESH_MS, slowest)
                + (late > 0 ? late + " did not open\n" : "");
    }

    private static String row(String name, List<Double> of) {
        return of.isEmpty() ? "" : String.format(Locale.ROOT, "%s: %.0f ms, slow ones %.0f ms (%d)\n",
                name, Seen.part(of, 0.5), Seen.part(of, 0.9), of.size());
    }

    private void share() {
        new Thread(() -> {
            try {
                File zip = LogShare.collect(activity.getApplicationContext());
                activity.runOnUiThread(() -> LogShare.share(activity, zip));
            } catch (IOException | RuntimeException e) {
                activity.runOnUiThread(() -> say(activity, "The logs could not be collected", String.valueOf(e.getMessage()), null));
            }
        }, "auto-test-share").start();
    }

    private static void say(Activity a, String title, String text, Runnable share) {
        if (a.isFinishing() || a.isDestroyed()) return;
        Dialogs.Builder b = Dialogs.builder(a).setTitle(title).setMessage(text)
                .setNegativeButton(share == null ? android.R.string.ok : android.R.string.cancel, null);
        if (share != null) b.setPositiveButton("Share logs", (d, w) -> share.run());
        b.show();
    }

    private void log(String line) throws IOException {
        SimpleDateFormat time = new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss.SSS'Z'", Locale.ROOT);
        time.setTimeZone(TimeZone.getTimeZone("UTC"));
        File file = new File(home, NAME);
        try (FileWriter out = new FileWriter(file, file.length() < MOST_BYTES)) {
            out.write(time.format(new Date()) + " " + line + "\n");
        }
    }

    private static boolean isNumber(String s) {
        return s.matches("[0-9]+");
    }

    private void sleep(double ms) {
        long until = SystemClock.elapsedRealtime() + (long) ms;
        for (long left; stop == null && (left = until - SystemClock.elapsedRealtime()) > 0; ) SystemClock.sleep(Math.min(left, 100));
    }
}
