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

#include "RestreamChatDock.hpp"

#include <oauth/RestreamOAuth.hpp>
#include <qt-wrappers.hpp>

#include <QJsonDocument>
#include <QJsonObject>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollBar>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QTime>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QWebSocket>
#include <QWebSocketProtocol>

#include "moc_RestreamChatDock.cpp"

static QString FirstString(const QJsonObject &object, std::initializer_list<const char *> keys)
{
	for (const char *key : keys) {
		QString value = object[key].toString();
		if (!value.isEmpty()) {
			return value;
		}
	}
	return QString();
}

static QString TargetName(const QJsonObject &target)
{
	QString name = FirstString(target, {"displayName", "name", "username"});

	if (name.isEmpty()) {
		for (auto it = target.begin(); it != target.end(); ++it) {
			if (it.value().isObject()) {
				name = TargetName(it.value().toObject());
				if (!name.isEmpty()) {
					break;
				}
			}
		}
	}
	return name;
}

RestreamChatWidget::RestreamChatWidget(QWidget *parent) : QWidget(parent)
{
	auto *layout = new QVBoxLayout(this);

	auto *top = new QHBoxLayout();
	statusLabel = new QLabel(QTStr("Restream.Chat.Hint"), this);
	statusLabel->setWordWrap(true);
	connectButton = new QPushButton(QTStr("Restream.Chat.Connect"), this);
	top->addWidget(statusLabel, 1);
	top->addWidget(connectButton);

	chatLog = new QTextBrowser(this);
	chatLog->setOpenExternalLinks(true);

	layout->addLayout(top);
	layout->addWidget(chatLog, 1);

	connect(connectButton, &QPushButton::clicked, this, &RestreamChatWidget::ToggleConnection);

	RestreamOAuth *oauth = RestreamOAuth::Get();
	connect(oauth, &RestreamOAuth::accessTokenReady, this, &RestreamChatWidget::OnAccessToken);
	connect(oauth, &RestreamOAuth::failed, this, &RestreamChatWidget::OnAuthFailed);
}

void RestreamChatWidget::SetStatus(const QString &text, bool error)
{
	statusLabel->setText(text);
	statusLabel->setStyleSheet(error ? QStringLiteral("color: #e06c75;") : QString());
}

void RestreamChatWidget::AppendHtml(const QString &html)
{
	QScrollBar *bar = chatLog->verticalScrollBar();
	bool atBottom = bar->value() >= bar->maximum() - 4;

	chatLog->append(html);

	QTextDocument *doc = chatLog->document();
	if (doc->blockCount() > 800) {
		QTextCursor cursor(doc);
		cursor.movePosition(QTextCursor::Start);
		cursor.select(QTextCursor::BlockUnderCursor);
		cursor.removeSelectedText();
	}

	if (atBottom) {
		bar->setValue(bar->maximum());
	}
}

void RestreamChatWidget::AppendSystem(const QString &text)
{
	QString html = QStringLiteral("<span style=\"color:#888\">%1</span>").arg(text.toHtmlEscaped());
	AppendHtml(html);
}

void RestreamChatWidget::ToggleConnection()
{
	if (socket) {
		DisconnectChat();
		return;
	}

	SetStatus(QTStr("Restream.Chat.Connecting"));
	connectButton->setEnabled(false);
	RestreamOAuth::Get()->requestAccessToken();
}

void RestreamChatWidget::OnAccessToken(const QString &token)
{
	connectButton->setEnabled(true);

	if (socket) {
		return;
	}

	socket = new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this);

	connect(socket, &QWebSocket::connected, this, &RestreamChatWidget::OnConnected);
	connect(socket, &QWebSocket::disconnected, this, &RestreamChatWidget::OnDisconnected);
	connect(socket, &QWebSocket::textMessageReceived, this, &RestreamChatWidget::OnTextMessage);
	connect(socket, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
		SetStatus(QTStr("Restream.Chat.Error").arg(socket ? socket->errorString() : QString()), true);
		connectButton->setEnabled(true);
	});

	QUrl url(QStringLiteral("wss://chat.api.restream.io/ws"));
	QUrlQuery query;
	query.addQueryItem("accessToken", token);
	url.setQuery(query);
	socket->open(url);

	connectButton->setText(QTStr("Restream.Chat.Disconnect"));
}

