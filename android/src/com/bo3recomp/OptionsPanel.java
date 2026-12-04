package com.bo3recomp;

import android.app.Activity;
import android.app.Dialog;
import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.drawable.RippleDrawable;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.concurrent.CountDownLatch;

import org.libsdl.app.SDL;

// The in-game options on Android (OPCIONES button / F1 -> runtime/src/video_options.cpp): a panel in the
// look of the installer instead of the system's message boxes. The calling (native) thread waits; the
// result goes back as { render scale, FPS counter, FPS limit, on-screen controller 0/1 } and the native
// side applies it. Video driver and error reports are saved here directly (GpuSettings / LogUpload files).
public class OptionsPanel {
    // the installer's look (InstallerActivity)
    static final int BG = Color.rgb(11, 13, 16), CARD = Color.rgb(24, 27, 32), LINE = Color.rgb(44, 49, 57),
        TEXT = Color.rgb(236, 238, 241), SUB = Color.rgb(150, 156, 165), ACCENT = Color.rgb(242, 107, 29),
        CHIP = Color.rgb(36, 40, 47), OK = Color.rgb(76, 196, 120);

    static final float[] SCALES = { 0.25f, 0.35f, 0.5f, 0.75f, 1f };   // the same in every port
    static final String[] OVERLAYS = { "Off", "FPS", "Detailed" };
    static final int[] LIMITS = { 30, 60, 120, 144, 165, 240 };
    static final String[] DRIVERS = { GpuSettings.AUTO, GpuSettings.TURNIP, GpuSettings.STOCK };
    static final String[] DRIVER_NAMES = { "Automatic", "Turnip", "Phone's" };

    public static float[] show(final float scale, final int overlay, final int limit, final boolean pad, final int online,
                               final int shadows, final boolean lite, final int fsr, final int lod) {
        final Context ctx = SDL.getContext();
        if (!(ctx instanceof Activity)) return null;
        final Activity act = (Activity) ctx;
        final float[] result = { scale, overlay, limit, pad ? 1 : 0, shadows, lite ? 1 : 0, fsr, lod };
        final CountDownLatch done = new CountDownLatch(1);
        new Handler(Looper.getMainLooper()).post(() -> {
            try {
                new OptionsPanel(act, result).open(online, done);
            } catch (Throwable t) {
                android.util.Log.w("BO3", "options panel: " + t);
                done.countDown();
            }
        });
        try { done.await(); } catch (InterruptedException e) { return null; }
        return result;
    }

    final Activity a;
    final float[] r;
    final float d;
    int lang;
    static final int GLASS_TINT = Color.argb(150, 16, 20, 28);

    OptionsPanel(Activity a, float[] r) {
        this.a = a;
        this.r = r;
        d = a.getResources().getDisplayMetrics().density;
        lang = LauncherActivity.langOf(a);
    }

    int dp(float v) { return Math.round(v * d); }
    String t(String en) { return LauncherActivity.tr(lang, en); }

    // liquid glass: a translucent tinted body, a soft sheen from the top, a light border and a specular line along the top edge
    static class GlassDrawable extends Drawable {
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        final float rad, stroke, strength;
        final boolean mark;
        GlassDrawable(float rad, float stroke, float strength, boolean mark) { this.rad = rad; this.stroke = stroke; this.strength = strength; this.mark = mark; }
        @Override public void draw(Canvas c) {
            RectF b = new RectF(getBounds());
            Path clip = new Path();
            clip.addRoundRect(b, rad, rad, Path.Direction.CW);
            p.setStyle(Paint.Style.FILL);
            p.setShader(null);
            p.setColor(Color.argb((int) (190 * strength), 14, 18, 26));
            c.drawRoundRect(b, rad, rad, p);
            c.save();
            c.clipPath(clip);
            p.setShader(new LinearGradient(0, b.top, 0, b.top + Math.min(b.height() * 0.6f, stroke * 90), Color.argb((int) (58 * strength), 255, 255, 255), Color.argb(0, 255, 255, 255), Shader.TileMode.CLAMP));
            c.drawRect(b, p);
            p.setShader(null);
            c.restore();
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(stroke);
            p.setColor(Color.argb((int) (100 * Math.min(strength, 1.4f)), 255, 255, 255));
            RectF in = new RectF(b); in.inset(stroke / 2, stroke / 2);
            c.drawRoundRect(in, rad, rad, p);
            p.setShader(new LinearGradient(b.left + rad, 0, b.right - rad, 0, new int[] { Color.argb(0, 255, 255, 255), Color.argb((int) (170 * strength), 255, 255, 255), Color.argb(0, 255, 255, 255) }, null, Shader.TileMode.CLAMP));
            p.setStrokeWidth(stroke * 1.4f);
            c.drawLine(b.left + rad, b.top + stroke, b.right - rad, b.top + stroke, p);
            p.setShader(null);
            if (mark) { p.setStyle(Paint.Style.FILL); p.setColor(Color.rgb(255, 104, 24)); c.drawRect(b.left + rad * 0.5f, b.top, b.left + rad * 0.5f + stroke * 36, b.top + stroke * 3, p); }
        }
        @Override public void setAlpha(int al) { }
        @Override public void setColorFilter(ColorFilter f) { }
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }

