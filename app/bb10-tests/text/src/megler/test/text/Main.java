package megler.test.text;

import android.app.Activity;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.os.Bundle;
import android.util.Log;
import android.view.View;

public class Main extends Activity {
    static final String TAG = "TextTest";
    static final String[][] LINES = {
        { "Russian", "\u041F\u0440\u0438\u0432\u0435\u0442, \u043C\u0438\u0440! Hello, world" },
        { "Arabic", "\u0645\u0631\u062D\u0628\u0627 \u0628\u0627\u0644\u0639\u0627\u0644\u0645\u060C \u0627\u0644\u0633\u0644\u0627\u0645 \u0639\u0644\u064A\u0643\u0645" },
        { "Hebrew", "\u05E9\u05DC\u05D5\u05DD \u05E2\u05D5\u05DC\u05DD (2026)!" },
        { "Mixed", "abc \u0633\u0644\u0627\u0645 123 \u05E2\u05D5\u05DC\u05DD end." },
        { "Hindi", "\u0928\u092E\u0938\u094D\u0924\u0947 \u0939\u093F\u0928\u094D\u0926\u0940 \u0915\u094D\u0937\u0924\u094D\u0930\u093F\u092F \u0915\u093F" },
        { "Bengali", "\u09AC\u09BE\u0982\u09B2\u09BE \u0995\u09CB\u09A5\u09BE\u09AF\u09BC" },
        { "Tamil", "\u0BA4\u0BAE\u0BBF\u0BB4\u0BCD \u0BAE\u0BCA\u0BB4\u0BBF \u0B95\u0BCA" },
        { "Telugu", "\u0C24\u0C46\u0C32\u0C41\u0C17\u0C41 \u0C15\u0C4D\u0C37\u0C40" },
        { "Kannada, Malayalam", "\u0C95\u0CA8\u0CCD\u0CA8\u0CA1 \u0D2E\u0D32\u0D2F\u0D3E\u0D33\u0D02" },
        { "Gujarati, Punjabi", "\u0A97\u0AC1\u0A9C\u0AB0\u0ABE\u0AA4\u0AC0 \u0A2A\u0A70\u0A1C\u0A3E\u0A2C\u0A40" },
        { "Sinhala", "\u0DC3\u0DD2\u0D82\u0DC4\u0DBD \u0DC1\u0DCA\u200D\u0DBB\u0DD3" },
        { "Thai", "\u0E2A\u0E27\u0E31\u0E2A\u0E14\u0E35 \u0E17\u0E35\u0E48\u0E19\u0E35\u0E48 \u0E19\u0E49\u0E33" },
        { "CJK", "\u4E2D\u6587 \u65E5\u672C\u8A9E \uD55C\uAD6D\uC5B4" },
        { "Emoji", "\uD83D\uDE00\uD83D\uDE02\u2764\u2764\uFE0F\uD83D\uDC4D\uD83D\uDC4D\uD83C\uDFFD\uD83D\uDD25\uD83E\uDD14\uD83E\uDD70\u263A\u231A" },
        { "Emoji, several", "\uD83C\uDDF7\uD83C\uDDFA\uD83C\uDDFA\uD83C\uDDF8\uD83D\uDC68\u200D\uD83D\uDC69\u200D\uD83D\uDC67\uD83D\uDC69\u200D\uD83D\uDCBB1\uFE0F\u20E3#\uFE0F\u20E3\uD83C\uDFF3\uFE0F\u200D\uD83C\uDF08" },
        { "Signs", "\u00A9 \u00AE \u2122 \u2192 \u2605 \u260E \u2713 \u2708 \u00BD" }
    };

    static class Lines extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG), small = new Paint(Paint.ANTI_ALIAS_FLAG);

        Lines(Context c) { super(c); }

        @Override
        protected void onDraw(Canvas c) {
            float y = 0;
            c.drawColor(Color.WHITE);
            small.setTextSize(18);
            small.setColor(0xFF808080);
            paint.setColor(0xFF102040);
            for (String[] l : LINES) {
                paint.setTextSize(40);
                y += 58;
                c.drawText(l[0], 16, y, small);
                c.drawText(l[1], 200, y, paint);
            }
            String some = LINES[13][1].substring(0, 4) + "a\u0633\u0644\u0627\u0645";
            y += 56;
            paint.setLetterSpacing(0.3f);
            c.drawText(some, 16, y, paint);
            paint.setLetterSpacing(0);
            paint.setAlpha(90);
            c.drawText(some, 300, y, paint);
            paint.setAlpha(255);
            paint.setTextAlign(Paint.Align.RIGHT);
            c.drawText(some, 700, y, paint);
            paint.setTextAlign(Paint.Align.LEFT);
            c.save();
            c.rotate(-20, 60, y + 160);
            paint.setTextSize(64);
            c.drawText(some, 60, y + 160, paint);
            c.restore();
            paint.setTextSize(110);
            c.drawText(LINES[13][1].substring(0, 4), 420, y + 170, paint);
        }
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Lines view = new Lines(this);
        /* The same lines in a WebView, whose Chromium draws them by Android's own list of fonts. */
        view.setOnClickListener(v -> startActivity(new android.content.Intent(this, Web.class)));
        setContentView(view);
        Paint p = new Paint();
        p.setTextSize(40);
        android.graphics.Rect r = new android.graphics.Rect();
        for (String[] l : LINES) {
            float[] w = new float[l[1].length()];
            float sum = 0, all = p.measureText(l[1]);
            p.getTextWidths(l[1], w);
            for (float x : w) sum += x;
            p.getTextBounds(l[1], 0, l[1].length(), r);
            int half = p.breakText(l[1], true, all / 2, null), whole = p.breakText(l[1], true, all + 1, null);
            Log.i(TAG, l[0] + ": " + l[1].length() + " units, " + all + " wide, their sum " + sum + (Math.abs(sum - all) < 0.1f ? "" : " WRONG") + ", ink " + r.toShortString()
                + ", half of it " + half + ", all of it " + whole + (whole == l[1].length() ? "" : " WRONG"));
        }
        Log.i(TAG, "glyphs: grinning " + p.hasGlyph("\uD83D\uDE00") + ", melting " + p.hasGlyph("\uD83E\uDEE0") + ", flag " + p.hasGlyph("\uD83C\uDDF7\uD83C\uDDFA") + ", alef " + p.hasGlyph("\u0627"));
    }
}
