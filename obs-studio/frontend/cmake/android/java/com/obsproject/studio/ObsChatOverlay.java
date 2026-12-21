/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Embeds a WebView over a rectangle of the Qt surface, so the official TikTok
 * chat can live inside an OBS dock instead of a separate dialog.
 */
package com.obsproject.studio;

import android.app.Activity;
import android.view.View;
import android.view.ViewGroup;
import android.webkit.CookieManager;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;

public final class ObsChatOverlay {
    private static WebView web;
    private static String loadedUrl;

    private ObsChatOverlay() {}

    public static void show(final Activity activity, final String url) {
        if (activity == null || url == null)
            return;

        activity.runOnUiThread(() -> {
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
                web.setWebViewClient(new WebViewClient());
                activity.addContentView(web, new FrameLayout.LayoutParams(1, 1));
            }
            if (!url.equals(loadedUrl)) {
                loadedUrl = url;
                web.loadUrl(url);
            }
            web.setVisibility(View.VISIBLE);
        });
    }

    public static void setBoundsLogical(final Activity activity, final int qx, final int qy, final int qw,
                                        final int qh, final int windowW, final int windowH) {
        if (activity == null)
            return;

        activity.runOnUiThread(() -> {
            if (web == null)
                return;

            final View content = activity.findViewById(android.R.id.content);
            final int cw = content.getWidth();
            final int ch = content.getHeight();

            final float scaleX = windowW > 0 ? (float) cw / windowW : 1f;
            final float scaleY = windowH > 0 ? (float) ch / windowH : 1f;

            final int x = Math.round(qx * scaleX);
            final int y = Math.round(qy * scaleY);
            final int w = Math.max(1, Math.round(qw * scaleX));
            final int h = Math.max(1, Math.round(qh * scaleY));

            ViewGroup.LayoutParams params = web.getLayoutParams();
            if (params instanceof FrameLayout.LayoutParams) {
                FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) params;
                lp.leftMargin = x;
                lp.topMargin = y;
                lp.width = w;
                lp.height = h;
                web.setLayoutParams(lp);
            }
            web.setVisibility(View.VISIBLE);
        });
    }

    public static void hide(final Activity activity) {
        if (activity == null)
            return;

        activity.runOnUiThread(() -> {
            if (web != null)
                web.setVisibility(View.GONE);
        });
    }

}
