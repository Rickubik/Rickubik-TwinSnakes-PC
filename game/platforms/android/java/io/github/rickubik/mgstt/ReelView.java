package io.github.rickubik.mgstt;

import android.content.Context;
import android.content.res.AssetManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.Shader;
import android.os.SystemClock;
import android.view.View;

import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * A personal build's start screen backdrop: its owner's launcher reel (assets/dev/art/snake-motion-*, the frames the
 * PC launcher plays) at 24 frames a second, filling the screen with a slow push in, darkened as the PC launcher does,
 * under scan lines, a moving light band and a vignette. Frames are decoded one ahead on a thread of their own.
 */
final class ReelView extends View {
    private static final int FPS = 24;
    private final AssetManager assets;
    private final List<String> frames = new ArrayList<>();
    private final Paint picture = new Paint(Paint.FILTER_BITMAP_FLAG), tint = new Paint(), lines = new Paint(),
            band = new Paint(), vignette = new Paint();
    private final Matrix place = new Matrix();
    private final long born = SystemClock.uptimeMillis();
    private volatile Bitmap shown, next;
    private Thread worker;
    private volatile boolean running;
    private float progress = -1f;  // the download's, 0..1 (-1: none): the light band speeds up with it

    ReelView(Context context) {
        super(context);
        assets = context.getAssets();
        try {
            final String[] all = assets.list("dev/art");
            if (all != null) {
                Arrays.sort(all);
                for (String name : all) if (name.startsWith("snake-motion-")) frames.add("dev/art/" + name);
            }
        } catch (IOException ignored) {
        }
        tint.setColor(Color.argb(90, 7, 16, 19));
        lines.setColor(Color.argb(38, 0, 0, 0));
        setLayerType(LAYER_TYPE_HARDWARE, null);
    }

    static boolean available(Context context) {
        try {
            final String[] all = context.getAssets().list("dev/art");
            if (all != null) for (String name : all) if (name.startsWith("snake-motion-")) return true;
        } catch (IOException ignored) {
        }
        return false;
    }

    void setProgress(float value) {
        progress = value;
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        running = true;
        worker = new Thread(this::run, "Reel");
        worker.setPriority(Thread.MIN_PRIORITY);
        worker.start();
    }

    @Override
    protected void onDetachedFromWindow() {
        running = false;
        if (worker != null) worker.interrupt();
        super.onDetachedFromWindow();
    }

    private void run() {
        if (frames.isEmpty()) return;
        final BitmapFactory.Options options = new BitmapFactory.Options();
        options.inPreferredConfig = Bitmap.Config.RGB_565;
        int index = 0;
        long due = SystemClock.uptimeMillis();
        while (running) {
            try (InputStream in = assets.open(frames.get(index))) {
                options.inMutable = true;
                final Bitmap spare = next;
                if (spare != null && spare != shown) options.inBitmap = spare;
                Bitmap decoded;
                try {
                    decoded = BitmapFactory.decodeStream(in, null, options);
                } catch (IllegalArgumentException e) {  // (inBitmap of another size)
                    options.inBitmap = null;
                    try (InputStream again = assets.open(frames.get(index))) {
                        decoded = BitmapFactory.decodeStream(again, null, options);
                    }
                }
                if (decoded != null) {
                    next = shown;
                    shown = decoded;
                    postInvalidateOnAnimation();
                }
            } catch (IOException e) {
                return;
            }
            index = (index + 1) % frames.size();
            due += 1000 / FPS;
            final long wait = due - SystemClock.uptimeMillis();
            if (wait > 0) {
                try {
                    Thread.sleep(wait);
                } catch (InterruptedException e) {
                    return;
                }
            } else {
                due = SystemClock.uptimeMillis();
            }
        }
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        vignette.setShader(new RadialGradient(w / 2f, h / 2f, Math.max(w, h) * .72f,
                                              new int[] {Color.TRANSPARENT, Color.TRANSPARENT, Color.argb(200, 0, 0, 0)},
                                              new float[] {0f, .55f, 1f}, Shader.TileMode.CLAMP));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        final int w = getWidth(), h = getHeight();
        canvas.drawColor(Color.rgb(4, 9, 11));
        final float t = (SystemClock.uptimeMillis() - born) / 1000f;
        final Bitmap frame = shown;
        if (frame != null && !frame.isRecycled()) {
            // fill the screen, then a push in and back over 40 seconds, drifting a little sideways
            final float cover = Math.max((float) w / frame.getWidth(), (float) h / frame.getHeight());
            final float zoom = cover * (1.06f + .05f * (float) Math.sin(t * Math.PI / 20));
            place.reset();
            place.postScale(zoom, zoom);
            place.postTranslate((w - frame.getWidth() * zoom) / 2f + (float) Math.sin(t * .23f) * w * .015f,
                                (h - frame.getHeight() * zoom) / 2f);
            // fade in over the first two seconds
            picture.setAlpha((int) (255 * Math.min(1f, t / 2f)));
            canvas.drawBitmap(frame, place, picture);
        }
        canvas.drawRect(0, 0, w, h, tint);
        // a band of light going down the screen, as over a monitor; faster while a disc comes down
        final float speed = progress >= 0 ? .55f : .18f;
        final float y = ((t * speed) % 1.3f - .15f) * h;
        band.setShader(new LinearGradient(0, y - h * .12f, 0, y + h * .12f,
                                          new int[] {Color.TRANSPARENT, Color.argb(progress >= 0 ? 40 : 22, 110, 220, 210),
                                                     Color.TRANSPARENT},
                                          null, Shader.TileMode.CLAMP));
        canvas.drawRect(0, y - h * .12f, w, y + h * .12f, band);
        final float step = Math.max(3f, h / 360f);
        for (float line = 0; line < h; line += step) canvas.drawRect(0, line, w, line + step / 2f, lines);
        canvas.drawRect(0, 0, w, h, vignette);
        postInvalidateOnAnimation();
    }
}
