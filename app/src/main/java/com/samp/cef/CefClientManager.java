package com.samp.cef;

import android.app.Activity;
import android.graphics.Color;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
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
        "})();" +
        "var vs=document.getElementById('volts-embed-style');if(!vs){vs=document.createElement('style');vs.id='volts-embed-style';vs.textContent='.volts-embed{position:fixed;z-index:2147483647;top:7%;right:3%;width:min(390px,92vw);background:linear-gradient(145deg,#151923,#090c12);border:1px solid var(--ve-color,#e52d40);border-left:5px solid var(--ve-color,#e52d40);border-radius:14px;box-shadow:0 12px 42px #0009;color:#fff;font-family:Arial,sans-serif;overflow:hidden;opacity:0;transform:translateX(120%);transition:opacity .28s ease,transform .28s ease;pointer-events:none}.volts-embed.ve-show{opacity:1;transform:translateX(0)}.volts-embed-head{display:flex;align-items:center;gap:10px;padding:13px 15px 8px}.volts-embed-icon{width:38px;height:38px;display:grid;place-items:center;border-radius:10px;background:color-mix(in srgb,var(--ve-color) 22%,#111);font-size:22px}.volts-embed-title{font-size:15px;font-weight:800;letter-spacing:.5px;flex:1}.volts-embed-tag{font-size:9px;font-weight:800;letter-spacing:1px;color:var(--ve-color)}.volts-embed-message{padding:3px 15px 14px;font-size:13px;line-height:1.5;color:#dce1eb;white-space:pre-wrap;overflow-wrap:anywhere}.volts-embed-foot{padding:0 15px 11px;font-size:9px;font-weight:700;letter-spacing:1.2px;color:#8e98aa}.volts-embed-progress{height:3px;background:#ffffff18}.volts-embed-progress i{display:block;height:100%;width:100%;background:var(--ve-color);transform-origin:left;transform:scaleX(1)}@media(max-width:480px){.volts-embed{top:5%;right:3%;width:94vw}}';document.head.appendChild(vs)}" +
        "var ve=document.getElementById('volts-embed');if(!ve){ve=document.createElement('div');ve.id='volts-embed';ve.className='volts-embed';ve.innerHTML='<div class=volts-embed-head><div class=volts-embed-icon id=volts-embed-icon>📢</div><div class=volts-embed-title id=volts-embed-title>AVISO</div><div class=volts-embed-tag>VOLTS RP</div></div><div class=volts-embed-message id=volts-embed-message></div><div class=volts-embed-foot id=volts-embed-author>EQUIPE VOLTS</div><div class=volts-embed-progress><i id=volts-embed-bar></i></div>';document.body.appendChild(ve)}" +
        "if(!window.__voltsEmbedBound){window.__voltsEmbedBound=true;var vt=null;window.addEventListener('volts:embedShow',function(ev){var d=ev.detail||{};if(typeof d==='string'){try{d=JSON.parse(d)}catch(e){d={message:d}}}var c=/^#[0-9a-f]{6}$/i.test(d.color||'')?d.color:'#e52d40';ve.style.setProperty('--ve-color',c);document.getElementById('volts-embed-icon').textContent=d.icon||'📢';document.getElementById('volts-embed-title').textContent=d.title||'AVISO';document.getElementById('volts-embed-message').textContent=d.message||'';document.getElementById('volts-embed-author').textContent=d.author||'EQUIPE VOLTS';var ms=Math.max(2000,Math.min(15000,Number(d.duration)||4000));var bar=document.getElementById('volts-embed-bar');bar.style.transition='none';bar.style.transform='scaleX(1)';ve.classList.add('ve-show');requestAnimationFrame(function(){bar.style.transition='transform '+ms+'ms linear';bar.style.transform='scaleX(0)'});if(vt)clearTimeout(vt);vt=setTimeout(function(){ve.classList.remove('ve-show')},ms)});window.addEventListener('volts:embedHide',function(){ve.classList.remove('ve-show');if(vt)clearTimeout(vt)})}" ;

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
    private void setFocusInternal(boolean value) {
        focused=value;
        if(browser!=null) { browser.setFocusable(value); browser.setFocusableInTouchMode(value); browser.setClickable(value); }
    }
    private void show(){activity.runOnUiThread(()->{if(overlay!=null)overlay.setVisibility(View.VISIBLE);});}
    private void hide(){activity.runOnUiThread(()->{if(overlay!=null)overlay.setVisibility(View.GONE);});}
    private void close(){activity.runOnUiThread(()->{if(overlay!=null)overlay.setVisibility(View.GONE);if(browser!=null){overlay.removeView(browser);browser.destroy();browser=null;}});}
    private void setUrl(String url){activity.runOnUiThread(()->{if(browser!=null)browser.loadUrl(url);});}
    private void dispatch(String name,String data){activity.runOnUiThread(()->{if(browser!=null){String js="window.dispatchEvent(new CustomEvent("+JSONObject.quote(name)+",{detail:"+JSONObject.quote(data)+"}));";browser.evaluateJavascript(js,null);}});}
    public void onPause(){hide(); if(browser!=null)browser.onPause();}
    public void onResume(){if(browser!=null)browser.onResume();}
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