    GradientDrawable round(int color, float radius, int stroke) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(color);
        g.setCornerRadius(dp(radius));
        if (stroke != 0) g.setStroke(dp(1), stroke);
        return g;
    }

    TextView text(String s, float size, int color, boolean bold) {
        TextView tv = new TextView(a);
        tv.setText(s);
        tv.setTextSize(size);
        tv.setTextColor(color);
        if (bold) tv.setTypeface(Typeface.DEFAULT_BOLD);
        return tv;
    }

    interface Pick { void on(int i); }

    // a row of chips sharing the row's width, one selected (translucent chips, the selected one in orange)
    View chips(String[] labels, String[] subs, int selected, Pick pick) {
        LinearLayout row = new LinearLayout(a);
        row.setOrientation(LinearLayout.HORIZONTAL);
        final TextView[] cs = new TextView[labels.length];
        for (int i = 0; i < labels.length; i++) {
            final int k = i;
            TextView c = text(subs == null ? labels[i] : labels[i] + "\n" + subs[i], subs == null ? 14 : 13, TEXT, true);
            c.setGravity(Gravity.CENTER);
            c.setSingleLine(false);
            c.setPadding(dp(4), dp(subs == null ? 9 : 7), dp(4), dp(subs == null ? 9 : 7));
            c.setLineSpacing(0, 1.05f);
            c.setOnClickListener(v -> {
                for (int j = 0; j < cs.length; j++) mark(cs[j], j == k);
                pick.on(k);
            });
            cs[i] = c;
            mark(c, i == selected);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            if (i < labels.length - 1) lp.rightMargin = dp(6);
            row.addView(c, lp);
        }
        return row;
    }

    void mark(TextView c, boolean on) {
        GradientDrawable shape = on ? round(Color.argb(235, 255, 104, 24), 20, 0) : round(Color.argb(40, 255, 255, 255), 20, Color.argb(70, 255, 255, 255));
        c.setBackground(new RippleDrawable(ColorStateList.valueOf(Color.argb(70, 255, 255, 255)), shape, round(Color.WHITE, 20, 0)));
        c.setTextColor(on ? Color.WHITE : TEXT);
    }

    LinearLayout section(LinearLayout parent, String title, String hint) {
        LinearLayout s = new LinearLayout(a);
        s.setOrientation(LinearLayout.VERTICAL);
        s.setPadding(dp(16), dp(14), dp(16), dp(14));
        s.setBackground(new GlassDrawable(dp(14), dp(1), 0.7f, false));
        s.addView(text(title, 16, TEXT, true));
        if (hint != null) {
            TextView h = text(hint, 13, SUB, false);
            h.setPadding(0, dp(2), 0, 0);
            s.addView(h);
        }
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(8);
        parent.addView(s, lp);
        return s;
    }

    void addSpaced(LinearLayout s, View v) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(10);
        s.addView(v, lp);
    }

    // a pill switch drawn here (the system Switch looks different on every phone); its value lives in flag[0] so it survives a tab change
    class Toggle extends android.widget.FrameLayout {
        final boolean[] flag;
        final View knob = new View(a);
        Toggle(boolean[] f) {
            super(a);
            flag = f;
            GradientDrawable k = new GradientDrawable();
            k.setShape(GradientDrawable.OVAL);
            k.setColor(Color.WHITE);
            knob.setBackground(k);
            LayoutParams lp = new LayoutParams(dp(24), dp(24));
            lp.gravity = Gravity.CENTER_VERTICAL;
            lp.leftMargin = lp.rightMargin = dp(3);
            addView(knob, lp);
            setOnClickListener(v -> { flag[0] = !flag[0]; set(flag[0]); });
            set(flag[0]);
        }
        void set(boolean on) {
            setBackground(round(on ? Color.argb(235, 255, 104, 24) : Color.argb(90, 255, 255, 255), 15, 0));
            LayoutParams lp = (LayoutParams) knob.getLayoutParams();
            lp.gravity = Gravity.CENTER_VERTICAL | (on ? Gravity.END : Gravity.START);
            knob.setLayoutParams(lp);
        }
    }

    void toggle(LinearLayout parent, String title, String hint, boolean[] flag) {
        LinearLayout s = section(parent, title, hint);
        s.removeAllViews();
        LinearLayout row = new LinearLayout(a);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout tx = new LinearLayout(a);
        tx.setOrientation(LinearLayout.VERTICAL);
        tx.addView(text(title, 16, TEXT, true));
        if (hint != null) tx.addView(text(hint, 13, SUB, false));
        row.addView(tx, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        Toggle sw = new Toggle(flag);
        row.addView(sw, new LinearLayout.LayoutParams(dp(52), dp(30)));
        row.setOnClickListener(v -> sw.performClick());
        s.addView(row);
    }

    static String res(float sc) { return Math.round(1280 * sc) + "×" + Math.round(720 * sc); }

    void open(int online, CountDownLatch done) {
        // a translucent window over the game, not the whole screen: the game behind it is dimmed and (Android 12+) blurred
        final Dialog dlg = new Dialog(a, android.R.style.Theme_DeviceDefault_Dialog_NoActionBar);
        boolean mp = a instanceof MultiplayerActivity;
        android.util.DisplayMetrics dm = a.getResources().getDisplayMetrics();
        boolean wide = dm.widthPixels / d >= 700;
        final int[] tab = { 0 };
        // state that must survive switching tabs
        final boolean[] lite = { r[5] != 0 }, padOn = { r[3] != 0 };
        final int[] pad = { VirtualPad.layoutChoice(a), VirtualPad.sensChoice(a), VirtualPad.opacityChoice(a) };
        final boolean[] editPad = { false };
        final int[] drv = { 0 };
        String curDrv = GpuSettings.choice(a);
        for (int i = 0; i < DRIVERS.length; i++) if (DRIVERS[i].equals(curDrv)) drv[0] = i;
        Boolean consent = LogUpload.consent(a);
        final boolean[] logs = { consent == null || consent };

        LinearLayout panel = new LinearLayout(a);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackground(new GlassDrawable(dp(24), dp(1), 1f, true));
        panel.setPadding(dp(18), dp(wide ? 12 : 18), dp(18), dp(14));

        // title row: OPTIONS, the mode, online players
        LinearLayout head = new LinearLayout(a);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout ht = new LinearLayout(a);
        ht.setOrientation(LinearLayout.VERTICAL);
        TextView kicker = text(mp ? "BO3 RECOMP · " + t("MULTIPLAYER") : "BO3 RECOMP · ZOMBIES", 11, Color.rgb(255, 150, 70), true);
        kicker.setLetterSpacing(0.12f);
        ht.addView(kicker);
        TextView title = text(t("OPTIONS"), wide ? 24 : 26, Color.WHITE, true);
        ht.addView(title);
        head.addView(ht, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        TextView on = text(online >= 0 ? "●  " + online + " online" : "●  " + t("offline"), 13, online >= 0 ? OK : SUB, true);
        on.setPadding(dp(12), dp(6), dp(12), dp(6));
        on.setBackground(round(Color.argb(60, 255, 255, 255), 14, 0));
        head.addView(on);
        panel.addView(head);

        // the section strip (the game menu's: the active one in orange)
        final String[] tabKeys = { "VIDEO", "PERFORMANCE", "CONTROLS", "SYSTEM" };
        final LinearLayout strip = new LinearLayout(a);
        strip.setOrientation(LinearLayout.HORIZONTAL);
        strip.setBackground(round(Color.argb(110, 0, 0, 0), 4, Color.argb(50, 255, 255, 255)));
        LinearLayout.LayoutParams stl = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        stl.topMargin = dp(10);
        panel.addView(strip, stl);

        final ScrollView sv = new ScrollView(a);
        sv.setVerticalScrollBarEnabled(false);
        final LinearLayout bodyHolder = new LinearLayout(a);
        bodyHolder.setOrientation(LinearLayout.VERTICAL);
        sv.addView(bodyHolder);
        LinearLayout.LayoutParams sp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f);
        sp.topMargin = dp(4);
        panel.addView(sv, sp);

        final Runnable[] rebuild = new Runnable[1];
        rebuild[0] = () -> {
            strip.removeAllViews();
            for (int i = 0; i < tabKeys.length; i++) {
                final int k = i;
                TextView tv = text(t(tabKeys[i]), 13, i == tab[0] ? Color.WHITE : Color.rgb(200, 205, 214), true);
                tv.setGravity(Gravity.CENTER);
                tv.setPadding(dp(6), dp(10), dp(6), dp(10));
                if (i == tab[0]) tv.setBackground(round(Color.argb(240, 255, 104, 24), 3, 0));
                tv.setOnClickListener(v -> { tab[0] = k; rebuild[0].run(); });
                strip.addView(tv, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            }
            bodyHolder.removeAllViews();
            sv.scrollTo(0, 0);
            LinearLayout cols = new LinearLayout(a);
            cols.setOrientation(wide ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
            LinearLayout c1 = new LinearLayout(a), c2 = new LinearLayout(a);
            c1.setOrientation(LinearLayout.VERTICAL);
            c2.setOrientation(LinearLayout.VERTICAL);
            if (wide) {
                LinearLayout.LayoutParams cl = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                cl.rightMargin = dp(10);
                cols.addView(c1, cl);
                cols.addView(c2, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            } else { cols.addView(c1); cols.addView(c2); }
            bodyHolder.addView(cols);
            switch (tab[0]) {
                case 0: {
                    int scaleSel = -1;
                    for (int i = 0; i < SCALES.length; i++) if (Math.abs(SCALES[i] - r[0]) < 0.01f) scaleSel = i;
                    String[] sl = new String[SCALES.length], ss = new String[SCALES.length];
                    for (int i = 0; i < SCALES.length; i++) { sl[i] = Math.round(SCALES[i] * 100) + "%"; ss[i] = res(SCALES[i]); }
                    LinearLayout s1 = section(c1, t("Internal resolution"), t("Lower = more FPS. 100% is the console's."));
                    addSpaced(s1, chips(sl, ss, scaleSel, i -> r[0] = SCALES[i]));
                    int limSel = -1;
                    String[] ll = new String[LIMITS.length];
                    for (int i = 0; i < LIMITS.length; i++) { ll[i] = String.valueOf(LIMITS[i]); if (LIMITS[i] == (int) r[2]) limSel = i; }
                    LinearLayout s3 = section(c2, t("FPS limit"), t("The game's speed does not change."));
                    addSpaced(s3, chips(ll, null, limSel, i -> r[2] = LIMITS[i]));
                    break;
                }
                case 1: {
                    String[] ov = new String[OVERLAYS.length];
                    for (int i = 0; i < ov.length; i++) ov[i] = t(OVERLAYS[i]);
                    LinearLayout s2 = section(c1, t("FPS counter"), null);
                    addSpaced(s2, chips(ov, null, Math.max(0, Math.min(2, (int) r[1])), i -> r[1] = i));
                    LinearLayout s5 = section(c1, t("Shadows"), t("High: full resolution. Low: more FPS."));
                    addSpaced(s5, chips(new String[] { t("Low"), t("High") }, null, r[4] != 0 ? 1 : 0, i -> r[4] = i));
                    toggle(c2, t("Light shaders"), t("More FPS on weak GPUs; some effects may show dots. At the next game start"), lite);
                    LinearLayout s7 = section(c2, t("Distant models"), t("Simplified: far objects use their low-detail versions sooner (fewer vertices, a bit more FPS)."));
                    addSpaced(s7, chips(new String[] { t("Normal"), t("Simplified") }, null, r[7] != 0 ? 1 : 0, i -> r[7] = i));
                    break;
                }
                case 2: {
                    toggle(c1, t("Virtual controller"), t("On-screen controls to play without a controller"), padOn);
                    LinearLayout s6 = section(c2, t("Controls layout"), t("Competitive: the left half moves, the right half aims by swiping."));
                    addSpaced(s6, chips(new String[] { t("Classic"), t("Competitive"), t("Custom") }, null, pad[0], i -> pad[0] = i));
                    addSpaced(s6, text(t("Aim sensitivity"), 14, SUB, true));
                    addSpaced(s6, chips(new String[] { t("Low"), t("Medium"), t("High"), t("Very high") }, null, pad[1], i -> pad[1] = i));
                    addSpaced(s6, text(t("Opacity"), 14, SUB, true));
                    addSpaced(s6, chips(VirtualPad.OPACITY_NAMES, null, pad[2], i -> pad[2] = i));
                    TextView editBtn = text(t("Move and resize the buttons"), 14, TEXT, true);
                    editBtn.setGravity(Gravity.CENTER);
                    editBtn.setPadding(0, dp(10), 0, dp(10));
                    editBtn.setBackground(new RippleDrawable(ColorStateList.valueOf(Color.argb(70, 255, 255, 255)), round(Color.argb(40, 255, 255, 255), 14, Color.argb(70, 255, 255, 255)), round(Color.WHITE, 14, 0)));
                    addSpaced(s6, editBtn);
                    editBtn.setOnClickListener(v -> { editPad[0] = true; dlg.dismiss(); });
                    break;
                }
                default: {
                    String[] dn = new String[DRIVER_NAMES.length];
                    for (int i = 0; i < dn.length; i++) dn[i] = t(DRIVER_NAMES[i]);
                    LinearLayout s4 = section(c1, t("Video driver"), t("Changes apply the next time you open the game."));
                    addSpaced(s4, chips(dn, null, drv[0], i -> drv[0] = i));
                    toggle(c2, t("Send error logs"), t("When the game fails, to help fix it"), logs);
                    break;
                }
            }
        };
        rebuild[0].run();

        TextView ok = text(t("Done"), 17, Color.WHITE, true);
        ok.setGravity(Gravity.CENTER);
        ok.setPadding(0, dp(wide ? 11 : 14), 0, dp(wide ? 11 : 14));
        ok.setBackground(new RippleDrawable(ColorStateList.valueOf(Color.argb(70, 255, 255, 255)), round(Color.argb(240, 255, 104, 24), 14, 0), round(Color.WHITE, 14, 0)));
        LinearLayout.LayoutParams op = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        op.topMargin = dp(10);
        panel.addView(ok, op);
        ok.setOnClickListener(v -> dlg.dismiss());

        dlg.setContentView(panel);
        dlg.setOnDismissListener(x -> {
            r[3] = padOn[0] ? 1 : 0;
            r[5] = lite[0] ? 1 : 0;
            GpuSettings.set(a, DRIVERS[drv[0]]);
            LogUpload.setConsent(a, logs[0]);
            VirtualPad.save(a, pad[0], pad[1], pad[2]);
            // after the native side has applied the result (it may show / hide the controller)
            if (editPad[0]) new Handler(Looper.getMainLooper()).postDelayed(() -> VirtualPad.edit(a), 300);
            done.countDown();
        });
        Window w = dlg.getWindow();
        if (w != null) {
            w.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
            int ww = Math.min((int) (dm.widthPixels * 0.9f), dp(wide ? 980 : 640)), hh = Math.min((int) (dm.heightPixels * 0.84f), dp(wide ? 560 : 760));
            w.setLayout(ww, hh);
            w.addFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
            w.setDimAmount(0.38f);
            if (android.os.Build.VERSION.SDK_INT >= 31) {
                try {
                    w.addFlags(WindowManager.LayoutParams.FLAG_BLUR_BEHIND);
                    WindowManager.LayoutParams lp = w.getAttributes();
                    lp.setBlurBehindRadius(dp(22));
                    w.setAttributes(lp);
                } catch (Throwable ignored) { }
            }
            // keep the game's full screen (no system bars popping up behind the panel)
            w.setFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE, WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
        }
        dlg.show();
        if (w != null) {
            w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
            w.clearFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
        }
    }
}
