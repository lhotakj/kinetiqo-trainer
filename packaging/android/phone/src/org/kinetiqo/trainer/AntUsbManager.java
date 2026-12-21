package org.kinetiqo.trainer;

import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.hardware.usb.UsbConstants;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbDeviceConnection;
import android.hardware.usb.UsbEndpoint;
import android.hardware.usb.UsbInterface;
import android.hardware.usb.UsbManager;
import android.os.Build;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.Arrays;
import java.util.HashMap;

public final class AntUsbManager {
    private static final int ANT_VID = 0x0FCF;
    private static final int ANT_PID_USB2 = 0x1008;
    private static final int ANT_PID_USBM = 0x1009;
    private static final String ACTION_USB_PERMISSION = "org.kinetiqo.trainer.USB_PERMISSION";

    private static final Object LOCK = new Object();
    private static UsbDeviceConnection sConnection;
    private static UsbInterface sInterface;
    private static UsbEndpoint sEpIn;
    private static UsbEndpoint sEpOut;
    private static String sOpenDeviceName;
    private static BroadcastReceiver sPermissionReceiver;

    private AntUsbManager() {}

    private static native void nativeOnUsbPermissionResult(boolean granted, String deviceName);

    private static boolean isSupportedAntDevice(UsbDevice device) {
        if (device == null) return false;
        if (device.getVendorId() != ANT_VID) return false;
        int pid = device.getProductId();
        return pid == ANT_PID_USB2 || pid == ANT_PID_USBM;
    }

    private static String defaultStickName(UsbDevice device) {
        String prod = device.getProductName();
        if (prod != null && !prod.trim().isEmpty()) {
            return prod.trim();
        }
        int pid = device.getProductId();
        if (pid == ANT_PID_USB2) return "ANT USB Stick 2";
        if (pid == ANT_PID_USBM) return "ANT USB-m Stick";
        return "ANT+ USB Receiver";
    }

    private static UsbDevice findDevice(UsbManager usbManager, String targetDeviceName) {
        if (usbManager == null) return null;
        HashMap<String, UsbDevice> devices = usbManager.getDeviceList();
        if (devices == null) return null;
        UsbDevice fallback = null;
        for (UsbDevice device : devices.values()) {
            if (!isSupportedAntDevice(device)) continue;
            if (targetDeviceName != null && !targetDeviceName.isEmpty()
                    && targetDeviceName.equals(device.getDeviceName())) {
                return device;
            }
            if (fallback == null) fallback = device;
        }
        return (targetDeviceName == null || targetDeviceName.isEmpty()) ? fallback : null;
    }

    public static String listAdaptersJson(Context context) {
        JSONArray arr = new JSONArray();
        if (context == null) return arr.toString();
        UsbManager usbManager = (UsbManager) context.getSystemService(Context.USB_SERVICE);
        if (usbManager == null) return arr.toString();
        HashMap<String, UsbDevice> devices = usbManager.getDeviceList();
        if (devices == null) return arr.toString();

        for (UsbDevice device : devices.values()) {
            if (!isSupportedAntDevice(device)) continue;
            boolean hasPerm = usbManager.hasPermission(device);
            int bus = 0;
            int addr = 0;
            String devName = device.getDeviceName();
            if (devName != null) {
                String[] parts = devName.split("/");
                if (parts.length >= 2) {
                    try {
                        bus = Integer.parseInt(parts[parts.length - 2]);
                        addr = Integer.parseInt(parts[parts.length - 1]);
                    } catch (NumberFormatException ignored) {
                    }
                }
            }
            String serial = "";
            if (hasPerm) {
                try {
                    String s = device.getSerialNumber();
                    if (s != null) serial = s.trim();
                } catch (Throwable ignored) {
                }
            }
            try {
                JSONObject obj = new JSONObject();
                obj.put("name", defaultStickName(device));
                obj.put("vid", String.format("%04X", device.getVendorId()));
                obj.put("pid", String.format("%04X", device.getProductId()));
                obj.put("bus", bus);
                obj.put("address", addr);
                obj.put("serial", serial);
                obj.put("available", true);
                obj.put("hasPermission", hasPerm);
                obj.put("status", hasPerm ? "Ready" : "USB permission required");
                obj.put("target", devName != null ? devName : "");
                arr.put(obj);
            } catch (Throwable ignored) {
            }
        }
        return arr.toString();
    }

    public static boolean hasPermission(Context context, String targetDeviceName) {
        if (context == null) return false;
        UsbManager usbManager = (UsbManager) context.getSystemService(Context.USB_SERVICE);
        UsbDevice device = findDevice(usbManager, targetDeviceName);
        return device != null && usbManager.hasPermission(device);
    }

