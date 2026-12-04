package com.bo3recomp;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.view.Gravity;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.InputStream;

// The launcher's home screen: the key art behind, a thin status line on top, a big PLAY button, four tiles
// (account, multiplayer, zombies, settings) and the version / latency line at the bottom. The other sections
// (account, online, settings, install) are the launcher's tabs, opened from here.
final class HomeScreen {
    static final int ORANGE = LauncherActivity.ORANGE;

    // icons (drawn, no images): the account, crossed rifles, a skull, a gear, wifi, signal bars, info, slashes, play
    static final int IC_ACCOUNT = 0, IC_RIFLES = 1, IC_SKULL = 2, IC_GEAR = 3, IC_WIFI = 4, IC_BARS = 5, IC_INFO = 6, IC_SLASH = 7, IC_PLAY = 8;

    final LauncherActivity a;
    TextView status, latency, version;
    IconView wifi, bars, bars2;

    HomeScreen(LauncherActivity act) { a = act; }

    String versionName() {
        try { return a.getPackageManager().getPackageInfo(a.getPackageName(), 0).versionName; } catch (Exception e) { return ""; }
    }

    static final int RED = Color.rgb(226, 38, 38);
    int accent;

    View build() {
        final boolean zm = "zm".equals(a.selMode());
        accent = zm ? RED : ORANGE;
        android.util.DisplayMetrics dm = a.getResources().getDisplayMetrics();
        final boolean land = dm.widthPixels > dm.heightPixels;
        FrameLayout root = new FrameLayout(a);
        BackgroundView bg = new BackgroundView(a);
        bg.red = zm;
        int rightW = land ? Math.max(a.dp(230), (int) (dm.widthPixels * 0.30f)) : 0;
        bg.rightPad = rightW;
        root.addView(bg, new FrameLayout.LayoutParams(-1, -1));

        float k = Math.max(0.55f, Math.min(1f, dm.heightPixels / (float) a.dp(700)));   // (small screens: everything smaller)
        int inset = 0;   // the system's status bar, which is drawn over the screen
        int sbId = a.getResources().getIdentifier("status_bar_height", "dimen", "android");
        if (sbId > 0) inset = a.getResources().getDimensionPixelSize(sbId);
        int sideM = a.dp(18);

        // the left / middle column: status line, PLAY, the version line (landscape) or the whole thing (portrait)
        LinearLayout col = new LinearLayout(a);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setPadding(sideM, land ? inset + a.dp(4) : Math.max(a.dp(26), inset + a.dp(4)), sideM, a.dp(10));
        int colW = land ? dm.widthPixels - rightW : Math.min(dm.widthPixels, a.dp(560));
        FrameLayout.LayoutParams cp = new FrameLayout.LayoutParams(colW, -1);
        cp.gravity = land ? Gravity.LEFT : Gravity.CENTER_HORIZONTAL;
        root.addView(col, cp);

        // status line: the slashes and the version on the left, the connection on the right
        LinearLayout top = new LinearLayout(a);
        top.setGravity(Gravity.CENTER_VERTICAL);
        top.addView(new IconView(a, IC_SLASH, accent), new LinearLayout.LayoutParams(a.dp(34), a.dp(18)));
        version = a.text("v" + versionName(), 14, Color.rgb(190, 194, 200), false);
        version.setPadding(a.dp(10), 0, 0, 0);
        top.addView(version);
        top.addView(new View(a), new LinearLayout.LayoutParams(0, 1, 1f));
        wifi = new IconView(a, IC_WIFI, LauncherActivity.OK);
        top.addView(wifi, new LinearLayout.LayoutParams(a.dp(22), a.dp(18)));
        status = a.text("", 15, LauncherActivity.OK, true);
        status.setPadding(a.dp(6), 0, a.dp(12), 0);
        top.addView(status);
        bars = new IconView(a, IC_BARS, Color.rgb(170, 174, 180));
        top.addView(bars, new LinearLayout.LayoutParams(a.dp(20), a.dp(18)));
        col.addView(top, new LinearLayout.LayoutParams(-1, -2));

        col.addView(new View(a), new LinearLayout.LayoutParams(-1, 0, 1f));

        // PLAY starts the mode that is chosen
        PlayButton play = new PlayButton(a, a.t("PLAY"), accent);
        play.setOnClickListener(v -> a.launch(a.selMode()));
        int playH = land ? Math.max(a.dp(52), (int) (dm.heightPixels * 0.15f)) : Math.max(a.dp(54), (int) (a.dp(78) * k));
        int playW = land ? Math.min(colW - 2 * sideM, a.dp(440)) : -1;
        LinearLayout.LayoutParams pl = new LinearLayout.LayoutParams(playW, playH);
        pl.gravity = Gravity.CENTER_HORIZONTAL;
        pl.leftMargin = a.dp(8); pl.rightMargin = a.dp(8); pl.bottomMargin = a.dp(land ? 14 : 16);
        col.addView(play, pl);

        String[] names = { a.t("ACCOUNT"), a.t("MULTIPLAYER"), a.t("ZOMBIES"), a.t("SETTINGS") };
        int[] icons = { IC_ACCOUNT, IC_RIFLES, IC_SKULL, IC_GEAR };
        Runnable[] acts = { () -> a.go(1), () -> a.chooseMode("mp"), () -> a.chooseMode("zm"), () -> a.go(3) };
        boolean[] sel = { false, !zm, zm, false };
        if (land) {
            // the four buttons on the right, one above the other
            LinearLayout right = new LinearLayout(a);
            right.setOrientation(LinearLayout.VERTICAL);
            right.setGravity(Gravity.CENTER_VERTICAL);
            right.setPadding(a.dp(8), inset + a.dp(8), a.dp(18), a.dp(12));
            int avail = dm.heightPixels - inset - a.dp(24) - a.dp(24);
            int th = Math.min(a.dp(88), avail / 4 - a.dp(8));
            for (int i = 0; i < 4; i++) {
                Tile t = new Tile(a, names[i], icons[i], accent, true, sel[i]);
                final Runnable r = acts[i];
                t.setOnClickListener(v -> r.run());
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, th);
                lp.topMargin = a.dp(4); lp.bottomMargin = a.dp(4);
                right.addView(t, lp);
            }
            FrameLayout.LayoutParams rp = new FrameLayout.LayoutParams(rightW, -1);
            rp.gravity = Gravity.RIGHT;
            root.addView(right, rp);
        } else {
            LinearLayout row = new LinearLayout(a);
            int th = Math.max(a.dp(66), (int) (a.dp(100) * k));
            for (int i = 0; i < 4; i++) {
                Tile t = new Tile(a, names[i], icons[i], accent, false, sel[i]);
                final Runnable r = acts[i];
                t.setOnClickListener(v -> r.run());
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, th, 1f);
                lp.leftMargin = a.dp(4); lp.rightMargin = a.dp(4);
                row.addView(t, lp);
            }
            col.addView(row, new LinearLayout.LayoutParams(-1, -2));
        }

        // bottom line: version on the left, latency on the right
        LinearLayout bot = new LinearLayout(a);
        bot.setGravity(Gravity.CENTER_VERTICAL);
        bot.setPadding(a.dp(6), a.dp(land ? 4 : 12), a.dp(6), 0);
        bot.addView(new IconView(a, IC_INFO, Color.rgb(150, 154, 160)), new LinearLayout.LayoutParams(a.dp(22), a.dp(22)));
        TextView ver = a.text(a.t("Version") + ": " + versionName(), 14, Color.rgb(160, 164, 170), false);
        ver.setPadding(a.dp(10), 0, 0, 0);
        bot.addView(ver);
        bot.addView(new View(a), new LinearLayout.LayoutParams(0, 1, 1f));
        bars2 = new IconView(a, IC_BARS, Color.rgb(170, 174, 180));
        bot.addView(bars2, new LinearLayout.LayoutParams(a.dp(20), a.dp(18)));
        latency = a.text("", 14, Color.rgb(160, 164, 170), false);
        latency.setPadding(a.dp(8), 0, 0, 0);
        bot.addView(latency);
        col.addView(bot, new LinearLayout.LayoutParams(-1, -2));

        refresh();
        return root;
    }

    // the connection and latency text (the launcher polls the server)
    void refresh() {
        if (status == null) return;
        boolean ok = a.serverColor == LauncherActivity.OK;
        status.setText(ok ? a.t("Connected") : a.serverText);
        status.setTextColor(a.serverColor);
        wifi.color = a.serverColor; wifi.invalidate();
        int ms = a.latencyMs;
        String l = a.t("Latency") + ": ";
        if (ok && ms >= 0) {
            android.text.SpannableString s = new android.text.SpannableString(l + ms + " ms");
            s.setSpan(new android.text.style.ForegroundColorSpan(LauncherActivity.OK), l.length(), s.length(), 0);
            latency.setText(s);
        } else latency.setText(l + "-");
    }

    // ---------------------------------------------------------------- drawing
    static void icon(Canvas c, int type, float cx, float cy, float s, int color, Paint p) {
        p.setStyle(Paint.Style.FILL);
        p.setColor(color);
        switch (type) {
            case IC_ACCOUNT: {
                c.drawCircle(cx, cy - 0.45f * s, 0.34f * s, p);
                Path q = new Path();
                q.moveTo(cx - 0.8f * s, cy + 0.9f * s);
                q.quadTo(cx - 0.8f * s, cy + 0.1f * s, cx, cy + 0.1f * s);
                q.quadTo(cx + 0.8f * s, cy + 0.1f * s, cx + 0.8f * s, cy + 0.9f * s);
                q.close();
                c.drawPath(q, p);
                break;
            }
            case IC_RIFLES: {
                for (int d = -1; d <= 1; d += 2) {
                    c.save();
                    c.rotate(d * 38f, cx, cy);
                    c.drawRoundRect(new RectF(cx - 1.05f * s, cy - 0.12f * s, cx + 1.05f * s, cy + 0.12f * s), 0.08f * s, 0.08f * s, p);   // barrel + body
                    c.drawRect(cx - 0.55f * s, cy + 0.05f * s, cx - 0.3f * s, cy + 0.5f * s, p);                                          // magazine
                    c.drawRect(cx + 0.7f * s, cy - 0.3f * s, cx + 0.95f * s, cy + 0.12f * s, p);                                          // stock
                    c.restore();
                }
                break;
            }
            case IC_SKULL: {
                c.drawCircle(cx, cy - 0.2f * s, 0.78f * s, p);
                c.drawRoundRect(new RectF(cx - 0.42f * s, cy + 0.3f * s, cx + 0.42f * s, cy + 0.95f * s), 0.12f * s, 0.12f * s, p);
                p.setColor(Color.rgb(12, 10, 10));
                c.drawCircle(cx - 0.3f * s, cy - 0.1f * s, 0.2f * s, p);
                c.drawCircle(cx + 0.3f * s, cy - 0.1f * s, 0.2f * s, p);
                Path n = new Path();
                n.moveTo(cx, cy + 0.12f * s); n.lineTo(cx - 0.1f * s, cy + 0.34f * s); n.lineTo(cx + 0.1f * s, cy + 0.34f * s); n.close();
                c.drawPath(n, p);
                p.setStrokeWidth(0.07f * s);
                for (int i = -1; i <= 1; i++) c.drawLine(cx + i * 0.2f * s, cy + 0.55f * s, cx + i * 0.2f * s, cy + 0.95f * s, p);
                break;
            }
            case IC_GEAR: {
                for (int i = 0; i < 8; i++) {
                    c.save();
                    c.rotate(i * 45f, cx, cy);
                    c.drawRoundRect(new RectF(cx - 0.17f * s, cy - 1.0f * s, cx + 0.17f * s, cy - 0.55f * s), 0.05f * s, 0.05f * s, p);
                    c.restore();
                }
                c.drawCircle(cx, cy, 0.72f * s, p);
                p.setColor(Color.rgb(12, 10, 10));
                c.drawCircle(cx, cy, 0.32f * s, p);
                break;
            }
            case IC_WIFI: {
                p.setStyle(Paint.Style.STROKE);
                p.setStrokeCap(Paint.Cap.ROUND);
                p.setStrokeWidth(0.2f * s);
                for (int i = 1; i <= 3; i++) {
                    float r = i * 0.62f * s;
                    c.drawArc(new RectF(cx - r, cy + 0.9f * s - r, cx + r, cy + 0.9f * s + r), 228, 84, false, p);
                }
                p.setStyle(Paint.Style.FILL);
                c.drawCircle(cx, cy + 0.9f * s, 0.13f * s, p);
                break;
            }
            case IC_BARS: {
                for (int i = 0; i < 4; i++) {
                    float x = cx - 0.95f * s + i * 0.5f * s, hh = (0.5f + i * 0.45f) * s;
                    c.drawRect(x, cy + 0.9f * s - hh, x + 0.32f * s, cy + 0.9f * s, p);
                }
                break;
            }
            case IC_INFO: {
                p.setStyle(Paint.Style.STROKE);
                p.setStrokeWidth(0.12f * s);
                c.drawCircle(cx, cy, 0.85f * s, p);
                p.setStyle(Paint.Style.FILL);
                c.drawCircle(cx, cy - 0.38f * s, 0.09f * s, p);
                c.drawRect(cx - 0.07f * s, cy - 0.15f * s, cx + 0.07f * s, cy + 0.42f * s, p);
                break;
            }
            case IC_SLASH: {
                for (int i = 0; i < 3; i++) {
                    Path q = new Path();
                    float x = cx - 1.5f * s + i * 1.05f * s;
                    q.moveTo(x, cy + 0.8f * s); q.lineTo(x + 0.55f * s, cy - 0.8f * s); q.lineTo(x + 1.0f * s, cy - 0.8f * s); q.lineTo(x + 0.45f * s, cy + 0.8f * s); q.close();
                    c.drawPath(q, p);
                }
                break;
            }
            case IC_PLAY: {
                Path q = new Path();
                q.moveTo(cx - 0.6f * s, cy - 0.85f * s); q.lineTo(cx + 0.85f * s, cy); q.lineTo(cx - 0.6f * s, cy + 0.85f * s); q.close();
                c.drawPath(q, p);
                break;
            }
            default: break;
        }
    }

    static final class IconView extends View {
        final int type;
        int color;
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        IconView(Context c, int type, int color) { super(c); this.type = type; this.color = color; }
        @Override protected void onDraw(Canvas c) {
            float s = Math.min(getWidth(), getHeight()) / 2f * (type == IC_SLASH ? 1.0f : 0.95f);
            icon(c, type, getWidth() / 2f, getHeight() / 2f, type == IC_SLASH ? getHeight() / 2f : s / 1.0f, color, p);
        }
    }

    // the key art. Tall screen: 80% of the height from just below the status line (its foot is black, behind the buttons). Wide
    // screen: the whole poster, as tall as the screen, in the part left of the button column. dim: the sub-screens' backdrop, the art
    // covering the screen and darkened. red: Zombies is chosen, a very light red over the art.
    static final class BackgroundView extends View {
        Bitmap bmp;
        boolean dim, red;
        int rightPad;
        final Paint p = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG);
        BackgroundView(Context c) {
            super(c);
            try (InputStream in = c.getAssets().open("launcher_bg.png")) { bmp = BitmapFactory.decodeStream(in); } catch (Exception e) { bmp = null; }
        }
        @Override protected void onDraw(Canvas c) {
            int w = getWidth(), h = getHeight();
            final int bgc = Color.rgb(5, 6, 8);
            c.drawColor(bgc);
            if (bmp == null) return;
            float bw = bmp.getWidth(), bh = bmp.getHeight();
            RectF dst;
            if (dim) {
                float sc = Math.max(w / bw, h / bh);
                dst = new RectF((w - bw * sc) / 2f, 0, (w + bw * sc) / 2f, bh * sc);
            } else if (w < h) {
                float sc = Math.max(w / bw, 0.80f * h / bh);
                dst = new RectF((w - bw * sc) / 2f, 0.065f * h, (w + bw * sc) / 2f, 0.065f * h + bh * sc);
            } else {
                float rw = w - rightPad, sc = 0.94f * h / bh, dw = bw * sc;
                dst = new RectF((rw - dw) / 2f, 0.03f * h, (rw + dw) / 2f, 0.03f * h + bh * sc);
            }
            c.drawBitmap(bmp, null, dst, p);
            Paint g = new Paint();
            if (dim) { c.drawColor(Color.argb(208, 5, 6, 8)); return; }
            if (red) { g.setColor(Color.argb(15, 235, 20, 20)); c.drawRect(Math.max(0, dst.left), dst.top, Math.min(w, dst.right), dst.bottom, g); }
            if (w >= h) {   // soft sides on the wide screen, and black beyond the art
                float fw = dst.width() * 0.12f;
                g.setColor(bgc);
                c.drawRect(0, 0, dst.left, h, g);
                c.drawRect(dst.right, 0, w, h, g);
                g.setShader(new LinearGradient(dst.left, 0, dst.left + fw, 0, bgc, Color.TRANSPARENT, Shader.TileMode.CLAMP));
                c.drawRect(dst.left, 0, dst.left + fw, h, g);
                g.setShader(new LinearGradient(dst.right - fw, 0, dst.right, 0, Color.TRANSPARENT, bgc, Shader.TileMode.CLAMP));
                c.drawRect(dst.right - fw, 0, dst.right, h, g);
                g.setShader(null);
            }
            g.setShader(new LinearGradient(0, 0, 0, h * 0.16f, Color.argb(200, 0, 0, 0), Color.TRANSPARENT, Shader.TileMode.CLAMP));
            c.drawRect(0, 0, w, h * 0.16f, g);
            g.setShader(new LinearGradient(0, h * 0.5f, 0, h, Color.TRANSPARENT, Color.argb(255, 5, 6, 8), Shader.TileMode.CLAMP));
            c.drawRect(0, h * 0.5f, w - (w >= h ? rightPad : 0), h, g);
        }
    }

    // the big orange-edged PLAY button
    static final class PlayButton extends View {
        final String label;
        final int acc;
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        PlayButton(Context c, String label, int acc) {
            super(c);
            this.label = label;
            this.acc = acc;
            setFocusable(true);
            setClickable(true);
            setDefaultFocusHighlightEnabled(false);
        }
        @Override protected void onDraw(Canvas c) {
            float w = getWidth(), h = getHeight(), cut = h * 0.28f, m = 3f;
            Path s = new Path();
            s.moveTo(m + cut, m); s.lineTo(w - m - cut, m); s.lineTo(w - m, h / 2f); s.lineTo(w - m - cut, h - m);
            s.lineTo(m + cut, h - m); s.lineTo(m, h / 2f); s.close();
            boolean down = isPressed(), foc = isFocused();
            p.setStyle(Paint.Style.FILL);
            p.setColor(down ? Color.argb(235, Color.red(acc) / 4, Color.green(acc) / 4, Color.blue(acc) / 4) : Color.argb(225, 22 + Color.red(acc) / 30, 14, 10));
            c.drawPath(s, p);
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeJoin(Paint.Join.ROUND);
            p.setColor(Color.argb(70, Color.red(acc), Color.green(acc), Color.blue(acc)));
            p.setStrokeWidth(h * 0.13f);
            c.drawPath(s, p);
            p.setColor(foc ? Color.WHITE : acc);
            p.setStrokeWidth(Math.max(2f, h * 0.035f));
            c.drawPath(s, p);
            // the slashes at the right foot
            c.save();
            c.clipPath(s);
            p.setColor(acc);
            p.setStrokeWidth(h * 0.07f);
            for (int i = 0; i < 3; i++) {
                float x = w - cut * 2.6f + i * h * 0.17f;
                c.drawLine(x, h - m, x + h * 0.3f, h - m - h * 0.42f, p);
            }
            c.restore();
            // triangle + label
            p.setStyle(Paint.Style.FILL);
            p.setTextSize(h * 0.46f);
            p.setTypeface(Typeface.create(Typeface.DEFAULT_BOLD, Typeface.BOLD));
            p.setLetterSpacing(0.04f);
            float tw = p.measureText(label);
            float cx = w / 2f + h * 0.2f;
            icon(c, IC_PLAY, cx - tw / 2f - h * 0.42f, h / 2f, h * 0.2f, acc, p);
            p.setStyle(Paint.Style.FILL);
            p.setColor(Color.rgb(236, 238, 241));
            p.setTextAlign(Paint.Align.LEFT);
            c.drawText(label, cx - tw / 2f, h / 2f + h * 0.16f, p);
            p.setLetterSpacing(0f);
        }
        @Override public void setPressed(boolean b) { super.setPressed(b); invalidate(); }
        @Override protected void onFocusChanged(boolean g, int d, android.graphics.Rect r) { super.onFocusChanged(g, d, r); invalidate(); }
    }

    // a dark tile with a coloured edge, an icon and its name; horizontal: the icon on the left and the name beside it (the button
    // column of the wide screen); selected: the mode that is chosen
    static final class Tile extends View {
        final String label;
        final int icon, acc;
        final boolean horizontal, selected;
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        Tile(Context c, String label, int icon, int acc, boolean horizontal, boolean selected) {
            super(c);
            this.label = label;
            this.icon = icon;
            this.acc = acc;
            this.horizontal = horizontal;
            this.selected = selected;
            setFocusable(true);
            setClickable(true);
            setDefaultFocusHighlightEnabled(false);
        }
        @Override protected void onDraw(Canvas c) {
            float w = getWidth(), h = getHeight(), cut = Math.min(w, h) * 0.14f, m = 2f;
            Path s = new Path();
            s.moveTo(m + cut, m); s.lineTo(w - m, m); s.lineTo(w - m, h - m - cut); s.lineTo(w - m - cut, h - m);
            s.lineTo(m, h - m); s.lineTo(m, m + cut); s.close();
            boolean down = isPressed(), foc = isFocused();
            p.setStyle(Paint.Style.FILL);
            int r = Color.red(acc), g = Color.green(acc), b = Color.blue(acc);
            p.setColor(down ? Color.argb(235, r / 4, g / 4, b / 4) : selected ? Color.argb(235, 18 + r / 12, 14 + g / 12, 14 + b / 12) : Color.argb(225, 18, 16, 16));
            c.drawPath(s, p);
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeJoin(Paint.Join.ROUND);
            p.setStrokeWidth(foc ? 3.5f : selected ? 3.2f : 1.8f);
            p.setColor(foc ? Color.WHITE : selected ? acc : Color.argb(140, r, g, b));
            c.drawPath(s, p);
            if (selected) {   // the bar under the chosen mode
                p.setStyle(Paint.Style.FILL);
                p.setColor(acc);
                c.drawRect(m + cut, h - m - 5f, w - m - cut * 1.2f, h - m - 1f, p);
            }
            p.setStyle(Paint.Style.FILL);
            p.setTypeface(Typeface.DEFAULT_BOLD);
            p.setColor(Color.rgb(236, 238, 241));
            if (horizontal) {
                float is = h * 0.26f;
                icon(c, icon, h * 0.62f, h / 2f, is, acc, p);
                p.setStyle(Paint.Style.FILL);
                p.setColor(Color.rgb(236, 238, 241));
                p.setTextAlign(Paint.Align.LEFT);
                float ts = Math.min(h * 0.24f, w * 0.12f);
                p.setTextSize(ts);
                float x0 = h * 1.12f;
                while (p.measureText(label) > w - x0 - 10 && ts > 8) { ts -= 1; p.setTextSize(ts); }
                c.drawText(label, x0, h / 2f + ts * 0.35f, p);
            } else {
                icon(c, icon, w / 2f, h * 0.36f, Math.min(w, h) * 0.2f, acc, p);
                p.setStyle(Paint.Style.FILL);
                p.setColor(Color.rgb(236, 238, 241));
                p.setTextAlign(Paint.Align.CENTER);
                float ts = Math.min(h * 0.17f, w * 0.15f);
                p.setTextSize(ts);
                while (p.measureText(label) > w - 8 && ts > 8) { ts -= 1; p.setTextSize(ts); }
                c.drawText(label, w / 2f, h - h * 0.14f, p);
            }
            p.setTextAlign(Paint.Align.LEFT);
        }
        @Override public void setPressed(boolean b) { super.setPressed(b); invalidate(); }
        @Override protected void onFocusChanged(boolean g, int d, android.graphics.Rect r) { super.onFocusChanged(g, d, r); invalidate(); }
    }
}
