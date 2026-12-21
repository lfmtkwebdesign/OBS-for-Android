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

#include <QByteArray>
#include <QHash>
#include <QWidget>

class QLabel;
class QJsonObject;
class QPushButton;
class QSslSocket;
class QTextBrowser;

class RestreamChatWidget : public QWidget {
	Q_OBJECT

public:
	explicit RestreamChatWidget(QWidget *parent = nullptr);
	~RestreamChatWidget() override;

private slots:
	void ToggleConnection();
	void OnAccessToken(const QString &token);
	void OnAuthFailed(const QString &message);

private:
	void SetStatus(const QString &text, bool error = false);
	void AppendHtml(const QString &html);
	void AppendSystem(const QString &text);
	void HandleText(const QString &text);
	void HandleAction(const QJsonObject &action);
	void DisconnectChat();
	void SendHandshake(const QUrl &url);
	void CheckHandshake();
	void ProcessFrames();
	void SendFrame(quint8 opcode, const QByteArray &payload);

	QLabel *statusLabel = nullptr;
	QPushButton *connectButton = nullptr;
	QTextBrowser *chatLog = nullptr;
	QSslSocket *socket = nullptr;

	QByteArray buffer;
	QByteArray fragment;
	QByteArray handshakeKey;
	quint8 fragmentOpcode = 0;
	bool upgraded = false;

	QHash<QString, QString> connectionNames;
	QHash<int, QString> sourceNames;
};
