package megler.test.codec;

import android.app.Activity;
import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.media.MediaFormat;
import android.os.Bundle;
import android.graphics.Color;
import android.graphics.SurfaceTexture;
import android.os.SystemClock;
import android.util.Log;
import android.view.Gravity;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.TextureView;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.TextView;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.nio.ByteBuffer;

/*
 * MediaCodec's H.264 on BlackBerry 10: the codec list (and whether it says the decoder is the hardware's), then a 576x1024
 * stream of 300 access units (assets/test576.h264, split at its AUDs) decoded to buffers as fast as it goes, the pictures
 * counted, the first one's size and a few of its luma bytes said, the speed in pictures a second ("CodecTest").
 *
 * Before that the stream is shown, 30 pictures a second: in a SurfaceView, then in a TextureView that stands still, moves, is
 * turned, is half seen through, has a round corner for its clip, and stands still again, some seconds each, a line of text over
 * it that says which (app/bb10/video.c shows each of them its own way). To be looked at.
 */
public class Main extends Activity {
    static final String T = "CodecTest";
    TextView text, over;
    FrameLayout all;
    volatile boolean playing;
    final StringBuilder said = new StringBuilder();

    void say(final String line) {
        Log.i(T, line);
        runOnUiThread(() -> { said.append(line).append('\n'); text.setText(said); });
    }

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        text = new TextView(this);
        text.setTextSize(10);
        all = new FrameLayout(this);
        all.addView(text);
        over = new TextView(this);
        over.setTextColor(Color.WHITE);
        over.setBackgroundColor(0x80000000);
        over.setTextSize(20);
        over.setPadding(20, 10, 20, 10);
        setContentView(all);
        new Thread(this::run, "codec test").start();
    }

    void run() {
        try {
            for (MediaCodecInfo i : new MediaCodecList(MediaCodecList.ALL_CODECS).getCodecInfos())
                say("codec " + i.getName() + " " + String.join(",", i.getSupportedTypes()));
            byte[] s;
            try (InputStream in = getAssets().open("test576.h264"); ByteArrayOutputStream o = new ByteArrayOutputStream()) {
                byte[] buf = new byte[65536];
                int n;
                while ((n = in.read(buf)) > 0) o.write(buf, 0, n);
                s = o.toByteArray();
            }
            shown(s);
            for (int round = 0; round < 2; round++) decode(s, round, false);
            /* (and paced as a player plays it, 30 a second, twice through: the log's processor lines say what it costs) */
            decode(s, 2, true);
            decode(s, 3, true);
        } catch (Throwable e) {
            say("FAILED " + e);
        }
    }

    static final int W = 432, H = 768;

    void put(View v) {
        FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(W, H, Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        p.topMargin = 200;
        all.addView(v, p);
        FrameLayout.LayoutParams o = new FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        o.topMargin = 230;
        all.addView(over, o);
    }

    void stage(String name) {
        Log.i(T, "stage: " + name);
        runOnUiThread(() -> over.setText(name));
        SystemClock.sleep(4000);
    }

    void shown(byte[] s) throws Exception {
        final Surface[] on = new Surface[1];
        final View[] in = new View[1];
        final Object lock = new Object();
        for (int k = 0; k < 2; k++) {
            final boolean texture = k == 1;
            on[0] = null;
            runOnUiThread(() -> {
                if (texture) {
                    TextureView v = new TextureView(this);
                    v.setSurfaceTextureListener(new TextureView.SurfaceTextureListener() {
                        @Override public void onSurfaceTextureAvailable(SurfaceTexture t, int w, int h) { synchronized (lock) { on[0] = new Surface(t); lock.notifyAll(); } }
                        @Override public void onSurfaceTextureSizeChanged(SurfaceTexture t, int w, int h) {}
                        @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture t) { return true; }
                        @Override public void onSurfaceTextureUpdated(SurfaceTexture t) {}
                    });
                    put(in[0] = v);
                } else {
                    SurfaceView v = new SurfaceView(this);
                    v.getHolder().addCallback(new SurfaceHolder.Callback() {
                        @Override public void surfaceCreated(SurfaceHolder h) { synchronized (lock) { on[0] = h.getSurface(); lock.notifyAll(); } }
                        @Override public void surfaceChanged(SurfaceHolder h, int f, int w, int hh) {}
                        @Override public void surfaceDestroyed(SurfaceHolder h) {}
                    });
                    put(in[0] = v);
                }
            });
            synchronized (lock) { while (on[0] == null) lock.wait(); }
            playing = true;
            final Surface to = on[0];
            Thread t = new Thread(() -> { try { play(s, to); } catch (Throwable e) { say("FAILED playing " + e); } }, "shown");
            t.start();
            final View v = in[0];
            if (texture) {
                stage("texture, still");
                runOnUiThread(() -> v.animate().translationY(260).setDuration(3900).start());
                stage("texture, moving");
                runOnUiThread(() -> { v.setTranslationY(0); v.setRotation(20); });
                stage("texture, turned");
                runOnUiThread(() -> { v.setRotation(0); v.setAlpha(0.4f); });
                stage("texture, half seen");
                runOnUiThread(() -> {
                    v.setAlpha(1);
                    v.setOutlineProvider(new android.view.ViewOutlineProvider() {
                        @Override public void getOutline(View w, android.graphics.Outline o) { o.setRoundRect(0, 0, w.getWidth(), w.getHeight(), 90); }
                    });
                    v.setClipToOutline(true);
                });
                stage("texture, round");
                runOnUiThread(() -> v.setClipToOutline(false));
                stage("texture, still again");
            } else {
                stage("surface");
                stage("surface, later");
            }
            playing = false;
            t.join();
            runOnUiThread(() -> { all.removeView(v); all.removeView(over); });
            SystemClock.sleep(500);
        }
    }

    /* The stream again and again into a surface, 30 pictures a second, until `playing` is over. */
    void play(byte[] s, Surface to) throws Exception {
        MediaCodec c = MediaCodec.createDecoderByType(MediaFormat.MIMETYPE_VIDEO_AVC);
        c.configure(MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC, 576, 1024), to, null, 0);
        c.start();
        MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
        int pos = 0, fed = 0, pictures = 0;
        final long t0 = SystemClock.uptimeMillis();
        while (playing) {
            int i = c.dequeueInputBuffer(0);
            if (i >= 0) {
                ByteBuffer ib = c.getInputBuffer(i);
                int end = pos + 4;
                while (end + 4 < s.length && !(s[end] == 0 && s[end + 1] == 0 && s[end + 2] == 0 && s[end + 3] == 1 && (s[end + 4] & 0x1f) == 9)) end++;
                if (end + 4 >= s.length) end = s.length;
                ib.clear();
                ib.put(s, pos, end - pos);
                c.queueInputBuffer(i, 0, end - pos, fed++ * 33333L, 0);
                pos = end == s.length ? 0 : end;
            }
            int o = c.dequeueOutputBuffer(info, 5000);
            if (o < 0) continue;
            long wait = t0 + pictures * 1000L / 30 - SystemClock.uptimeMillis();
            if (wait > 0) SystemClock.sleep(wait);
            c.releaseOutputBuffer(o, true);
            pictures++;
        }
        say("shown " + pictures + " pictures in " + (SystemClock.uptimeMillis() - t0) + " ms");
        c.stop();
        c.release();
    }

    void decode(byte[] s, int round, boolean paced) throws Exception {
        MediaCodec c = MediaCodec.createDecoderByType(MediaFormat.MIMETYPE_VIDEO_AVC);
        MediaFormat f = MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC, 576, 1024);
        c.configure(f, null, null, 0);
        c.start();
        say("round " + round + ": decoder " + c.getName());
        MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
        int pos = 0, fed = 0, pictures = 0;
        boolean inDone = false, outDone = false;
        long t0 = SystemClock.uptimeMillis(), tFirst = 0;
        while (!outDone && SystemClock.uptimeMillis() - t0 < 30000) {
            if (paced && fed * 33L > SystemClock.uptimeMillis() - t0) {
                SystemClock.sleep(2);
            } else if (!inDone) {
                int i = c.dequeueInputBuffer(10000);
                if (i >= 0) {
                    ByteBuffer ib = c.getInputBuffer(i);
                    int end = pos + 4;
                    while (end + 4 < s.length && !(s[end] == 0 && s[end + 1] == 0 && s[end + 2] == 0 && s[end + 3] == 1 && (s[end + 4] & 0x1f) == 9)) end++;
                    if (end + 4 >= s.length) end = s.length;
                    ib.clear();
                    ib.put(s, pos, end - pos);
                    boolean last = end == s.length;
                    c.queueInputBuffer(i, 0, end - pos, fed * 33333L, last ? MediaCodec.BUFFER_FLAG_END_OF_STREAM : 0);
                    pos = end;
                    fed++;
                    inDone = last;
                }
            }
            int o = c.dequeueOutputBuffer(info, inDone ? 10000 : 0);
            if (o >= 0) {
                if (info.size > 0) {
                    if (pictures == 0) {
                        tFirst = SystemClock.uptimeMillis();
                        MediaFormat of = c.getOutputFormat();
                        say("first picture after " + (tFirst - t0) + " ms: " + info.size + " bytes, " + of.getInteger(MediaFormat.KEY_WIDTH) + "x"
                            + of.getInteger(MediaFormat.KEY_HEIGHT));
                    }
                    pictures++;
                }
                c.releaseOutputBuffer(o, false);
                if ((info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) outDone = true;
            }
        }
        long t1 = SystemClock.uptimeMillis();
        say("round " + round + (paced ? " (paced)" : "") + ": " + fed + " in, " + pictures + " pictures in " + (t1 - t0) + " ms, "
            + String.format("%.1f", pictures > 1 ? (pictures - 1) * 1000.0 / (t1 - tFirst) : 0) + " a second");
        c.stop();
        c.release();
    }
}
