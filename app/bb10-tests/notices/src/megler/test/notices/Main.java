package megler.test.notices;

import android.app.Activity;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.media.AudioManager;
import android.os.Bundle;
import android.os.Handler;
import android.util.Log;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

/*
 * What an app asks of the phone around it, a button each; what comes back is said in the log ("NoticesTest") and at the top:
 *
 *   Post, Again, Quiet   a notification 5 s later (time to put the app away): a new one, the same one with other words, one of
 *                        a channel of low importance. Pressed in the Hub it opens this page with its number.
 *   Call                 a call that comes in, with Answer (opens this page) and Decline (a broadcast)
 *   Clear                all of them taken away
 *   Copy, Paste          a text with Cyrillic and an emoji into the phone's clipboard, and what is in it
 *   Louder, Softer       the media volume, each change of it said (VOLUME_CHANGED_ACTION), the phone's keys' too
 */
public class Main extends Activity {
    static final String T = "NoticesTest", DECLINE = "megler.test.notices.DECLINE";
    final Handler handler = new Handler();
    final StringBuilder said = new StringBuilder();
    TextView text;
    NotificationManager notices;
    ClipboardManager clip;
    AudioManager audio;
    int count;

    void say(String line) {
        Log.i(T, line);
        said.insert(0, line + "\n");
        text.setText(said);
    }

    final BroadcastReceiver heard = new BroadcastReceiver() {
        @Override public void onReceive(Context c, Intent i) {
            if (DECLINE.equals(i.getAction())) say("declined, call " + i.getIntExtra("call", -1));
            else say("volume now " + audio.getStreamVolume(AudioManager.STREAM_MUSIC) + " of " + audio.getStreamMaxVolume(AudioManager.STREAM_MUSIC)
                     + (audio.isStreamMute(AudioManager.STREAM_MUSIC) ? ", muted" : ""));
        }
    };

    PendingIntent page(String what, int n) {
        return PendingIntent.getActivity(this, n, new Intent(this, Main.class).putExtra("page", what + " " + n), PendingIntent.FLAG_UPDATE_CURRENT);
    }

    Notification.Builder one(String channel, String title, String words) {
        return new Notification.Builder(this, channel).setSmallIcon(android.R.drawable.ic_dialog_info).setContentTitle(title).setContentText(words).setAutoCancel(true);
    }

    void later(String what, Runnable r) {
        say(what + " in 5 s; areNotificationsEnabled " + notices.areNotificationsEnabled());
        handler.postDelayed(() -> { r.run(); say(what + ": posted"); }, 5000);
    }

    void button(LinearLayout to, String name, View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(name);
        b.setAllCaps(false);
        b.setOnClickListener(l);
        to.addView(b, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
    }

    LinearLayout row(LinearLayout in) {
        LinearLayout r = new LinearLayout(this);
        in.addView(r, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        return r;
    }

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        LinearLayout all = new LinearLayout(this);
        all.setOrientation(LinearLayout.VERTICAL);
        text = new TextView(this);
        text.setTextSize(15);
        notices = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
        clip = (ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
        audio = (AudioManager) getSystemService(AUDIO_SERVICE);
        notices.createNotificationChannel(new NotificationChannel("news", "News", NotificationManager.IMPORTANCE_HIGH));
        notices.createNotificationChannel(new NotificationChannel("low", "Quiet", NotificationManager.IMPORTANCE_LOW));
        IntentFilter f = new IntentFilter(DECLINE);
        f.addAction("android.media.VOLUME_CHANGED_ACTION");
        registerReceiver(heard, f);
        LinearLayout r = row(all);
        button(r, "Post", v -> later("a new one", () -> { count++; notices.notify(count, one("news", "Письмо " + count, "Привет из Android \uD83D\uDE00 номер " + count).setContentIntent(page("notice", count)).build()); }));
        button(r, "Again", v -> later("the same", () -> notices.notify(count, one("news", "Письмо " + count + ", ещё раз", "Другой текст").setContentIntent(page("notice", count)).build())));
        button(r, "Quiet", v -> later("a quiet one", () -> { count++; notices.notify(count, one("low", "Тихое " + count, "Без звука").setContentIntent(page("quiet", count)).build()); }));
        r = row(all);
        button(r, "Call", v -> later("a call", () -> {
            count++;
            PendingIntent decline = PendingIntent.getBroadcast(this, count, new Intent(DECLINE).setPackage(getPackageName()).putExtra("call", count), PendingIntent.FLAG_UPDATE_CURRENT);
            notices.notify(count, one("news", "Входящий звонок", "Анна").setCategory(Notification.CATEGORY_CALL).setFullScreenIntent(page("call", count), true)
                .setContentIntent(page("call", count)).addAction(new Notification.Action.Builder(null, "Ответить", page("answer", count)).build())
                .addAction(new Notification.Action.Builder(null, "Отклонить", decline).build()).build());
        }));
        button(r, "Clear", v -> { notices.cancelAll(); say("all taken away; active " + notices.getActiveNotifications().length); });
        r = row(all);
        button(r, "Copy", v -> { count++; clip.setPrimaryClip(ClipData.newPlainText("test", "Скопировано в Android \uD83D\uDE00 " + count)); say("copied " + count); });
        button(r, "Paste", v -> {
            ClipData c = clip.getPrimaryClip();
            say("clipboard: " + (c == null ? "nothing" : "\"" + c.getItemAt(0).coerceToText(this) + "\""));
        });
        r = row(all);
        button(r, "Softer", v -> { audio.adjustStreamVolume(AudioManager.STREAM_MUSIC, AudioManager.ADJUST_LOWER, 0); say("asked softer"); });
        button(r, "Louder", v -> { audio.adjustStreamVolume(AudioManager.STREAM_MUSIC, AudioManager.ADJUST_RAISE, 0); say("asked louder"); });
        all.addView(text);
        setContentView(all);
        say("volume " + audio.getStreamVolume(AudioManager.STREAM_MUSIC) + " of " + audio.getStreamMaxVolume(AudioManager.STREAM_MUSIC));
        opened(getIntent(), "started");
    }

    void opened(Intent i, String how) { say(how + ", page: " + (i == null ? null : i.getStringExtra("page"))); }

    @Override protected void onNewIntent(Intent i) { super.onNewIntent(i); opened(i, "opened again"); }
    @Override protected void onResume() { super.onResume(); say("resumed"); }
    @Override protected void onPause() { super.onPause(); say("paused"); }
    @Override protected void onDestroy() { unregisterReceiver(heard); super.onDestroy(); }
}
