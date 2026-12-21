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

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>

class QNetworkAccessManager;
class QNetworkRequest;
class QTcpServer;
class QTcpSocket;

class RestreamOAuth : public QObject {
	Q_OBJECT

public:
	static RestreamOAuth *Get();

	QString clientId() const;
	QString clientSecret() const;
	void setCredentials(const QString &clientId, const QString &clientSecret);
	QString redirectUri() const;
	bool hasRefreshToken() const;

	void login(QWidget *parent);
	void logout();

	void requestStreamKey();
	void requestAccessToken();

signals:
	void streamKeyReady(const QString &key);
	void accessTokenReady(const QString &token);
	void failed(const QString &message);
	void status(const QString &message);

private:
	explicit RestreamOAuth(QObject *parent = nullptr);

	int redirectPort() const;
	QString accessToken() const;
	bool tokenValid() const;
	QNetworkRequest tokenRequest() const;
	void refreshToken();
	void exchangeCode(const QString &code);
	void fetchStreamKey();
	void saveTokens(const QJsonObject &json);
	void clearTokens();
	void fail(const QString &message);
	void handleRedirect(QTcpSocket *socket);
	void startServer();

	QNetworkAccessManager *nam = nullptr;
	QTcpServer *server = nullptr;
	QString pendingState;
	bool wantStreamKey = false;
};