    public static void requestPermission(Context context, String targetDeviceName) {
        if (context == null) {
            nativeOnUsbPermissionResult(false, "");
            return;
        }
        final Context appCtx = context.getApplicationContext();
        final UsbManager usbManager = (UsbManager) appCtx.getSystemService(Context.USB_SERVICE);
        final UsbDevice device = findDevice(usbManager, targetDeviceName);
        if (device == null) {
            nativeOnUsbPermissionResult(false, "");
            return;
        }
        if (usbManager.hasPermission(device)) {
            nativeOnUsbPermissionResult(true, device.getDeviceName());
            return;
        }

        synchronized (LOCK) {
            if (sPermissionReceiver != null) {
                try {
                    appCtx.unregisterReceiver(sPermissionReceiver);
                } catch (Throwable ignored) {
                }
                sPermissionReceiver = null;
            }
            sPermissionReceiver = new BroadcastReceiver() {
                @Override
                public void onReceive(Context ctx, Intent intent) {
                    if (!ACTION_USB_PERMISSION.equals(intent.getAction())) return;
                    synchronized (LOCK) {
                        if (sPermissionReceiver == this) {
                            try {
                                appCtx.unregisterReceiver(this);
                            } catch (Throwable ignored) {
                            }
                            sPermissionReceiver = null;
                        }
                    }
                    boolean granted = intent.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED, false);
                    UsbDevice dev = intent.getParcelableExtra(UsbManager.EXTRA_DEVICE);
                    String name = dev != null && dev.getDeviceName() != null ? dev.getDeviceName() : "";
                    nativeOnUsbPermissionResult(granted, name);
                }
            };
            IntentFilter filter = new IntentFilter(ACTION_USB_PERMISSION);
            if (Build.VERSION.SDK_INT >= 33) {
                appCtx.registerReceiver(sPermissionReceiver, filter, Context.RECEIVER_NOT_EXPORTED);
            } else {
                appCtx.registerReceiver(sPermissionReceiver, filter);
            }
        }

        Intent intent = new Intent(ACTION_USB_PERMISSION);
        intent.setPackage(appCtx.getPackageName());
        int flags = PendingIntent.FLAG_UPDATE_CURRENT;
        if (Build.VERSION.SDK_INT >= 31) {
            flags |= PendingIntent.FLAG_MUTABLE;
        }
        PendingIntent pi = PendingIntent.getBroadcast(appCtx, 0, intent, flags);
        usbManager.requestPermission(device, pi);
    }

    public static boolean open(Context context, String targetDeviceName) {
        close();
        if (context == null) return false;
        UsbManager usbManager = (UsbManager) context.getSystemService(Context.USB_SERVICE);
        UsbDevice device = findDevice(usbManager, targetDeviceName);
        if (device == null || !usbManager.hasPermission(device)) {
            return false;
        }

        UsbInterface chosenIface = null;
        UsbEndpoint epIn = null;
        UsbEndpoint epOut = null;
        for (int i = 0; i < device.getInterfaceCount(); ++i) {
            UsbInterface iface = device.getInterface(i);
            UsbEndpoint in = null;
            UsbEndpoint out = null;
            for (int e = 0; e < iface.getEndpointCount(); ++e) {
                UsbEndpoint ep = iface.getEndpoint(e);
                if (ep.getType() == UsbConstants.USB_ENDPOINT_XFER_BULK) {
                    if (ep.getDirection() == UsbConstants.USB_DIR_IN) in = ep;
                    else if (ep.getDirection() == UsbConstants.USB_DIR_OUT) out = ep;
                }
            }
            if (in != null && out != null) {
                chosenIface = iface;
                epIn = in;
                epOut = out;
                break;
            }
        }
        if (chosenIface == null) return false;

        UsbDeviceConnection conn = usbManager.openDevice(device);
        if (conn == null) return false;
        if (!conn.claimInterface(chosenIface, true)) {
            conn.close();
            return false;
        }

        synchronized (LOCK) {
            sConnection = conn;
            sInterface = chosenIface;
            sEpIn = epIn;
            sEpOut = epOut;
            sOpenDeviceName = device.getDeviceName();
        }
        return true;
    }

    public static boolean isConnected(Context context) {
        synchronized (LOCK) {
            if (sConnection == null || sOpenDeviceName == null) return false;
        }
        if (context == null) return false;
        UsbManager usbManager = (UsbManager) context.getSystemService(Context.USB_SERVICE);
        return findDevice(usbManager, sOpenDeviceName) != null;
    }

    public static byte[] readBulk(int timeoutMs) {
        UsbDeviceConnection conn;
        UsbEndpoint epIn;
        synchronized (LOCK) {
            conn = sConnection;
            epIn = sEpIn;
        }
        if (conn == null || epIn == null) return null;
        int maxPacket = Math.max(64, epIn.getMaxPacketSize());
        byte[] buf = new byte[maxPacket];
        int read = conn.bulkTransfer(epIn, buf, buf.length, timeoutMs);
        if (read > 0) {
            return Arrays.copyOf(buf, read);
        }
        return null;
    }

    public static int writeBulk(byte[] data, int timeoutMs) {
        if (data == null || data.length == 0) return 0;
        UsbDeviceConnection conn;
        UsbEndpoint epOut;
        synchronized (LOCK) {
            conn = sConnection;
            epOut = sEpOut;
        }
        if (conn == null || epOut == null) return -1;
        return conn.bulkTransfer(epOut, data, data.length, timeoutMs);
    }

    public static void close() {
        synchronized (LOCK) {
            if (sConnection != null) {
                if (sInterface != null) {
                    try {
                        sConnection.releaseInterface(sInterface);
                    } catch (Throwable ignored) {
                    }
                }
                try {
                    sConnection.close();
                } catch (Throwable ignored) {
                }
            }
            sConnection = null;
            sInterface = null;
            sEpIn = null;
            sEpOut = null;
            sOpenDeviceName = null;
        }
    }
}
