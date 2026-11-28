package com.samp.cef;

import android.app.Activity;
import android.graphics.Color;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.MotionEvent;
import android.os.Handler;
import android.os.Looper;
import android.webkit.JavascriptInterface;
import android.webkit.WebChromeClient;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;
import android.util.Log;
import org.json.JSONObject;
import android.content.SharedPreferences;
import java.security.SecureRandom;

/** Single-browser Android WebView bridge compatible with SA-MP Mobile CEF protocol v1. */
public final class CefClientManager {
    private static final String TAG = "VoltsCEF";
    private static volatile CefClientManager instance;
    private final Activity activity;
    private FrameLayout overlay;
    private WebView browser;
    private FrameLayout embedOverlay;
    private WebView embedBrowser;
    // Loja Volts RP
    private FrameLayout storeOverlay;
    private WebView storeBrowser;
    private boolean storeReady;
    private static final String STORE_URL =
    "https://dannieliradokrr19-tech.github.io/volts-rp-CSite/store.html?utm_source=chatgpt.com";
    private boolean embedReady;
    private String pendingEmbedData;
    private final Handler embedHandler = new Handler(Looper.getMainLooper());
    private Runnable embedHideTask;
    private boolean focused;
    private String getOrCreateDeviceToken() {
    SharedPreferences prefs = activity.getSharedPreferences(
        "volts_device",
        Activity.MODE_PRIVATE
    );

    String token = prefs.getString("device_token", null);

    if (token != null && token.matches("[0-9a-fA-F]{64}")) {
        return token;
    }

    byte[] bytes = new byte[32];
    new SecureRandom().nextBytes(bytes);

    StringBuilder builder = new StringBuilder(64);

    for (byte b : bytes) {
        builder.append(String.format("%02x", b & 0xff));
    }

    token = builder.toString();

    prefs.edit().putString("device_token", token).apply();

    Log.i(TAG, "Identificador do dispositivo criado.");

    return token;
    }

