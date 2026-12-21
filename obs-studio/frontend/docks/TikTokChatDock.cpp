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

#include "TikTokChatDock.hpp"

#include <OBSApp.hpp>
#include <qt-wrappers.hpp>

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#ifdef __ANDROID__
#include <QJniObject>

#include <utility/AndroidJniContext.hpp>
#endif

#include <util/config-file.h>

#include "moc_TikTokChatDock.cpp"

static const char *kDefaultTikTokChatUrl = "https://livecenter.tiktok.com/common_live_chat?apply_mode=11";

QString TikTokChatUrl()
{
	const char *url = config_get_string(App()->GetUserConfig(), "TikTok", "ChatUrl");
	return url && *url ? QString::fromUtf8(url) : QString::fromUtf8(kDefaultTikTokChatUrl);
}

void SetTikTokChatUrl(const QString &url)
{
	if (url.isEmpty()) {
		return;
	}

	config_t *config = App()->GetUserConfig();
	config_set_string(config, "TikTok", "ChatUrl", url.toUtf8().constData());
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

TikTokChatWidget::TikTokChatWidget(QWidget *parent) : QWidget(parent)
{
	auto *layout = new QVBoxLayout(this);

	auto *row = new QHBoxLayout();
	auto *hint = new QLabel(QTStr("TikTokChat.Hint"), this);
	hint->setWordWrap(true);
	auto *open = new QPushButton(QTStr("TikTokChat.Open"), this);
	row->addWidget(hint, 1);
	row->addWidget(open);

	layout->addLayout(row);
	layout->addStretch(1);

	connect(open, &QPushButton::clicked, this, &TikTokChatWidget::OpenChat);
}

void TikTokChatWidget::OpenChat()
{
	OpenTikTokChatPanel(TikTokChatUrl());
}
