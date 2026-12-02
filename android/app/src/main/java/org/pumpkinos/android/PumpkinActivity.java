package org.pumpkinos.android;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageInfo;
import android.content.res.AssetManager;
import android.database.Cursor;
import android.net.Uri;
import android.os.BatteryManager;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.util.Log;
import android.view.KeyEvent;
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Locale;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

import org.libsdl.app.SDLActivity;

/**
 * Runs PumpkinOS inside SDL2's activity.
 *
 * The APK carries the PumpkinOS files (script/ and vfs/) under assets/pumpkin.
 * They are copied to files/pumpkin the first time the app starts, and again
 * after each update. Folders PumpkinOS writes to at run time (installed
 * apps, their data, the registry and the card) are never overwritten, so
 * updating the app keeps the user's Palm apps and data.
 */
public class PumpkinActivity extends SDLActivity {
    private static final String TAG = "PumpkinOS";
    private static final String ASSETS = "pumpkin";
    private static final String STAMP = ".installed";

    // relative to files/pumpkin: copied only if missing
    private static final String[] KEEP = {
        "vfs/app_storage/", "vfs/app_registry/", "vfs/app_card/", "vfs/app_data/", "registry/"
    };

    // the phone's battery level for PumpkinOS (Launcher gauge, SysBatteryInfo)
    private static native void nativeSetBattery(int level, boolean plugged);

