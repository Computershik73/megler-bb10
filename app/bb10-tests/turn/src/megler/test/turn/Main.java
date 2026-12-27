package megler.test.turn;

import android.app.Activity;
import android.content.pm.ActivityInfo;
import android.content.res.Configuration;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.os.Bundle;
import android.util.Log;
import android.view.MotionEvent;
import android.view.View;

/** One view: six buttons that ask for the screen's ways, what the screen is now, its four corners marked, and the last touch as a cross. */
public class Main extends Activity {
    static final String TAG = "TurnTest";
    static final String[] NAMES = { "Landscape", "Portrait", "Any", "Reverse", "Side by sensor", "Locked" };
    static final int[] WAYS = { ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE, ActivityInfo.SCREEN_ORIENTATION_PORTRAIT, ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED,
        ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE, ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE, ActivityInfo.SCREEN_ORIENTATION_LOCKED };
    private Screen view;

    class Screen extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private float x = -1, y = -1;
        private int touches;

        Screen() { super(Main.this); }

        /* The buttons: two rows of three across the middle. */
        private int button(float px, float py) {
            int w = getWidth() / 3, h = getHeight() / 6, col = (int) (px / w), row = (int) ((py - getHeight() / 2f) / h);
            return py < getHeight() / 2f || row > 1 || col > 2 ? -1 : row * 3 + col;
        }

        @Override
        protected void onDraw(Canvas c) {
            int w = getWidth(), h = getHeight(), i;
            c.drawColor(0xFF203040);
            int[] corners = { Color.RED, Color.GREEN, Color.BLUE, Color.YELLOW };
            for (i = 0; i < 4; i++) {
                paint.setColor(corners[i]);
                float l = (i & 1) == 0 ? 0 : w - 60, t = i < 2 ? 0 : h - 60;
                c.drawRect(l, t, l + 60, t + 60, paint);
            }
            paint.setColor(Color.WHITE);
            paint.setTextSize(36);
            Configuration k = getResources().getConfiguration();
            c.drawText((k.orientation == Configuration.ORIENTATION_LANDSCAPE ? "landscape" : "portrait") + " " + w + "x" + h + ", rotation "
                + getWindowManager().getDefaultDisplay().getRotation(), 80, 100, paint);
            c.drawText("asked: " + getRequestedOrientation() + ", touches " + touches + ", the last " + (int) x + "," + (int) y, 80, 150, paint);
            for (i = 0; i < NAMES.length; i++) {
                float bw = w / 3f, bh = h / 6f, l = (i % 3) * bw, t = h / 2f + (i / 3) * bh;
                paint.setColor(getRequestedOrientation() == WAYS[i] ? 0xFF2080FF : 0xFF506070);
                c.drawRect(l + 6, t + 6, l + bw - 6, t + bh - 6, paint);
                paint.setColor(Color.WHITE);
                paint.setTextSize(28);
                c.drawText(NAMES[i], l + 20, t + bh / 2 + 10, paint);
            }
            if (x >= 0) {
                paint.setColor(0xFFFF8000);
                paint.setStrokeWidth(4);
                c.drawLine(x - 60, y, x + 60, y, paint);
                c.drawLine(x, y - 60, x, y + 60, paint);
            }
        }

        @Override
        public boolean onTouchEvent(MotionEvent e) {
            x = e.getX();
            y = e.getY();
            if (e.getActionMasked() == MotionEvent.ACTION_DOWN) {
                touches++;
                Log.i(TAG, "touch " + (int) x + "," + (int) y + " of " + getWidth() + "x" + getHeight());
            }
            if (e.getActionMasked() == MotionEvent.ACTION_UP) {
                int b = button(x, y);
                if (b >= 0) {
                    Log.i(TAG, "asked: " + NAMES[b]);
                    setRequestedOrientation(WAYS[b]);
                }
            }
            invalidate();
            return true;
        }
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        view = new Screen();
        setContentView(view);
        say("created");
    }

    @Override
    public void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);
        say("changed");
        view.invalidate();
    }

    private void say(String what) {
        Configuration c = getResources().getConfiguration();
        Log.i(TAG, what + ": " + c.screenWidthDp + "x" + c.screenHeightDp + " dp, orientation " + c.orientation + ", rotation " + getWindowManager().getDefaultDisplay().getRotation());
    }
}