    static { try { System.loadLibrary("samp"); } catch (UnsatisfiedLinkError e) { Log.e(TAG,"samp native library not loaded",e); } }
    public CefClientManager(Activity activity) { this.activity=activity; instance=this; }
    public void attach() {
        activity.runOnUiThread(() -> {
            if (overlay != null) return;
            View decor=activity.getWindow().getDecorView();
            if (!(decor instanceof ViewGroup)) { Log.e(TAG,"Window decor is not a ViewGroup"); return; }
            overlay=new FrameLayout(activity); overlay.setBackgroundColor(Color.TRANSPARENT);
            ((ViewGroup)decor).addView(overlay,new ViewGroup.LayoutParams(-1,-1));
            overlay.setVisibility(View.GONE);

            embedOverlay = new FrameLayout(activity);
            embedOverlay.setBackgroundColor(Color.TRANSPARENT);
            embedBrowser = new WebView(activity) {
                @Override public boolean onTouchEvent(MotionEvent event) { return false; }
            };
            embedBrowser.setBackgroundColor(Color.TRANSPARENT);
            embedBrowser.setClickable(false);
            embedBrowser.setFocusable(false);
            embedBrowser.setFocusableInTouchMode(false);
            WebSettings embedSettings = embedBrowser.getSettings();
            embedSettings.setJavaScriptEnabled(true);
            embedBrowser.setWebChromeClient(new WebChromeClient());
            embedBrowser.setWebViewClient(new WebViewClient() {
                @Override public void onPageFinished(WebView view, String url) {
                    embedReady = true;
                    if (pendingEmbedData != null) {
                        String data = pendingEmbedData;
                        pendingEmbedData = null;
                        dispatch("volts:embedShow", data);
                    }
                }
            });
            embedOverlay.addView(embedBrowser, new FrameLayout.LayoutParams(-1, -1));
            ((ViewGroup)decor).addView(embedOverlay, new ViewGroup.LayoutParams(-1, -1));
            embedOverlay.setVisibility(View.GONE);
            // ======================================
// VOLTS RP - INTERFACE DA LOJA
// ======================================

storeOverlay = new FrameLayout(activity);
storeOverlay.setBackgroundColor(Color.TRANSPARENT);

storeBrowser = new WebView(activity);
storeBrowser.setBackgroundColor(Color.TRANSPARENT);

WebSettings storeSettings = storeBrowser.getSettings();
storeSettings.setJavaScriptEnabled(true);
storeSettings.setDomStorageEnabled(true);
storeSettings.setAllowFileAccess(false);

storeBrowser.addJavascriptInterface(
    new Bridge(),
    "AndroidCefBridge"
);

storeBrowser.addJavascriptInterface(
    new StoreBridge(),
    "AndroidStoreBridge"
);

storeBrowser.setWebChromeClient(new WebChromeClient());

storeBrowser.setWebViewClient(new WebViewClient() {
    @Override
    public void onPageFinished(WebView view, String url) {
        storeReady = true;

        String script =
            "(function(){" +
            "window.cef=window.cef||{};" +
            "window.cef.emit=function(n,d){" +
            "AndroidCefBridge.sendEvent(String(n),typeof d==='string'?d:JSON.stringify(d||''));" +
            "};" +
            "window.cef.on=function(n,f){" +
            "window.addEventListener(n,function(e){f(e.detail);});" +
            "};" +
            "window.Cef=window.Cef||{};" +
            "window.Cef.sendEvent=function(n,d){" +
            "AndroidCefBridge.sendEvent(String(n),typeof d==='string'?d:JSON.stringify(d==null?'':d));" +
            "};" +
            "})();";

        view.evaluateJavascript(script, null);
        Log.i(TAG, "Loja Volts RP carregada.");
    }
});

storeOverlay.addView(
    storeBrowser,
    new FrameLayout.LayoutParams(-1, -1)
);

((ViewGroup) activity.getWindow().getDecorView()).addView(
    storeOverlay,
    new ViewGroup.LayoutParams(-1, -1)
);

storeOverlay.setVisibility(View.GONE);
            embedBrowser.loadDataWithBaseURL("https://volts.local/", buildEmbedHtml(), "text/html", "UTF-8", null);
        });
    }
    private void open(String url, boolean focus) {
        activity.runOnUiThread(() -> {
            if(overlay==null) attach();
            if(browser==null) {
                browser=new WebView(activity);
                browser.setBackgroundColor(Color.TRANSPARENT);
                WebSettings s=browser.getSettings(); s.setJavaScriptEnabled(true); s.setDomStorageEnabled(true);
                s.setAllowFileAccess(true); s.setMediaPlaybackRequiresUserGesture(false);
                browser.addJavascriptInterface(new Bridge(),"AndroidCefBridge");
                browser.setWebChromeClient(new WebChromeClient());
                browser.setWebViewClient(new WebViewClient(){
                 @Override
public void onPageFinished(WebView v, String u) {

    String script =
        "(function(){" +
        "window.cef=window.cef||{};" +
        "window.cef.emit=function(n,d){" +
        "AndroidCefBridge.sendEvent(String(n),typeof d==='string'?d:JSON.stringify(d||''));" +
        "};" +
        "window.cef.on=function(n,f){" +
        "window.addEventListener(n,function(e){f(e.detail);});" +
        "};" +
        "window.Cef=window.Cef||{};" +
        "window.Cef.registerEventCallback=function(n,callbackName){" +
        "window.addEventListener(String(n),function(e){" +
        "var fn=window[String(callbackName)];" +
        "if(typeof fn==='function')fn(e.detail);" +
        "});" +
        "};" +
        "window.Cef.sendEvent=function(n,d){" +
        "AndroidCefBridge.sendEvent(String(n),typeof d==='string'?d:JSON.stringify(d==null?'':d));" +
        "};" +
        "})();";

    v.evaluateJavascript(script, result -> {

        nativeBrowserInit(true, -1);

        String token = getOrCreateDeviceToken();

        nativeSendEvent("volts:device", token);

        Log.i(TAG, "Identificador enviado ao servidor.");
    });
}
                });
                overlay.addView(browser,new FrameLayout.LayoutParams(-1,-1,Gravity.CENTER));
            }
            browser.loadUrl(url); overlay.setVisibility(View.VISIBLE); setFocusInternal(focus);
        });
    }

    private void openStore() {
    activity.runOnUiThread(() -> {
        if (storeOverlay == null || storeBrowser == null) {
            Log.e(TAG, "Interface da loja não foi inicializada.");
            return;
        }

        storeOverlay.setVisibility(View.VISIBLE);

        if (!storeReady) {
            storeBrowser.loadUrl(STORE_URL);
        } else {
            storeBrowser.evaluateJavascript(
                "window.dispatchEvent(new CustomEvent('volts:storeShow'));",
                null
            );
        }

        Log.i(TAG, "Abrindo loja Volts RP.");
    });
}

private void closeStore() {
    activity.runOnUiThread(() -> {
        if (storeOverlay != null) {
            storeOverlay.setVisibility(View.GONE);
        }

        Log.i(TAG, "Loja Volts RP fechada.");
    });
}

private final class StoreBridge {
    @JavascriptInterface
    public void close() {
        closeStore();
    }
}
    
