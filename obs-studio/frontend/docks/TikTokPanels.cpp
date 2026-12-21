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
#include <QApplication>
#include <QJniObject>

#include <utility/AndroidJniContext.hpp>
#endif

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
}
