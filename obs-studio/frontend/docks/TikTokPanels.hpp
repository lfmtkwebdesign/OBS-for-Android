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

#include <QString>
#include <QTimer>
#include <QWidget>

const char *DefaultTikTokChatUrl();
const char *DefaultTikTokLiveCenterUrl();

QString TikTokPanelUrl(const char *key);
void SetTikTokPanelUrl(const char *key, const QString &url);
void OpenTikTokChatPanel(const QString &url);

class WebPanelWidget : public QWidget {
	Q_OBJECT

public:
	WebPanelWidget(const char *overlayId, const char *configKey, const char *defaultUrl,
		       int virtualWidth = 0, int virtualHeight = 0, QWidget *parent = nullptr);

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
	bool overlayVisible = false;
};
