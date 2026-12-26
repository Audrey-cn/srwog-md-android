package dev.wie.ps4recomp;

import android.app.Service;
import android.content.Intent;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.Message;
import android.os.Messenger;
import android.os.RemoteException;

/** A driver crash must not take down the recovery screen. */
public final class GpuProbe extends Service {
    private static native String inspect(android.view.Surface target);
    private final Messenger inbox = new Messenger(new Handler(Looper.getMainLooper(), request -> {
        final Messenger reply = request.replyTo;
        new Thread(() -> {
            String value;
            try {
                System.loadLibrary("startup_probe");
                android.graphics.SurfaceTexture texture = new android.graphics.SurfaceTexture(false);
                texture.setDefaultBufferSize(64, 64);
                android.view.Surface surface = new android.view.Surface(texture);
                try { value = inspect(surface); }
                finally { surface.release(); texture.release(); }
            } catch (RuntimeException e) {
                value = "Surface initialization failed";
            } catch (LinkageError error) {
                value = "probe library unavailable";
            }
            Message result = Message.obtain();
            result.getData().putString("gpu", value);
            try { reply.send(result); } catch (RemoteException ignored) {}
        }, "VulkanCheck").start();
        return true;
    }));
    @Override public IBinder onBind(Intent intent) { return inbox.getBinder(); }
}
