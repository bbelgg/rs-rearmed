// The phone probe's Java half (android/stub/probe.c): what Android tells an app about the phone, as lines of text, and
// a process of its own for the driver test, so that a graphics driver that ends it ends the test alone.
//
// Not asked for, as the log may be passed on: the phone's and a USB device's serial numbers, the name its owner gave
// it, accounts, networks, and the names of Bluetooth devices.
package io.github.bbelgg.rsrearmed;

import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.app.Service;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.FeatureInfo;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbEndpoint;
import android.hardware.usb.UsbInterface;
import android.hardware.usb.UsbManager;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.net.Uri;
import android.os.BatteryManager;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;
import android.provider.MediaStore;
import android.view.Display;

import java.io.File;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.file.Files;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Date;
import java.util.List;
import java.util.Locale;

public final class RsProbe extends Service {
    static native void nativeDriver(String home, String switches);

    // --- the driver test's process ---
    @Override public IBinder onBind(Intent i) { return null; }

    @Override public int onStartCommand(Intent i, int flags, int id) {
        String switches = i != null ? i.getStringExtra("switches") : null, home = RsActivity.home(this).getPath();
        new Thread(null, () -> {
            System.loadLibrary("SDL3");
            System.loadLibrary("main");
            nativeDriver(home, switches != null ? switches : "");  // (ends the process)
        }, "driver", 16 << 20).start();
        return START_NOT_STICKY;
    }

    static boolean start(Context c, String switches) {
        try {
            return c.startService(new Intent(c, RsProbe.class).putExtra("switches", switches)) != null;
        } catch (RuntimeException e) {
            return false;
        }
    }

    // How process PID of the app's ended, as Android has it (a moment after it did)
    static String ended(Context c, int pid) {
        ActivityManager am = c.getSystemService(ActivityManager.class);
        List<ApplicationExitInfo> l = am.getHistoricalProcessExitReasons(null, pid, 1);
        if (l.isEmpty()) return "";
        ApplicationExitInfo x = l.get(0);
        return "reason " + x.getReason() + ", status " + x.getStatus() + ", " + x.getDescription();
    }

    // --- what the phone is ---
    static String about(Context c) {
        StringBuilder b = new StringBuilder();
        line(b, "phone: %s %s", Build.MANUFACTURER, Build.MODEL);
        if (Build.VERSION.SDK_INT >= 31) line(b, "chip: %s %s", Build.SOC_MANUFACTURER, Build.SOC_MODEL);
        line(b, "hardware: %s, board %s", Build.HARDWARE, Build.BOARD);
        line(b, "Android %s (API %d), security patch %s, build %s", Build.VERSION.RELEASE, Build.VERSION.SDK_INT,
                Build.VERSION.SECURITY_PATCH, Build.DISPLAY);
        line(b, "processor kinds: %s", String.join(", ", Build.SUPPORTED_ABIS));

        ActivityManager am = c.getSystemService(ActivityManager.class);
        ActivityManager.MemoryInfo m = new ActivityManager.MemoryInfo();
        am.getMemoryInfo(m);
        line(b, "memory: %d MB, %d MB free, low under %d MB", m.totalMem >> 20, m.availMem >> 20, m.threshold >> 20);
        line(b, "storage: %d MB free for the app", c.getFilesDir().getUsableSpace() >> 20);

        PowerManager pm = c.getSystemService(PowerManager.class);
        line(b, "sustained performance mode: %s; power saving: %s", yes(pm.isSustainedPerformanceModeSupported()),
            yes(pm.isPowerSaveMode()));
        Intent bat = c.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        if (bat != null)
            line(b, "battery: %d%%, %.1f C, %s", bat.getIntExtra(BatteryManager.EXTRA_LEVEL, -1),
                bat.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0) / 10.0,
                bat.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0 ? "charging" : "not charging");

