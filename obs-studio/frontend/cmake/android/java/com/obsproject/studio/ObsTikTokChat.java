/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Full-screen WebView dialog used to show the official TikTok live chat page
 * inside the app.
 */
package com.obsproject.studio;

import android.app.Activity;
import android.app.Dialog;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.webkit.CookieManager;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.LinearLayout;

public final class ObsTikTokChat {
    private static Dialog dialog;

    private ObsTikTokChat() {}

    public static void show(final Activity activity, final String url, final String closeLabel) {
        if (activity == null || url == null)
            return;

        activity.runOnUiThread(() -> {
            if (dialog != null && dialog.isShowing())
                dialog.dismiss();

            final Dialog d = new Dialog(activity, android.R.style.Theme_DeviceDefault_NoActionBar);
            final WebView web = new WebView(activity);

            WebSettings settings = web.getSettings();
            settings.setJavaScriptEnabled(true);
            settings.setDomStorageEnabled(true);
            settings.setDatabaseEnabled(true);
            settings.setUserAgentString(settings.getUserAgentString().replace("; wv", ""));

            CookieManager cookies = CookieManager.getInstance();
            cookies.setAcceptCookie(true);
            cookies.setAcceptThirdPartyCookies(web, true);

            web.setWebViewClient(new WebViewClient());
            web.loadUrl(url);

            final Button close = new Button(activity);
            close.setText(closeLabel != null ? closeLabel : "Close");
            close.setOnClickListener(v -> d.dismiss());

            final LinearLayout layout = new LinearLayout(activity);
            layout.setOrientation(LinearLayout.VERTICAL);
            layout.addView(web, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
            layout.addView(close, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                                                               ViewGroup.LayoutParams.WRAP_CONTENT));

            d.setContentView(layout);
            d.setOnDismissListener(x -> {
                dialog = null;
                web.stopLoading();
                web.destroy();
            });

            final Window window = d.getWindow();
            if (window != null) {
                window.setLayout(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
                window.setFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON,
                                WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            }

            dialog = d;
            d.show();
        });
    }
}
