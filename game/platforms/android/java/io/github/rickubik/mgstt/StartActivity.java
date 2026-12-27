package io.github.rickubik.mgstt;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.animation.ObjectAnimator;
import android.animation.ValueAnimator;
import android.graphics.BitmapFactory;
import android.media.MediaPlayer;
import android.media.audiofx.Equalizer;
import android.media.audiofx.PresetReverb;
import android.view.animation.DecelerateInterpolator;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.ProgressBar;
import android.net.Uri;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.os.Process;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.PrintWriter;
import java.io.RandomAccessFile;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;
import java.util.List;
import java.util.Properties;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/** The first screen: the player's own discs, found in the app's folder or picked, then the game. */
public class StartActivity extends Activity {
    static final String AFTER = "after";
    private static final String TAG = "MGSTT";
    private static final String[] IMAGES = {".iso", ".gcm", ".rvz", ".wia", ".gcz", ".ciso"};

    private final String[] disc = new String[2], edition = new String[2], problem = new String[2];
    private final TextView[] shown = new TextView[2];
    private final Button[] choose = new Button[2];
    private TextView note;
    private Button play, both;
    private boolean ready, downloading;
    // A personal build's own settings (assets/dev/dev.properties, put in by apk.sh with DEV=1; a public build has
    // none): where its owner's two discs are downloaded from, and the theme played on this screen
    private Properties dev;
    private MediaPlayer theme;
    private PresetReverb hall;
    private Equalizer soft;
    private ReelView reel;
    private ProgressBar bar;

    static File filesFolder(Context context) {
        return new File(context.getFilesDir(), "rt");
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        dev = devSettings();
        buildScreen();
        final SharedPreferences kept = getPreferences(MODE_PRIVATE);
        disc[0] = kept.getString(GameActivity.DISC1, null);
        disc[1] = kept.getString(GameActivity.DISC2, null);
        work(getIntent());
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (theme == null) theme = startTheme();
        else theme.start();
    }

