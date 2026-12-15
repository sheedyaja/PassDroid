package id.passport.volume;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.res.Configuration;
import android.graphics.PixelFormat;
import android.graphics.Point;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.content.res.ColorStateList;
import android.media.AudioManager;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.WindowManager;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

/** A draggable bubble; a tap opens volume up, the level, volume down and mute. */
public class BubbleService extends Service {
    static volatile boolean running;

    private static final int BLUE = 0xFF1F3B57;
    private static final long CLOSE_MS = 4000;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable close = new Runnable() { public void run() { setOpen(false); } };
    private WindowManager wm;
    private AudioManager audio;
    private WindowManager.LayoutParams lp;
    private LinearLayout root;
    private ImageView bubble, muteKey;
    private LinearLayout panel;
    private TextView level;
    private boolean open;
    private int bubbleY;    // where the closed bubble sits; opening near the bottom edge moves the window up

    private final BroadcastReceiver changed = new BroadcastReceiver() {
        @Override public void onReceive(Context c, Intent i) { refresh(); }
    };

    static SharedPreferences prefs(Context c) { return c.getSharedPreferences("bubble", MODE_PRIVATE); }
    static boolean wanted(Context c) { return prefs(c).getBoolean("wanted", true); }
    static void setWanted(Context c, boolean on) { prefs(c).edit().putBoolean("wanted", on).apply(); }

    @Override public IBinder onBind(Intent i) { return null; }

    @Override public int onStartCommand(Intent i, int flags, int id) {
        if (i != null && "hide".equals(i.getAction())) {
            setWanted(this, false);
            stopSelf();
            return START_NOT_STICKY;
        }
        return START_STICKY;
    }

    @Override public void onCreate() {
        super.onCreate();
        NotificationManager nm = getSystemService(NotificationManager.class);
        NotificationChannel ch = new NotificationChannel("bubble", "Volume bubble", NotificationManager.IMPORTANCE_MIN);
        nm.createNotificationChannel(ch);
        startForeground(1, new Notification.Builder(this, "bubble")
                .setSmallIcon(R.drawable.ic_speaker)
                .setContentTitle("Volume bubble is on")
                .setContentText("Open the Volume Bubble app to bring it back after hiding")
                .addAction(new Notification.Action.Builder(null, "Hide",
                        PendingIntent.getService(this, 0, new Intent(this, BubbleService.class).setAction("hide"),
                                PendingIntent.FLAG_IMMUTABLE)).build())
                .build());
        audio = getSystemService(AudioManager.class);
        wm = getSystemService(WindowManager.class);
        build();
        try {
            wm.addView(root, lp);
        } catch (RuntimeException e) {   // the overlay permission was taken away
            root = null;
            stopSelf();
            return;
        }
        running = true;
        registerReceiver(changed, new IntentFilter("android.media.VOLUME_CHANGED_ACTION"));
        refresh();
    }

    @Override public void onDestroy() {
        handler.removeCallbacksAndMessages(null);
        if (running) {
            running = false;
            unregisterReceiver(changed);
        }
        if (root != null) wm.removeView(root);
        super.onDestroy();
    }

