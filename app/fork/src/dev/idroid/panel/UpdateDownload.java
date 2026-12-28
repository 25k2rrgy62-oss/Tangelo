// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;

/**
 * The file of an update, from its address to a file here (SelfUpdate shows how far it is). It has
 * its name only once it is whole, so one that is there is one that arrived.
 */
final class UpdateDownload {
    interface Progress {
        /** On the download's thread, some ten times a second: total is -1 where the site gives none. */
        void at(long bytes, long total);
    }

    /** The user ended it: nothing is wrong. */
    static final class Cancelled extends IOException {}

    private static final long MOST_BYTES = 1L << 30;
    private static final long TELL_NS = 100_000_000;

    private final String url, agent;
    private final File file;
    private volatile boolean cancelled;
    private volatile HttpURLConnection connection;

    UpdateDownload(String url, String agent, File file) {
        this.url = url;
        this.agent = agent;
        this.file = file;
    }

    /** From any thread but the main one, as it closes a connection. */
    void cancel() {
        cancelled = true;
        HttpURLConnection c = connection;
        if (c != null) c.disconnect();
    }

    boolean cancelled() {
        return cancelled;
    }

    /** Gets the file, or gives the one that an earlier run got. */
    File get(Progress progress) throws IOException {
        if (file.isFile()) return file;
        File dir = file.getParentFile();
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("no folder for the download");
        File[] old = dir.listFiles();  // other versions, and what a broken download left
        if (old != null) for (File f : old) f.delete();
        File part = new File(dir, file.getName() + ".part");
        boolean whole = false;
        try {
            HttpURLConnection h = (HttpURLConnection) new URL(url).openConnection();
            connection = h;
            h.setConnectTimeout(15_000);
            h.setReadTimeout(30_000);
            h.setRequestProperty("User-Agent", agent);
            h.setRequestProperty("Accept-Encoding", "identity");  // else its length is not told
            if (cancelled) throw new Cancelled();
            int code = h.getResponseCode();
            if (code != 200) throw new IOException("HTTP " + code);
            copy(h.getInputStream(), h.getContentLengthLong(), part, progress);
            if (!part.renameTo(file)) throw new IOException("the download was not kept");
            whole = true;
            return file;
        } catch (IOException | RuntimeException e) {
            if (cancelled) throw new Cancelled();  // a closed connection's words say nothing
            throw e;
        } finally {
            HttpURLConnection h = connection;
            if (h != null) h.disconnect();
            if (!whole) part.delete();
        }
    }

    private void copy(InputStream from, long total, File to, Progress progress) throws IOException {
        long bytes = 0, told = System.nanoTime();
        progress.at(0, total);
        try (InputStream in = from; FileOutputStream out = new FileOutputStream(to)) {
            byte[] buffer = new byte[1 << 16];
            for (int n; (n = in.read(buffer)) > 0; ) {
                if (cancelled) throw new Cancelled();
                out.write(buffer, 0, n);
                bytes += n;
                if (bytes > MOST_BYTES) throw new IOException("the download does not end");
                long now = System.nanoTime();
                if (now - told < TELL_NS) continue;
                told = now;
                progress.at(bytes, total);
            }
            out.getFD().sync();
        }
        if (cancelled) throw new Cancelled();
        if (bytes == 0 || (total >= 0 && bytes != total))
            throw new IOException("the connection ended after " + megabytes(bytes) + " MB");
        progress.at(bytes, bytes);
    }

    static String megabytes(long bytes) {
        return String.format(java.util.Locale.ROOT, "%.1f", bytes / 1e6);
    }

    /** "12.3 of 41.4 MB, 29%". */
    static String line(long bytes, long total) {
        return total <= 0 ? megabytes(bytes) + " MB"
                : megabytes(bytes) + " of " + megabytes(total) + " MB, " + bytes * 100 / total + "%";
    }
}