        Display d = c.getDisplay();
        if (d != null) {
            Display.Mode now = d.getMode();
            line(b, "screen: %dx%d at %.1f Hz, shown at %.1f", now.getPhysicalWidth(), now.getPhysicalHeight(),
                now.getRefreshRate(), d.getRefreshRate());
            for (Display.Mode x : d.getSupportedModes())
                line(b, "  mode %d: %dx%d at %.1f Hz", x.getModeId(), x.getPhysicalWidth(), x.getPhysicalHeight(),
                    x.getRefreshRate());
        }
        line(b, "OpenGL ES as Android has it: %s", am.getDeviceConfigurationInfo().getGlEsVersion());
        for (FeatureInfo f : c.getPackageManager().getSystemAvailableFeatures())
            if (f.name != null
                && (f.name.startsWith("android.hardware.vulkan") || f.name.startsWith("android.hardware.audio")
                    || f.name.startsWith("android.hardware.usb") || f.name.equals("android.software.midi")))
                line(b, "  %s%s", f.name, f.version != 0 ? String.format(" 0x%x", f.version) : "");
        return b.toString();
    }

    static String sound(Context c) {
        StringBuilder b = new StringBuilder();
        AudioManager am = c.getSystemService(AudioManager.class);
        line(b, "the phone's own rate %s Hz, buffer %s frames; the input unprocessed: %s; volume %d of %d",
            am.getProperty(AudioManager.PROPERTY_OUTPUT_SAMPLE_RATE),
            am.getProperty(AudioManager.PROPERTY_OUTPUT_FRAMES_PER_BUFFER),
            am.getProperty(AudioManager.PROPERTY_SUPPORT_AUDIO_SOURCE_UNPROCESSED),
            am.getStreamVolume(AudioManager.STREAM_MUSIC), am.getStreamMaxVolume(AudioManager.STREAM_MUSIC));
        for (AudioDeviceInfo d : am.getDevices(AudioManager.GET_DEVICES_ALL)) {
            boolean usb = d.getType() == AudioDeviceInfo.TYPE_USB_DEVICE
                || d.getType() == AudioDeviceInfo.TYPE_USB_HEADSET || d.getType() == AudioDeviceInfo.TYPE_USB_ACCESSORY;
            line(b, "%s %d: type %d (%s)%s, rates %s, channels %s, masks %s, formats %s",
                d.isSource() ? "input" : "output", d.getId(), d.getType(), type(d.getType()),
                usb ? " \"" + d.getProductName() + "\" " + d.getAddress() : "", Arrays.toString(d.getSampleRates()),
                Arrays.toString(d.getChannelCounts()), hex(d.getChannelMasks()), Arrays.toString(d.getEncodings()));
        }
        return b.toString();
    }

    static String usb(Context c) {
        StringBuilder b = new StringBuilder();
        UsbManager um = c.getSystemService(UsbManager.class);
        boolean cable = false;
        if (um == null || um.getDeviceList().isEmpty()) line(b, "nothing is connected");
        else for (UsbDevice d : um.getDeviceList().values()) {
            cable |= d.getVendorId() == 0x12ba && d.getProductId() == 0x00ff;
            line(b, "%04x:%04x \"%s\" by \"%s\", class %d", d.getVendorId(), d.getProductId(), d.getProductName(),
                d.getManufacturerName(), d.getDeviceClass());
            for (int i = 0; i < d.getInterfaceCount(); i++) {
                UsbInterface f = d.getInterface(i);
                StringBuilder e = new StringBuilder();
                for (int k = 0; k < f.getEndpointCount(); k++) {
                    UsbEndpoint p = f.getEndpoint(k);
                    e.append(String.format(", endpoint 0x%02x type %d, %d bytes every %d", p.getAddress(), p.getType(),
                        p.getMaxPacketSize(), p.getInterval()));
                }
                line(b, "  interface %d.%d: class %d.%d%s", f.getId(), f.getAlternateSetting(), f.getInterfaceClass(),
                    f.getInterfaceSubclass(), e);
            }
        }
        line(b, "the Real Tone Cable (12ba:00ff): %s", cable ? "seen" : "not seen");
        return b.toString();
    }

    // The finished log as a text file in the phone's Downloads, where any file manager finds it (Samsung's My Files
    // shows no other app's folder, RsFiles' among them). Its name, or "".
    static String keep(Context c) {
        String name =
            "rs-rearmed-probe-" + new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(new Date()) + ".txt";
        ContentValues v = new ContentValues();
        v.put(MediaStore.MediaColumns.DISPLAY_NAME, name);
        v.put(MediaStore.MediaColumns.MIME_TYPE, "text/plain");
        try {
            Uri u = c.getContentResolver().insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, v);
            try (OutputStream out = c.getContentResolver().openOutputStream(u)) {
                Files.copy(new File(RsActivity.home(c), "logs/last-run.log").toPath(), out);
            }
            return name;
        } catch (IOException | RuntimeException e) {
            return "";
        }
    }

    private static void line(StringBuilder b, String f, Object... a) {
        b.append(String.format(Locale.ROOT, f, a)).append('\n');
    }
    private static String yes(boolean b) { return b ? "yes" : "no"; }
    private static String hex(int[] a) {
        StringBuilder b = new StringBuilder("[");
        for (int x : a) b.append(b.length() > 1 ? ", " : "").append(Integer.toHexString(x));
        return b.append(']').toString();
    }
    private static String type(int t) {
        switch (t) {
            case AudioDeviceInfo.TYPE_BUILTIN_EARPIECE: return "earpiece";
            case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER: return "speaker";
            case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER_SAFE: return "speaker, safe level";
            case AudioDeviceInfo.TYPE_BUILTIN_MIC: return "microphone";
            case AudioDeviceInfo.TYPE_WIRED_HEADSET: return "wired headset";
            case AudioDeviceInfo.TYPE_WIRED_HEADPHONES: return "wired headphones";
            case AudioDeviceInfo.TYPE_USB_DEVICE: case AudioDeviceInfo.TYPE_USB_ACCESSORY: return "USB";
            case AudioDeviceInfo.TYPE_USB_HEADSET: return "USB headset";
            case AudioDeviceInfo.TYPE_BLUETOOTH_A2DP:
            case AudioDeviceInfo.TYPE_BLUETOOTH_SCO:
            case AudioDeviceInfo.TYPE_BLE_HEADSET:
            case AudioDeviceInfo.TYPE_BLE_SPEAKER: return "Bluetooth";
            case AudioDeviceInfo.TYPE_TELEPHONY: return "telephone";
            default: return "other";
        }
    }
}
