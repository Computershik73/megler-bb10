package megler.test.natives;

import android.app.Activity;
import android.database.Cursor;
import android.database.sqlite.SQLiteDatabase;
import android.os.Bundle;
import android.os.Process;
import android.os.SystemClock;
import android.util.Log;
import android.widget.TextView;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;

/**
 * What the framework's natives cost: a call into the core and back that does next to nothing, one that gives a string, a
 * table read through a cursor (2000 rows of 12 columns), small files looked at, written and read. Each five times over, the
 * least said ("NativesTest").
 */
public class Main extends Activity {
    static final String T = "NativesTest";
    TextView text;
    final StringBuilder said = new StringBuilder();

    void say(final String line) {
        Log.i(T, line);
        runOnUiThread(() -> { said.append(line).append('\n'); text.setText(said); });
    }

    interface Work { void run() throws Exception; }

    double best(Work w) throws Exception {
        long least = Long.MAX_VALUE;
        for (int i = 0; i < 5; i++) {
            long t = System.nanoTime();
            w.run();
            least = Math.min(least, System.nanoTime() - t);
        }
        return least / 1e6;
    }

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        text = new TextView(this);
        text.setTextSize(12);
        setContentView(text);
        new Thread(() -> { try { SystemClock.sleep(1500); run(); } catch (Throwable e) { say("FAILED " + e); Log.e(T, "failed", e); } }, "natives test").start();
    }

    long sink;

    void run() throws Exception {
        final int calls = 50000;
        say(String.format("System.nanoTime, libcore's own: %.2f us a call", best(() -> { long s = 0; for (int i = 0; i < calls; i++) s += System.nanoTime(); sink += s; }) * 1000 / calls));
        say(String.format("SystemClock.uptimeMillis: %.2f us a call", best(() -> { long s = 0; for (int i = 0; i < calls; i++) s += SystemClock.uptimeMillis(); sink += s; }) * 1000 / calls));
        say(String.format("Process.getThreadPriority: %.2f us a call", best(() -> { long s = 0; int me = Process.myTid(); for (int i = 0; i < calls; i++) s += Process.getThreadPriority(me); sink += s; }) * 1000 / calls));

        final int rows = 2000;
        SQLiteDatabase db = openOrCreateDatabase("natives.db", 0, null);
        db.execSQL("DROP TABLE IF EXISTS t");
        db.execSQL("CREATE TABLE t (a INTEGER PRIMARY KEY, b INTEGER, c INTEGER, d TEXT, e TEXT, f TEXT, g TEXT, h TEXT, i REAL, j BLOB, k TEXT, l INTEGER)");
        db.beginTransaction();
        for (int r = 0; r < rows; r++)
            db.execSQL("INSERT INTO t VALUES (?,?,?,?,?,?,?,?,?,?,?,?)", new Object[] { r, r * 7L, 1700000000000L + r, "com.example.package" + r, "a title of an app " + r, "1", "",
                "строка " + r, r / 3.0, new byte[40], null, r & 1 });
        db.setTransactionSuccessful();
        db.endTransaction();
        say(String.format("a cursor of %d rows of 12 columns filled: %.1f ms", rows, best(() -> { try (Cursor c = db.rawQuery("SELECT * FROM t", null)) { sink += c.getCount(); } })));
        say(String.format("... of 3 columns of numbers: %.1f ms", best(() -> { try (Cursor c = db.rawQuery("SELECT a, b, c FROM t", null)) { sink += c.getCount(); } })));
        say(String.format("... of 3 of text: %.1f ms", best(() -> { try (Cursor c = db.rawQuery("SELECT d, e, h FROM t", null)) { sink += c.getCount(); } })));
        say(String.format("500 queries of a row: %.1f ms", best(() -> { for (int i = 0; i < 500; i++) try (Cursor c = db.rawQuery("SELECT d FROM t WHERE a = ?", new String[] { "" + i })) { c.moveToFirst(); sink += c.getString(0).length(); } })));
        db.close();

        final File d = new File(getFilesDir(), "small");
        d.mkdirs();
        say(String.format("100 files written: %.1f ms", best(() -> { for (int i = 0; i < 100; i++) try (FileOutputStream o = new FileOutputStream(new File(d, "f" + i))) { o.write(new byte[300]); } })));
        say(String.format("100 files read: %.1f ms", best(() -> { byte[] q = new byte[8192]; for (int i = 0; i < 100; i++) try (FileInputStream in = new FileInputStream(new File(d, "f" + i))) { while (in.read(q) > 0) sink++; } })));
        say(String.format("1000 files asked about: %.1f ms", best(() -> { for (int i = 0; i < 1000; i++) sink += new File(d, "f" + (i % 100)).length(); })));
        say("over");
    }
}
