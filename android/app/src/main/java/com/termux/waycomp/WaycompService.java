package com.termux.waycomp;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Intent;
import android.net.LocalServerSocket;
import android.net.LocalSocket;
import android.os.IBinder;
import android.os.ParcelFileDescriptor;

import java.io.IOException;

public final class WaycompService extends Service {
    private static final String CHANNEL_ID = "termux_waycomp_host";
    private static final String ABSTRACT_SOCKET = "termux-waycomp-host";

    private volatile boolean running = true;
    private LocalServerSocket serverSocket;
    private Thread acceptThread;

    @Override
    public void onCreate() {
        super.onCreate();
        NotificationChannel ch = new NotificationChannel(
                CHANNEL_ID, "Termux:Waycomp Display Host", NotificationManager.IMPORTANCE_LOW);
        NotificationManager nm = getSystemService(NotificationManager.class);
        if (nm != null) nm.createNotificationChannel(ch);

        Notification notif = new Notification.Builder(this, CHANNEL_ID)
                .setSmallIcon(android.R.drawable.sym_def_app_icon)
                .setContentTitle("Termux:Waycomp")
                .setContentText("Wayland hardware display host active")
                .build();
        startForeground(1, notif);

        acceptThread = new Thread(this::runSocketLoop, "WaycompIpcServer");
        acceptThread.start();
    }

    private void runSocketLoop() {
        try {
            serverSocket = new LocalServerSocket(ABSTRACT_SOCKET);
            while (running) {
                LocalSocket client = serverSocket.accept();
                ParcelFileDescriptor dupPfd = ParcelFileDescriptor.dup(client.getFileDescriptor());
                final int nativeFd = dupPfd.detachFd();
                client.close();
                Thread reader = new Thread(() -> nativeAttachIpcFd(nativeFd), "WaycompIpcClient");
                reader.setDaemon(true);
                reader.start();
            }
        } catch (IOException ignored) {
        }
    }

    @Override
    public void onDestroy() {
        running = false;
        nativeCloseActiveIpc();
        if (serverSocket != null) {
            try {
                serverSocket.close();
            } catch (IOException ignored) {
            }
        }
        super.onDestroy();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        return START_STICKY;
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    private native void nativeAttachIpcFd(int sockFd);
    private native void nativeCloseActiveIpc();
}
