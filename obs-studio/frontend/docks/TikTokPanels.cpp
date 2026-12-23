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
#include <obs.hpp>
#include <obs-module.h>
#include <qt-wrappers.hpp>
#include <widgets/OBSBasic.hpp>

#include <QDesktopServices>
#include <QGridLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <cstring>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#ifdef __ANDROID__
#include <utility/AndroidJniContext.hpp>
#endif

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonArray>

#include <utility/TikTokIngest.hpp>

#include <util/config-file.h>

#include "moc_TikTokPanels.cpp"

static const char *kScrapeScript =
	"(function(){"
	"var parts=[];"
	"var walk=function(root){"
	"if(!root)return;"
	"if(root.nodeType===3){var t=root.textContent.trim();if(t)parts.push(t);return;}"
	"if(root.nodeType===1||root.nodeType===11){"
	"if(root.shadowRoot)walk(root.shadowRoot);"
	"for(var c=root.firstChild;c;c=c.nextSibling)walk(c);}};"
	"walk(document.body||document.documentElement);"
	"return parts.join('\\n').slice(0,20000);})()";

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
			       int virtualWidth_, int virtualHeight_, bool hideWhenLoggedIn_,
			       QWidget *parent)
	: QWidget(parent),
	  overlayId(QString::fromUtf8(overlayId_)),
	  configKey(QString::fromUtf8(configKey_)),
	  defaultUrl(QString::fromUtf8(defaultUrl_)),
	  virtualWidth(virtualWidth_),
	  virtualHeight(virtualHeight_),
	  hideWhenLoggedIn(hideWhenLoggedIn_)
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
			appliedValid = false;
			appliedVisibilityValid = false;
			appliedUrl.clear();
			QJniObject::callStaticMethod<void>("com/obsproject/studio/ObsWebOverlay", "hide",
							  "(Landroid/app/Activity;Ljava/lang/String;)V",
							  activity.object<jobject>(), jid.object<jstring>());
			QJniObject::callStaticMethod<void>("com/obsproject/studio/ObsWebOverlay", "clearDismissed",
							  "(Ljava/lang/String;)V", jid.object<jstring>());
		}
		return;
	}

	const QString url = currentUrl();
	if (!overlayVisible || appliedUrl != url) {
		overlayVisible = true;
		appliedUrl = url;
		appliedValid = false;
		QJniObject jurl = QJniObject::fromString(url);
		QJniObject::callStaticMethod<void>("com/obsproject/studio/ObsWebOverlay", "show",
						  "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;)V",
						  activity.object<jobject>(), jid.object<jstring>(),
						  jurl.object<jstring>());
	}

	const QPoint pos = mapTo(top, QPoint(0, 0));
	const int windowW = top->width();
	const int windowH = top->height();

	const bool loggedIn = QJniObject::callStaticMethod<jboolean>(
				      "com/obsproject/studio/ObsWebOverlay", "isLoggedIn", "()Z") != 0;
	const bool dismissed = QJniObject::callStaticMethod<jboolean>(
				       "com/obsproject/studio/ObsWebOverlay", "isDismissed",
				       "(Ljava/lang/String;)Z", jid.object<jstring>()) != 0;

	if (!appliedValid || appliedX != pos.x() || appliedY != pos.y() || appliedW != width() ||
	    appliedH != height() || appliedWindowW != windowW || appliedWindowH != windowH ||
	    appliedLoggedIn != loggedIn || appliedDismissed != dismissed) {
		appliedValid = true;
		appliedX = pos.x();
		appliedY = pos.y();
		appliedW = width();
		appliedH = height();
		appliedWindowW = windowW;
		appliedWindowH = windowH;
		appliedLoggedIn = loggedIn;
		appliedDismissed = dismissed;

		QJniObject::callStaticMethod<void>("com/obsproject/studio/ObsWebOverlay", "setVirtualSize",
						  "(Landroid/app/Activity;Ljava/lang/String;II)V",
						  activity.object<jobject>(), jid.object<jstring>(),
						  virtualWidth, virtualHeight);
		QJniObject::callStaticMethod<void>("com/obsproject/studio/ObsWebOverlay", "setBoundsLogical",
						  "(Landroid/app/Activity;Ljava/lang/String;IIIIII)V",
						  activity.object<jobject>(), jid.object<jstring>(), pos.x(),
						  pos.y(), width(), height(), windowW, windowH);
	}

	const bool pageVisible = !hideWhenLoggedIn || !loggedIn;
	if (!appliedVisibilityValid || appliedPageVisible != pageVisible) {
		appliedVisibilityValid = true;
		appliedPageVisible = pageVisible;
		QJniObject::callStaticMethod<void>("com/obsproject/studio/ObsWebOverlay", "setVisible",
						  "(Landroid/app/Activity;Ljava/lang/String;Z)V",
						  activity.object<jobject>(), jid.object<jstring>(),
						  pageVisible);
	}
