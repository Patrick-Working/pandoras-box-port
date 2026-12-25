// HdService.java -- HDP1 (docs/PORT_HDPHONE.md): makes the HD pictures from the player's own disc files, in a process of its own (":hd"): it goes on while
// the phone is locked or another app is in front, and a failure there never takes the game with it. How it stands is in the file "hdwork", for the game.
package org.pbport.game;

import android.app.ActivityManager;
import android.app.AlarmManager;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.pm.ServiceInfo;
import android.content.res.AssetManager;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.os.Process;
import android.os.SystemClock;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;

public final class HdService extends Service {
    static final String START = "org.pbport.game.HD_START", STOP = "org.pbport.game.HD_STOP", LOOK = "org.pbport.game.HD_LOOK";
    // battery, tenths of a degree and percent: it waits from the first value on and goes on at the second: OnePlus ends an app by force only with the battery at 40
    private static final int HOT = 395, COOL = 380, LOW = 15, ENOUGH = 18;
    // Android's own word for the heat: from "critical" on it waits. (Not at "severe": a OnePlus 6T says that from the 85th second on and keeps saying it below 36 degrees)
    private static final int STOP_AT = 4;
    // the battery's degrees where the rests begin: none at 37, half as long as the step at 38, as long at 39, twice as long from 41 on. The phone finds its own balance
    private static final double WARM = 37, PER_REST = 2, MOST_REST = 2;
    // OnePlus ends an app by force that used about 11 % of all cores for five minutes in the background with the battery at 40 degrees; others have such guards too.
    // So the work keeps to less, on average: BACK, and while the game is in front FRONT (whether that guard spares an app in front is not known)
    private static final double BACK = .05, FRONT = .08;   // of all cores: .4 and .64 of a core of eight
    private static final int AGAIN = 2;                    // so often it goes on by itself without a picture made in between
    private static final int WORKS = 1, ENDED = 2;   // (notifications)

    private static native int run(AssetManager assets, String data, String out, int[] first, String[] only, String dump, boolean gui, boolean look, int tileSlow, int tileFast, int way);
    private static native void stop();
    private static native void pause(boolean on);
    private static native void ease(double warm);   // rests after each step so many times as long as it took
    private static native void thrift(double cores);   // processor cores on average, 0: as many as it likes
    private static native double cores();              // seconds of the processor used so far
    private static native double[] now();
    private static native String why();

    // ---- from the game's process
    static boolean start(Context c, String data, String out, int[] first, boolean gui, boolean again) {
        return begin(c, new Intent(c, HdService.class).setAction(START).putExtra("data", data).putExtra("out", out).putExtra("first", first).putExtra("gui", gui).putExtra("again", again));
    }

    // pictures came from a pack: only counts anew what is there
    static void look(Context c, String data, String out) {
        begin(c, new Intent(c, HdService.class).setAction(START).putExtra("data", data).putExtra("out", out).putExtra("look", true));
    }

    static boolean begin(Context c, Intent i) {
        try {
            if (Build.VERSION.SDK_INT >= 26) c.startForegroundService(i);
            else c.startService(i);
            return true;
        } catch (RuntimeException e) {   // (Android 12 and newer: not from the background)
            Log.w("pbhd", "not started: " + e);
            return false;
        }
    }

    static void end(Context c) {
        try {
            c.startService(new Intent(c, HdService.class).setAction(STOP));
        } catch (RuntimeException e) {
            Log.w("pbhd", "not stopped: " + e);
        }
    }

    // ---- the service
    private final Handler handler = new Handler(Looper.getMainLooper());
    private PowerManager.WakeLock awake;
    private boolean working, over;
    private String waits = "", shown = "";
    private File status;
    private boolean looks;                           // (nothing is made, nothing is told)
    private double warmth;
    private boolean gui;                    // (GUI: "Interface Only")
    private int ticks;
    private double used;
    private int made = -1;
    private int plantCrash;                          // (debug: ends hard after so many pictures)

    @Override
    public IBinder onBind(Intent i) { return null; }

