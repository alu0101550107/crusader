package com.crusader.app;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.PersistableBundle;
import android.util.Log;

public class ClipboardHelper {
    private static final String TAG = "CrusaderClipboard";
    private static final Handler HANDLER = new Handler(Looper.getMainLooper());

    // Copia secret y lo borra tras clearAfterMs. Si el sistema congela la app
    // en segundo plano, el borrado se retrasa hasta que vuelva a ejecutarse.
    public static void copySecret(Context context, String secret, long clearAfterMs) {
        HANDLER.post(() -> {
            ClipboardManager clipboard = context.getSystemService(ClipboardManager.class);
            ClipData clip = ClipData.newPlainText("", secret);
            // Android 13+ oculta el contenido en su vista previa. Es el valor de
            // ClipDescription.EXTRA_IS_SENSITIVE, que no existe en SDK anteriores.
            PersistableBundle extras = new PersistableBundle();
            extras.putBoolean("android.content.extra.IS_SENSITIVE", true);
            clip.getDescription().setExtras(extras);
            clipboard.setPrimaryClip(clip);

            HANDLER.removeCallbacksAndMessages(null);
            HANDLER.postDelayed(() -> clear(clipboard, secret), clearAfterMs);
        });
    }

    private static void clear(ClipboardManager clipboard, String secret) {
        try {
            // En segundo plano Android 10+ no deja leer el portapapeles (devuelve
            // null) pero si borrarlo: ante la duda, se borra.
            ClipData current = clipboard.getPrimaryClip();
            if (current != null && current.getItemCount() > 0
                    && !secret.contentEquals(String.valueOf(current.getItemAt(0).getText()))) {
                return;
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                clipboard.clearPrimaryClip();
            } else {
                clipboard.setPrimaryClip(ClipData.newPlainText("", ""));
            }
        } catch (RuntimeException e) {
            Log.w(TAG, "No se pudo borrar el portapapeles", e);
        }
    }
}
