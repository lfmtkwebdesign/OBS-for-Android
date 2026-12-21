/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Embeds a WebView over a rectangle of the Qt surface, so the official TikTok
 * chat can live inside an OBS dock instead of a separate dialog.
 */
package com.obsproject.studio;

import android.app.Activity;
import android.view.SurfaceView;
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

            final int[] surface = surfaceRect(activity);
            final View decor = activity.getWindow().getDecorView();
            final int sx = surface != null ? surface[0] : 0;
            final int sy = surface != null ? surface[1] : 0;
            final int sw = surface != null ? surface[2] : decor.getWidth();
            final int sh = surface != null ? surface[3] : decor.getHeight();

            final int[] content = new int[2];
            activity.findViewById(android.R.id.content).getLocationOnScreen(content);

            final float scaleX = windowW > 0 ? (float) sw / windowW : 1f;
            final float scaleY = windowH > 0 ? (float) sh / windowH : 1f;

            final int x = sx - content[0] + Math.round(qx * scaleX);
            final int y = sy - content[1] + Math.round(qy * scaleY);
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

    private static int[] surfaceRect(Activity activity) {
        View surface = findLargestSurface(activity.getWindow().getDecorView());
        if (surface == null)
            return null;

        int[] location = new int[2];
        surface.getLocationOnScreen(location);
        return new int[] {location[0], location[1], surface.getWidth(), surface.getHeight()};
    }

    private static View findLargestSurface(View view) {
        View best = view instanceof SurfaceView ? view : null;
        long bestArea = best != null ? (long) best.getWidth() * best.getHeight() : -1;

        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++) {
                View found = findLargestSurface(group.getChildAt(i));
                if (found == null)
                    continue;
                long area = (long) found.getWidth() * found.getHeight();
                if (area > bestArea) {
                    best = found;
                    bestArea = area;
                }
            }
        }
        return best;
    }
}
