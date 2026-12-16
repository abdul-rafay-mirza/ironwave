package io.github.ironwave.app;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.media.AudioManager;
import android.net.Uri;
import android.net.http.SslError;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.webkit.ConsoleMessage;
import android.webkit.RenderProcessGoneDetail;
import android.webkit.SslErrorHandler;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.io.IOException;
import java.util.Locale;

/**
 * IRONWAVE for Android.
 *
 * A single fullscreen, landscape-locked WebView that plays the bundled mobile web
 * build of the game from assets/web/ through a loopback-only local asset server.
 * The APK is self-contained and works offline: no internet connection is needed
 * to play. External links (source / desktop downloads) open in the system browser.
 */
public class MainActivity extends Activity {

    private static final String TAG = "IRONWAVE";

    /** Loopback server that serves the bundled web build from assets/web/. */
    private AssetServer assetServer;
    private String gameUrl;

    private static final int BG = 0xFF0F0D16;
    private static final int INK = 0xFF14121C;
    private static final int AMBER = 0xFFFFBC4A;
    private static final int CREAM = 0xFFFFF4D6;
    private static final int MUTED = 0xFFA79FBD;

    private static final int MATCH_PARENT = ViewGroup.LayoutParams.MATCH_PARENT;
    private static final int WRAP_CONTENT = ViewGroup.LayoutParams.WRAP_CONTENT;

    private WebView webView;
    private View errorView;
    private TextView errorDetail;

