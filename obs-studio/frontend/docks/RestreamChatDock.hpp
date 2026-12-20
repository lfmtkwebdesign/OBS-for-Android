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

#include <QHash>
#include <QWidget>

class QLabel;
class QJsonObject;
class QPushButton;
class QTextBrowser;
class QWebSocket;

class RestreamChatWidget : public QWidget {
	Q_OBJECT

public:
	explicit RestreamChatWidget(QWidget *parent = nullptr);

private slots:
	void ToggleConnection();
	void OnAccessToken(const QString &token);
	void OnAuthFailed(const QString &message);
	void OnConnected();
	void OnDisconnected();
	void OnTextMessage(const QString &message);

private:
	void SetStatus(const QString &text, bool error = false);
	void AppendHtml(const QString &html);
	void AppendSystem(const QString &text);
	void HandleAction(const QJsonObject &action);
	void DisconnectChat();

	QLabel *statusLabel = nullptr;
	QPushButton *connectButton = nullptr;
	QTextBrowser *chatLog = nullptr;
	QWebSocket *socket = nullptr;

	QHash<QString, QString> connectionNames;
	QHash<int, QString> sourceNames;
};
