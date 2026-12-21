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

#include "RestreamOAuth.hpp"

#include <OBSApp.hpp>
#include <qt-wrappers.hpp>
#include <ui-config.h>

#include <QDateTime>
#include <QDesktopServices>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrlQuery>

#include <QWidget>

#include <memory>

#include <util/config-file.h>

#define RESTREAM_TOKEN_URL "https://api.restream.io/oauth/token"
#define RESTREAM_STREAMKEY_URL "https://api.restream.io/v2/user/streamKey"

static config_t *RestreamConfig()
{
	return App()->GetUserConfig();
}

static QString ConfigString(const char *name)
{
	const char *value = config_get_string(RestreamConfig(), "Restream", name);
	return value ? QString::fromUtf8(value) : QString();
}

static void SetConfigString(const char *name, const QString &value)
{
	config_set_string(RestreamConfig(), "Restream", name, value.toUtf8().constData());
}

RestreamOAuth::RestreamOAuth(QObject *parent) : QObject(parent)
{
	nam = new QNetworkAccessManager(this);
}

RestreamOAuth *RestreamOAuth::Get()
{
	static RestreamOAuth *instance = new RestreamOAuth(qApp);
	return instance;
}

QString RestreamOAuth::clientId() const
{
	QString value = ConfigString("ClientId");
	return value.isEmpty() ? QString::fromUtf8(RESTREAM_OAUTH_CLIENT_ID) : value;
}

QString RestreamOAuth::clientSecret() const
{
	QString value = ConfigString("ClientSecret");
	return value.isEmpty() ? QString::fromUtf8(RESTREAM_OAUTH_CLIENT_SECRET) : value;
}

void RestreamOAuth::setCredentials(const QString &clientId_, const QString &clientSecret_)
{
	SetConfigString("ClientId", clientId_);
	SetConfigString("ClientSecret", clientSecret_);
	config_save_safe(RestreamConfig(), "tmp", nullptr);
}

int RestreamOAuth::redirectPort() const
{
	int port = (int)config_get_int(RestreamConfig(), "Restream", "RedirectPort");
	return port > 0 ? port : RESTREAM_OAUTH_REDIRECT_PORT;
}

QString RestreamOAuth::redirectUri() const
{
	return QStringLiteral("http://127.0.0.1:%1/").arg(redirectPort());
}

bool RestreamOAuth::hasRefreshToken() const
{
	return !ConfigString("RefreshToken").isEmpty();
}

QString RestreamOAuth::accessToken() const
{
	return ConfigString("AccessToken");
}

bool RestreamOAuth::tokenValid() const
{
	return !accessToken().isEmpty() &&
	       config_get_int(RestreamConfig(), "Restream", "ExpiresAt") > QDateTime::currentSecsSinceEpoch() + 60;
}

void RestreamOAuth::fail(const QString &message)
{
	emit failed(message);
}

void RestreamOAuth::clearTokens()
{
	config_t *cfg = RestreamConfig();
	config_remove_value(cfg, "Restream", "AccessToken");
	config_remove_value(cfg, "Restream", "RefreshToken");
	config_remove_value(cfg, "Restream", "ExpiresAt");
	config_save_safe(cfg, "tmp", nullptr);
}

void RestreamOAuth::logout()
{
	clearTokens();
	emit status(QTStr("Restream.Status.Disconnected"));
}

void RestreamOAuth::saveTokens(const QJsonObject &json)
{
	config_t *cfg = RestreamConfig();
	SetConfigString("AccessToken", json["access_token"].toString());

	QString refresh = json["refresh_token"].toString();
	if (!refresh.isEmpty()) {
		SetConfigString("RefreshToken", refresh);
	}

	int64_t expires = QDateTime::currentSecsSinceEpoch() + json["expires_in"].toInteger() - 60;
	config_set_int(cfg, "Restream", "ExpiresAt", expires);
	config_save_safe(cfg, "tmp", nullptr);
}

static QString ErrorText(const QJsonObject &json, const QString &fallback)
{
	QJsonValue error = json["error"];
	if (error.isObject()) {
		QString message = error.toObject()["message"].toString();
		if (!message.isEmpty()) {
			return message;
		}
	} else if (error.isString()) {
		QString message = error.toString();
		QString description = json["error_description"].toString();
		if (!description.isEmpty()) {
			message += QStringLiteral(": ") + description;
		}
		return message;
	}
	return fallback;
}

QNetworkRequest RestreamOAuth::tokenRequest() const
{
	QNetworkRequest request{QUrl(QStringLiteral(RESTREAM_TOKEN_URL))};
	request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
	QByteArray credentials = (clientId() + QLatin1Char(':') + clientSecret()).toUtf8().toBase64();
	request.setRawHeader("Authorization", "Basic " + credentials);
	return request;
}

void RestreamOAuth::startServer()
{
	if (server) {
		server->close();
		server->deleteLater();
	}

	server = new QTcpServer(this);
	connect(server, &QTcpServer::newConnection, this, [this]() {
		while (server && server->hasPendingConnections()) {
			handleRedirect(server->nextPendingConnection());
		}
	});

	if (!server->listen(QHostAddress::LocalHost, redirectPort())) {
		server->deleteLater();
		server = nullptr;
		fail(QTStr("Restream.Errors.PortInUse").arg(redirectPort()));
	}
}

