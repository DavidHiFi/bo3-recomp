package com.bo3recomp;

import android.app.Activity;
import android.app.Presentation;
import android.content.Context;
import android.hardware.display.DisplayManager;
import android.os.Bundle;
import android.view.Display;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.WindowManager;

// Game output on an external screen (HDMI / USB-C / wireless display) through a Presentation: the native
// renderer asks for this Surface instead of the activity's, so the game is drawn at the TV's resolution
// while the phone keeps showing the on-screen controller. Only looked at when the game starts.
public final class ExternalDisplay
{
    private static final Object lock = new Object();
    private static Presentation presentation;
    private static Surface surface;
    private static boolean tried;

    private ExternalDisplay() { }

    // The external screen's Surface, or null when none is connected (the game then uses the phone).
    public static Surface getSurface(final Activity a)
    {
        synchronized (lock)
        {
            if (surface != null && surface.isValid()) return surface;
            if (tried && presentation == null) return null;
            if (presentation == null)
            {
                tried = true;
                DisplayManager dm = (DisplayManager) a.getSystemService(Context.DISPLAY_SERVICE);
                Display[] ds = dm.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION);
                if (ds == null || ds.length == 0) return null;
                final Display d = ds[0];
                a.runOnUiThread(new Runnable()
                {
                    public void run()
                    {
                        try
                        {
                            Presentation p = new Presentation(a, d)
                            {
                                @Override protected void onCreate(Bundle b)
                                {
                                    super.onCreate(b);
                                    getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                                    SurfaceView sv = new SurfaceView(getContext());
                                    sv.getHolder().addCallback(new SurfaceHolder.Callback()
                                    {
                                        public void surfaceCreated(SurfaceHolder h)
                                        {
                                            synchronized (lock) { surface = h.getSurface(); lock.notifyAll(); }
                                        }
                                        public void surfaceChanged(SurfaceHolder h, int f, int w, int hh) { }
                                        public void surfaceDestroyed(SurfaceHolder h)
                                        {
                                            synchronized (lock) { surface = null; }
                                        }
                                    });
                                    setContentView(sv);
                                }
                            };
                            synchronized (lock) { presentation = p; }
                            p.show();
                        }
                        catch (Throwable t) { synchronized (lock) { lock.notifyAll(); } }
                    }
                });
            }
            long end = System.currentTimeMillis() + 4000;
            while (surface == null && System.currentTimeMillis() < end)
            {
                try { lock.wait(200); } catch (InterruptedException e) { break; }
            }
            if (surface == null) { presentation = null; return null; }   // never came up: stay on the phone
            return surface;
        }
    }
}