    private void setFocusInternal(boolean value) {
        focused=value;
        if(browser!=null) { browser.setFocusable(value); browser.setFocusableInTouchMode(value); browser.setClickable(value); }
    }
    private void show(){activity.runOnUiThread(()->{if(overlay!=null)overlay.setVisibility(View.VISIBLE);});}
    private void hide(){activity.runOnUiThread(()->{if(overlay!=null)overlay.setVisibility(View.GONE);});}
    private void close(){activity.runOnUiThread(()->{if(overlay!=null)overlay.setVisibility(View.GONE);if(browser!=null){overlay.removeView(browser);browser.destroy();browser=null;}});}
    private void setUrl(String url){activity.runOnUiThread(()->{if(browser!=null)browser.loadUrl(url);});}
    private void dispatch(String name,String data) {
        activity.runOnUiThread(() -> {

            if ("volts:storeOpen".equals(name)) {
                openStore();
                return;
            }

            if ("volts:storeClose".equals(name)) {
                   closeStore();
                   return;
            }
            
            if ("volts:embedShow".equals(name) || "volts:embedHide".equals(name)) {
                if (embedBrowser == null || embedOverlay == null) return;
                if (!embedReady) {
                    if ("volts:embedShow".equals(name)) pendingEmbedData = data;
                    return;
                }
                String js = "window.dispatchEvent(new CustomEvent(" + JSONObject.quote(name) +
                    ",{detail:" + JSONObject.quote(data) + "}));";
                embedBrowser.evaluateJavascript(js, null);
                if ("volts:embedShow".equals(name)) {
                    embedOverlay.setVisibility(View.VISIBLE);
                    if (embedHideTask != null) embedHandler.removeCallbacks(embedHideTask);
                    long duration = 4000;
                    try { duration = new JSONObject(data).optLong("duration", 4000); } catch (Exception ignored) {}
                    duration = Math.max(2000, Math.min(15000, duration));
                    embedHideTask = () -> { if (embedOverlay != null) embedOverlay.setVisibility(View.GONE); };
                    embedHandler.postDelayed(embedHideTask, duration + 450);
                } else {
                    if (embedHideTask != null) embedHandler.removeCallbacks(embedHideTask);
                    embedOverlay.setVisibility(View.GONE);
                }
                return;
            }
            String js = "window.dispatchEvent(new CustomEvent(" +
    JSONObject.quote(name) +
    ",{detail:" + JSONObject.quote(data) + "}));";

if (browser != null) {
    browser.evaluateJavascript(js, null);
}

if (storeBrowser != null &&
    storeOverlay != null &&
    storeOverlay.getVisibility() == View.VISIBLE &&
    storeReady) {

    storeBrowser.evaluateJavascript(js, null);
}
        });
    }

