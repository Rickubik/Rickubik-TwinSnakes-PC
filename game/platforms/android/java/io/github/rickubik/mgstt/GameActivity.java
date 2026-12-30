package io.github.rickubik.mgstt;

import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.net.Uri;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.os.Process;
import android.util.Log;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import dev.encounter.aurora.AuroraSurface;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

/** The game: SDL's activity, with the edition's library and the discs the start screen chose. */
public class GameActivity extends SDLActivity {
    static final String EDITION = "edition", DISC1 = "disc1", DISC2 = "disc2", TO_TITLE = "toTitle", TEST = "test",
            PLAY = "play";
    private static final String TAG = "MGSTT";

    private final List<String> arguments = new ArrayList<>();
    private String edition = "GGSEA4";

    @Override
    protected void onCreate(Bundle state) {
        final Intent intent = getIntent();
        if (intent.getStringExtra(EDITION) != null) edition = intent.getStringExtra(EDITION);
        try {
            prepare(intent);
        } catch (Exception e) {
            Log.e(TAG, "cannot prepare the game", e);
        }
        final String problem = Native.load("libmgstt_" + edition + ".so");
        if (problem != null) Log.e(TAG, "the game's library: " + problem);
        getWindow().getAttributes().layoutInDisplayCutoutMode =
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        // A personal build (its phone's screen goes to 144 Hz): 120, where each of the game's 60 pictures shows for
        // exactly two refreshes (at 144 they would alternate 2 and 3: an uneven motion)
        if (hasDevSettings()) {
            final WindowManager.LayoutParams attributes = getWindow().getAttributes();
            attributes.preferredRefreshRate = 120f;
            getWindow().setAttributes(attributes);
        }
        super.onCreate(state);
        wholeScreen();
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) wholeScreen();
    }

    /**
     * The game's window is the whole screen, whether the system's bars are up or not: they come over the picture and take
     * none of its lines. Laid out under them, 1020 lines of 1080 were stretched over the screen and the top of the HUD was
     * lost (issue 19: a Retroid Pocket 6, Android 13; worked out from its photos).
     */
    private void wholeScreen() {
        getWindow().setDecorFitsSystemWindows(false);
        final WindowInsetsController bars = getWindow().getInsetsController();
        if (bars == null) return;
        bars.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        bars.hide(WindowInsets.Type.systemBars());
    }

    private boolean hasDevSettings() {
        try (InputStream in = getAssets().open("dev/dev.properties")) {
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    private void prepare(Intent intent) throws Exception {
        final File data = getExternalFilesDir(null);
        Native.environment("MGSTT_BASE_DIR", StartActivity.filesFolder(this).getPath());
        Native.environment("HOME", data.getPath());
        Native.environment("TMPDIR", getCacheDir().getPath());
        if (intent.getBooleanExtra(TO_TITLE, false)) Native.environment("MGSTT_BOOT_TO_TITLE", "1");
        // (as on Windows: the game's own launcher first; straight into the game when the game restarts itself)
        if (intent.getBooleanExtra(PLAY, false)) arguments.add("--play");
        arguments.add("--data");
        arguments.add(data.getPath());
        addDisc("--disc", intent.getStringExtra(DISC1));
        addDisc("--disc2", intent.getStringExtra(DISC2));
        // Test builds: "KEY=value" lines for the game's environment
        final String test = intent.getStringExtra(TEST);
        if (test != null && (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0) {
            for (String line : test.split("\n")) {
                final int equals = line.indexOf('=');
                if (equals > 0) Native.environment(line.substring(0, equals), line.substring(equals + 1));
            }
        }
    }

    private void addDisc(String option, String disc) throws IOException {
        if (disc == null || disc.isEmpty()) return;
        arguments.add(option);
        if (!disc.startsWith("content:")) {
            arguments.add(disc);
            return;
        }
        final ParcelFileDescriptor file = getContentResolver().openFileDescriptor(Uri.parse(disc), "r");
        arguments.add("fd:" + file.detachFd());
    }

    @Override
    protected String[] getLibraries() {
        return new String[] {"mgstt_" + edition};
    }

    @Override
    protected String[] getArguments() {
        return arguments.toArray(new String[0]);
    }

    @Override
    protected SDLSurface createSDLSurface(Context context) {
        return new AuroraSurface(context);
    }

    // --- called by src/android/app.cpp ---

    /** The start screen comes back, ends this process and starts the game again with the same discs. */
    public void restart(boolean toTitle, boolean toLauncher) {
        startActivity(new Intent(this, StartActivity.class)
                .putExtra(StartActivity.AFTER, Process.myPid())
                .putExtra(EDITION, edition)
                .putExtra(DISC1, getIntent().getStringExtra(DISC1))
                .putExtra(DISC2, getIntent().getStringExtra(DISC2))
                .putExtra(TEST, getIntent().getStringExtra(TEST))
                .putExtra(TO_TITLE, toTitle)
                .putExtra(PLAY, !toLauncher));
        // (until it does)
        try {
            Thread.sleep(5000);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }

    public void leave() {
        final CountDownLatch gone = new CountDownLatch(1);
        runOnUiThread(() -> {
            finishAndRemoveTask();
            gone.countDown();
        });
        try {
            gone.await(1, TimeUnit.SECONDS);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }

    private static native boolean received(long to, byte[] data, int size, long total);

    /** One HTTP request, its answer handed over piece by piece; the status, or 0. */
    public static int fetch(
            String url, String agent, String contentType, byte[] post, String[] headers, int timeoutSeconds, long to) {
        HttpURLConnection connection = null;
        try {
            connection = (HttpURLConnection) new URL(url).openConnection();
            connection.setConnectTimeout(10000);
            connection.setReadTimeout((timeoutSeconds > 0 ? timeoutSeconds : 30) * 1000);
            connection.setRequestProperty("User-Agent", agent);
            for (String header : headers) {
                final int colon = header.indexOf(':');
                if (colon > 0)
                    connection.setRequestProperty(header.substring(0, colon), header.substring(colon + 1).trim());
            }
            if (post != null) {
                connection.setDoOutput(true);
                connection.setFixedLengthStreamingMode(post.length);
                connection.setRequestProperty("Content-Type", contentType);
                try (OutputStream out = connection.getOutputStream()) {
                    out.write(post);
                }
            }
            final int status = connection.getResponseCode();
            try (InputStream in = status >= 400 ? connection.getErrorStream() : connection.getInputStream()) {
                final byte[] part = new byte[65536];
                final long total = connection.getContentLengthLong();
                for (int size; in != null && (size = in.read(part)) > 0; ) {
                    if (!received(to, part, size, total)) return 0;
                }
            }
            return status;
        } catch (IOException | RuntimeException e) {
            Log.w(TAG, "request failed: " + e);
            return 0;
        } finally {
            if (connection != null) connection.disconnect();
        }
    }
}
