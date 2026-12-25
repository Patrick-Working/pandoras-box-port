// GameActivity.java -- AND1 (docs/PORT_ANDROID.md): SDL's activity with this program's libraries, always landscape (both ways) and full screen
package org.pbport.game;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;

import android.graphics.Insets;
import android.os.Build;
import android.os.Bundle;
import android.view.SurfaceHolder;
import android.view.View;
import android.view.WindowInsets;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

public class GameActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "main"};   // (libpb_video.so is loaded by the program itself)
    }

    @Override
    protected String[] getArguments() {
        // only a test build takes more from outside: adb shell am start -n org.pbport.game/.GameActivity --es args "--iso /path"
        String more = null;
        if ((getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0 && getIntent() != null) more = getIntent().getStringExtra("args");
        return (more == null || more.isEmpty() ? "--fullscreen" : "--fullscreen " + more).split(" ");
    }

    // HDP1: the button Start (any thread). Android 13 and newer ask the player whether the notification may be shown; the work goes on without it, too
    static boolean hdStart(Activity a, String data, String out, int[] first, boolean gui, boolean again) {
        if (Build.VERSION.SDK_INT >= 33 && a.checkSelfPermission("android.permission.POST_NOTIFICATIONS") != PackageManager.PERMISSION_GRANTED)
            a.runOnUiThread(() -> a.requestPermissions(new String[] {"android.permission.POST_NOTIFICATIONS"}, 77));
        return HdService.start(a, data, out, first, gui, again);
    }

    // HDP1: a test build's own run of HdService: --es hd OUT (a folder in the app's own), with --es hd_only, hd_dump, --ei hd_slow, hd_fast, hd_way, hd_crash
    private void testHd(Intent i) {
        if (i == null || i.getStringExtra("hd") == null || (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) == 0) return;
        String files = getFilesDir().getPath(), only = i.getStringExtra("hd_only"), dump = i.getStringExtra("hd_dump");
        if (i.getStringExtra("hd").equals("stop")) { HdService.end(this); return; }
        Intent s = new Intent(this, HdService.class).setAction(HdService.START).putExtra("data", files + "/disc/DATA").putExtra("out", new java.io.File(files, i.getStringExtra("hd")).getPath());
        if (only != null) s.putExtra("only", only.split(","));
        if (dump != null) s.putExtra("dump", new java.io.File(files, dump).getPath());
        s.putExtra("gui", i.getBooleanExtra("hd_gui", false));
        for (String n : new String[] {"slow", "fast", "way", "crash"}) if (i.hasExtra("hd_" + n)) s.putExtra(n, i.getIntExtra("hd_" + n, 0));
        HdService.begin(this, s);
    }

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        testHd(getIntent());
    }

    @Override
    protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        testHd(i);
    }

    // The native part runs once per process. SDL leaves the process alive after the game has ended, and the next start would then only end that process
    // (SDLActivity.onCreate, "activity finished"): the player would have to tap the icon twice. So the process ends with the activity.
    @Override
    protected void onDestroy() {
        super.onDestroy();   // (tells the game to end and waits a second for it)
        try {
            if (mSDLThread != null) mSDLThread.join(3000);   // (it may still be writing)
        } catch (InterruptedException e) {
            // ends anyway
        }
        System.exit(0);
    }

    // TCH2 (docs/PORT_ANDROID.md): what SDL calls the safe area is here the screen without the camera's cut-out and nothing else. SDL would take off the
    // borders for the system's own swipes too: wide strips of a phone's screen, though a game may well show something there. The program lays the
    // view out beside the cut-out (SDL_GetWindowSafeArea, sdl_wide.cpp).
    private static class GameSurface extends SDLSurface {
        GameSurface(Context context) {
            super(context);
            setDefaultFocusHighlightEnabled(false);   // (Android draws a thin line round the whole view after a key was used)
        }

        @Override
        public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
            if (Build.VERSION.SDK_INT < 30) return super.onApplyWindowInsets(v, insets);   // (there Android itself keeps the window beside the cut-out)
            super.onApplyWindowInsets(v, new WindowInsets.Builder(insets)
                .setInsets(WindowInsets.Type.systemBars(), Insets.NONE)
                .setInsets(WindowInsets.Type.systemGestures(), Insets.NONE)
                .setInsets(WindowInsets.Type.mandatorySystemGestures(), Insets.NONE)
                .setInsets(WindowInsets.Type.tappableElement(), Insets.NONE)
                .build());
            return insets;
        }

        // (SDL forgets the insets whenever it sets the window to full screen, and Android tells them again only when they change: asked for)
        @Override
        public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
            super.surfaceChanged(holder, format, width, height);
            requestApplyInsets();
            postDelayed(this::requestApplyInsets, 1000);
        }
    }

    @Override
    protected SDLSurface createSDLSurface(Context context) {
        return new GameSurface(context);
    }

    // SDL would let a resizable window turn upright
    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }
}
