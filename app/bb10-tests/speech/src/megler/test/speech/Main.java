package megler.test.speech;

import android.app.Activity;
import android.os.Bundle;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import android.speech.tts.Voice;
import android.util.Log;
import android.widget.TextView;

import java.util.Locale;
import java.util.Set;

/*
 * Speech on BlackBerry 10: TextToSpeech bound to Megler's engine, its voices (eSpeak NG's on BB10), then a Russian and an
 * English sentence spoken, each utterance's start, its words (onRangeStart, from the SSML's marks) and its end said in
 * the log ("SpeechTest") and on the screen.
 */
public class Main extends Activity {
    static final String T = "SpeechTest";
    TextView text;
    TextToSpeech tts;
    final StringBuilder said = new StringBuilder();

    void say(final String line) {
        Log.i(T, line);
        runOnUiThread(() -> {
            said.append(line).append('\n');
            text.setText(said);
        });
    }

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        text = new TextView(this);
        text.setTextSize(16);
        setContentView(text);
        tts = new TextToSpeech(this, status -> {
            say("init " + (status == TextToSpeech.SUCCESS ? "ok" : "failed " + status) + " engine=" + tts.getDefaultEngine());
            if (status != TextToSpeech.SUCCESS) return;
            Set<Voice> voices = tts.getVoices();
            say("voices " + (voices == null ? 0 : voices.size()));
            tts.setOnUtteranceProgressListener(new UtteranceProgressListener() {
                int words;
                @Override public void onStart(String id) { words = 0; say("start " + id); }
                @Override public void onDone(String id) { say("done " + id + " words=" + words); }
                @Override public void onError(String id) { say("error " + id); }
                @Override public void onRangeStart(String id, int start, int end, int frame) { words++; }
            });
            say("ru " + tts.setLanguage(new Locale("ru", "RU")));
            tts.speak("Привет! Это Меглер говорит на БлэкБерри.", TextToSpeech.QUEUE_ADD, null, "ru");
            say("en " + tts.setLanguage(Locale.US));
            tts.speak("Hello, this is Megler speaking on a BlackBerry.", TextToSpeech.QUEUE_ADD, null, "en");
        });
    }

    @Override
    protected void onDestroy() {
        if (tts != null) tts.shutdown();
        super.onDestroy();
    }
}
