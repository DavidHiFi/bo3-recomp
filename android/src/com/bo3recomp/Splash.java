package com.bo3recomp;

import android.app.Activity;
import android.content.Context;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

// The loading screen over the game: from the start of the game's activity until it presents its first frames
// (Hud.nativeReady), instead of a black screen for the seconds the game takes to load. Fades out; gives up
// after a minute so it can never cover a running game.
public class Splash extends FrameLayout {
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final long start = System.currentTimeMillis();
    private boolean closing;
    private final TextView hint;

    private final Runnable tick = new Runnable() {
        @Override public void run() {
            if (closing) return;
            bringToFront();   // (above the on-screen controller the game adds meanwhile)
            boolean ready = false;
            try { ready = Hud.nativeReady(); } catch (Throwable ignored) { }
            long t = System.currentTimeMillis() - start;
            if (ready && t > 1200 || t > 60000) { close(); return; }
            hint.setText(t < 8000 ? "Cargando..." : t < 25000 ? "Cargando... la primera vez tarda más" : "Cargando... un momento más");
            ui.postDelayed(this, 200);
        }
    };

    Splash(Context c, String mode) {
        super(c);
        float d = c.getResources().getDisplayMetrics().density;
        setBackground(new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, new int[] { Color.rgb(38, 22, 12), Color.rgb(14, 13, 15), Color.rgb(8, 9, 11) }));
        setClickable(true);   // (the loading screen takes the touches)
        LinearLayout col = new LinearLayout(c);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setGravity(Gravity.CENTER);
        ImageView icon = new ImageView(c);
        icon.setImageResource("mp".equals(mode) ? R.mipmap.ic_mp : R.mipmap.ic_zm);
        col.addView(icon, new LinearLayout.LayoutParams((int) (96 * d), (int) (96 * d)));
        TextView title = new TextView(c);
        title.setText("BO3 Recomp");
        title.setTextColor(Color.WHITE);
        title.setTextSize(24);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setPadding(0, (int) (14 * d), 0, 0);
        title.setGravity(Gravity.CENTER);
        col.addView(title, new LinearLayout.LayoutParams(-1, -2));
        TextView sub = new TextView(c);
        sub.setText("mp".equals(mode) ? "Multijugador" : "Zombies");
        sub.setTextColor(OptionsPanel.ACCENT);
        sub.setTextSize(16);
        sub.setTypeface(Typeface.DEFAULT_BOLD);
        sub.setGravity(Gravity.CENTER);
        col.addView(sub, new LinearLayout.LayoutParams(-1, -2));
        ProgressBar bar = new ProgressBar(c, null, android.R.attr.progressBarStyleHorizontal);
        bar.setIndeterminate(true);
        bar.getIndeterminateDrawable().setTint(OptionsPanel.ACCENT);
        LinearLayout.LayoutParams bp = new LinearLayout.LayoutParams((int) (200 * d), (int) (6 * d));
        bp.topMargin = (int) (22 * d);
        col.addView(bar, bp);
        hint = new TextView(c);
        hint.setText("Cargando...");
        hint.setTextColor(OptionsPanel.SUB);
        hint.setTextSize(13);
        hint.setPadding(0, (int) (10 * d), 0, 0);
        hint.setGravity(Gravity.CENTER);
        col.addView(hint, new LinearLayout.LayoutParams(-1, -2));
        addView(col, new FrameLayout.LayoutParams((int) (260 * d), -2, Gravity.CENTER));
    }

    static void attach(Activity a, String mode) {
        Splash s = new Splash(a, mode);
        a.addContentView(s, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        s.ui.post(s.tick);
    }

    private void close() {
        closing = true;
        animate().alpha(0f).setDuration(450).withEndAction(() -> {
            ViewGroup p = (ViewGroup) getParent();
            if (p != null) p.removeView(this);
        }).start();
    }
}