void RestreamChatWidget::OnAuthFailed(const QString &message)
{
	connectButton->setEnabled(true);
	connectButton->setText(QTStr("Restream.Chat.Connect"));
	SetStatus(message, true);
}

void RestreamChatWidget::OnConnected()
{
	SetStatus(QTStr("Restream.Chat.Connected"));
	connectButton->setText(QTStr("Restream.Chat.Disconnect"));
	connectButton->setEnabled(true);
}

void RestreamChatWidget::OnDisconnected()
{
	SetStatus(QTStr("Restream.Chat.Disconnected"));
	connectButton->setText(QTStr("Restream.Chat.Connect"));
	connectButton->setEnabled(true);
	connectionNames.clear();
	sourceNames.clear();

	if (socket) {
		socket->deleteLater();
		socket = nullptr;
	}
}

void RestreamChatWidget::DisconnectChat()
{
	if (!socket) {
		return;
	}

	QWebSocket *closing = socket;
	socket = nullptr;
	closing->close();
	closing->deleteLater();
}

void RestreamChatWidget::OnTextMessage(const QString &message)
{
	QJsonObject action = QJsonDocument::fromJson(message.toUtf8()).object();
	HandleAction(action);
}

void RestreamChatWidget::HandleAction(const QJsonObject &action)
{
	QString type = action["action"].toString();
	QJsonObject payload = action["payload"].toObject();

	if (type == QStringLiteral("event")) {
		QJsonObject eventPayload = payload["eventPayload"].toObject();
		QJsonObject author = eventPayload["author"].toObject();

		QString name = FirstString(author, {"displayName", "username", "name"});
		if (name.isEmpty()) {
			name = QTStr("Restream.Chat.Anonymous");
		}

		QString text = eventPayload["text"].toString();
		if (text.isEmpty()) {
			return;
		}

		QString source = sourceNames.value(payload["eventSourceId"].toInt());
		QString sourceHtml;
		if (!source.isEmpty()) {
			sourceHtml = QStringLiteral(" <span style=\"color:#61afef\">[%1]</span>").arg(source.toHtmlEscaped());
		}

		QString html = QStringLiteral("<span style=\"color:#888\">%1</span> <b>%2</b>%3: %4")
				       .arg(QTime::currentTime().toString("HH:mm"), name.toHtmlEscaped(),
					    sourceHtml, text.toHtmlEscaped());
		AppendHtml(html);
	} else if (type == QStringLiteral("connection_info")) {
		QString id = payload["connectionIdentifier"].toString();
		QString name = TargetName(payload["target"].toObject());
		if (name.isEmpty()) {
			name = QStringLiteral("Restream");
		}
		QString status = payload["status"].toString();

		connectionNames.insert(id, name);
		sourceNames.insert(payload["eventSourceId"].toInt(), name);

		if (status == QStringLiteral("error")) {
			AppendSystem(QTStr("Restream.Chat.ConnectionError").arg(name, payload["reason"].toString()));
		} else {
			AppendSystem(QTStr("Restream.Chat.ConnectionAdded").arg(name));
		}
	} else if (type == QStringLiteral("connection_closed")) {
		QString id = payload["connectionIdentifier"].toString();
		QString name = connectionNames.take(id);
		if (name.isEmpty()) {
			name = QStringLiteral("Restream");
		}
		AppendSystem(QTStr("Restream.Chat.ConnectionRemoved").arg(name));
	} else if (type == QStringLiteral("reply_created")) {
		QString text = payload["text"].toString();
		if (!text.isEmpty()) {
			AppendHtml(QStringLiteral("<span style=\"color:#888\">%1</span> <b>%2</b>: %3")
					   .arg(QTime::currentTime().toString("HH:mm"),
						QTStr("Restream.Chat.You").toHtmlEscaped(), text.toHtmlEscaped()));
		}
	}
}