    @Override
    protected void onPause() {
        super.onPause();
        if (theme != null) theme.pause();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (theme != null) theme.release();
        theme = null;
        if (hall != null) hall.release();
        if (soft != null) soft.release();
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        work(intent);
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused && getWindow().getInsetsController() != null)
            getWindow().getInsetsController().hide(WindowInsets.Type.systemBars());
    }

    /** Off the screen's thread: the game's files, the discs, and the game itself after a restart or in a test. */
    private void work(Intent intent) {
        show(getString(R.string.preparing));
        new Thread(() -> {
            try {
                unpack();
                firstSettings();
            } catch (IOException e) {
                Log.e(TAG, "cannot unpack the game's files", e);
                show(getString(R.string.no_room));
                return;
            }
            final int before = intent.getIntExtra(AFTER, 0);
            if (before != 0) {
                end(before);
                runOnUiThread(() -> start(intent));
                return;
            }
            findDiscs();
            ready = true;
            show(null);
            if (intent.hasExtra(GameActivity.TEST) && edition[0] != null)
                runOnUiThread(() -> start(game().putExtra(GameActivity.TEST, intent.getStringExtra(GameActivity.TEST))));
        }).start();
    }

    private static void end(int process) {
        Process.killProcess(process);
        for (int i = 0; i < 50 && new File("/proc/" + process).exists(); i++) {
            try {
                Thread.sleep(50);
            } catch (InterruptedException e) {
                return;
            }
        }
    }

    // --- the files that come with the game ---

    private void unpack() throws IOException {
        final File folder = filesFolder(this), stamp = new File(folder, "stamp-" + packageStamp());
        if (stamp.exists()) return;
        remove(folder);
        final String root = folder.getCanonicalPath() + File.separator;
        try (ZipInputStream zip = new ZipInputStream(getAssets().open("rt.zip"))) {
            final byte[] part = new byte[65536];
            for (ZipEntry entry; (entry = zip.getNextEntry()) != null; ) {
                final File to = new File(folder, entry.getName());
                if (!to.getCanonicalPath().startsWith(root)) continue;
                if (entry.isDirectory()) {
                    to.mkdirs();
                    continue;
                }
                to.getParentFile().mkdirs();
                try (OutputStream out = new FileOutputStream(to)) {
                    for (int size; (size = zip.read(part)) > 0; ) out.write(part, 0, size);
                }
            }
        }
        if (!stamp.createNewFile()) throw new IOException(stamp + " exists");
    }

    private long packageStamp() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            return 0;
        }
    }

    private static void remove(File file) {
        final File[] inside = file.listFiles();
        if (inside != null) for (File f : inside) remove(f);
        file.delete();
    }

    /**
     * The game starts in the device's language, where it speaks it, as wide as the screen, at 960 lines whatever the
     * screen has, and without what takes a phone's GPU or memory the most: the menu has all of it.
     */
    private void firstSettings() throws IOException {
        final File settings = new File(getExternalFilesDir(null), "settings.ini");
        if (settings.exists()) return;
        final String language = Locale.getDefault().getLanguage();
        try (PrintWriter out = new PrintWriter(settings, "UTF-8")) {
            out.println("fullscreen=1");
            out.println("aspect=5");
            if (dev != null) {
                // The personal build's phone (Xiaomi 17T Pro: Dimensity 9500, Mali G1-Ultra, 12 GB, 2772 x 1280):
                // 3x (1440 lines, above the screen's 1280: drawn finer than it shows), 60 fps, light and shadows,
                // the texture packs in memory, sharp textures at an angle; the touch controls larger and lighter
                // for a 6.83" screen (they are placed in fractions of the screen, which is a third lower than a
                // tablet's)
                out.println("resolution=3");
                out.println("fps=60");
                out.println("shadows=1");
                out.println("prefetch_textures=1");
                out.println("anisotropy=16");
                out.println("touch_size=125");
                out.println("touch_opacity=70");
            } else {
                out.println("resolution=2");
                out.println("shadows=0");
                out.println("prefetch_textures=0");
            }
            out.println("ubershaders=0");
            out.println("perf_defaults=1");
            if ("pt".equals(language)) out.println("language=pt-br");
            else if ("en fr de it es ja ko".contains(language)) out.println("language=" + language);
        }
    }

    // --- the discs ---

    private void findDiscs() {
        for (int i = 0; i < 2; i++) if (disc[i] != null) look(disc[i], i);
        final File[] files = getExternalFilesDir(null).listFiles();
        if (files == null) return;
        for (File f : files) {
            final String name = f.getName().toLowerCase(Locale.ROOT);
            for (String end : IMAGES) if (name.endsWith(end)) look(f.getPath(), -1);
        }
    }

    /** Where an image goes: disc 1 or 2 by what it says itself. Asked for one of them, the answer shows there. */
    private void look(String image, int asked) {
        String told;
        if (image.startsWith("content:")) {
            try (ParcelFileDescriptor file = getContentResolver().openFileDescriptor(Uri.parse(image), "r")) {
                told = Native.identify("fd:" + file.getFd());
            } catch (IOException | RuntimeException e) {
                told = "?" + e.getMessage();
            }
        } else {
            told = Native.identify(image);
        }
        Log.i(TAG, image + ": " + told);
        if (told.startsWith("?")) {
            if (asked >= 0) {
                disc[asked] = edition[asked] = null;
                problem[asked] = told.substring(1);
            }
            return;
        }
        final String[] words = told.split(" ");
        final int number = "2".equals(words[1]) ? 1 : 0;
        if (asked < 0 && edition[number] != null) return;  // (the player's own choice stays)
        if (asked >= 0 && asked != number) disc[asked] = edition[asked] = null;
        disc[number] = image;
        edition[number] = words[0];
        problem[number] = null;
    }

    private void pick(int number) {
        startActivityForResult(
                new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), number);
    }

    @Override
    protected void onActivityResult(int number, int result, Intent chosen) {
        if (result != RESULT_OK || chosen == null || chosen.getData() == null) return;
        final Uri image = chosen.getData();
        getContentResolver().takePersistableUriPermission(image, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        show(getString(R.string.preparing));
        new Thread(() -> {
            look(image.toString(), number);
            show(null);
        }).start();
    }

    // --- a personal build: its owner's discs, its theme ---

    private Properties devSettings() {
        try (InputStream in = getAssets().open("dev/dev.properties")) {
            final Properties p = new Properties();
            p.load(in);
            return p;
        } catch (IOException e) {
            return null;  // (a public build)
        }
    }

    /** The theme the owner put in the build (assets/dev/theme.*), looped while this screen shows. */
    private MediaPlayer startTheme() {
        if (dev == null) return null;
        try {
            for (String name : getAssets().list("dev")) {
                if (!name.startsWith("theme.")) continue;
                final MediaPlayer player = new MediaPlayer();
                try (android.content.res.AssetFileDescriptor file = getAssets().openFd("dev/" + name)) {
                    player.setDataSource(file.getFileDescriptor(), file.getStartOffset(), file.getLength());
                }
                player.setLooping(true);
                player.setVolume(0f, 0f);
                player.prepare();
                dress(player);
                player.start();
                // in from silence over four seconds, to a level under the screen's sounds
                final ValueAnimator in = ValueAnimator.ofFloat(0f, .32f).setDuration(4000);
                in.addUpdateListener(a -> {
                    final float v = (float) a.getAnimatedValue();
                    if (theme == player) player.setVolume(v, v);
                });
                runOnUiThread(in::start);
                return player;
            }
        } catch (IOException | RuntimeException e) {
            Log.w(TAG, "the theme does not play", e);
        }
        return null;
    }

    /** The theme as from the far end of a hall: a large hall's reverb, the highs taken down, the lows kept. */
    private void dress(MediaPlayer player) {
        try {
            hall = new PresetReverb(0, player.getAudioSessionId());
            hall.setPreset(PresetReverb.PRESET_LARGEHALL);
            hall.setEnabled(true);
        } catch (RuntimeException e) {
            Log.w(TAG, "no reverb", e);
        }
        try {
            soft = new Equalizer(0, player.getAudioSessionId());
            final short bands = soft.getNumberOfBands();
            final short[] range = soft.getBandLevelRange();
            for (short b = 0; b < bands; b++) {
                final int hz = soft.getCenterFreq(b) / 1000;
                // -9 dB from 4 kHz up, -4 dB around 1-2 kHz, the bass +2 dB
                final int mb = hz >= 4000 ? -900 : hz >= 900 ? -400 : hz <= 250 ? 200 : 0;
                soft.setBandLevel(b, (short) Math.max(range[0], Math.min(range[1], mb)));
            }
            soft.setEnabled(true);
        } catch (RuntimeException e) {
            Log.w(TAG, "no equalizer", e);
        }
    }

    /** The theme away over a second (into the game). */
    private void fadeTheme() {
        final MediaPlayer player = theme;
        if (player == null) return;
        theme = null;
        final ValueAnimator out = ValueAnimator.ofFloat(.32f, 0f).setDuration(900);
        out.addUpdateListener(a -> {
            final float v = (float) a.getAnimatedValue();
            player.setVolume(v, v);
        });
        out.addListener(new android.animation.AnimatorListenerAdapter() {
            @Override
            public void onAnimationEnd(android.animation.Animator a) {
                player.release();
                if (hall != null) hall.release();
                if (soft != null) soft.release();
                hall = null;
                soft = null;
            }
        });
        out.start();
    }

    /**
     * Both discs from the owner's own addresses (disc1, disc2; header: "Name: value" sent with both), into the
     * folder the discs are found in. A download that stopped goes on from where it was; the screen stays on.
     */
    private void download() {
        downloading = true;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        show(getString(R.string.downloading, 1, 0, "", ""));
        new Thread(() -> {
            String failure = null;
            for (int i = 0; i < 2 && failure == null; i++) {
                // one address, or the disc's parts in order (commas or spaces between them): each part comes down
                // on its own (and goes on from where it stopped), then they are joined and checked
                final String[] parts = dev.getProperty("disc" + (i + 1), "").trim().split("[,\\s]+");
                final List<String> addresses = new ArrayList<>();
                for (String part : parts) if (part.startsWith("https://")) addresses.add(part);
                if (addresses.isEmpty()) continue;  // (empty, or the file's "put your link here")
                final File done = new File(getExternalFilesDir(null), "disc" + (i + 1) + ".iso");
                if (!done.exists()) {
                    try {
                        final List<File> pieces = new ArrayList<>();
                        for (int k = 0; k < addresses.size(); k++) {
                            final File piece = new File(done.getPath() + ".p" + (k + 1));
                            if (!piece.exists()) fetch(addresses.get(k), piece, i + 1, k, addresses.size());
                            pieces.add(piece);
                        }
                        join(pieces, done, dev.getProperty("disc" + (i + 1) + ".sha256", "").trim(), i + 1);
                    } catch (IOException e) {
                        Log.e(TAG, "disc " + (i + 1) + " download", e);
                        failure = e.getMessage();
                        break;
                    }
                }
                look(done.getPath(), i);
            }
            downloading = false;
            progress(-1f);
            final String said = failure;
            runOnUiThread(() -> getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON));
            // (the buttons back on; a failure stays written under them)
            show(null);
            if (said != null) runOnUiThread(() -> note.setText(getString(R.string.download_failed, said)));
        }).start();
    }

    private void fetch(String address, File done, int number, int piece, int pieces) throws IOException {
        final File part = new File(done.getPath() + ".part");
        long have = part.length();
        HttpURLConnection http = null;
        for (int hops = 0; ; hops++) {
            http = (HttpURLConnection) new URL(address).openConnection();
            http.setInstanceFollowRedirects(false);
            http.setConnectTimeout(15000);
            http.setReadTimeout(30000);
            final String header = dev.getProperty("header", "");
            final int colon = header.indexOf(':');
            if (colon > 0) http.setRequestProperty(header.substring(0, colon).trim(), header.substring(colon + 1).trim());
            if (have > 0) http.setRequestProperty("Range", "bytes=" + have + "-");
            final int code = http.getResponseCode();
            if (code / 100 == 3 && hops < 8 && http.getHeaderField("Location") != null) {
                address = new URL(new URL(address), http.getHeaderField("Location")).toString();  // (https to https too)
                http.disconnect();
                continue;
            }
            if (code == 416 && have > 0) {  // (all of it was there already)
                http.disconnect();
                if (!part.renameTo(done)) throw new IOException("rename");
                return;
            }
            if (code != 200 && code != 206) throw new IOException("HTTP " + code);
            if (code == 200) have = 0;  // (the server does not go on from the middle)
            break;
        }
        final long total = http.getContentLengthLong() < 0 ? -1 : have + http.getContentLengthLong();
        if (total > 0 && getExternalFilesDir(null).getUsableSpace() < total - have + (64L << 20))
            throw new IOException(getString(R.string.no_room));
        try (InputStream in = http.getInputStream(); RandomAccessFile out = new RandomAccessFile(part, "rw")) {
            out.setLength(have);
            out.seek(have);
            final byte[] buffer = new byte[1 << 20];
            long shownAt = 0;
            for (int n; (n = in.read(buffer)) > 0; ) {
                out.write(buffer, 0, n);
                have += n;
                final long now = android.os.SystemClock.uptimeMillis();
                if (now - shownAt > 500) {
                    shownAt = now;
                    final float share = total > 0 ? (piece + (float) have / total) / pieces : 0f;
                    show(getString(R.string.downloading, number, (int) (share * 100),
                                   (piece + 1) + "/" + pieces, size(have) + (total > 0 ? " / " + size(total) : "")));
                    progress(total > 0 ? (number - 1 + share) / 2f : -1f);
                }
            }
        } finally {
            http.disconnect();
        }
        if (total > 0 && have < total) throw new IOException(size(have) + " / " + size(total));
        if (!part.renameTo(done)) throw new IOException("rename");
    }

    /** The parts into the disc, in order; the disc's SHA-256 checked when one was given; the parts then go. */
    private void join(List<File> pieces, File done, String sha256, int number) throws IOException {
        show(getString(R.string.joining, number));
        final File whole = new File(done.getPath() + ".join");
        final java.security.MessageDigest digest;
        try {
            digest = java.security.MessageDigest.getInstance("SHA-256");
        } catch (java.security.NoSuchAlgorithmException e) {
            throw new IOException(e);
        }
        final byte[] buffer = new byte[1 << 20];
        try (OutputStream out = new FileOutputStream(whole)) {
            for (File piece : pieces) {
                try (InputStream in = new java.io.FileInputStream(piece)) {
                    for (int n; (n = in.read(buffer)) > 0; ) {
                        out.write(buffer, 0, n);
                        digest.update(buffer, 0, n);
                    }
                }
            }
        }
        final StringBuilder hex = new StringBuilder();
        for (byte b : digest.digest()) hex.append(String.format(Locale.ROOT, "%02x", b));
        if (!sha256.isEmpty() && !sha256.equalsIgnoreCase(hex.toString())) {
            whole.delete();
            for (File piece : pieces) piece.delete();  // (a damaged part: all of them come down again)
            throw new IOException(getString(R.string.damaged));
        }
        if (!whole.renameTo(done)) throw new IOException("rename");
        for (File piece : pieces) piece.delete();
    }

    /** Both discs' share done, 0..1 (-1: none): the bar and the backdrop's light band. */
    private void progress(float done) {
        runOnUiThread(() -> {
            if (reel != null) reel.setProgress(done);
            if (bar == null) return;
            bar.setVisibility(done < 0 ? View.GONE : View.VISIBLE);
            if (done >= 0) bar.setProgress((int) (done * 1000));
        });
    }

    private static String size(long bytes) {
        return String.format(Locale.ROOT, "%.2f GB", bytes / 1e9);
    }

    // --- the game ---

    private Intent game() {
        getPreferences(MODE_PRIVATE).edit()
                .putString(GameActivity.DISC1, disc[0])
                .putString(GameActivity.DISC2, disc[1])
                .apply();
        return new Intent()
                .putExtra(GameActivity.EDITION, edition[0])
                .putExtra(GameActivity.DISC1, disc[0])
                .putExtra(GameActivity.DISC2, disc[1]);
    }

    private void start(Intent with) {
        fadeTheme();
        startActivity(new Intent(this, GameActivity.class).putExtras(with));
        finish();
    }

    // --- the screen ---

    private static final int RED = Color.rgb(196, 30, 36), CYAN = Color.rgb(110, 220, 210),
            TEXT = Color.rgb(214, 232, 220), PANEL = Color.rgb(12, 26, 30);

    private int dp(float size) {
        return Math.round(size * getResources().getDisplayMetrics().density);
    }

    private TextView text(float size, int color) {
        final TextView view = new TextView(this);
        view.setTextSize(size);
        view.setTextColor(color);
        view.setTypeface(Typeface.create("sans-serif-condensed", Typeface.NORMAL));
        return view;
    }

    private Button button(String label) {
        final Button view = new Button(this);
        view.setText(label);
        view.setTextColor(TEXT);
        view.setAllCaps(true);
        final GradientDrawable plain = new GradientDrawable(), lit = new GradientDrawable();
        plain.setColor(PANEL);
        plain.setStroke(dp(1), CYAN);
        lit.setColor(Color.rgb(24, 62, 66));
        lit.setStroke(dp(2), RED);
        final android.graphics.drawable.StateListDrawable look = new android.graphics.drawable.StateListDrawable();
        look.addState(new int[] {android.R.attr.state_pressed}, lit);
        look.addState(new int[] {android.R.attr.state_focused}, lit);
        look.addState(new int[] {}, plain);
        view.setBackground(look);
        view.setPadding(dp(20), dp(10), dp(20), dp(10));
        return view;
    }

    private void buildScreen() {
        final LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(48), dp(32), dp(48), dp(32));
        final TextView title = text(26, TEXT);
        title.setText(R.string.app_name);
        title.setTypeface(Typeface.create("sans-serif-condensed", Typeface.BOLD));
        page.addView(title);
        final View line = new View(this);
        line.setBackgroundColor(RED);
        final LinearLayout.LayoutParams thin = new LinearLayout.LayoutParams(dp(96), dp(2));
        thin.setMargins(0, dp(6), 0, dp(20));
        page.addView(line, thin);
        for (int i = 0; i < 2; i++) {
            final int number = i;
            final LinearLayout row = new LinearLayout(this);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setPadding(0, 0, 0, dp(12));
            shown[i] = text(17, TEXT);
            row.addView(shown[i], new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
            choose[i] = button(getString(R.string.choose));
            choose[i].setOnClickListener(v -> pick(number));
            row.addView(choose[i]);
            page.addView(row);
        }
        if (dev != null) {
            both = button(getString(R.string.download_both));
            both.setOnClickListener(v -> download());
            page.addView(both, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                                                             ViewGroup.LayoutParams.WRAP_CONTENT));
        }
        note = text(14, CYAN);
        note.setPadding(0, dp(6), 0, dp(20));
        page.addView(note);
        play = button(getString(R.string.play));
        play.setOnClickListener(v -> start(game()));
        page.addView(play, new LinearLayout.LayoutParams(dp(220), ViewGroup.LayoutParams.WRAP_CONTENT));
        final ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(Color.rgb(4, 9, 11));
        scroll.addView(page);
        if (dev == null || !ReelView.available(this)) {
            setContentView(scroll);
            return;
        }
        // A personal build with its owner's launcher art: the reel behind, the box floating at the right, the
        // download's bar, and everything coming in one after the other
        scroll.setBackgroundColor(Color.TRANSPARENT);
        // a column of its own width (the buttons beside their discs, not across the screen) and larger letters:
        // the note under the buttons reads at arm's length
        final android.util.DisplayMetrics screen = getResources().getDisplayMetrics();
        final int column = Math.min(dp(640), Math.round(screen.widthPixels * .5f));
        scroll.removeView(page);
        scroll.addView(page, new FrameLayout.LayoutParams(column, ViewGroup.LayoutParams.WRAP_CONTENT));
        title.setTextSize(34);
        for (TextView v : shown) v.setTextSize(20);
        note.setTextSize(17);
        note.setShadowLayer(dp(4), 0, 0, Color.BLACK);
        for (TextView v : shown) v.setShadowLayer(dp(4), 0, 0, Color.BLACK);
        for (Button b : choose) b.setMinWidth(dp(150));
        if (both != null) both.setMinWidth(dp(260));
        play.getLayoutParams().width = dp(260);
        play.setTextSize(18);
        final FrameLayout stage = new FrameLayout(this);
        reel = new ReelView(this);
        stage.addView(reel, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                                                          ViewGroup.LayoutParams.MATCH_PARENT));
        final ImageView box = new ImageView(this);
        try (InputStream in = getAssets().open("dev/art/0-front")) {
            box.setImageBitmap(BitmapFactory.decodeStream(in));
        } catch (IOException e) {
            box.setVisibility(View.GONE);
        }
        box.setAdjustViewBounds(true);
        box.setElevation(dp(24));
        final FrameLayout.LayoutParams boxAt = new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                                                                            Math.round(getResources().getDisplayMetrics().heightPixels * .52f),
                                                                            Gravity.END | Gravity.CENTER_VERTICAL);
        boxAt.setMargins(0, 0, Math.round(getResources().getDisplayMetrics().widthPixels * .07f), 0);
        stage.addView(box, boxAt);
        // (the page keeps to the left of the box: the box takes the right two fifths)
        final FrameLayout.LayoutParams pageAt = new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                                                                             ViewGroup.LayoutParams.MATCH_PARENT);
        pageAt.setMargins(0, 0, Math.round(getResources().getDisplayMetrics().widthPixels * .4f), 0);
        stage.addView(scroll, pageAt);
        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);
        bar.setVisibility(View.GONE);
        bar.setProgressTintList(android.content.res.ColorStateList.valueOf(CYAN));
        bar.setProgressBackgroundTintList(android.content.res.ColorStateList.valueOf(Color.argb(90, 196, 30, 36)));
        final FrameLayout.LayoutParams barAt = new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(6),
                                                                            Gravity.BOTTOM);
        barAt.setMargins(dp(48), 0, dp(48), dp(28));
        stage.addView(bar, barAt);
        setContentView(stage);

        // the box: in from the right, then floating, turning a little in depth
        box.setCameraDistance(dp(2400));
        box.post(() -> box.setPivotX(box.getWidth()));  // (turning about its right edge: it stays on the screen)
        box.setAlpha(0f);
        box.setTranslationX(dp(120));
        box.animate().alpha(1f).translationX(0).setStartDelay(900).setDuration(1400)
                .setInterpolator(new DecelerateInterpolator(2f)).start();
        final ObjectAnimator turn = ObjectAnimator.ofFloat(box, View.ROTATION_Y, -9f, -2f);
        turn.setDuration(5200);
        turn.setRepeatMode(ValueAnimator.REVERSE);
        turn.setRepeatCount(ValueAnimator.INFINITE);
        turn.setStartDelay(2300);
        turn.start();
        final ObjectAnimator bob = ObjectAnimator.ofFloat(box, View.TRANSLATION_Y, -dp(6), dp(6));
        bob.setDuration(3600);
        bob.setRepeatMode(ValueAnimator.REVERSE);
        bob.setRepeatCount(ValueAnimator.INFINITE);
        bob.start();
        // the page: each line in after the one before, from the left
        for (int i = 0; i < page.getChildCount(); i++) {
            final View v = page.getChildAt(i);
            v.setAlpha(0f);
            v.setTranslationX(-dp(36));
            v.animate().alpha(1f).translationX(0).setStartDelay(300 + 160L * i).setDuration(700)
                    .setInterpolator(new DecelerateInterpolator(1.6f)).start();
        }
        // the red line under the title draws itself out
        line.setPivotX(0);
        line.setScaleX(0f);
        line.animate().scaleX(1f).setStartDelay(500).setDuration(900).setInterpolator(new DecelerateInterpolator()).start();
        // the title's glow breathes
        title.setShadowLayer(dp(10), 0, 0, RED);
        final ValueAnimator glow = ValueAnimator.ofFloat(4f, 14f).setDuration(2400);
        glow.setRepeatMode(ValueAnimator.REVERSE);
        glow.setRepeatCount(ValueAnimator.INFINITE);
        glow.addUpdateListener(a -> title.setShadowLayer(dp((float) a.getAnimatedValue()), 0, 0, RED));
        glow.start();
    }

    /** The discs as they stand, with a message under them (null: what is missing, or where they can also be put). */
    private void show(String message) {
        runOnUiThread(() -> {
            for (int i = 0; i < 2; i++) {
                final String state = edition[i] != null ? name(edition[i])
                        : problem[i] != null ? getString(R.string.refused, problem[i])
                        : getString(R.string.none);
                shown[i].setText(getString(R.string.disc, i + 1, state));
                choose[i].setEnabled(message == null);
            }
            if (both != null) {
                both.setEnabled(message == null && !downloading);
                both.setAlpha(both.isEnabled() ? 1f : .4f);
            }
            final boolean pair = edition[0] != null && (edition[1] == null || edition[0].equals(edition[1]));
            play.setEnabled(message == null && ready && pair);
            play.setAlpha(play.isEnabled() ? 1f : .4f);
            if (play.isEnabled()) play.requestFocus();
            note.setText(message != null ? message
                    : edition[0] != null && !pair ? getString(R.string.mixed)
                    : getString(R.string.folder, getExternalFilesDir(null).getPath()));
        });
    }

    private String name(String edition) {
        switch (edition) {
            case "GGSPA4": return getString(R.string.europe);
            case "GGSJA4": return getString(R.string.japan);
            case "GGSJA4-KO": return getString(R.string.korea);
            default: return getString(R.string.usa);
        }
    }
}
