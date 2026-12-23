/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Embeds WebViews over rectangles of the Qt surface, so web pages (TikTok chat,
 * Live Center) can live inside OBS docks instead of separate dialogs.
 */
package com.obsproject.studio;

import android.app.Activity;
import android.view.View;
import android.view.ViewGroup;
import android.webkit.CookieManager;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.FrameLayout;

import java.util.HashMap;
import java.util.Map;

public final class ObsWebOverlay {
    private static final Map<String, WebView> views = new HashMap<>();
    private static final Map<String, String> loadedUrls = new HashMap<>();
    private static final Map<String, int[]> virtualSizes = new HashMap<>();
    private static final Map<String, String> latestText = new HashMap<>();
    private static final String[] TIKTOK_HOSTS = {
        "https://www.tiktok.com", "https://livecenter.tiktok.com"
    };
    private static final String[] AUTH_COOKIES = {
        "sessionid", "sessionid_ss", "sid_tt", "uid_tt", "tt_chain_token"
    };
    private static String dismissedId;
    private static String expandedId;
    private static Button closeButton;

    private ObsWebOverlay() {}

    public static void show(final Activity activity, final String id, final String url) {
        if (activity == null || id == null || url == null)
            return;

        activity.runOnUiThread(() -> {
            WebView web = views.get(id);
            if (web == null) {
                web = new WebView(activity);
                WebSettings settings = web.getSettings();
                settings.setJavaScriptEnabled(true);
                settings.setDomStorageEnabled(true);
                settings.setDatabaseEnabled(true);
                settings.setUseWideViewPort(true);
                settings.setLoadWithOverviewMode(true);
                settings.setUserAgentString(settings.getUserAgentString().replace("; wv", ""));

                CookieManager cookies = CookieManager.getInstance();
                cookies.setAcceptCookie(true);
                cookies.setAcceptThirdPartyCookies(web, true);

                web.setBackgroundColor(0xFF14141E);
                web.setWebViewClient(new WebViewClient() {
                    @Override
                    public void onPageFinished(WebView view, String pageUrl) {
                        syncCookies();
                    }
                });
                activity.addContentView(web, new FrameLayout.LayoutParams(1, 1));
                views.put(id, web);
            }

            if (!url.equals(loadedUrls.get(id))) {
                loadedUrls.put(id, url);
                web.loadUrl(url);
            }
            web.setVisibility(View.VISIBLE);
        });
    }

    public static void setVirtualSize(final Activity activity, final String id, final int width, final int height) {
        if (activity == null || id == null)
            return;

        activity.runOnUiThread(() -> {
            if (width > 0 && height > 0)
                virtualSizes.put(id, new int[] {width, height});
            else
                virtualSizes.remove(id);
        });
    }

    public static boolean isDismissed(final String id) {
        return id != null && id.equals(dismissedId);
    }

    public static void clearDismissed(final String id) {
        if (id != null && id.equals(dismissedId))
            dismissedId = null;
    }

    private static Map<String, String> readAuthCookies() {
        CookieManager cookies = CookieManager.getInstance();
        Map<String, String> found = new HashMap<>();
        for (String site : TIKTOK_HOSTS) {
            String cookie = cookies.getCookie(site);
            if (cookie == null)
                continue;
            for (String pair : cookie.split(";")) {
                int eq = pair.indexOf('=');
                if (eq <= 0)
                    continue;
                String name = pair.substring(0, eq).trim();
                for (String auth : AUTH_COOKIES) {
                    if (auth.equals(name))
                        found.putIfAbsent(name, pair.substring(eq + 1).trim());
                }
            }
        }
        return found;
    }

    public static void syncCookies() {
        try {
            CookieManager cookies = CookieManager.getInstance();
            cookies.setAcceptCookie(true);

            Map<String, String> found = readAuthCookies();
            if (!found.containsKey("sessionid") && found.containsKey("sessionid_ss"))
                found.put("sessionid", found.get("sessionid_ss"));

            for (Map.Entry<String, String> entry : found.entrySet()) {
                if (entry.getValue().isEmpty())
                    continue;
                String value = entry.getKey() + "=" + entry.getValue() + "; path=/; domain=.tiktok.com";
                for (String site : TIKTOK_HOSTS)
                    cookies.setCookie(site, value);
            }
            cookies.flush();
        } catch (Throwable ignored) {
        }
    }

