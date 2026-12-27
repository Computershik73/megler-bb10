package megler.test.sound;

import android.app.Activity;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import android.media.MediaMetadata;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.os.Bundle;
import android.os.SystemClock;
import android.util.Log;
import android.widget.TextView;

/*
 * Sound, in front and behind: a quiet 440 Hz tone through an AudioTrack for 90 s, its playback head said every 2 s
 * ("SoundCheck: ..."), and the activity's pauses and resumes. Played on while the app is not in front, as a music app's
 * is: what reaches the speaker is what the head says went out. A media session tells the phone what plays (the lock
 * screen's controls), and their buttons pause, play and skip ("SoundCheck: session ...").
 */
public final class Main extends Activity {
    private volatile boolean stop, paused;
    private MediaSession session;
    private TextView text;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        text = new TextView(this);
        text.setTextSize(22);
        text.setText("Megler sound checks: a tone for 90 s");
        setContentView(text);
        session = new MediaSession(this, "tone");
        session.setCallback(new MediaSession.Callback() {
            @Override public void onPlay() { Log.i("SoundCheck", "session: play"); paused = false; state(PlaybackState.STATE_PLAYING); }
            @Override public void onPause() { Log.i("SoundCheck", "session: pause"); paused = true; state(PlaybackState.STATE_PAUSED); }
            @Override public void onStop() { Log.i("SoundCheck", "session: stop"); paused = true; state(PlaybackState.STATE_STOPPED); }
            @Override public void onSkipToNext() { Log.i("SoundCheck", "session: next"); }
            @Override public void onSkipToPrevious() { Log.i("SoundCheck", "session: previous"); }
        });
        Bitmap art = Bitmap.createBitmap(128, 128, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(art);
        c.drawColor(0xff2a5db0);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setColor(0xffffc107);
        c.drawCircle(64, 64, 40, p);
        session.setMetadata(new MediaMetadata.Builder()
            .putString(MediaMetadata.METADATA_KEY_TITLE, "A 440 Hz tone")
            .putString(MediaMetadata.METADATA_KEY_ARTIST, "Megler sound checks")
            .putString(MediaMetadata.METADATA_KEY_ALBUM, "BlackBerry 10")
            .putLong(MediaMetadata.METADATA_KEY_DURATION, 90000)
            .putBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART, art).build());
        session.setActive(true);
        state(PlaybackState.STATE_PLAYING);
        new Thread(this::play, "tone").start();
    }

    private void state(int s) {
        session.setPlaybackState(new PlaybackState.Builder()
            .setActions(PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PAUSE | PlaybackState.ACTION_PLAY_PAUSE | PlaybackState.ACTION_SKIP_TO_NEXT | PlaybackState.ACTION_SKIP_TO_PREVIOUS)
            .setState(s, 0, 1).build());
    }

    @Override protected void onPause() { super.onPause(); Log.i("SoundCheck", "activity paused"); }
    @Override protected void onResume() { super.onResume(); Log.i("SoundCheck", "activity resumed"); }
    @Override protected void onStop() { super.onStop(); Log.i("SoundCheck", "activity stopped"); }

    private void play() {
        final int rate = 44100;
        int min = AudioTrack.getMinBufferSize(rate, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_16BIT);
        AudioTrack t = new AudioTrack.Builder()
            .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            .setAudioFormat(new AudioFormat.Builder().setSampleRate(rate).setEncoding(AudioFormat.ENCODING_PCM_16BIT).setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build())
            .setBufferSizeInBytes(Math.max(min, rate)).setTransferMode(AudioTrack.MODE_STREAM).build();
        short[] buf = new short[2 * 2048];
        double phase = 0, step = 2 * Math.PI * 440 / rate;
        /*
         * The first String.format loads the formatter and the locale's number symbols (ICU's): most of a second on the Leap
         * when it was first done between two writes, and the track ran dry. Done here, before the sound, and timed.
         */
        long f0 = SystemClock.uptimeMillis();
        String.format("%.1f", 1.5);
        long f1 = SystemClock.uptimeMillis();
        String.format("t=%.1f s: head %d frames", 2.5, 7);
        long f2 = SystemClock.uptimeMillis();
        java.text.NumberFormat.getInstance().format(1234.5);
        long f3 = SystemClock.uptimeMillis();
        new java.text.SimpleDateFormat("yyyy-MM-dd HH:mm").format(new java.util.Date());
        long f4 = SystemClock.uptimeMillis();
        Log.i("SoundCheck", "the first String.format " + (f1 - f0) + " ms, the second " + (f2 - f1) + " ms; NumberFormat " + (f3 - f2) + " ms; SimpleDateFormat " + (f4 - f3) + " ms");
        long start = SystemClock.elapsedRealtime(), said = start;
        long written = 0;
        t.play();
        Log.i("SoundCheck", "playing, state " + t.getPlayState() + ", buffer " + Math.max(min, rate) + " bytes");
        while (!stop && SystemClock.elapsedRealtime() - start < 90000) {
            if (paused) {
                if (t.getPlayState() == AudioTrack.PLAYSTATE_PLAYING) t.pause();
                SystemClock.sleep(50);
                continue;
            }
            if (t.getPlayState() != AudioTrack.PLAYSTATE_PLAYING) t.play();
            for (int i = 0; i < buf.length; i += 2) {
                short v = (short) (Math.sin(phase) * 1500);
                buf[i] = v;
                buf[i + 1] = v;
                phase += step;
                if (phase > 2 * Math.PI) phase -= 2 * Math.PI;
            }
            int w = t.write(buf, 0, buf.length);
            if (w > 0) written += w / 2;
            long now = SystemClock.elapsedRealtime();
            if (now - said >= 2000) {
                said = now;
                double secs = (now - start) / 1000.0;
                int head = t.getPlaybackHeadPosition();
                Log.i("SoundCheck", String.format("t=%.1f s: head %d frames (%.1f s of sound), written %d", secs, head, head / (double) rate, written));
                final String s = String.format("t=%.0f s, %.1f s of sound", secs, head / (double) rate);
                runOnUiThread(() -> text.setText("Megler sound checks: " + s));
            }
        }
        t.stop();
        t.release();
        Log.i("SoundCheck", "SOUND DONE");
        runOnUiThread(() -> { state(PlaybackState.STATE_STOPPED); session.setActive(false); });
    }

    @Override protected void onDestroy() { stop = true; super.onDestroy(); }
}
