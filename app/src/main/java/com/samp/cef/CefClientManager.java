package com.samp.cef;

import android.app.Activity;
import android.graphics.Color;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.MotionEvent;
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
    // Login/account pages need full-screen touch; only the phone page is touch-limited.
    private volatile boolean phoneOnlyTouch;
    // A pure HUD page must never intercept gameplay touches.
    private volatile boolean serverNamePassthrough;

    // The CEF page is full-screen, but only the phone at the lower-right
    // should receive touch input. Let the game receive all other touches.
    private final class PhoneTouchOverlay extends FrameLayout {
        private boolean phoneGesture;

        PhoneTouchOverlay(Activity context) { super(context); }

        @Override
        public boolean dispatchTouchEvent(MotionEvent event) {
            int action = event.getActionMasked();
            if (serverNamePassthrough) {
                phoneGesture = false;
                return false;
            }
            if (!phoneOnlyTouch) {
                phoneGesture = false;
                return super.dispatchTouchEvent(event);
            }

            if (action == MotionEvent.ACTION_DOWN) {
                phoneGesture = event.getX() >= getWidth() * 0.76f
                    && event.getY() >= getHeight() * 0.20f;
            }

            if (!phoneGesture) return false;

            boolean handled = super.dispatchTouchEvent(event);
            if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
                phoneGesture = false;
            }
            return handled;
        }
    }
    private WebView browser;
    // Dedicated transparent WebView for the always-visible server name.
    private WebView serverNameBrowser;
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
    private void ensureOverlay() {
        if (overlay != null) return;
        View decor=activity.getWindow().getDecorView();
        if (!(decor instanceof ViewGroup)) { Log.e(TAG,"Window decor is not a ViewGroup"); return; }
        overlay=new PhoneTouchOverlay(activity);
        overlay.setBackgroundColor(Color.TRANSPARENT);
        ((ViewGroup)decor).addView(overlay,new ViewGroup.LayoutParams(-1,-1));
        overlay.setVisibility(View.GONE);
    }

    public void attach() {
        activity.runOnUiThread(() -> ensureOverlay());
    }
    private void open(String url, boolean focus) {
        activity.runOnUiThread(() -> {
            if (url != null && url.toLowerCase().contains("servername.html")) {
                openServerName(url);
                return;
            }
            // The account/character UI is a full-screen CEF page. The restricted
            // touch area applies only when the browser is showing the phone page.
            String lowerUrl = url == null ? "" : url.toLowerCase();
            phoneOnlyTouch = lowerUrl.contains("celular.html");
            serverNamePassthrough = lowerUrl.contains("servername.html");
            ensureOverlay();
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
            // Uma página interativa precisa ficar acima do HUD passivo do nome.
            // Caso contrário, o WebView do servername cobre inventário/loja e recebe
            // a camada visual, deixando apenas os efeitos colaterais do RPC visíveis.
            if (serverNameBrowser != null) serverNameBrowser.setVisibility(View.GONE);
            browser.loadUrl(url);
            browser.setVisibility(View.VISIBLE);
            overlay.setVisibility(View.VISIBLE);
            overlay.bringChildToFront(browser);
            setFocusInternal(focus);
        });
    }
    // Keeps the server branding independent from normal CEF pages (store, inventory, phone).
    private void openServerName(String url) {
        activity.runOnUiThread(() -> {
            // The server-name HUD is passive: hide any previous full-screen page
            // and let every gameplay touch pass through to the native game UI.
            phoneOnlyTouch = false;
            serverNamePassthrough = true;
            if (browser != null) browser.setVisibility(View.GONE);
            ensureOverlay();
            Log.i(TAG, "Abrindo identidade do servidor: " + url);
            if (serverNameBrowser == null) {
                serverNameBrowser = new WebView(activity);
                serverNameBrowser.setBackgroundColor(Color.TRANSPARENT);
                serverNameBrowser.setLayerType(View.LAYER_TYPE_HARDWARE, null);
                WebSettings settings = serverNameBrowser.getSettings();
                settings.setJavaScriptEnabled(false);
                settings.setDomStorageEnabled(false);
                serverNameBrowser.setFocusable(false);
                serverNameBrowser.setFocusableInTouchMode(false);
                serverNameBrowser.setClickable(false);
                serverNameBrowser.setLongClickable(false);
                serverNameBrowser.setWebViewClient(new WebViewClient() {
                    @Override
                    public void onPageFinished(WebView view, String loadedUrl) {
                        nativeBrowserInit(true, -1);
                    }
                });
                // Use the same full-screen viewport reference as inventory/phone.
                // PhoneTouchOverlay returns false while serverNamePassthrough is true,
                // so the transparent HUD does not consume gameplay touches.
                FrameLayout.LayoutParams nameParams = new FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    Gravity.TOP | Gravity.START
                );
                overlay.addView(serverNameBrowser, nameParams);
            }
            serverNameBrowser.loadUrl(url);
            serverNameBrowser.setVisibility(View.VISIBLE);
            overlay.setVisibility(View.VISIBLE);
            overlay.bringChildToFront(serverNameBrowser);
        });
    }

    private void setFocusInternal(boolean value) {
        focused=value;
        if(browser!=null) { browser.setFocusable(value); browser.setFocusableInTouchMode(value); browser.setClickable(value); }
    }
    private void show(){activity.runOnUiThread(()->{if(overlay!=null)overlay.setVisibility(View.VISIBLE);if(browser!=null)browser.setVisibility(View.VISIBLE);if(serverNameBrowser!=null)serverNameBrowser.setVisibility(View.VISIBLE);});}
    private void hide(){
        activity.runOnUiThread(() -> {
            // Fechar/ocultar uma página CEF precisa devolver imediatamente
            // todos os toques ao jogo, inclusive depois de sair do celular.
            phoneOnlyTouch = false;
            serverNamePassthrough = serverNameBrowser != null;
            setFocusInternal(false);

            if (browser != null) {
                browser.clearFocus();
                browser.setVisibility(View.GONE);
            }

            if (serverNameBrowser != null) {
                serverNameBrowser.setVisibility(View.VISIBLE);
                if (overlay != null) {
                    overlay.setVisibility(View.VISIBLE);
                    overlay.bringChildToFront(serverNameBrowser);
                }
            } else if (overlay != null) {
                overlay.setVisibility(View.GONE);
            }
        });
    }
    private void close(){
        activity.runOnUiThread(() -> {
            // Limpar foco e filtros antes de destruir a página interativa.
            phoneOnlyTouch = false;
            setFocusInternal(false);

            if (browser != null) {
                browser.clearFocus();
                if (overlay != null) overlay.removeView(browser);
                browser.destroy();
                browser = null;
            }

            serverNamePassthrough = serverNameBrowser != null;
            if (serverNameBrowser != null) {
                serverNameBrowser.setVisibility(View.VISIBLE);
            }

            if (overlay != null) {
                if (serverNameBrowser != null) {
                    overlay.setVisibility(View.VISIBLE);
                    overlay.bringChildToFront(serverNameBrowser);
                } else {
                    overlay.setVisibility(View.GONE);
                }
            }
        });
    }
    private void setUrl(String url){activity.runOnUiThread(()->{
        // RPC de troca de página também precisa atualizar o filtro de toque.
        // O painel da staff pode ser aberto por essa rota depois do celular.
        String lowerUrl = url == null ? "" : url.toLowerCase();
        phoneOnlyTouch = lowerUrl.contains("celular.html");
        serverNamePassthrough = lowerUrl.contains("servername.html");
        if (browser != null) {
            if (serverNameBrowser != null) serverNameBrowser.setVisibility(View.GONE);
            browser.setVisibility(View.VISIBLE);
            browser.loadUrl(url);
            if (overlay != null) overlay.bringChildToFront(browser);
        }
    });}
    private void dispatch(String name,String data){activity.runOnUiThread(()->{if(browser!=null){String js="window.dispatchEvent(new CustomEvent("+JSONObject.quote(name)+",{detail:"+JSONObject.quote(data)+"}));";browser.evaluateJavascript(js,null);}});}
    public void onPause(){hide(); if(browser!=null)browser.onPause(); if(serverNameBrowser!=null)serverNameBrowser.onPause();}
    public void onResume(){if(browser!=null)browser.onResume();if(serverNameBrowser!=null){serverNameBrowser.onResume();serverNameBrowser.setVisibility(View.VISIBLE);if(overlay!=null)overlay.setVisibility(View.VISIBLE);}}
    public void release(){close();instance=null;}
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