void RestreamOAuth::login(QWidget *parent)
{
	UNUSED_PARAMETER(parent);
	wantStreamKey = true;

	if (clientId().isEmpty() || clientSecret().isEmpty()) {
		fail(QTStr("Restream.Errors.NoCredentials"));
		return;
	}

	pendingState = QString::number(QRandomGenerator::global()->generate64(), 16) +
		       QString::number(QRandomGenerator::global()->generate64(), 16);

	startServer();
	if (!server) {
		return;
	}

	QUrl url(QStringLiteral("https://api.restream.io/login"));
	QUrlQuery query;
	query.addQueryItem("response_type", "code");
	query.addQueryItem("client_id", clientId());
	query.addQueryItem("redirect_uri", redirectUri());
	query.addQueryItem("state", pendingState);
	url.setQuery(query);

	emit status(QTStr("Restream.Status.Waiting"));
	QDesktopServices::openUrl(url);
}

void RestreamOAuth::handleRedirect(QTcpSocket *socket)
{
	auto buffer = std::make_shared<QByteArray>();
	auto handled = std::make_shared<bool>(false);

	connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
	connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer, handled]() {
		if (*handled) {
			return;
		}

		buffer->append(socket->readAll());
		int lineEnd = buffer->indexOf("\r\n");
		if (lineEnd < 0) {
			return;
		}
		*handled = true;

		QByteArray requestLine = buffer->left(lineEnd);
		QList<QByteArray> parts = requestLine.split(' ');
		QByteArray target = parts.size() > 1 ? parts[1] : QByteArray("/");
		QUrl url = QUrl::fromEncoded(QByteArrayLiteral("http://127.0.0.1") + target);

		QByteArray body;
		QByteArray response;

		if (url.path() != QStringLiteral("/")) {
			body = "<html><body>Not found</body></html>";
			response = "HTTP/1.1 404 Not Found\r\n";
		} else {
			body = "<html><body style=\"font-family:sans-serif;text-align:center;padding-top:48px\">"
			       "<h2>Restream</h2><p>Autoriza&ccedil;&atilde;o recebida. Volte para o OBS.</p>"
			       "</body></html>";
			response = "HTTP/1.1 200 OK\r\n";
		}

		response += "Content-Type: text/html; charset=utf-8\r\n";
		response += "Connection: close\r\n";
		response += "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n";
		socket->write(response + body);
		socket->disconnectFromHost();

		if (url.path() != QStringLiteral("/")) {
			return;
		}

		if (server) {
			server->close();
		}

		QUrlQuery query(url);
		QString code = query.queryItemValue("code");
		QString state = query.queryItemValue("state");
		QString error = query.queryItemValue("error");

		if (!error.isEmpty()) {
			fail(QTStr("Restream.Errors.Cancelled"));
			return;
		}
		if (code.isEmpty()) {
			fail(QTStr("Restream.Errors.Cancelled"));
			return;
		}
		if (state != pendingState) {
			fail(QTStr("Restream.Errors.StateMismatch"));
			return;
		}

		exchangeCode(code);
	});
}

void RestreamOAuth::exchangeCode(const QString &code)
{
	QUrlQuery body;
	body.addQueryItem("grant_type", "authorization_code");
	body.addQueryItem("redirect_uri", redirectUri());
	body.addQueryItem("code", code);

	QNetworkReply *reply = nam->post(tokenRequest(), body.toString(QUrl::FullyEncoded).toUtf8());
	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		reply->deleteLater();
		QJsonObject json = QJsonDocument::fromJson(reply->readAll()).object();

		if (reply->error() != QNetworkReply::NoError || json.contains("error")) {
			fail(QTStr("Restream.Errors.Token").arg(ErrorText(json, reply->errorString())));
			return;
		}

		saveTokens(json);
		emit status(QTStr("Restream.Status.Connected"));

		if (wantStreamKey) {
			fetchStreamKey();
		} else {
			emit accessTokenReady(accessToken());
		}
	});
}

void RestreamOAuth::refreshToken()
{
	QUrlQuery body;
	body.addQueryItem("grant_type", "refresh_token");
	body.addQueryItem("refresh_token", ConfigString("RefreshToken"));

	QNetworkReply *reply = nam->post(tokenRequest(), body.toString(QUrl::FullyEncoded).toUtf8());
	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		reply->deleteLater();
		QJsonObject json = QJsonDocument::fromJson(reply->readAll()).object();

		if (reply->error() != QNetworkReply::NoError || json.contains("error")) {
			QString message = ErrorText(json, reply->errorString());
			clearTokens();
			fail(QTStr("Restream.Errors.SessionExpired") + QLatin1Char('\n') + message);
			return;
		}

		saveTokens(json);

		if (wantStreamKey) {
			fetchStreamKey();
		} else {
			emit accessTokenReady(accessToken());
		}
	});
}

void RestreamOAuth::fetchStreamKey()
{
	QNetworkRequest request{QUrl(QStringLiteral(RESTREAM_STREAMKEY_URL))};
	request.setRawHeader("Authorization", "Bearer " + accessToken().toUtf8());

	QNetworkReply *reply = nam->get(request);
	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		reply->deleteLater();
		QJsonObject json = QJsonDocument::fromJson(reply->readAll()).object();

		QString key = json["streamKey"].toString();
		if (reply->error() != QNetworkReply::NoError || key.isEmpty()) {
			fail(QTStr("Restream.Errors.StreamKey").arg(ErrorText(json, reply->errorString())));
			return;
		}

		emit streamKeyReady(key);
	});
}

void RestreamOAuth::requestStreamKey()
{
	wantStreamKey = true;

	if (tokenValid()) {
		fetchStreamKey();
	} else if (hasRefreshToken()) {
		refreshToken();
	} else {
		fail(QTStr("Restream.Errors.NoSession"));
	}
}

void RestreamOAuth::requestAccessToken()
{
	wantStreamKey = false;

	if (tokenValid()) {
		emit accessTokenReady(accessToken());
	} else if (hasRefreshToken()) {
		refreshToken();
	} else {
		fail(QTStr("Restream.Errors.NoSession"));
	}
}