#endif
}

void WebPanelWidget::RequestPageText()
{
#ifdef __ANDROID__
	if (!isVisible()) {
		return;
	}

	QJniObject activity = obsAndroidActivity();
	if (!activity.isValid()) {
		return;
	}

	QJniObject jid = QJniObject::fromString(overlayId);
	QJniObject script = QJniObject::fromString(QString::fromUtf8(kScrapeScript));

	QJniObject::callStaticMethod<void>("com/obsproject/studio/ObsWebOverlay", "evaluate",
					  "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;)V",
					  activity.object<jobject>(), jid.object<jstring>(), script.object<jstring>());
#endif
}

QString WebPanelWidget::PageText() const
{
#ifdef __ANDROID__
	QJniObject jid = QJniObject::fromString(overlayId);
	QJniObject result = QJniObject::callStaticObjectMethod(
		"com/obsproject/studio/ObsWebOverlay", "latestText", "(Ljava/lang/String;)Ljava/lang/String;",
		jid.object<jstring>());

	QString encoded = result.toString();
	if (encoded.isEmpty()) {
		return QString();
	}

	const QByteArray wrapped = "{\"v\":" + encoded.toUtf8() + "}";
	const QJsonObject object = QJsonDocument::fromJson(wrapped).object();
	if (object.isEmpty()) {
		return encoded;
	}
	return object.value(QStringLiteral("v")).toString();
#else
	return QString();
#endif
}

LiveMetricsWidget::LiveMetricsWidget(WebPanelWidget *panel_, QWidget *parent)
	: QWidget(parent), panel(panel_)
{
	metrics.append({QTStr("LiveMetrics.Viewers"),
			{QStringLiteral("espectadores"), QStringLiteral("viewers"), QStringLiteral("watching"),
			 QStringLiteral("assistindo")}});
	metrics.append({QTStr("LiveMetrics.Diamonds"),
			{QStringLiteral("diamantes"), QStringLiteral("diamonds")}});
	metrics.append(
		{QTStr("LiveMetrics.Likes"), {QStringLiteral("curtidas"), QStringLiteral("likes")}});
	metrics.append({QTStr("LiveMetrics.Comments"),
			{QStringLiteral("comentários"), QStringLiteral("comentarios"),
			 QStringLiteral("comments")}});
	metrics.append({QTStr("LiveMetrics.Gifts"),
			{QStringLiteral("presentes"), QStringLiteral("gifts")}});

	BuildTiles();

#ifdef __ANDROID__
	timer.setInterval(1000);
	connect(&timer, &QTimer::timeout, this, &LiveMetricsWidget::Refresh);
	timer.start();
#else
	hide();
#endif
}

void LiveMetricsWidget::BuildTiles()
{
	auto *grid = new QGridLayout(this);
	grid->setContentsMargins(6, 6, 6, 6);
	grid->setSpacing(6);

	int index = 0;
	for (Metric &metric : metrics) {
		auto *tile = new QWidget(this);
		auto *layout = new QVBoxLayout(tile);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(0);

		metric.value = new QLabel(QStringLiteral("—"), tile);
		QFont font = metric.value->font();
		font.setBold(true);
		font.setPointSizeF(font.pointSizeF() + 6);
		metric.value->setFont(font);

		auto *caption = new QLabel(metric.label, tile);
		caption->setStyleSheet(QStringLiteral("color: #888;"));

		layout->addWidget(metric.value);
		layout->addWidget(caption);

		grid->addWidget(tile, index / 3, index % 3);
		index++;
	}

	auto *keyButton = new QPushButton(QTStr("LiveMetrics.FetchKey"), this);
	connect(keyButton, &QPushButton::clicked, this, &LiveMetricsWidget::FetchStreamKey);
	grid->addWidget(keyButton, index / 3, index % 3);

	keyStatus = new QLabel(QString(), this);
	keyStatus->setWordWrap(true);
	keyStatus->setStyleSheet(QStringLiteral("color: #888;"));
	grid->addWidget(keyStatus, index / 3 + 1, 0, 1, 3);
}

void LiveMetricsWidget::SetValue(Metric &metric, const QString &text)
{
	if (metric.value && metric.value->text() != text) {
		metric.value->setText(text);
	}
}

