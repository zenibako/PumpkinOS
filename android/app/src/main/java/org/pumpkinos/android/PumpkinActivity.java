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
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Locale;

import org.libsdl.app.SDLActivity;

/**
 * Runs PumpkinOS inside SDL2's activity.
 *
 * The APK carries the PumpkinOS files (script/ and vfs/) under assets/pumpkin.
 * They are copied to files/pumpkin the first time the app starts, and again
 * after each update. Folders PumpkinOS writes to at run time (installed
 * apps, their data, the registry and the card) are never overwritten, so
 * updating the app keeps the user's Palm apps and data.
 *
 * Opening or sharing a .prc/.pdb/.pqa with PumpkinOS installs it: before
 * PumpkinOS starts, the file is copied into vfs/app_install (installed at
 * boot); while it runs, the file is handed to PumpkinOS as a dropped file,
 * the same way a file dropped on the desktop window is installed.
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

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        installFiles();
        // files handed over earlier were already copied into vfs/app_install
        File[] old = new File(getCacheDir(), "incoming").listFiles();
        if (old != null) {
            for (File f : old) {
                f.delete();
            }
        }
        Intent intent = getIntent();
        if (savedInstanceState == null && isInstallIntent(intent)) {
            receiveFile(intent, new File(rootDir(), "vfs/app_install"), false);
        }
        // SDLActivity treats an intent's data as a file path, which a content: URI is not
        setIntent(new Intent(Intent.ACTION_MAIN));
        super.onCreate(savedInstanceState);
        // sticky: the current state is delivered right away, then each change
        sendBattery(registerReceiver(batteryReceiver, new IntentFilter(Intent.ACTION_BATTERY_CHANGED)));
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        if (isInstallIntent(intent)) {
            // PumpkinOS is running: hand the file over as a dropped file
            receiveFile(intent, new File(getCacheDir(), "incoming"), true);
        }
    }

    private static boolean isInstallIntent(Intent intent) {
        if (intent == null) {
            return false;
        }
        String action = intent.getAction();
        return Intent.ACTION_VIEW.equals(action) || Intent.ACTION_SEND.equals(action);
    }

    private void receiveFile(Intent intent, File dir, boolean drop) {
        Uri uri = Intent.ACTION_SEND.equals(intent.getAction())
                ? (Uri) intent.getParcelableExtra(Intent.EXTRA_STREAM)
                : intent.getData();
        if (uri == null) {
            return;
        }
        String name = palmName(displayName(uri));
        if (name == null) {
            toast("PumpkinOS installs .prc, .pdb and .pqa files only");
            return;
        }
        File dest = new File(dir, name);
        dir.mkdirs();
        try (InputStream in = getContentResolver().openInputStream(uri);
             OutputStream out = new FileOutputStream(dest)) {
            if (in == null) {
                throw new IOException("no data");
            }
            byte[] buf = new byte[65536];
            int n;
            while ((n = in.read(buf)) > 0) {
                out.write(buf, 0, n);
            }
        } catch (IOException | SecurityException e) {
            Log.e(TAG, "could not receive " + uri, e);
            dest.delete();
            toast("Could not read " + name);
            return;
        }
        Log.i(TAG, "received " + name + " from " + uri);
        toast("Installing " + name);
        if (drop) {
            try {
                // PumpkinOS copies it into vfs/app_install and installs it
                SDLActivity.onNativeDropFile(dest.getAbsolutePath());
            } catch (UnsatisfiedLinkError e) {
                // libmain.so did not load
            }
        }
    }

    // the file name shown by the app that shared the file, or the URI's last segment
    private String displayName(Uri uri) {
        if ("content".equals(uri.getScheme())) {
            try (Cursor c = getContentResolver().query(uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
                if (c != null && c.moveToFirst() && !c.isNull(0)) {
                    return c.getString(0);
                }
            } catch (RuntimeException e) {
                // fall back to the URI
            }
        }
        return uri.getLastPathSegment();
    }

    // a safe file name for vfs/app_install (printable ASCII, no path), or null if not a Palm file
    private static String palmName(String name) {
        if (name == null) {
            return null;
        }
        int slash = name.lastIndexOf('/');
        if (slash >= 0) {
            name = name.substring(slash + 1);
        }
        StringBuilder sb = new StringBuilder();
        for (char ch : name.toCharArray()) {
            sb.append(ch > 32 && ch < 127 && ch != '%' && ch != '\\' ? ch : '_');
        }
        String s = sb.toString().replace("..", "_");
        String lower = s.toLowerCase(Locale.ROOT);
        if (!lower.endsWith(".prc") && !lower.endsWith(".pdb") && !lower.endsWith(".pqa")) {
            return null;
        }
        return s.length() > 4 ? s : null;
    }

    private void toast(String text) {
        Toast.makeText(this, text, Toast.LENGTH_LONG).show();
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
        int status = intent.getIntExtra(BatteryManager.EXTRA_STATUS, -1);
        if (level < 0 || scale <= 0) {
            return;
        }
        boolean plugged = status == BatteryManager.BATTERY_STATUS_CHARGING || status == BatteryManager.BATTERY_STATUS_FULL;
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
