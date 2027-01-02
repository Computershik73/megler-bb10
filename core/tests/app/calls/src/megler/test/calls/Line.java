package megler.test.calls;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.os.Handler;
import android.os.IBinder;
import android.util.Log;

/** The service that waits for calls, its own quiet notification meanwhile, and rings. */
public final class Line extends Service {
    private static final int LINE = 1, CALL = 2;
    private final Handler handler = new Handler();
    private int calls;
    private boolean waits;

    private PendingIntent page(String action, int request) {
        return PendingIntent.getActivity(this, request, new Intent(this, Ringing.class).setAction(action), PendingIntent.FLAG_UPDATE_CURRENT);
    }

    @Override public void onCreate() {
        final NotificationManager m = getSystemService(NotificationManager.class);
        m.createNotificationChannel(new NotificationChannel("line", "The line", NotificationManager.IMPORTANCE_LOW));
        m.createNotificationChannel(new NotificationChannel("calls", "Calls", NotificationManager.IMPORTANCE_HIGH));
    }

    private void quiet() {
        startForeground(LINE, new Notification.Builder(this, "line").setSmallIcon(android.R.drawable.sym_call_incoming).setContentTitle("Megler call checks").setContentText("Waiting for a call").build());
    }

    @Override public int onStartCommand(Intent i, int flags, int id) {
        final String what = i == null ? null : i.getAction();
        if ("decline".equals(what)) Log.i("CallCheck", "declined");
        if (!waits) for (int k = 1; k <= 2; k++) handler.postDelayed(this::ring, 20000L * k);
        waits = true;
        if ("decline".equals(what) || "over".equals(what)) {
            quiet();
            getSystemService(NotificationManager.class).cancel(CALL);
            return START_NOT_STICKY;
        }
        quiet();
        return START_NOT_STICKY;
    }

    /* (Notification.CallStyle is newer than the library this is built against.) */
    private static Notification.Style comesIn(PendingIntent decline, PendingIntent answer) {
        try {
            return (Notification.Style) Class.forName("android.app.Notification$CallStyle").getMethod("forIncomingCall", android.app.Person.class, PendingIntent.class, PendingIntent.class)
                .invoke(null, new android.app.Person.Builder().setName("Ada Lovelace").build(), decline, answer);
        } catch (ReflectiveOperationException e) { throw new IllegalStateException(e); }
    }
    private void ring() {
        calls++;
        Log.i("CallCheck", "call " + calls + " comes in, the app " + (Main.front ? "in front" : "not in front"));
        final PendingIntent decline = PendingIntent.getService(this, 9, new Intent(this, Line.class).setAction("decline"), PendingIntent.FLAG_UPDATE_CURRENT);
        final Notification n = new Notification.Builder(this, "calls").setSmallIcon(android.R.drawable.sym_call_incoming).setCategory(Notification.CATEGORY_CALL)
            .setContentTitle("Ada Lovelace").setContentText("Incoming call " + calls).setOngoing(true).setContentIntent(page("the notification", 1))
            .setFullScreenIntent(page("the full-screen intent", 2), true)
            .addAction(new Notification.Action.Builder(null, "Answer", page("Answer", 3)).build())
            .addAction(new Notification.Action.Builder(null, "Decline", decline).build()).build();
        // (The first as a notification of its own, with buttons of its own; the second as the service's and by a call's style, whose buttons are the system's, as WhatsApp's and Telegram's are.)
        if (calls == 1) getSystemService(NotificationManager.class).notify(CALL, n);
        else startForeground(LINE, new Notification.Builder(this, "calls").setSmallIcon(android.R.drawable.sym_call_incoming)
            .setStyle(comesIn(decline, page("Answer", 3)))
            .setOngoing(true).setContentIntent(page("the notification", 1)).setFullScreenIntent(page("the full-screen intent", 2), true).build());
    }

    @Override public IBinder onBind(Intent i) { return null; }
}
