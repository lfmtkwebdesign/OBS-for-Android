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

#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QWidget>

class QLabel;

const char *DefaultTikTokChatUrl();
const char *DefaultTikTokLiveCenterUrl();

QString TikTokPanelUrl(const char *key);
void SetTikTokPanelUrl(const char *key, const QString &url);
void OpenTikTokChatPanel(const QString &url);

class WebPanelWidget : public QWidget {
	Q_OBJECT

public:
	WebPanelWidget(const char *overlayId, const char *configKey, const char *defaultUrl,
		       int virtualWidth = 0, int virtualHeight = 0, bool hideWhenLoggedIn = false,
		       QWidget *parent = nullptr);

	void RequestPageText();
	QString PageText() const;

private slots:
	void OpenExternally();
	void SyncOverlay();

private:
	QString currentUrl() const;

	QTimer timer;
	QString overlayId;
	QString configKey;
	QString defaultUrl;
	int virtualWidth;
	int virtualHeight;
	bool hideWhenLoggedIn;

	QString appliedUrl;
	bool overlayVisible = false;
	bool appliedValid = false;
	bool appliedLoggedIn = false;
	bool appliedDismissed = false;
	bool appliedPageVisible = false;
	bool appliedVisibilityValid = false;
	int appliedX = 0;
	int appliedY = 0;
	int appliedW = 0;
	int appliedH = 0;
	int appliedWindowW = 0;
	int appliedWindowH = 0;
};

class LiveMetricsWidget : public QWidget {
	Q_OBJECT

public:
	LiveMetricsWidget(WebPanelWidget *panel, QWidget *parent = nullptr);

private slots:
	void Refresh();
	void FetchStreamKey();

private:
	struct Metric {
		QString label;
		QStringList words;
		QLabel *value = nullptr;
	};

	void BuildTiles();
	void SetValue(Metric &metric, const QString &text);
	void Parse(const QString &text);
	void ParseStreamCredentials(const QString &text);
	void ApplyStreamCredentials(const QString &server, const QString &key);

	WebPanelWidget *panel = nullptr;
	QTimer timer;
	QList<Metric> metrics;
	QLabel *keyStatus = nullptr;
	bool pendingKey = false;
	int pendingAttempts = 0;
};