    public static boolean isLoggedIn() {
        Map<String, String> found = readAuthCookies();
        return found.containsKey("sessionid") || found.containsKey("sessionid_ss");
    }

    private static void updateCloseButton(Activity activity, boolean expand, String id) {
        if (expand) {
            expandedId = id;
            if (closeButton == null) {
                final float density = activity.getResources().getDisplayMetrics().density;
                final int size = Math.round(48 * density);
                closeButton = new Button(activity);
                closeButton.setText("✕");
                closeButton.setAlpha(0.85f);
                FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(
                    size, size, android.view.Gravity.TOP | android.view.Gravity.END);
                activity.addContentView(closeButton, lp);
                closeButton.setOnClickListener(v -> {
                    dismissedId = expandedId;
                    if (closeButton != null)
                        closeButton.setVisibility(View.GONE);
                });
            }
            closeButton.setVisibility(View.VISIBLE);
        } else {
            if (id.equals(expandedId))
                expandedId = null;
            if (closeButton != null)
                closeButton.setVisibility(View.GONE);
        }
    }

    public static void setBoundsLogical(final Activity activity, final String id, final int qx, final int qy,
                                        final int qw, final int qh, final int windowW, final int windowH) {
        if (activity == null || id == null)
            return;

        activity.runOnUiThread(() -> {
            final WebView web = views.get(id);
            if (web == null)
                return;

            final View content = activity.findViewById(android.R.id.content);
            final int cw = content.getWidth();
            final int ch = content.getHeight();

            final float scaleX = windowW > 0 ? (float) cw / windowW : 1f;
            final float scaleY = windowH > 0 ? (float) ch / windowH : 1f;

            final int dockX = Math.round(qx * scaleX);
            final int dockY = Math.round(qy * scaleY);
            final int dockW = Math.max(1, Math.round(qw * scaleX));
            final int dockH = Math.max(1, Math.round(qh * scaleY));

            final boolean expand = !isLoggedIn() && !id.equals(dismissedId);
            updateCloseButton(activity, expand, id);

            final int[] virtual = virtualSizes.get(id);
            int x = dockX;
            int y = dockY;
            int w = dockW;
            int h = dockH;
            float scale = 1f;

            if (expand) {
                x = 0;
                y = 0;
                w = cw;
                h = ch;
            } else if (virtual != null) {
                final float density = activity.getResources().getDisplayMetrics().density;
                final int vw = Math.round(virtual[0] * density);
                final int vh = Math.round(virtual[1] * density);
                scale = Math.min((float) dockW / vw, (float) dockH / vh);
                x = dockX + Math.round((dockW - vw * scale) / 2f);
                y = dockY + Math.round((dockH - vh * scale) / 2f);
                w = vw;
                h = vh;
            }

            ViewGroup.LayoutParams params = web.getLayoutParams();
            if (params instanceof FrameLayout.LayoutParams) {
                FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) params;
                lp.leftMargin = x;
                lp.topMargin = y;
                lp.width = w;
                lp.height = h;
                web.setLayoutParams(lp);
            }
            web.setPivotX(0);
            web.setPivotY(0);
            web.setScaleX(scale);
            web.setScaleY(scale);
            web.setVisibility(View.VISIBLE);
        });
    }

    public static void evaluate(final Activity activity, final String id, final String script) {
        if (activity == null || id == null || script == null)
            return;

        activity.runOnUiThread(() -> {
            WebView web = views.get(id);
            if (web != null)
                web.evaluateJavascript(script, value -> latestText.put(id, value != null ? value : ""));
        });
    }

    public static String latestText(final String id) {
        String value = latestText.get(id);
        return value != null ? value : "";
    }

    public static void setVisible(final Activity activity, final String id, final boolean visible) {
        if (activity == null || id == null)
            return;

        activity.runOnUiThread(() -> {
            WebView web = views.get(id);
            if (web != null)
                web.setVisibility(visible ? View.VISIBLE : View.INVISIBLE);
        });
    }

    public static void hide(final Activity activity, final String id) {
        if (activity == null || id == null)
            return;

        activity.runOnUiThread(() -> {
            WebView web = views.get(id);
            if (web != null)
                web.setVisibility(View.GONE);
            if (id.equals(expandedId)) {
                expandedId = null;
                if (closeButton != null)
                    closeButton.setVisibility(View.GONE);
            }
        });
    }
}
