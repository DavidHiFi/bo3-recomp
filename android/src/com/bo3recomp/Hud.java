package com.bo3recomp;

import android.app.Activity;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.ViewGroup;

// The performance counter (top left) and the OPCIONES button (top right) over the game, drawn with Android's
// own graphics: smooth text on translucent rounded panels. Replaces the CPU-drawn bitmaps of
// runtime/src/gpu/overlay.cpp (which stop drawing once this reports the button's rectangle). The view takes
// no touches: the game surface gets them, and the native side tests the tap against the rectangle reported
// here (nativeButtonRect), so the button keeps working with the screen's touches.
public class Hud extends View {
    static native String nativeLines();
    static native boolean nativeReady();
    static native void nativeButtonRect(float x0, float y0, float x1, float y1);
    static native float[] nativeButtonPos();   // centre x, y (fraction of the screen) and 1 while the user is moving it
    static native void nativeSetButtonPos(float cx, float cy);

    static final int GREEN = Color.rgb(76, 196, 120), PANEL = Color.argb(150, 12, 14, 18);

    private final Paint panel = new Paint(Paint.ANTI_ALIAS_FLAG), stroke = new Paint(Paint.ANTI_ALIAS_FLAG),
        text = new Paint(Paint.ANTI_ALIAS_FLAG), label = new Paint(Paint.ANTI_ALIAS_FLAG), bar = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final float d;
    private String[] lines = new String[0];
    private final RectF btn = new RectF();
    private boolean attached, moving;
    private float cx = -1, cy = -1;   // gear centre (fraction of the screen), as the native side has it
    private final android.content.SharedPreferences prefs;

    private final Runnable poll = new Runnable() {
        @Override public void run() {
            try {
                String s = nativeLines();
                String[] l = s == null || s.isEmpty() ? new String[0] : s.split("\n");
                if (!java.util.Arrays.equals(l, lines)) { lines = l; invalidate(); }
            } catch (Throwable ignored) { }
            if (attached) ui.postDelayed(this, 250);
        }
    };

    private final Runnable posPoll = new Runnable() {
        @Override public void run() {
            try {
                float[] p = nativeButtonPos();
                if (p != null && p.length >= 3) {
                    boolean m = p[2] > 0.5f;
                    if (p[0] != cx || p[1] != cy || m != moving) {
                        boolean ended = moving && !m;
                        cx = p[0]; cy = p[1]; moving = m;
                        if (ended) prefs.edit().putFloat("gear_x", cx).putFloat("gear_y", cy).apply();
                        placeButton();
                        invalidate();
                    }
                }
            } catch (Throwable ignored) { }
            if (attached) ui.postDelayed(this, moving ? 16 : 80);
        }
    };

    Hud(Context c) {
        super(c);
        prefs = c.getSharedPreferences("hud", Context.MODE_PRIVATE);
        d = c.getResources().getDisplayMetrics().density;
        panel.setColor(PANEL);
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setColor(Color.argb(60, 255, 255, 255));
        stroke.setStrokeWidth(Math.max(1f, d));
        text.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
        text.setTextSize(12.5f * d);
        label.setTypeface(Typeface.DEFAULT_BOLD);
        label.setColor(Color.argb(235, 255, 255, 255));
        label.setLetterSpacing(0.09f);
        bar.setColor(Color.argb(235, 255, 255, 255));
        bar.setStrokeCap(Paint.Cap.ROUND);
    }

    // Adds the HUD over the game (main thread, once per activity).
    static void attach(Activity a) {
        Hud h = new Hud(a);
        a.addContentView(h, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
    }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        attached = true;
        ui.post(poll);
        ui.post(posPoll);
    }

    @Override protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        attached = false;
        ui.removeCallbacks(poll);
        ui.removeCallbacks(posPoll);
    }

    // the gear: a round button, centred on the saved (or default top right) spot
    private void placeButton() {
        int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0 || cx < 0) return;
        float bh = Math.max(40 * d, h * 0.085f), half = bh / 2;
        float x = Math.min(Math.max(cx * w, half), w - half), y = Math.min(Math.max(cy * h, half), h - half);
        btn.set(x - half, y - half, x + half, y + half);
    }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        super.onSizeChanged(w, h, ow, oh);
        if (w <= 0 || h <= 0) return;
        float bh = Math.max(40 * d, h * 0.085f), margin = Math.max(8 * d, h / 60f);
        try {
            // the default spot (top right) and the drawn size; the native side adds the touch margin and moves it with the finger
            nativeButtonRect((w - margin - bh) / w, margin / h, (w - margin) / w, (margin + bh) / h);
            float sx = prefs.getFloat("gear_x", -1), sy = prefs.getFloat("gear_y", -1);
            if (sx >= 0 && sy >= 0) nativeSetButtonPos(sx, sy);
            float[] p = nativeButtonPos();
            if (p != null && p.length >= 3) { cx = p[0]; cy = p[1]; }
        } catch (Throwable t) { android.util.Log.w("BO3", "hud: " + t); }
        placeButton();
    }

    @Override protected void onDraw(Canvas cv) {
        if (btn.isEmpty()) return;
        // the gear: a round translucent button with a cogwheel (hold + drag moves it; a green ring while it moves)
        float r = btn.width() / 2, x = btn.centerX(), y = btn.centerY();
        cv.drawCircle(x, y, r, panel);
        stroke.setColor(moving ? GREEN : Color.argb(60, 255, 255, 255));
        stroke.setStrokeWidth(moving ? Math.max(2f, 2.5f * d) : Math.max(1f, d));
        cv.drawCircle(x, y, r, stroke);
        bar.setStrokeWidth(Math.max(2f, r * 0.17f));
        for (int i = 0; i < 8; i++) {
            double a = i * Math.PI / 4;
            float c = (float) Math.cos(a), sn = (float) Math.sin(a);
            cv.drawLine(x + c * r * 0.5f, y + sn * r * 0.5f, x + c * r * 0.66f, y + sn * r * 0.66f, bar);
        }
        label.setColor(Color.argb(235, 255, 255, 255));
        cv.drawCircle(x, y, r * 0.5f, label);
        label.setColor(PANEL | 0xFF000000);
        cv.drawCircle(x, y, r * 0.2f, label);
        label.setColor(Color.argb(235, 255, 255, 255));

        if (lines.length == 0) return;
        float margin = Math.max(8 * d, getHeight() / 60f), padX = 10 * d, padY = 7 * d;
        float lh = text.getFontSpacing(), w = 0;
        for (String l : lines) w = Math.max(w, text.measureText(l));
        RectF box = new RectF(margin, margin, margin + w + padX * 2, margin + lh * lines.length + padY * 2 - (lh - text.getTextSize()) * 0.4f);
        cv.drawRoundRect(box, 12 * d, 12 * d, panel);
        cv.drawRoundRect(box, 12 * d, 12 * d, stroke);
        for (int i = 0; i < lines.length; i++) {
            text.setColor(i == 0 ? GREEN : Color.argb(225, 235, 238, 241));
            cv.drawText(lines[i], box.left + padX, box.top + padY + lh * (i + 1) - text.getFontMetrics().descent, text);
        }
    }
}