void LiveMetricsWidget::Parse(const QString &text)
{
	if (text.isEmpty()) {
		return;
	}

	static const QRegularExpression numberRe(QStringLiteral("(\\d[\\d.,]*\\s*[KkMmBb]?)"));
	const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);

	for (Metric &metric : metrics) {
		for (int i = 0; i < lines.size(); i++) {
			bool labelled = false;
			for (const QString &word : metric.words) {
				if (lines[i].contains(word, Qt::CaseInsensitive)) {
					labelled = true;
					break;
				}
			}
			if (!labelled) {
				continue;
			}

			QString found;
			for (int offset : {0, -1, 1}) {
				const int line = i + offset;
				if (line < 0 || line >= lines.size()) {
					continue;
				}
				const auto match = numberRe.match(lines[line]);
				if (match.hasMatch()) {
					found = match.captured(1).trimmed();
					break;
				}
			}

			if (!found.isEmpty()) {
				SetValue(metric, found);
				break;
			}
		}
	}
}

void LiveMetricsWidget::Refresh()
{
	if (!panel || !panel->isVisible()) {
		return;
	}

	panel->RequestPageText();
	Parse(panel->PageText());

	if (pendingKey) {
		ParseStreamCredentials(panel->PageText());
	}
}

void LiveMetricsWidget::FetchStreamKey()
{
	if (!panel) {
		return;
	}

	pendingKey = true;
	pendingAttempts = 0;
	keyStatus->setText(QTStr("LiveMetrics.SearchingKey"));
	panel->RequestPageText();
}

void LiveMetricsWidget::ParseStreamCredentials(const QString &text)
{
	static const QRegularExpression serverRe(QStringLiteral("(rtmps?://[^\\s\"'<>]+)"));
	static const QRegularExpression tokenRe(QStringLiteral("([A-Za-z0-9_\\-]{12,})"));

	if (text.isEmpty()) {
		return;
	}

	const auto serverMatch = serverRe.match(text);
	if (!serverMatch.hasMatch()) {
		if (++pendingAttempts >= 3) {
			pendingKey = false;
			keyStatus->setText(QTStr("LiveMetrics.KeyNotFound"));
		}
		return;
	}

	const QString server = serverMatch.captured(1);
	QString key;

	const QStringList lines = text.split(QLatin1Char('\n'));
	for (int i = 0; i < lines.size() && key.isEmpty(); i++) {
		const QString lower = lines[i].toLower();
		if (!lower.contains(QStringLiteral("chave")) && !lower.contains(QStringLiteral("key")) &&
		    !lower.contains(QStringLiteral("transmiss"))) {
			continue;
		}

		for (int offset : {0, 1, -1}) {
			const int line = i + offset;
			if (line < 0 || line >= lines.size()) {
				continue;
			}
			const auto tokenMatch = tokenRe.match(lines[line]);
			if (!tokenMatch.hasMatch()) {
				continue;
			}
			const QString token = tokenMatch.captured(1);
			if (server.contains(token)) {
				continue;
			}
			const QString tokenLower = token.toLower();
			if (tokenLower == QStringLiteral("transmissao") || tokenLower == QStringLiteral("transmission") ||
			    tokenLower == QStringLiteral("streaming") || tokenLower == QStringLiteral("tiktok") ||
			    tokenLower == QStringLiteral("copiar") || tokenLower == QStringLiteral("configuracoes")) {
				continue;
			}
			key = token;
			break;
		}
	}

	if (key.isEmpty()) {
		if (++pendingAttempts >= 3) {
			pendingKey = false;
			keyStatus->setText(QTStr("LiveMetrics.KeyNotFound"));
		}
		return;
	}

	pendingKey = false;

	QString pushServer = server;
	QString pushKey = key;

	auto classify = [](const QString &url) {
		return QJsonDocument::fromJson(TikTokIngest::ClassifyPushUrl(
						       url, 0, QDateTime::currentMSecsSinceEpoch(),
						       QString())
						       .toUtf8())
			.object();
	};

	QJsonObject info = classify(server);
	if (info.value(QStringLiteral("key")).toString().size() < 12) {
		const QString fullUrl = server.endsWith(QLatin1Char('/'))
						? server + key
						: server + QLatin1Char('/') + key;
		info = classify(fullUrl);
	}

	if (!info.isEmpty()) {
		pushServer = info.value(QStringLiteral("url")).toString();
		pushKey = info.value(QStringLiteral("key")).toString();
	}

	ApplyStreamCredentials(pushServer, pushKey);
}

void LiveMetricsWidget::ApplyStreamCredentials(const QString &server, const QString &key)
{
	OBSDataAutoRelease settings = obs_data_create();
	obs_data_set_string(settings, "server", server.toUtf8().constData());
	obs_data_set_string(settings, "key", key.toUtf8().constData());

	OBSBasic *main = OBSBasic::Get();
	OBSServiceAutoRelease service =
		obs_service_create("rtmp_custom", "default_service", settings, nullptr);

	if (service && main) {
		main->SetService(service);
		main->SaveService();
	}

	QGuiApplication::clipboard()->setText(key);
	keyStatus->setText(QTStr("LiveMetrics.KeyFound").arg(server));
	blog(LOG_INFO, "tiktok: stream credentials found, server=%s", QT_TO_UTF8(server));
}
