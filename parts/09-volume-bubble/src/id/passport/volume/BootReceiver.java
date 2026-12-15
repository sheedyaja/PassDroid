package id.passport.volume;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.provider.Settings;

public class BootReceiver extends BroadcastReceiver {
    @Override public void onReceive(Context c, Intent i) {
        String a = i.getAction();
        if (!Intent.ACTION_BOOT_COMPLETED.equals(a) && !Intent.ACTION_MY_PACKAGE_REPLACED.equals(a)) return;
        if (BubbleService.wanted(c) && Settings.canDrawOverlays(c)) {
            c.startForegroundService(new Intent(c, BubbleService.class));
        }
    }
}
