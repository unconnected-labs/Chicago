package com.chicago.webfishing;

import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.DisplayMetrics;
import android.widget.RelativeLayout;
import org.libsdl.app.SDLActivity;

public class ChicagoActivity extends SDLActivity {
    // away this long (screen off, or another app in front) and it is closed
    private static final long AWAY_MS = 10 * 60 * 1000;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private boolean gaveUp;
    private final Runnable giveUp = () -> {
        gaveUp = true;
        finishAndRemoveTask();
    };

    @Override
    protected void onStart() {
        super.onStart();
        handler.removeCallbacks(giveUp);
    }

    @Override
    protected void onStop() {
        super.onStop();
        handler.postDelayed(giveUp, AWAY_MS);
    }

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "fmod", "main"};
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (mSurface != null) mSurface.setDefaultFocusHighlightEnabled(false);  // no outline round the game
        org.fmod.FMOD.init(this);
        drawSmaller();
    }

    // drawn 720 pixels high and scaled up by the screen
    private void drawSmaller() {
        DisplayMetrics screen = new DisplayMetrics();
        getWindowManager().getDefaultDisplay().getRealMetrics(screen);
        int wide = Math.max(screen.widthPixels, screen.heightPixels);
        int high = Math.min(screen.widthPixels, screen.heightPixels);
        // a phone with little memory (under 3 GB) draws 540 high
        android.app.ActivityManager.MemoryInfo memory = new android.app.ActivityManager.MemoryInfo();
        ((android.app.ActivityManager) getSystemService(ACTIVITY_SERVICE)).getMemoryInfo(memory);
        int lines = memory.totalMem < 3L << 30 ? 540 : 720;
        if (mSurface == null || high <= lines) return;
        int to = Math.round(wide * (float) lines / high);
        mSurface.getHolder().setFixedSize(to, lines);
        // a view of a fixed size measures itself by it unless told to fill
        mSurface.setLayoutParams(new RelativeLayout.LayoutParams(
                RelativeLayout.LayoutParams.MATCH_PARENT, RelativeLayout.LayoutParams.MATCH_PARENT));
        nativeSetenv("CHICAGO_TOUCH_SCALE", Float.toString((to - 1f) / (wide - 1f)));
    }

    @Override
    protected void onDestroy() {
        handler.removeCallbacks(giveUp);
        super.onDestroy();  // the game's thread is over by the end of this
        org.fmod.FMOD.close();
        if (gaveUp) System.exit(0);
    }
}
