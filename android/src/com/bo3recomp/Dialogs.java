package com.bo3recomp;

import android.app.Activity;
import android.app.Dialog;
import android.content.Context;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.concurrent.CountDownLatch;

import org.libsdl.app.SDL;

// The game's dialogs (account forms, choices, messages: runtime/src/ui.cpp) in the look of the installer
// and the options panel - a dark card over a dimmed game - instead of the system's message boxes. They
// keep the game's full-screen mode (no status / navigation bars popping up). The calling (native)
// thread waits for the answer.
public class Dialogs {
    static final int CARD = OptionsPanel.CARD, LINE = OptionsPanel.LINE, TEXT = OptionsPanel.TEXT,
        SUB = OptionsPanel.SUB, ACCENT = OptionsPanel.ACCENT, CHIP = OptionsPanel.CHIP;

    static int dp(Context c, float v) { return Math.round(v * c.getResources().getDisplayMetrics().density); }

    static GradientDrawable round(Context c, int color, float radius, int stroke) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(color);
        g.setCornerRadius(dp(c, radius));
        if (stroke != 0) g.setStroke(dp(c, 1), stroke);
        return g;
    }

    static TextView text(Context c, String s, float size, int color, boolean bold) {
        TextView t = new TextView(c);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(color);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }

    static TextView button(Context c, String s, boolean primary) {
        TextView t = text(c, s, 15, primary ? Color.WHITE : TEXT, true);
        t.setGravity(Gravity.CENTER);
        t.setBackground(round(c, primary ? ACCENT : CHIP, 12, primary ? 0 : LINE));
        t.setPadding(dp(c, 18), dp(c, 13), dp(c, 18), dp(c, 13));
        return t;
    }

    // a dark card in a dimmed, full-screen-mode dialog; the content goes into the card
    static Dialog card(Activity a, LinearLayout content, boolean cancelable) {
        Dialog d = new Dialog(a, android.R.style.Theme_Material_Dialog_NoActionBar);
        d.setCancelable(cancelable);
        content.setBackground(round(a, CARD, 18, LINE));
        content.setPadding(dp(a, 22), dp(a, 20), dp(a, 22), dp(a, 18));
        ScrollView sv = new ScrollView(a);
        sv.addView(content);
        d.setContentView(sv);
        Window w = d.getWindow();
        w.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        w.setDimAmount(0.65f);
        w.addFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
        int width = Math.min(a.getResources().getDisplayMetrics().widthPixels - dp(a, 32), dp(a, 440));
        w.setLayout(width, WindowManager.LayoutParams.WRAP_CONTENT);
        w.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
        // not focusable while it appears, so the system bars do not flash in (the same flags as the game)
        w.setFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE, WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
        return d;
    }

    static void showImmersive(Dialog d) {
        d.show();
        Window w = d.getWindow();
        w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        w.clearFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE);
    }

    static LinearLayout column(Activity a, String title, String message) {
        LinearLayout box = new LinearLayout(a);
        box.setOrientation(LinearLayout.VERTICAL);
        box.addView(text(a, title, 20, TEXT, true));
        if (message != null && !message.isEmpty()) {
            TextView m = text(a, message, 14.5f, SUB, false);
            m.setPadding(0, dp(a, 8), 0, dp(a, 4));
            m.setLineSpacing(0, 1.12f);
            box.addView(m);
        }
        return box;
    }

    static LinearLayout.LayoutParams gap(Context c, int top) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        lp.topMargin = dp(c, top);
        return lp;
    }

    // title + message + stacked buttons (the first is the highlighted one); the index of the tapped
    // button, -1 when dismissed or no activity
    public static int choice(final String title, final String text, final String[] buttons) {
        final Context ctx = SDL.getContext();
        if (!(ctx instanceof Activity)) return -1;
        final Activity act = (Activity) ctx;
        final int[] result = { -1 };
        final CountDownLatch done = new CountDownLatch(1);
        new Handler(Looper.getMainLooper()).post(() -> {
            try {
                LinearLayout box = column(act, title, text);
                final Dialog d = card(act, box, buttons.length == 1);
                // three or more options: two per row (a phone held sideways has little height)
                boolean grid = buttons.length >= 3 && act.getResources().getDisplayMetrics().heightPixels < dp(act, 520);
                LinearLayout row = null;
                for (int i = 0; i < buttons.length; i++) {
                    final int k = i;
                    TextView b = button(act, buttons[i], i == 0);
                    b.setOnClickListener(v -> { result[0] = k; d.dismiss(); });
                    if (!grid) { box.addView(b, gap(act, i == 0 ? 14 : 8)); continue; }
                    if (i % 2 == 0) { row = new LinearLayout(act); box.addView(row, gap(act, i == 0 ? 14 : 8)); }
                    LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, -2, 1f);
                    if (i % 2 == 0) lp.rightMargin = dp(act, 8);
                    row.addView(b, lp);
                }
                d.setOnDismissListener(x -> done.countDown());
                showImmersive(d);
            } catch (Throwable t) {
                android.util.Log.w("BO3", "choice dialog: " + t);
                done.countDown();
            }
        });
        try { done.await(); } catch (InterruptedException e) { return -1; }
        return result[0];
    }

    // Text-input form for the native account flow: the values, or null when cancelled.
    public static String[] form(final String title, final String text, final String[] labels, final boolean[] secret) {
        final Context ctx = SDL.getContext();
        if (!(ctx instanceof Activity)) return null;
        final Activity act = (Activity) ctx;
        final String[][] result = { null };
        final CountDownLatch done = new CountDownLatch(1);
        new Handler(Looper.getMainLooper()).post(() -> {
            try {
                LinearLayout box = column(act, title, text);
                final EditText[] edits = new EditText[labels.length];
                // short screens (a phone held sideways): two fields per row
                boolean grid = labels.length >= 3 && act.getResources().getDisplayMetrics().heightPixels < dp(act, 520);
                LinearLayout fieldRow = null;
                for (int i = 0; i < labels.length; i++) {
                    LinearLayout cell = new LinearLayout(act);
                    cell.setOrientation(LinearLayout.VERTICAL);
                    TextView cap = text(act, labels[i], 12.5f, SUB, false);
                    cap.setPadding(dp(act, 2), dp(act, 10), 0, dp(act, 4));
                    cap.setSingleLine(true);
                    cell.addView(cap);
                    EditText e = new EditText(act);
                    e.setSingleLine(true);
                    e.setTextColor(TEXT);
                    e.setTextSize(16);
                    e.setHighlightColor(Color.argb(90, 242, 107, 29));
                    e.setBackground(round(act, Color.rgb(16, 18, 22), 10, LINE));
                    e.setPadding(dp(act, 12), dp(act, 10), dp(act, 12), dp(act, 10));
                    e.setInputType(secret[i] ? InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD
                                             : InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
                    edits[i] = e;
                    cell.addView(e, new LinearLayout.LayoutParams(-1, -2));
                    if (!grid) { box.addView(cell, new LinearLayout.LayoutParams(-1, -2)); continue; }
                    if (i % 2 == 0) { fieldRow = new LinearLayout(act); box.addView(fieldRow, new LinearLayout.LayoutParams(-1, -2)); }
                    LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, -2, 1f);
                    if (i % 2 == 0) lp.rightMargin = dp(act, 10);
                    fieldRow.addView(cell, lp);
                }
                final Dialog d = card(act, box, false);
                LinearLayout row = new LinearLayout(act);
                TextView cancel = button(act, "Cancelar", false), ok = button(act, "Aceptar", true);
                cancel.setOnClickListener(v -> d.dismiss());
                ok.setOnClickListener(v -> {
                    String[] vals = new String[edits.length];
                    for (int i = 0; i < edits.length; i++) vals[i] = edits[i].getText().toString();
                    result[0] = vals;
                    d.dismiss();
                });
                LinearLayout.LayoutParams l1 = new LinearLayout.LayoutParams(0, -2, 1f), l2 = new LinearLayout.LayoutParams(0, -2, 1f);
                l1.rightMargin = dp(act, 8);
                row.addView(cancel, l1);
                row.addView(ok, l2);
                box.addView(row, gap(act, 18));
                d.setOnDismissListener(x -> done.countDown());
                showImmersive(d);
            } catch (Throwable t) {
                android.util.Log.w("BO3", "form dialog: " + t);
                done.countDown();
            }
        });
        try { done.await(); } catch (InterruptedException e) { return null; }
        return result[0];
    }
}
