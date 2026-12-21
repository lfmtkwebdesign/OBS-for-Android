/******************************************************************************
    Copyright (C) 2026 cl0udly

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
******************************************************************************/

#include "TikTokPanels.hpp"

#include <OBSApp.hpp>
#include <qt-wrappers.hpp>

#include <QDesktopServices>
#include <cstring>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#ifdef __ANDROID__
#include <QApplication>
#include <QJniObject>

#include <utility/AndroidJniContext.hpp>
#endif

#include <util/config-file.h>

#include "moc_TikTokPanels.cpp"

static const char *kTikTokChatUrl = "https://livecenter.tiktok.com/common_live_chat?apply_mode=11";
static const char *kTikTokLiveCenterUrl = "https://livecenter.tiktok.com/realtime";

const char *DefaultTikTokChatUrl()
{
	return kTikTokChatUrl;
}

const char *DefaultTikTokLiveCenterUrl()
{
	return kTikTokLiveCenterUrl;
}

QString TikTokPanelUrl(const char *key)
{
	const char *url = config_get_string(App()->GetUserConfig(), "TikTok", key);
	if (url && *url) {
		if (strcmp(key, "LiveCenterUrl") == 0 && strcmp(url, "https://livecenter.tiktok.com/") == 0) {
			return QString::fromUtf8(kTikTokLiveCenterUrl);
		}
		return QString::fromUtf8(url);
	}
	return QString::fromUtf8(strcmp(key, "LiveCenterUrl") == 0 ? kTikTokLiveCenterUrl : kTikTokChatUrl);
}

void SetTikTokPanelUrl(const char *key, const QString &url)
{
	if (url.isEmpty()) {
		return;
	}

	config_t *config = App()->GetUserConfig();
	config_set_string(config, "TikTok", key, url.toUtf8().constData());
	config_save_safe(config, "tmp", nullptr);
}

void OpenTikTokChatPanel(const QString &url)
{
	if (url.isEmpty()) {
		return;
	}

#ifdef __ANDROID__
	QJniObject activity = obsAndroidActivity();
	if (!activity.isValid()) {
		return;
	}

	QJniObject jurl = QJniObject::fromString(url);
	QJniObject closeLabel = QJniObject::fromString(QTStr("TikTokChat.Close"));

	QJniObject::callStaticMethod<void>("com/obsproject/studio/ObsTikTokChat", "show",
					  "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;)V",
					  activity.object<jobject>(), jurl.object<jstring>(),
					  closeLabel.object<jstring>());
#else
	QDesktopServices::openUrl(QUrl(url));
#endif
}

WebPanelWidget::WebPanelWidget(const char *overlayId_, const char *configKey_, const char *defaultUrl_,
			       int virtualWidth_, int virtualHeight_, QWidget *parent)
	: QWidget(parent),
	  overlayId(QString::fromUtf8(overlayId_)),
	  configKey(QString::fromUtf8(configKey_)),
	  defaultUrl(QString::fromUtf8(defaultUrl_)),
	  virtualWidth(virtualWidth_),
	  virtualHeight(virtualHeight_)
{
#ifdef __ANDROID__
	setMinimumHeight(120);
	timer.setInterval(300);
	connect(&timer, &QTimer::timeout, this, &WebPanelWidget::SyncOverlay);
	timer.start();
#else
	auto *layout = new QVBoxLayout(this);

	auto *row = new QHBoxLayout();
	auto *hint = new QLabel(QTStr("TikTokChat.Hint"), this);
	hint->setWordWrap(true);
	auto *open = new QPushButton(QTStr("TikTokChat.Open"), this);
	row->addWidget(hint, 1);
	row->addWidget(open);

	layout->addLayout(row);
	layout->addStretch(1);

	connect(open, &QPushButton::clicked, this, &WebPanelWidget::OpenExternally);
#endif
}

QString WebPanelWidget::currentUrl() const
{
	const char *url = config_get_string(App()->GetUserConfig(), "TikTok", configKey.toUtf8().constData());
	return url && *url ? QString::fromUtf8(url) : defaultUrl;
}

void WebPanelWidget::OpenExternally()
{
	OpenTikTokChatPanel(currentUrl());
}

void WebPanelWidget::SyncOverlay()
{
#ifdef __ANDROID__
	QWidget *top = window();
	const bool wanted = isVisible() && top && top->isActiveWindow() &&
			    !QApplication::activeModalWidget() && !QApplication::activePopupWidget();

	QJniObject activity = obsAndroidActivity();
	if (!activity.isValid()) {
		return;
	}

	QJniObject jid = QJniObject::fromString(overlayId);

	if (!wanted) {
		if (overlayVisible) {
			overlayVisible = false;
			QJniObject::callStaticMethod<void>("com/obsproject/studio/ObsWebOverlay", "hide",
							  "(Landroid/app/Activity;Ljava/lang/String;)V",
							  activity.object<jobject>(), jid.object<jstring>());
		}
		return;
	}

	QJniObject jurl = QJniObject::fromString(currentUrl());
	QJniObject::callStaticMethod<void>("com/obsproject/studio/ObsWebOverlay", "show",
					  "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;)V",
					  activity.object<jobject>(), jid.object<jstring>(),
					  jurl.object<jstring>());

	QJniObject::callStaticMethod<void>("com/obsproject/studio/ObsWebOverlay", "setVirtualSize",
					  "(Landroid/app/Activity;Ljava/lang/String;II)V",
					  activity.object<jobject>(), jid.object<jstring>(), virtualWidth,
					  virtualHeight);

	const QPoint pos = mapTo(top, QPoint(0, 0));
	QJniObject::callStaticMethod<void>("com/obsproject/studio/ObsWebOverlay", "setBoundsLogical",
					  "(Landroid/app/Activity;Ljava/lang/String;IIIIII)V",
					  activity.object<jobject>(), jid.object<jstring>(), pos.x(), pos.y(),
					  width(), height(), top->width(), top->height());
	overlayVisible = true;
#endif
}