    private String buildEmbedHtml() {
        return "<!doctype html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>" +
            "<style>*{box-sizing:border-box}html,body{margin:0;width:100%;height:100%;overflow:hidden;background:transparent;font-family:Arial,sans-serif;pointer-events:none}" +
            "#notice{position:absolute;top:10%;right:2.5%;width:min(245px,64vw);opacity:0;transform:translateX(110%);transition:opacity .22s ease,transform .22s ease}#notice.show{opacity:1;transform:translateX(0)}" +
            ".iconRow{height:15px;display:flex;justify-content:flex-end;margin:0 5px 3px}.icon{width:15px;height:15px;display:grid;place-items:center;border-radius:2px;background:var(--accent,#e5b52d);color:#fff;font-size:8px;line-height:1;box-shadow:0 1px 4px #0007}" +
            "#card{position:relative;width:100%;margin-top:7px;padding-top:1px;background:rgba(20,22,27,.88);border:1px solid rgba(255,255,255,.12);border-radius:2px;box-shadow:0 3px 12px #0006;color:#fff;overflow:visible}" +
            ".head{position:absolute;left:7px;top:-8px;display:flex;align-items:center;max-width:calc(100% - 14px);height:15px;padding:0 6px;background:rgba(12,14,18,.96);border:1px solid rgba(255,255,255,.13);border-radius:2px}.title{font-size:8px;font-weight:800;letter-spacing:.35px;color:#fff;white-space:nowrap}.message{padding:11px 8px 5px;font-size:9px;line-height:1.35;color:#f0f0f0;white-space:pre-wrap;overflow-wrap:anywhere}.author{padding:0 8px 5px;font-size:7px;font-weight:700;letter-spacing:.45px;color:#b8bbc2}.progress{position:absolute;left:0;right:0;bottom:0;height:2px;background:rgba(255,255,255,.18);overflow:hidden}.progress i{display:block;height:100%;width:100%;background:var(--accent);transform-origin:left;transform:scaleX(1)}@media(max-width:480px){#notice{top:10%;right:2%;width:min(245px,68vw)}}</style></head>" +
            "<body><div id='notice'><div class='iconRow'><div class='icon' id='icon'>!</div></div><div id='card'><div class='head'><div class='title' id='title'>AVISO</div></div><div class='message' id='message'></div><div class='author' id='author'>EQUIPE VOLTS</div><div class='progress'><i id='bar'></i></div></div></div>" +
            "<script>var timer=null;window.addEventListener('volts:embedShow',function(ev){var d=ev.detail||{};if(typeof d==='string'){try{d=JSON.parse(d)}catch(e){d={message:d}}}var color=/^#[0-9a-f]{6}$/i.test(d.color||'')?d.color:'#e5b52d';var notice=document.getElementById('notice');notice.style.setProperty('--accent',color);document.getElementById('icon').textContent=d.icon||'!';var title=d.title||'AVISO';var titleKey=String(title).trim().toLocaleLowerCase('pt-BR');var titleMap={'polícia':'Polícia Volts','policia':'Polícia Volts','prefeitura':'Prefeitura Volts','administração':'Administração Volts','administracao':'Administração Volts'};document.getElementById('title').textContent=titleMap[titleKey]||title;document.getElementById('message').textContent=d.message||'';document.getElementById('author').textContent=d.author||'EQUIPE VOLTS';var ms=Math.max(2000,Math.min(15000,Number(d.duration)||4000));var bar=document.getElementById('bar');bar.style.transition='none';bar.style.transform='scaleX(1)';notice.classList.add('show');requestAnimationFrame(function(){bar.style.transition='transform '+ms+'ms linear';bar.style.transform='scaleX(0)'});if(timer)clearTimeout(timer);timer=setTimeout(function(){notice.classList.remove('show')},ms)});window.addEventListener('volts:embedHide',function(){document.getElementById('notice').classList.remove('show');if(timer)clearTimeout(timer)});</script></body></html>";
    }
    public void onPause(){hide(); if(browser!=null)browser.onPause(); if(embedOverlay!=null)embedOverlay.setVisibility(View.GONE); if(embedBrowser!=null)embedBrowser.onPause(); if (storeBrowser != null) storeBrowser.onPause();
if (storeOverlay != null) storeOverlay.setVisibility(View.GONE);}
    public void onResume(){if(browser!=null)browser.onResume(); if(embedBrowser!=null)embedBrowser.onResume(); if (storeBrowser != null) storeBrowser.onResume();}
    public void release(){close(); if(embedHideTask!=null)embedHandler.removeCallbacks(embedHideTask); if(embedBrowser!=null){embedBrowser.destroy();embedBrowser=null;} if(embedOverlay!=null){ViewGroup parent=(ViewGroup)embedOverlay.getParent();if(parent!=null)parent.removeView(embedOverlay);embedOverlay=null;} if (storeBrowser != null) {
    storeBrowser.destroy();
    storeBrowser = null;
}

if (storeOverlay != null) {
    ViewGroup parent = (ViewGroup) storeOverlay.getParent();
    if (parent != null) parent.removeView(storeOverlay);
    storeOverlay = null;
} instance=null;}
    private final class Bridge {
        @JavascriptInterface public void sendEvent(String name,String data){nativeSendEvent(name==null?"":name,data==null?"":data);}
    }
    public static void staticOpenBrowser(String url,boolean focus){CefClientManager i=instance;if(i!=null)i.open(url,focus);}
    public static void staticCloseBrowser(){CefClientManager i=instance;if(i!=null)i.close();}
    public static void staticShowBrowser(){CefClientManager i=instance;if(i!=null)i.show();}
    public static void staticHideBrowser(){CefClientManager i=instance;if(i!=null)i.hide();}
    public static void staticSetBrowserUrl(String url){CefClientManager i=instance;if(i!=null)i.setUrl(url);}
    public static void staticSetBrowserFocus(boolean focus){CefClientManager i=instance;if(i!=null)i.activity.runOnUiThread(()->i.setFocusInternal(focus));}
    public static void staticDispatchServerEvent(String name,String data){CefClientManager i=instance;if(i!=null)i.dispatch(name,data);}
    private static native void nativeSendEvent(String name,String data);
    private static native void nativeBrowserInit(boolean success,int errorCode);
}