    @Override public void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);
        if (root != null) root.post(new Runnable() { public void run() { snap(); } });
    }

    private int dp(float v) { return Math.round(v * getResources().getDisplayMetrics().density); }

    private Point screen() {
        Point p = new Point();
        wm.getDefaultDisplay().getSize(p);
        return p;
    }

    private void build() {
        root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER_HORIZONTAL);

        bubble = key(R.drawable.ic_speaker, "Volume");
        GradientDrawable circle = new GradientDrawable();
        circle.setShape(GradientDrawable.OVAL);
        circle.setColor(BLUE);
        circle.setStroke(dp(1.5f), 0x66FFFFFF);
        bubble.setBackground(circle);
        bubble.setOnTouchListener(new Drag());
        bubble.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) { setOpen(!open); }
        });
        root.addView(bubble, new LinearLayout.LayoutParams(dp(52), dp(52)));

        panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setGravity(Gravity.CENTER_HORIZONTAL);
        GradientDrawable pill = new GradientDrawable();
        pill.setCornerRadius(dp(26));
        pill.setColor(BLUE);
        pill.setStroke(dp(1.5f), 0x66FFFFFF);
        panel.setBackground(pill);

        ImageView up = key(R.drawable.ic_plus, "Volume up");
        ImageView down = key(R.drawable.ic_minus, "Volume down");
        muteKey = key(R.drawable.ic_mute, "Mute");
        level = new TextView(this);
        level.setTextColor(0xFFFFFFFF);
        level.setTextSize(15);
        level.setGravity(Gravity.CENTER);
        up.setOnTouchListener(new Hold(AudioManager.ADJUST_RAISE));
        down.setOnTouchListener(new Hold(AudioManager.ADJUST_LOWER));
        up.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) { adjust(AudioManager.ADJUST_RAISE); }
        });
        down.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) { adjust(AudioManager.ADJUST_LOWER); }
        });
        muteKey.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) { adjust(AudioManager.ADJUST_TOGGLE_MUTE); }
        });
        LinearLayout.LayoutParams k = new LinearLayout.LayoutParams(dp(52), dp(52));
        panel.addView(up, k);
        panel.addView(level, new LinearLayout.LayoutParams(dp(52), dp(26)));
        panel.addView(down, k);
        panel.addView(muteKey, k);
        panel.setVisibility(View.GONE);
        LinearLayout.LayoutParams pl = new LinearLayout.LayoutParams(dp(52), LinearLayout.LayoutParams.WRAP_CONTENT);
        pl.topMargin = dp(6);
        root.addView(panel, pl);

        root.setOnTouchListener(new View.OnTouchListener() {
            public boolean onTouch(View v, MotionEvent e) {
                if (e.getAction() == MotionEvent.ACTION_OUTSIDE) setOpen(false);
                return false;
            }
        });

        lp = new WindowManager.LayoutParams(WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.WRAP_CONTENT, WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_WATCH_OUTSIDE_TOUCH,
                PixelFormat.TRANSLUCENT);
        lp.gravity = Gravity.TOP | Gravity.LEFT;
        Point s = screen();
        lp.x = prefs(this).getBoolean("left", false) ? 0 : s.x - dp(52);
        bubbleY = clampY(prefs(this).getInt("y", s.y / 4), dp(52));
        lp.y = bubbleY;
        root.setAlpha(0.75f);
    }

    private ImageView key(int icon, String name) {
        ImageView v = new ImageView(this);
        v.setImageResource(icon);
        v.setContentDescription(name);
        v.setPadding(dp(13), dp(13), dp(13), dp(13));
        GradientDrawable mask = new GradientDrawable();
        mask.setShape(GradientDrawable.OVAL);
        mask.setColor(0xFFFFFFFF);
        v.setBackground(new RippleDrawable(ColorStateList.valueOf(0x55FFFFFF), null, mask));
        return v;
    }

    private int stream() {
        int m = audio.getMode();
        return m == AudioManager.MODE_IN_CALL || m == AudioManager.MODE_IN_COMMUNICATION
                ? AudioManager.STREAM_VOICE_CALL : AudioManager.STREAM_MUSIC;
    }

    private void adjust(int how) {
        try {
            audio.adjustStreamVolume(stream(), how, 0);
        } catch (SecurityException e) {
            // Do Not Disturb forbids the change
        }
        refresh();
        armClose();
    }

    private void refresh() {
        int st = stream(), min = audio.getStreamMinVolume(st), max = audio.getStreamMaxVolume(st);
        int v = audio.isStreamMute(st) ? 0 : audio.getStreamVolume(st);
        boolean silent = audio.isStreamMute(st) || v == 0;
        int pct = max > min ? Math.round(100f * Math.max(0, v - min) / (max - min)) : 0;
        level.setText(pct + "%");
        bubble.setImageResource(silent ? R.drawable.ic_mute : R.drawable.ic_speaker);
        muteKey.setImageResource(silent ? R.drawable.ic_speaker : R.drawable.ic_mute);
        muteKey.setContentDescription(silent ? "Unmute" : "Mute");
    }

    private void armClose() {
        handler.removeCallbacks(close);
        handler.postDelayed(close, CLOSE_MS);
    }

    private void setOpen(boolean on) {
        handler.removeCallbacks(close);
        if (root == null) return;
        if (on == open) { if (on) armClose(); return; }
        open = on;
        panel.setVisibility(on ? View.VISIBLE : View.GONE);
        root.setAlpha(on ? 1f : 0.75f);
        lp.y = on ? clampY(bubbleY, dp(52 + 6 + 52 * 3 + 26)) : bubbleY;
        wm.updateViewLayout(root, lp);
        if (on) { refresh(); armClose(); }
    }

    private int clampY(int y, int height) {
        return Math.max(dp(28), Math.min(y, screen().y - height - dp(48)));
    }

    /** To the nearer side, inside the screen. */
    private void snap() {
        Point s = screen();
        boolean left = lp.x + dp(26) < s.x / 2;
        lp.x = left ? 0 : s.x - dp(52);
        bubbleY = clampY(bubbleY, dp(52));
        lp.y = open ? clampY(bubbleY, dp(52 + 6 + 52 * 3 + 26)) : bubbleY;
        wm.updateViewLayout(root, lp);
        prefs(this).edit().putBoolean("left", left).putInt("y", bubbleY).apply();
    }

    private class Drag implements View.OnTouchListener {
        private float downX, downY;
        private int startX, startY;
        private boolean moved;

        @Override public boolean onTouch(View v, MotionEvent e) {
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    downX = e.getRawX(); downY = e.getRawY();
                    startX = lp.x; startY = lp.y;
                    moved = false;
                    return true;
                case MotionEvent.ACTION_MOVE:
                    float dx = e.getRawX() - downX, dy = e.getRawY() - downY;
                    if (!moved && Math.hypot(dx, dy) < ViewConfiguration.get(BubbleService.this).getScaledTouchSlop() * 1.5)
                        return true;
                    if (!moved && open) { setOpen(false); startY = bubbleY; }
                    moved = true;
                    Point s = screen();
                    lp.x = Math.max(0, Math.min(startX + (int) dx, s.x - dp(52)));
                    lp.y = bubbleY = clampY(startY + (int) dy, dp(52));
                    wm.updateViewLayout(root, lp);
                    return true;
                case MotionEvent.ACTION_UP:
                    if (moved) snap(); else v.performClick();
                    return true;
                case MotionEvent.ACTION_CANCEL:
                    if (moved) snap();
                    return true;
            }
            return false;
        }
    }

    /** Step at once, then keep stepping while held. */
    private class Hold implements View.OnTouchListener {
        private final int how;
        private final Runnable step = new Runnable() {
            public void run() { adjust(how); handler.postDelayed(this, 130); }
        };
        Hold(int how) { this.how = how; }

        @Override public boolean onTouch(View v, MotionEvent e) {
            int a = e.getActionMasked();
            if (a == MotionEvent.ACTION_DOWN) {
                v.setPressed(true);
                adjust(how);
                handler.postDelayed(step, 450);
            } else if (a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_CANCEL) {
                v.setPressed(false);
                handler.removeCallbacks(step);
            }
            return true;
        }
    }
}