    @Override
    public void onCreate() {
        super.onCreate();
        System.loadLibrary("pb_hd");
        awake = ((PowerManager) getSystemService(POWER_SERVICE)).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "pbport:hd");
        awake.setReferenceCounted(false);
        NotificationManager m = getSystemService(NotificationManager.class);
        if (Build.VERSION.SDK_INT >= 26) {
            NotificationChannel ch = new NotificationChannel("hd", "HD Textures", NotificationManager.IMPORTANCE_LOW);
            ch.setShowBadge(false);
            m.createNotificationChannel(ch);
        }
        m.cancel(ENDED);
    }

    @Override
    public int onStartCommand(Intent i, int flags, int id) {
        String what = i == null ? null : i.getAction();
        if (START.equals(what)) {
            show("Starting", 0, true);
            if (!working) work(i);
            return START_REDELIVER_INTENT;           // (Android ended the process for its memory: it begins again and goes on)
        }
        if (!working) {
            stopSelf();
            return START_NOT_STICKY;
        }
        if (STOP.equals(what)) {
            stop();
            finish("stopped", "");                   // (every finished picture is a whole file: nothing is waited for)
        } else tick();
        return START_REDELIVER_INTENT;
    }

    private void work(Intent i) {
        working = true;
        final String data = i.getStringExtra("data"), out = i.getStringExtra("out"), dump = i.getStringExtra("dump");
        final int[] first = i.getIntArrayExtra("first");
        final String[] only = i.getStringArrayExtra("only");
        final int slow = i.getIntExtra("slow", 200), fast = i.getIntExtra("fast", 200);
        looks = i.getBooleanExtra("look", false);
        gui = i.getBooleanExtra("gui", false);
        plantCrash = i.getIntExtra("crash", 0);
        status = new File(out, "hdwork");
        new File(out).mkdirs();
        // a start that never ended in order: the process crashed or was ended. Again and again without a picture made: on the processor, then not at all
        SharedPreferences p = getSharedPreferences("hd", MODE_PRIVATE);
        final int broken = p.getInt("open", 0);
        p.edit().putInt("open", broken + 1).commit();
        final int way = i.getIntExtra("way", broken >= 2 ? 1 : 0);
        if (i.getBooleanExtra("again", false) && broken > AGAIN) {   // (begun by the game, not by the player)
            finish("stopped", "");
            return;
        }
        if (broken >= 4 && !looks) {
            finish("failed", "it ended four times without a picture");
            return;
        }
        Log.i("pbhd", "start, " + broken + " broken before, way " + way);
        tick();
        new Thread(null, () -> {
            Process.setThreadPriority(Process.THREAD_PRIORITY_BACKGROUND);
            final int r = run(getAssets(), data, out, first, only, dump == null ? "" : dump, gui, looks, slow, fast, way);
            final String w = why();
            handler.post(() -> {
                if (looks) gui = (r & 4) != 0;
                ended(r & 3, w);
            });
        }, "hd", 8 << 20).start();
    }

    private void ended(int r, String w) {
        finish(r == 0 ? "done" : r == 1 ? "stopped" : r == 2 ? "noroom" : "failed", w);
    }

    private final Runnable next = this::tick;

    private void tick() {
        if (!working || over) return;
        handler.removeCallbacks(next);
        String w = looks ? "" : reasonToWait();
        if (!w.equals(waits)) {
            Log.i("pbhd", w.isEmpty() ? "goes on" : "waits: " + w);
            waits = w;
        }
        pause(!w.isEmpty());
        ease(warmth);
        thrift(Math.max(.25, (inFront() ? FRONT : BACK) * Runtime.getRuntime().availableProcessors()));
        if (++ticks % 300 == 0) {
            Log.i("pbhd", String.format(java.util.Locale.ROOT, "processor: %.1f %% of all cores in five minutes", (cores() - used) / 3 / Runtime.getRuntime().availableProcessors()));
            used = cores();
        }
        double[] n = now();
        write(w.isEmpty() ? "work" : "wait", n, w);
        if (made >= 0 && (int) n[2] > made) getSharedPreferences("hd", MODE_PRIVATE).edit().putInt("open", 1).commit();
        if (plantCrash > 0 && (int) n[2] >= plantCrash && made >= 0) Process.sendSignal(Process.myPid(), 11);
        made = (int) n[2];
        show(!w.isEmpty() ? w : n[3] > 0 && n[1] > 0 ? "about " + time(n[1]) + " left" : "Starting", n[0], false);
        if (w.isEmpty()) {
            awake.acquire(60000);                    // (renewed every second; should this program hang, it ends by itself)
            handler.postDelayed(next, 1000);
        } else {
            // the phone may sleep: it is woken to look again
            if (awake.isHeld()) awake.release();
            handler.postDelayed(next, 5000);
            ((AlarmManager) getSystemService(ALARM_SERVICE)).setAndAllowWhileIdle(AlarmManager.ELAPSED_REALTIME_WAKEUP, SystemClock.elapsedRealtime() + 120000, look());
        }
    }

    private PendingIntent look() {
        return PendingIntent.getService(this, 2, new Intent(this, HdService.class).setAction(LOOK), PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
    }

    private boolean inFront() {
        java.util.List<ActivityManager.RunningAppProcessInfo> l = ((ActivityManager) getSystemService(ACTIVITY_SERVICE)).getRunningAppProcesses();   // (only this app's own)
        if (l != null) for (ActivityManager.RunningAppProcessInfo p : l) if (p.processName.equals(getPackageName())) return p.importance <= ActivityManager.RunningAppProcessInfo.IMPORTANCE_FOREGROUND;
        return false;
    }

    private String reasonToWait() {
        Intent b = registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        int warm = b == null ? 0 : b.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0), full = b == null ? 100 : b.getIntExtra(BatteryManager.EXTRA_LEVEL, 100) * 100 / Math.max(1, b.getIntExtra(BatteryManager.EXTRA_SCALE, 100));
        boolean plugged = b != null && b.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0;
        int state = Build.VERSION.SDK_INT >= 29 ? ((PowerManager) getSystemService(POWER_SERVICE)).getCurrentThermalStatus() : 0;
        boolean hot = waits.startsWith("Too"), low = waits.startsWith("Battery");
        if ((getApplicationInfo().flags & android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0) {   // (a test's values: files/hdplant, "temperature level plugged state")
            File f = new File(getFilesDir(), "hdplant");
            if (f.exists()) try (java.util.Scanner s = new java.util.Scanner(f)) {
                warm = s.nextInt();
                full = s.nextInt();
                plugged = s.nextInt() != 0;
                state = s.nextInt();
            } catch (IOException | RuntimeException e) {
                Log.w("pbhd", "hdplant: " + e);
            }
        }
        double rest = Math.max(0, Math.min(MOST_REST, (warm / 10.0 - WARM) / PER_REST));
        if (Math.abs(rest - warmth) >= .25 || (rest == 0) != (warmth == 0)) Log.i("pbhd", String.format(java.util.Locale.ROOT, "battery %.1f, state %d: rests %.2f of a step", warm / 10.0, state, rest));
        warmth = rest;
        if (warm >= (hot ? COOL : HOT) || state >= (STOP_AT)) return "Too warm: goes on when the phone is cooler.";
        if (!plugged && full < (low ? ENOUGH : LOW)) return "Battery low: goes on at the charger.";
        return "";
    }

    static String time(double s) {
        int m = (int) Math.ceil(s / 60);
        return m < 60 ? m + (m == 1 ? " minute" : " minutes") : m / 60 + " h " + m % 60 + " min";
    }

    private void write(String state, double[] n, String text) {
        String s = String.format(java.util.Locale.ROOT, "%s %.5f %.0f %d %d %d %s\n%s\n", state, n[0], n[1], (int) n[2], (int) n[3], System.currentTimeMillis() / 1000, gui ? "interface" : "everything", text);
        File f = new File(status.getPath() + ".new");
        try (FileOutputStream o = new FileOutputStream(f)) {
            o.write(s.getBytes("UTF-8"));
        } catch (IOException e) {
            return;
        }
        f.renameTo(status);
    }

    private Notification.Builder note(String title) {
        Notification.Builder b = Build.VERSION.SDK_INT >= 26 ? new Notification.Builder(this, "hd") : new Notification.Builder(this);
        Intent open = new Intent(this, GameActivity.class).setAction(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        return b.setSmallIcon(R.drawable.ic_hd).setContentTitle(title).setOnlyAlertOnce(true).setShowWhen(false)
            .setContentIntent(PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_IMMUTABLE));
    }

    private void show(String text, double share, boolean must) {
        int percent = (int) (share * 100);
        String all = percent + " " + text;
        if (!must && all.equals(shown)) return;
        shown = all;
        PendingIntent halt = PendingIntent.getService(this, 1, new Intent(this, HdService.class).setAction(STOP), PendingIntent.FLAG_IMMUTABLE);
        Notification n = note((gui ? "HD Interface: " : "HD Textures: ") + percent + " %").setContentText(text).setProgress(1000, (int) (share * 1000), false).setOngoing(true)
            .addAction(new Notification.Action.Builder(null, "Stop", halt).build()).build();
        if (Build.VERSION.SDK_INT >= 29) startForeground(WORKS, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
        else startForeground(WORKS, n);
    }

    private void finish(String state, String text) {
        if (over) return;
        over = true;
        Log.i("pbhd", "finish: " + state + " " + text);
        write(state, now(), text);
        getSharedPreferences("hd", MODE_PRIVATE).edit().putInt("open", looks ? getSharedPreferences("hd", MODE_PRIVATE).getInt("open", 1) - 1 : 0).commit();
        ((AlarmManager) getSystemService(ALARM_SERVICE)).cancel(look());
        if (awake.isHeld()) awake.release();
        stopForeground(true);
        if (!state.equals("stopped") && !looks)
            getSystemService(NotificationManager.class).notify(ENDED, note(state.equals("done") ? (gui ? "The HD Interface is finished" : "HD Textures are finished") : "HD Textures: not finished").setAutoCancel(true)
                .setContentText(state.equals("done") ? "The game uses them at once." : state.equals("noroom") ? "There is not enough free space on the phone." : "Something went wrong. Start it again in the game's menu.").build());
        stopSelf();
        handler.postDelayed(() -> Process.killProcess(Process.myPid()), 400);   // (a step of the graphics chip may still run; its memory goes with the process)
    }

    @Override
    public void onDestroy() {
        super.onDestroy();
        if (working && !over) Process.killProcess(Process.myPid());   // (ended from outside: the work must not go on without its notification)
    }

    // Android 15: this kind of service may work six hours a day
    @Override
    public void onTimeout(int id, int type) {
        stop();
        finish("stopped", "");
    }
}