    private final BroadcastReceiver batteryReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            sendBattery(intent);
        }
    };

    // Counts down when a file received before PumpkinOS started is in
    // vfs/app_receive; getArguments, on the SDL thread, waits for it so the
    // boot install sees the file. Null when there is nothing to wait for.
    private volatile CountDownLatch startCopy;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        installFiles();
        // a Palm app opened with PumpkinOS while it was not running: put it in
        // vfs/app_receive, which PumpkinOS installs (and confirms) when it starts
        Intent intent = getIntent();
        if (receive(intent, new File(rootDir(), "vfs/app_receive"), false)) {
            // keep SDLActivity from passing the content: URI on as a file
            setIntent(new Intent(Intent.ACTION_MAIN));
        }
        super.onCreate(savedInstanceState);
        // sticky: the current state is delivered right away, then each change
        sendBattery(registerReceiver(batteryReceiver, new IntentFilter(Intent.ACTION_BATTERY_CHANGED)));
    }

    // "Open with" or Share while PumpkinOS is running: the file goes through
    // the same path as a file dropped on the desktop window, and the Launcher
    // installs it right away
    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        if (SDLActivity.mSDLThread != null) {
            receive(intent, new File(getCacheDir(), "incoming"), true);
        } else {
            receive(intent, new File(rootDir(), "vfs/app_receive"), false);
        }
    }

    // Copies a .prc/.pdb from an intent into dir on a background thread, so a
    // slow provider can't block the UI; with drop, hands it to PumpkinOS as a
    // dropped file when the copy is done. Without drop (PumpkinOS not running
    // yet), PumpkinOS's start waits for the copy. Returns true if the intent
    // carried a file.
    private boolean receive(Intent intent, File dir, boolean drop) {
        if (intent == null) {
            return false;
        }
        Uri uri = null;
        if (Intent.ACTION_VIEW.equals(intent.getAction())) {
            uri = intent.getData();
        } else if (Intent.ACTION_SEND.equals(intent.getAction())) {
            uri = intent.getParcelableExtra(Intent.EXTRA_STREAM);
        }
        if (uri == null) {
            return false;
        }

        final Uri src = uri;
        final File into = dir;
        final CountDownLatch done = drop ? null : new CountDownLatch(1);
        if (done != null) startCopy = done;
        new Thread(() -> {
            try {
                copy(src, into, drop);
            } finally {
                if (done != null) done.countDown();
            }
        }, "PumpkinReceive").start();
        return true;
    }

    private void toast(String text, int length) {
        runOnUiThread(() -> Toast.makeText(this, text, length).show());
    }

    // the copy itself, on a background thread
    private void copy(Uri uri, File dir, boolean drop) {
        if (drop) {
            // each received file gets its own folder, so a file whose drop
            // event is still pending is never overwritten or deleted. Folders
            // older than a day were copied into PumpkinOS long ago (a drop
            // waits only while PumpkinOS isn't running its event loop, for
            // example while it is in the background).
            File[] old = dir.listFiles();
            if (old != null) {
                long cutoff = System.currentTimeMillis() - 24L * 60 * 60 * 1000;
                for (File d : old) {
                    if (d.lastModified() < cutoff) {
                        File[] files = d.listFiles();
                        if (files != null) {
                            for (File f : files) f.delete();
                        }
                        d.delete();
                    }
                }
            }
            dir = new File(dir, Long.toString(System.nanoTime()));
        }

        byte[] header = new byte[78];
        String name;
        File tmp = new File(dir, ".incoming");
        try {
            dir.mkdirs();
            try (InputStream in = getContentResolver().openInputStream(uri); OutputStream out = new FileOutputStream(tmp)) {
                if (in == null) {
                    throw new IOException("no data");
                }
                byte[] buf = new byte[65536];
                int n, total = 0;
                while ((n = in.read(buf)) > 0) {
                    if (total < header.length) {
                        System.arraycopy(buf, 0, header, total, Math.min(n, header.length - total));
                    }
                    out.write(buf, 0, n);
                    total += n;
                }
                if (total < header.length) {
                    throw new IOException("too short for a Palm database");
                }
            }
            name = isPalmDatabase(header, tmp.length()) ? palmFileName(header, displayName(uri)) : null;
            if (name == null) {
                throw new IOException("not a Palm app or database");
            }
            File dest = new File(dir, name);
            if (!tmp.renameTo(dest)) {
                throw new IOException("could not rename to " + name);
            }
            Log.i(TAG, "received " + name + " for installation");
            if (drop) {
                SDLActivity.onNativeDropFile(dest.getAbsolutePath());
            }
            // PumpkinOS confirms the install itself, in a dialog
        } catch (IOException | SecurityException e) {
            Log.e(TAG, "could not receive " + uri, e);
            tmp.delete();
            toast("PumpkinOS: " + e.getMessage(), Toast.LENGTH_LONG);
        }
    }

    private String displayName(Uri uri) {
        try (Cursor c = getContentResolver().query(uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                return c.getString(0);
            }
        } catch (Exception e) {
            // no name, fall back to the Palm database name
        }
        return uri.getLastPathSegment();
    }

    // A Palm database header: a NUL-terminated name in the first 32 bytes
    // and room for its record list. Like PumpkinOS's own installer, the
    // characters in the name, type and creator are not checked.
    static boolean isPalmDatabase(byte[] h, long length) {
        int n = 0;
        while (n < 32 && h[n] != 0) n++;
        if (n == 0 || n == 32) return false;
        boolean resource = (h[33] & 0x01) != 0;
        int records = ((h[76] & 0xff) << 8) | (h[77] & 0xff);
        return length >= 78 + (long) records * (resource ? 10 : 8);
    }

    // A file name PumpkinOS accepts (printable ASCII, no path), with .prc for
    // a resource database and .pdb otherwise; null if the header is not a
    // Palm database.
    static String palmFileName(byte[] h, String display) {
        boolean resource = (h[33] & 0x01) != 0;
        String ext = resource ? ".prc" : ".pdb";

        String base = display;
        if (base != null) {
            int slash = base.lastIndexOf('/');
            if (slash >= 0) base = base.substring(slash + 1);
            String lower = base.toLowerCase(Locale.ROOT);
            if (lower.endsWith(".prc") || lower.endsWith(".pdb") || lower.endsWith(".pqa")) {
                base = base.substring(0, base.length() - 4);
            }
        }
        if (base == null || base.isEmpty()) {
            int n = 0;
            while (n < 32 && h[n] != 0) n++;
            base = new String(h, 0, n, java.nio.charset.StandardCharsets.ISO_8859_1);
        }
        StringBuilder sb = new StringBuilder();
        for (char c : base.toCharArray()) {
            sb.append(c >= 32 && c <= 126 && c != '/' && c != '\\' && c != '%' ? c : '_');
        }
        String clean = sb.toString().replace("..", "_").trim();
        if (clean.isEmpty()) clean = "app";
        return clean + ext;
    }

    // SDL leaves the volume keys to Android. PumpkinOS uses them as the Palm
    // scroll up and down buttons instead, so they don't change the volume
    // while PumpkinOS is in front.
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        int code = event.getKeyCode();
        if (code == KeyEvent.KEYCODE_VOLUME_UP || code == KeyEvent.KEYCODE_VOLUME_DOWN) {
            try {
                if (event.getAction() == KeyEvent.ACTION_DOWN) {
                    SDLActivity.onNativeKeyDown(code);
                } else if (event.getAction() == KeyEvent.ACTION_UP) {
                    SDLActivity.onNativeKeyUp(code);
                }
            } catch (UnsatisfiedLinkError e) {
                return super.dispatchKeyEvent(event);
            }
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    protected void onDestroy() {
        try {
            unregisterReceiver(batteryReceiver);
        } catch (IllegalArgumentException e) {
            // not registered
        }
        super.onDestroy();
    }

    private static void sendBattery(Intent intent) {
        if (intent == null) {
            return;
        }
        int level = intent.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
        int scale = intent.getIntExtra(BatteryManager.EXTRA_SCALE, 100);
        if (level < 0 || scale <= 0) {
            return;
        }
        // on external power, whether or not it is charging right now
        boolean plugged = intent.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0;
        try {
            nativeSetBattery(level * 100 / scale, plugged);
        } catch (UnsatisfiedLinkError e) {
            // libmain.so did not load (SDLActivity shows an error then)
        }
    }

    @Override
    protected String[] getLibraries() {
        // libmain.so (SDL_main) needs libpit.so; the rest are loaded by
        // PumpkinOS itself with dlopen.
        return new String[] { "SDL2", "pit", "main" };
    }

    @Override
    protected String[] getArguments() {
        // called on the SDL thread right before PumpkinOS starts: a file still
        // being copied into vfs/app_receive must be there for the boot install
        CountDownLatch c = startCopy;
        if (c != null) {
            try {
                if (!c.await(60, TimeUnit.SECONDS)) Log.w(TAG, "received file still copying, starting anyway");
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        }
        return new String[] { rootDir().getAbsolutePath(), hostLang() };
    }

    // the phone's locale as a POSIX LANG value, e.g. "en_US.UTF-8"
    private static String hostLang() {
        Locale l = Locale.getDefault();
        String lang = l.getLanguage();
        if (lang.isEmpty()) {
            return "";
        }
        String country = l.getCountry();
        return lang + (country.isEmpty() ? "" : "_" + country) + ".UTF-8";
    }

    private File rootDir() {
        return new File(getFilesDir(), ASSETS);
    }

    private void installFiles() {
        File root = rootDir();
        File stamp = new File(root, STAMP);
        String version;
        try {
            PackageInfo info = getPackageManager().getPackageInfo(getPackageName(), 0);
            version = info.versionName + "/" + info.lastUpdateTime;
        } catch (Exception e) {
            version = "unknown";
        }

        if (version.equals(readStamp(stamp))) {
            return;
        }

        Log.i(TAG, "installing PumpkinOS files into " + root);
        try {
            copyAssets(getAssets(), ASSETS, root, "");
            // PumpkinOS expects these to exist
            new File(root, "vfs/app_install").mkdirs();
            new File(root, "vfs/app_receive").mkdirs();
            new File(root, "vfs/app_storage").mkdirs();
            new File(root, "vfs/app_card/PALM/Programs").mkdirs();
            writeStamp(stamp, version);
        } catch (IOException e) {
            Log.e(TAG, "could not install PumpkinOS files", e);
        }
    }

    private void copyAssets(AssetManager am, String assetPath, File dest, String rel) throws IOException {
        String[] children = am.list(assetPath);
        if (children != null && children.length > 0) {
            dest.mkdirs();
            for (String child : children) {
                copyAssets(am, assetPath + "/" + child, new File(dest, child), rel + child + "/");
            }
            return;
        }

        String file = rel.endsWith("/") ? rel.substring(0, rel.length() - 1) : rel;
        if (dest.exists() && keep(file)) {
            return;
        }
        dest.getParentFile().mkdirs();
        try (InputStream in = am.open(assetPath); OutputStream out = new FileOutputStream(dest)) {
            byte[] buf = new byte[65536];
            int n;
            while ((n = in.read(buf)) > 0) {
                out.write(buf, 0, n);
            }
        }
    }

    private static boolean keep(String rel) {
        for (String k : KEEP) {
            if (rel.startsWith(k)) {
                return true;
            }
        }
        return false;
    }

    private static String readStamp(File f) {
        try (InputStream in = new java.io.FileInputStream(f)) {
            byte[] buf = new byte[256];
            int n = in.read(buf);
            return n > 0 ? new String(buf, 0, n, "UTF-8") : null;
        } catch (IOException e) {
            return null;
        }
    }

    private static void writeStamp(File f, String s) throws IOException {
        try (OutputStream out = new FileOutputStream(f)) {
            out.write(s.getBytes("UTF-8"));
        }
    }
}
