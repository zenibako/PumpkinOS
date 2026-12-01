package org.pumpkinos.android;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageInfo;
import android.content.res.AssetManager;
import android.os.BatteryManager;
import android.os.Bundle;
import android.util.Log;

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
        super.onCreate(savedInstanceState);
        // sticky: the current state is delivered right away, then each change
        sendBattery(registerReceiver(batteryReceiver, new IntentFilter(Intent.ACTION_BATTERY_CHANGED)));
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