    @SuppressWarnings("deprecation")
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        Window window = getWindow();
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
                | WindowManager.LayoutParams.FLAG_FULLSCREEN);
        window.setStatusBarColor(BG);
        window.setNavigationBarColor(BG);
        setVolumeControlStream(AudioManager.STREAM_MUSIC);

        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(BG);
        root.setLayoutParams(new ViewGroup.LayoutParams(MATCH_PARENT, MATCH_PARENT));

        webView = createWebView();
        errorView = buildErrorView();
        errorView.setVisibility(View.GONE);

        root.addView(webView, new FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT));
        root.addView(errorView, new FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT));
        setContentView(root);

        enterImmersive();

        if (savedInstanceState == null || webView.restoreState(savedInstanceState) == null) {
            loadGame();
        }
    }

    @SuppressWarnings("deprecation")
    private WebView createWebView() {
        WebView view = new WebView(this);
        view.setBackgroundColor(BG);
        // Hardware acceleration for the WebGL/canvas game (also set app-wide in the manifest).
        view.setLayerType(View.LAYER_TYPE_HARDWARE, null);
        view.setVerticalScrollBarEnabled(false);
        view.setHorizontalScrollBarEnabled(false);
        view.setOverScrollMode(View.OVER_SCROLL_NEVER);
        view.setLongClickable(false);
        view.setHapticFeedbackEnabled(false);

        WebSettings s = view.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);           // localStorage saves
        s.setDatabaseEnabled(true);
        s.setMediaPlaybackRequiresUserGesture(false); // audio unlocked without an extra gesture gate
        s.setLoadWithOverviewMode(true);
        s.setUseWideViewPort(true);
        s.setSupportZoom(false);
        s.setBuiltInZoomControls(false);
        s.setDisplayZoomControls(false);
        s.setSupportMultipleWindows(false);
        s.setJavaScriptCanOpenWindowsAutomatically(false);
        s.setAllowFileAccess(false);
        s.setAllowContentAccess(false);
        s.setGeolocationEnabled(false);
        s.setMixedContentMode(WebSettings.MIXED_CONTENT_NEVER_ALLOW);
        s.setCacheMode(WebSettings.LOAD_DEFAULT);
        s.setTextZoom(100);

        view.setWebViewClient(new IronwaveWebViewClient());
        view.setWebChromeClient(new WebChromeClient() {
            @Override
            public boolean onConsoleMessage(ConsoleMessage message) {
                if (message != null) {
                    Log.d(TAG, "console: " + message.message());
                }
                return true;
            }
        });
        return view;
    }

    private View buildErrorView() {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER);
        box.setBackgroundColor(BG);
        box.setClickable(true);
        box.setFocusable(true);
        box.setPadding(dp(32), dp(16), dp(32), dp(16));

        TextView kicker = new TextView(this);
        kicker.setText(R.string.error_kicker);
        kicker.setTextColor(AMBER);
        kicker.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        kicker.setTypeface(Typeface.DEFAULT_BOLD);
        kicker.setLetterSpacing(0.32f);
        kicker.setGravity(Gravity.CENTER);

        TextView title = new TextView(this);
        title.setText(R.string.error_title);
        title.setTextColor(CREAM);
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 32);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setLetterSpacing(0.08f);
        title.setGravity(Gravity.CENTER);

        TextView message = new TextView(this);
        message.setText(R.string.error_message);
        message.setTextColor(CREAM);
        message.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        message.setGravity(Gravity.CENTER);
        message.setLineSpacing(dp(2), 1f);

        errorDetail = new TextView(this);
        errorDetail.setTextColor(MUTED);
        errorDetail.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        errorDetail.setTypeface(Typeface.MONOSPACE);
        errorDetail.setGravity(Gravity.CENTER);
        errorDetail.setSingleLine(true);

        TextView retry = new TextView(this);
        retry.setText(R.string.error_retry);
        retry.setTextColor(INK);
        retry.setTextSize(TypedValue.COMPLEX_UNIT_SP, 17);
        retry.setTypeface(Typeface.DEFAULT_BOLD);
        retry.setLetterSpacing(0.14f);
        retry.setGravity(Gravity.CENTER);
        GradientDrawable pill = new GradientDrawable();
        pill.setShape(GradientDrawable.RECTANGLE);
        pill.setColor(AMBER);
        pill.setCornerRadius(dp(6));
        pill.setStroke(dp(2), INK);
        retry.setBackground(pill);
        retry.setPadding(dp(30), dp(12), dp(30), dp(12));
        retry.setClickable(true);
        retry.setFocusable(true);
        retry.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                loadGame();
            }
        });

        TextView hint = new TextView(this);
        hint.setText(R.string.error_hint);
        hint.setTextColor(MUTED);
        hint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        hint.setGravity(Gravity.CENTER);

        box.addView(kicker, margins(0, 0, 0, 2));
        box.addView(title, margins(0, 0, 0, 6));
        box.addView(message, margins(0, 0, 0, 6));
        box.addView(errorDetail, margins(0, 0, 0, 12));
        box.addView(retry, margins(0, 0, 0, 12));
        box.addView(hint, margins(0, 0, 0, 0));
        return box;
    }

    private static LinearLayout.LayoutParams margins(int l, int t, int r, int b) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT);
        lp.setMargins(l, t, r, b);
        return lp;
    }

    private void loadGame() {
        hideError();
        if (webView == null) {
            return;
        }
        if (gameUrl == null) {
            try {
                if (assetServer == null) {
                    assetServer = new AssetServer(getAssets());
                }
                assetServer.start();
                gameUrl = assetServer.getUrl();
            } catch (IOException e) {
                String msg = e.getMessage() == null ? "LOCAL ASSET SERVER FAILED" : e.getMessage();
                showError("ERR_ASSETS", msg);
                return;
            }
        }
        webView.loadUrl(gameUrl);
    }

    private void showError(String code, String description) {
        if (errorView == null || errorDetail == null) {
            return;
        }
        StringBuilder sb = new StringBuilder();
        if (code != null && code.length() > 0) {
            sb.append(code);
        }
        if (description != null && description.length() > 0) {
            if (sb.length() > 0) {
                sb.append(" - ");
            }
            sb.append(description);
        }
        String line = sb.toString().trim();
        if (line.length() > 90) {
            line = line.substring(0, 90);
        }
        errorDetail.setText(line.isEmpty() ? "" : "[" + line.toUpperCase(Locale.US) + "]");
        errorView.setVisibility(View.VISIBLE);
        errorView.bringToFront();
    }

    private void hideError() {
        if (errorView != null) {
            errorView.setVisibility(View.GONE);
        }
    }

    /** True for URLs served by this app's own loopback asset server. */
    private boolean isGameUri(Uri uri) {
        if (uri == null || assetServer == null || assetServer.getPort() <= 0) {
            return false;
        }
        return "http".equalsIgnoreCase(uri.getScheme())
                && "127.0.0.1".equals(uri.getHost())
                && uri.getPort() == assetServer.getPort();
    }

    /**
     * Decides what to do with a top-level navigation.
     * @return true if the WebView should NOT load the URL itself.
     */
    private boolean handleNavigation(Uri uri) {
        if (uri == null) {
            return true;
        }
        if (isGameUri(uri)) {
            return false;
        }
        // Everything else: only HTTPS links leave the app (SOURCE / DOWNLOAD etc.
        // open in the system browser). Other http:, intent:, file:, javascript: are blocked.
        if ("https".equalsIgnoreCase(uri.getScheme())) {
            openExternal(uri);
        }
        return true;
    }

    private void openExternal(Uri uri) {
        try {
            Intent intent = new Intent(Intent.ACTION_VIEW, uri);
            intent.addCategory(Intent.CATEGORY_BROWSABLE);
            startActivity(intent);
        } catch (ActivityNotFoundException e) {
            Toast.makeText(this, R.string.no_browser, Toast.LENGTH_SHORT).show();
        } catch (SecurityException e) {
            Toast.makeText(this, R.string.no_browser, Toast.LENGTH_SHORT).show();
        }
    }

    private static String errorName(int code) {
        switch (code) {
            case WebViewClient.ERROR_HOST_LOOKUP:
                return "ERR_NAME_NOT_RESOLVED";
            case WebViewClient.ERROR_CONNECT:
                return "ERR_CONNECTION_FAILED";
            case WebViewClient.ERROR_TIMEOUT:
                return "ERR_TIMED_OUT";
            case WebViewClient.ERROR_FAILED_SSL_HANDSHAKE:
                return "ERR_SSL_HANDSHAKE";
            case WebViewClient.ERROR_IO:
                return "ERR_IO";
            case WebViewClient.ERROR_PROXY_AUTHENTICATION:
                return "ERR_PROXY_AUTH";
            case WebViewClient.ERROR_REDIRECT_LOOP:
                return "ERR_REDIRECT_LOOP";
            case WebViewClient.ERROR_UNSUPPORTED_SCHEME:
                return "ERR_UNSUPPORTED_SCHEME";
            case WebViewClient.ERROR_BAD_URL:
                return "ERR_BAD_URL";
            case WebViewClient.ERROR_FILE_NOT_FOUND:
                return "ERR_FILE_NOT_FOUND";
            case WebViewClient.ERROR_TOO_MANY_REQUESTS:
                return "ERR_TOO_MANY_REQUESTS";
            case WebViewClient.ERROR_UNSAFE_RESOURCE:
                return "ERR_UNSAFE_RESOURCE";
            case WebViewClient.ERROR_UNKNOWN:
            default:
                return "ERR_OFFLINE";
        }
    }

    private class IronwaveWebViewClient extends WebViewClient {

        @Override
        public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
            Uri uri = request.getUrl();
            if (request.isForMainFrame()) {
                return handleNavigation(uri);
            }
            // Sub-frames: only the hosted game origin over HTTPS may load; everything else
            // (including external https) is blocked silently rather than launching a browser.
            return !isGameUri(uri);
        }

        @SuppressWarnings("deprecation")
        @Override
        public boolean shouldOverrideUrlLoading(WebView view, String url) {
            return handleNavigation(Uri.parse(url));
        }

        @Override
        public void onPageStarted(WebView view, String url, Bitmap favicon) {
            if (url != null && isGameUri(Uri.parse(url))) {
                hideError();
            }
        }

        @Override
        public void onPageFinished(WebView view, String url) {
            if (url != null && isGameUri(Uri.parse(url))) {
                hideError();
            }
        }

        @Override
        public void onReceivedError(WebView view, WebResourceRequest request, WebResourceError error) {
            if (request != null && request.isForMainFrame()) {
                String desc = (error != null && error.getDescription() != null)
                        ? String.valueOf(error.getDescription()) : "";
                showError(errorName(error != null ? error.getErrorCode() : WebViewClient.ERROR_UNKNOWN), desc);
            }
        }

        @SuppressWarnings("deprecation")
        @Override
        public void onReceivedError(WebView view, int errorCode, String description, String failingUrl) {
            if (failingUrl != null && isGameUri(Uri.parse(failingUrl))) {
                showError(errorName(errorCode), description == null ? "" : description);
            }
        }

        @Override
        public void onReceivedHttpError(WebView view, WebResourceRequest request,
                                       WebResourceResponse errorResponse) {
            if (request != null && request.isForMainFrame() && errorResponse != null
                    && errorResponse.getStatusCode() >= 400) {
                String reason = errorResponse.getReasonPhrase();
                showError("HTTP " + errorResponse.getStatusCode(), reason == null ? "" : reason);
            }
        }

        @Override
        public void onReceivedSslError(WebView view, SslErrorHandler handler, SslError error) {
            // Never proceed past a certificate error; show the offline/retry page instead.
            if (handler != null) {
                handler.cancel();
            }
            showError("ERR_SSL", "SECURE CONNECTION FAILED");
        }

        @Override
        public boolean onRenderProcessGone(WebView view, RenderProcessGoneDetail detail) {
            Log.w(TAG, "WebView renderer gone; recreating activity");
            if (view == webView) {
                webView = null;
                view.destroy();
            }
            recreate();
            return true;
        }
    }

    @SuppressWarnings("deprecation")
    private void enterImmersive() {
        Window window = getWindow();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            // targetSdk 35 (Android 15) is edge-to-edge by default; make that explicit
            // and hide both system bars with sticky (swipe-to-reveal) behaviour.
            window.setDecorFitsSystemWindows(false);
            WindowInsetsController controller = window.getInsetsController();
            if (controller != null) {
                controller.hide(WindowInsets.Type.systemBars());
                controller.setSystemBarsBehavior(
                        WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
            WindowManager.LayoutParams lp = window.getAttributes();
            lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
            window.setAttributes(lp);
        } else {
            window.getDecorView().setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                            | View.SYSTEM_UI_FLAG_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                WindowManager.LayoutParams lp = window.getAttributes();
                lp.layoutInDisplayCutoutMode =
                        WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
                window.setAttributes(lp);
            }
        }
    }

    private int dp(int value) {
        return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value,
                getResources().getDisplayMetrics()));
    }

    @SuppressWarnings("deprecation")
    @Override
    public void onBackPressed() {
        // Back: step back in WebView history when possible, otherwise leave the game.
        // (The error overlay is not part of history, so back closes the app from it.)
        if (webView != null && (errorView == null || errorView.getVisibility() != View.VISIBLE)
                && webView.canGoBack()) {
            webView.goBack();
            return;
        }
        super.onBackPressed();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            enterImmersive();
        }
    }

    @Override
    public void onConfigurationChanged(Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        enterImmersive();
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        if (webView != null) {
            webView.saveState(outState);
        }
        super.onSaveInstanceState(outState);
    }

    @Override
    protected void onPause() {
        if (webView != null) {
            webView.onPause();
            webView.pauseTimers();
        }
        super.onPause();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (webView != null) {
            webView.resumeTimers();
            webView.onResume();
        }
        enterImmersive();
    }

    @Override
    protected void onDestroy() {
        if (assetServer != null) {
            assetServer.stop();
            assetServer = null;
        }
        gameUrl = null;
        if (webView != null) {
            ViewGroup parent = (ViewGroup) webView.getParent();
            if (parent != null) {
                parent.removeView(webView);
            }
            webView.stopLoading();
            webView.setWebChromeClient(null);
            webView.setWebViewClient(new WebViewClient());
            webView.destroy();
            webView = null;
        }
        super.onDestroy();
    }
}
