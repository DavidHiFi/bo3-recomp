package com.bo3recomp;

import android.content.Intent;
import android.os.Bundle;

import org.libsdl.app.SDLActivity;

// Runs libbo3_mp.so (SDL is linked into it); game data in the app's external files folder.
// Before the game: the installer if not installed yet, the video driver choice if the last run never
// showed a picture (GameStart).
public class MultiplayerActivity extends SDLActivity {
    boolean redirected;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        Intent go = GameStart.check(this, "mp");
        if (go != null) {
            redirected = true;
            startActivity(go);
            finish();
        } else { Hud.attach(this); Splash.attach(this, "mp"); Stats.started(this, "mp"); }
    }

    // any touch shows the on-screen controller again (VirtualPad: it fades out when idle)
    @Override
    public boolean dispatchTouchEvent(android.view.MotionEvent e) {
        VirtualPad.touched();
        return super.dispatchTouchEvent(e);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (!redirected) Stats.resumed();
    }

    @Override
    protected void onPause() {
        super.onPause();
        if (!redirected) Stats.paused(this, "mp");
    }

    // called from the runtime (XamLoaderLaunchTitle): the game asked for the other executable
    public void switchTo(String mode) {
        startActivity(new Intent(this, GameStart.activityFor(mode)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (redirected) GameStart.exitWhenDone();
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "bo3_mp" };
    }
}
