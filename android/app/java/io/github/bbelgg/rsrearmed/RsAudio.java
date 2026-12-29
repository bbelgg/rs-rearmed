// The sound devices, told to the native half (android/compat/rs_audio_aaudio.c) at the start and at each change: the
// NDK has no list of them. A USB one's ids come from UsbManager, which tells them of any device without asking.
package io.github.bbelgg.rsrearmed;

import android.content.Context;
import android.hardware.usb.UsbConstants;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbManager;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;

final class RsAudio extends AudioDeviceCallback {
    private final AudioManager audio;
    private final UsbManager usb;

    RsAudio(Context c) {
        audio = c.getSystemService(AudioManager.class);
        usb = c.getSystemService(UsbManager.class);
        audio.registerAudioDeviceCallback(this, null);  // (called at once with the devices there are)
        tell();
    }

    void close() { audio.unregisterAudioDeviceCallback(this); }

    @Override public void onAudioDevicesAdded(AudioDeviceInfo[] d) { tell(); }
    @Override public void onAudioDevicesRemoved(AudioDeviceInfo[] d) { tell(); }

    private static boolean isUsb(int type) {
        return type == AudioDeviceInfo.TYPE_USB_DEVICE || type == AudioDeviceInfo.TYPE_USB_HEADSET;
    }

    // The USB device a sound device is of: the one of its name with an audio interface, else the only one with one.
    private UsbDevice deviceOf(String name) {
        UsbDevice only = null;
        int n = 0;
        if (usb == null) return null;
        for (UsbDevice d : usb.getDeviceList().values()) {
            boolean sound = false;
            for (int i = 0; i < d.getInterfaceCount(); i++)
                sound |= d.getInterface(i).getInterfaceClass() == UsbConstants.USB_CLASS_AUDIO;
            if (!sound) continue;
            String p = d.getProductName();
            if (p != null && !p.trim().isEmpty() && name.contains(p.trim())) return d;
            only = d;
            n++;
        }
        return n == 1 ? only : null;
    }

    private void tell() {
        AudioDeviceInfo[] all = audio.getDevices(AudioManager.GET_DEVICES_ALL);
        int[] numbers = new int[6 * all.length];
        String[] strings = new String[2 * all.length];
        for (int i = 0; i < all.length; i++) {
            AudioDeviceInfo d = all[i];
            int channels = 0;
            for (int c : d.getChannelCounts()) channels = Math.max(channels, c);
            for (int m : d.getChannelIndexMasks()) channels = Math.max(channels, Integer.bitCount(m));
            String name = d.getProductName().toString();
            UsbDevice u = isUsb(d.getType()) ? deviceOf(name) : null;
            numbers[6 * i] = d.getId();
            numbers[6 * i + 1] = d.getType();
            numbers[6 * i + 2] = d.isSource() ? 1 : 0;
            numbers[6 * i + 3] = channels;
            numbers[6 * i + 4] = u != null ? u.getVendorId() : 0;
            numbers[6 * i + 5] = u != null ? u.getProductId() : 0;
            strings[2 * i] = name;
            strings[2 * i + 1] = d.getAddress();
        }
        RsActivity.nativeAudioDevices(numbers, strings);
    }
}
