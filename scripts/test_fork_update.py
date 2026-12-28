# SPDX-License-Identifier: GPL-3.0-or-later
"""The fork's updater: the download that gives its file a name only once it is whole."""
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
MAIN = """package dev.idroid.panel;
import com.sun.net.httpserver.HttpServer;
import java.io.*;
import java.net.*;
import java.nio.file.Files;
import java.util.*;
final class Main {
    static void check(boolean ok, String what) { if (!ok) throw new AssertionError(what); }
    static String fails(UpdateDownload d) {
        try { d.get((b, t) -> { }); } catch (UpdateDownload.Cancelled e) { return "cancelled"; }
        catch (IOException e) { return e.getMessage(); }
        return null;
    }
    public static void main(String[] a) throws Exception {
        byte[] body = new byte[3_000_000];
        new Random(1).nextBytes(body);
        int[] asked = {0};
        HttpServer s = HttpServer.create(new InetSocketAddress(InetAddress.getLoopbackAddress(), 0), 0);
        s.setExecutor(java.util.concurrent.Executors.newCachedThreadPool(r -> {
            Thread t = new Thread(r); t.setDaemon(true); return t; }));
        s.createContext("/there", x -> { x.getResponseHeaders().add("Location", "/app.apk"); x.sendResponseHeaders(302, -1); x.close(); });
        s.createContext("/app.apk", x -> { asked[0]++; x.sendResponseHeaders(200, body.length); x.getResponseBody().write(body); x.close(); });
        s.createContext("/none", x -> { x.sendResponseHeaders(404, -1); x.close(); });
        s.createContext("/slow", x -> {
            x.sendResponseHeaders(200, body.length);
            try {
                for (int i = 0; i < 200; i++) {
                    x.getResponseBody().write(body, i * 1000, 1000); x.getResponseBody().flush();
                    Thread.sleep(50);
                }
            } catch (IOException | InterruptedException e) { }
        });
        s.start();
        String site = "http://127.0.0.1:" + s.getAddress().getPort();
        // One that says more than it sends.
        ServerSocket cut = new ServerSocket(0, 1, InetAddress.getLoopbackAddress());
        Thread cutter = new Thread(() -> { try (Socket c = cut.accept()) {
            c.getInputStream().read(new byte[4096]);
            c.getOutputStream().write("HTTP/1.1 200 OK\\r\\nContent-Length: 500\\r\\n\\r\\nshort".getBytes("US-ASCII"));
        } catch (IOException e) { } });
        cutter.setDaemon(true); cutter.start();

        File dir = new File(a[0], "update"), apk = new File(dir, "2.0.0.apk");
        check(dir.mkdirs() && new File(dir, "1.9.apk").createNewFile(), "an older one");
        List<Long> seen = new ArrayList<>();
        UpdateDownload d = new UpdateDownload(site + "/there", "Test/1", apk);
        d.get((b, t) -> { check(t == body.length, "the length"); seen.add(b); });
        check(Arrays.equals(body, Files.readAllBytes(apk.toPath())), "the bytes");
        check(seen.get(0) == 0 && seen.get(seen.size() - 1) == body.length, "from none to all");
        check(Arrays.equals(dir.list(), new String[] {"2.0.0.apk"}), "what was there before is gone");
        d.get((b, t) -> { });
        check(asked[0] == 1, "got once");

        File other = new File(dir, "2.0.1.apk");
        check("HTTP 404".equals(fails(new UpdateDownload(site + "/none", "Test/1", other))), "404");
        check(fails(new UpdateDownload("http://127.0.0.1:" + cut.getLocalPort() + "/x.apk", "Test/1", other)) != null, "cut short");
        UpdateDownload slow = new UpdateDownload(site + "/slow", "Test/1", other);
        new Thread(() -> { try { Thread.sleep(500); } catch (InterruptedException e) { } slow.cancel(); }).start();
        long from = System.nanoTime();
        check("cancelled".equals(fails(slow)), "cancelled");
        check(System.nanoTime() - from < 5_000_000_000L, "at once");
        check(dir.list().length == 0, "nothing is left of a broken one");
        check("12.3 of 41.4 MB, 29%".equals(UpdateDownload.line(12_300_000, 41_360_989)), UpdateDownload.line(12_300_000, 41_360_989));
        check("0.5 MB".equals(UpdateDownload.line(500_000, -1)), "no length");
        System.out.println("ok");
        System.exit(0);
    }
}
"""


class ForkUpdate(unittest.TestCase):
    @unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "needs a JDK")
    def test_download(self):
        with tempfile.TemporaryDirectory() as directory:
            d = Path(directory)
            (d / "Main.java").write_text(MAIN, encoding="utf-8")
            subprocess.run(["javac", "-d", str(d), str(d / "Main.java"),
                            str(ROOT / "app/fork/src/dev/idroid/panel/UpdateDownload.java")], check=True, timeout=120)
            done = subprocess.run(["java", "-cp", str(d), "dev.idroid.panel.Main", str(d)],
                                  capture_output=True, text=True, timeout=60)
        self.assertEqual(done.stdout, "ok\n", done.stderr)

    def test_staged(self):
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory) / "app"
            subprocess.run(["python3", str(ROOT / "scripts/stage-fork.py"), str(out)], check=True, timeout=60)
            check = (out / "src/dev/idroid/panel/UpdateCheck.java").read_text(encoding="utf-8")
            manifest = (out / "AndroidManifest.xml").read_text(encoding="utf-8")
        # Both offers, at a start and in the settings, update here; the page is still the browser's.
        self.assertEqual(check.count("SelfUpdate.start(a, r)"), 2)
        self.assertNotIn("open(a, r.download)", check)
        self.assertIn("open(a, r.page)", check)
        self.assertIn("android.permission.REQUEST_INSTALL_PACKAGES", manifest)
        provider = re.search(r'<provider\s+android:name="\.UpdateProvider".*?/>', manifest, re.S)[0]
        self.assertIn('android:authorities="app.tangelo.panel.update"', provider)
        self.assertIn('android:exported="false"', provider)


if __name__ == "__main__":
    unittest.main()
