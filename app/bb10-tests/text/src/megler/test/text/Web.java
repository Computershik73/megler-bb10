package megler.test.text;

import android.app.Activity;
import android.os.Bundle;
import android.util.Log;
import android.webkit.WebView;
import android.webkit.WebViewClient;

public class Web extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        WebView w = new WebView(this);
        StringBuilder page = new StringBuilder("<meta name=viewport content='width=device-width'><body style='font-size:20px;margin:8px'>");
        for (String[] l : Main.LINES) page.append("<div style='line-height:29px'><small style='color:#888;font-size:9px;display:inline-block;width:92px'>").append(l[0]).append("</small>").append(l[1]).append("</div>");
        w.setWebViewClient(new WebViewClient() {
            @Override
            public void onPageFinished(WebView v, String url) { Log.i(Main.TAG, "the page is loaded"); }
        });
        w.loadDataWithBaseURL("https://megler.test/", page.toString(), "text/html", "utf-8", null);
        setContentView(w);
    }
}
