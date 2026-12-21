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

#include <OBSApp.hpp>
#include <oauth/RestreamOAuth.hpp>
#include <qt-wrappers.hpp>

#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScrollBar>
#include <QSslSocket>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QTime>
#include <QUrlQuery>
#include <QVBoxLayout>

#include <obs-module.h>

#ifdef __ANDROID__
#include <utility/AndroidJniContext.hpp>
#include <QJniObject>
#endif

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

#ifdef __ANDROID__
	auto *tiktokButton = new QPushButton(QTStr("Restream.Chat.TikTok"), this);
	top->addWidget(tiktokButton);
	connect(tiktokButton, &QPushButton::clicked, this, []() {
		QJniObject activity = obsAndroidActivity();
		if (!activity.isValid()) {
			return;
		}

		QJniObject url = QJniObject::fromString(
			QStringLiteral("https://livecenter.tiktok.com/common_live_chat?apply_mode=11"));
		QJniObject closeLabel = QJniObject::fromString(QTStr("Restream.Chat.Close"));

		QJniObject::callStaticMethod<void>("com/obsproject/studio/ObsTikTokChat", "show",
						  "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;)V",
						  activity.object<jobject>(), url.object<jstring>(),
						  closeLabel.object<jstring>());
	});
#endif

	chatLog = new QTextBrowser(this);
	chatLog->setOpenExternalLinks(true);

	layout->addLayout(top);
	layout->addWidget(chatLog, 1);

	connect(connectButton, &QPushButton::clicked, this, &RestreamChatWidget::ToggleConnection);

	RestreamOAuth *oauth = RestreamOAuth::Get();
	connect(oauth, &RestreamOAuth::accessTokenReady, this, &RestreamChatWidget::OnAccessToken);
	connect(oauth, &RestreamOAuth::failed, this, &RestreamChatWidget::OnAuthFailed);
}

RestreamChatWidget::~RestreamChatWidget()
{
	if (socket) {
		socket->disconnect();
		socket->abort();
		socket = nullptr;
	}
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

	buffer.clear();
	fragment.clear();
	fragmentOpcode = 0;
	upgraded = false;

	QUrl url(QStringLiteral("wss://chat.api.restream.io/ws"));
	QUrlQuery query;
	query.addQueryItem("accessToken", token);
	url.setQuery(query);

	socket = new QSslSocket(this);

	connect(socket, &QSslSocket::encrypted, this, [this, url]() { SendHandshake(url); });
	connect(socket, &QSslSocket::readyRead, this, [this]() {
		if (!socket) {
			return;
		}
		buffer.append(socket->readAll());
		if (upgraded) {
			ProcessFrames();
		} else {
			CheckHandshake();
		}
	});
	connect(socket, &QSslSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
		SetStatus(QTStr("Restream.Chat.Error").arg(socket ? socket->errorString() : QString()), true);
		connectButton->setEnabled(true);
	});
	connect(socket, &QSslSocket::disconnected, this, [this]() {
		SetStatus(QTStr("Restream.Chat.Disconnected"));
		connectButton->setText(QTStr("Restream.Chat.Connect"));
		connectButton->setEnabled(true);
		connectionNames.clear();
		sourceNames.clear();

		QSslSocket *closed = socket;
		socket = nullptr;
		if (closed) {
			closed->deleteLater();
		}
	});

	socket->connectToHostEncrypted(url.host(), url.port(443));
	connectButton->setText(QTStr("Restream.Chat.Disconnect"));
}

void RestreamChatWidget::OnAuthFailed(const QString &message)
{
	connectButton->setEnabled(true);
	connectButton->setText(QTStr("Restream.Chat.Connect"));
	SetStatus(message, true);
}

void RestreamChatWidget::DisconnectChat()
{
	if (!socket) {
		return;
	}

	QSslSocket *closing = socket;
	socket = nullptr;
	upgraded = false;
	closing->disconnect();
	closing->abort();
	closing->deleteLater();

	SetStatus(QTStr("Restream.Chat.Disconnected"));
	connectButton->setText(QTStr("Restream.Chat.Connect"));
	connectButton->setEnabled(true);
}

void RestreamChatWidget::SendHandshake(const QUrl &url)
{
	if (!socket || upgraded) {
		return;
	}

	handshakeKey.resize(16);
	for (int i = 0; i < 16; i++) {
		handshakeKey[i] = (char)(QRandomGenerator::global()->generate() & 0xFF);
	}

	QByteArray path = url.path(QUrl::FullyEncoded).toUtf8();
	if (path.isEmpty()) {
		path = "/";
	}
	if (!url.query().isEmpty()) {
		path += "?" + url.query(QUrl::FullyEncoded).toUtf8();
	}

	QByteArray request;
	request += "GET " + path + " HTTP/1.1\r\n";
	request += "Host: " + url.host().toUtf8() + "\r\n";
	request += "Upgrade: websocket\r\n";
	request += "Connection: Upgrade\r\n";
	request += "Sec-WebSocket-Key: " + handshakeKey.toBase64() + "\r\n";
	request += "Sec-WebSocket-Version: 13\r\n";
	request += "User-Agent: OBS-RestreamChat\r\n";
	request += "\r\n";

	socket->write(request);
}

void RestreamChatWidget::CheckHandshake()
{
	int headerEnd = buffer.indexOf("\r\n\r\n");
	if (headerEnd < 0) {
		if (buffer.size() > 32768) {
			OnAuthFailed(QTStr("Restream.Chat.Error").arg(QStringLiteral("handshake")));
			DisconnectChat();
		}
		return;
	}

	QByteArray header = buffer.left(headerEnd);
	buffer.remove(0, headerEnd + 4);

	QByteArray status = header.left(header.indexOf("\r\n"));
	if (!status.contains(" 101")) {
		OnAuthFailed(QTStr("Restream.Chat.Error").arg(QString::fromUtf8(status)));
		DisconnectChat();
		return;
	}

	upgraded = true;
	SetStatus(QTStr("Restream.Chat.Connected"));
	connectButton->setText(QTStr("Restream.Chat.Disconnect"));
	connectButton->setEnabled(true);
	AppendSystem(QTStr("Restream.Chat.Waiting"));
	blog(LOG_INFO, "restream-chat: websocket connected");
	ProcessFrames();
}

void RestreamChatWidget::ProcessFrames()
{
	for (;;) {
		if (buffer.size() < 2) {
			return;
		}

		quint8 first = (quint8)buffer.at(0);
		quint8 second = (quint8)buffer.at(1);
		bool fin = (first & 0x80) != 0;
		quint8 opcode = first & 0x0F;
		bool masked = (second & 0x80) != 0;
		quint64 length = second & 0x7F;
		int offset = 2;

		if (length == 126) {
			if (buffer.size() < 4) {
				return;
			}
			length = ((quint8)buffer.at(2) << 8) | (quint8)buffer.at(3);
			offset = 4;
		} else if (length == 127) {
			if (buffer.size() < 10) {
				return;
			}
			length = 0;
			for (int i = 0; i < 8; i++) {
				length = (length << 8) | (quint8)buffer.at(2 + i);
			}
			offset = 10;
		}

		QByteArray mask;
		if (masked) {
			if (buffer.size() < offset + 4) {
				return;
			}
			mask = buffer.mid(offset, 4);
			offset += 4;
		}

		if ((quint64)buffer.size() < offset + length) {
			return;
		}

		const int payloadLength = (int)length;
		QByteArray payload = buffer.mid(offset, payloadLength);
		buffer.remove(0, offset + payloadLength);

		if (masked) {
			for (int i = 0; i < payload.size(); i++) {
				payload[i] = payload.at(i) ^ mask.at(i % 4);
			}
		}

		if (opcode == 0x9) {
			SendFrame(0xA, payload);
			continue;
		}
		if (opcode == 0xA) {
			continue;
		}
		if (opcode == 0x8) {
			int code = 0;
			QString reason;
			if (payload.size() >= 2) {
				code = ((quint8)payload.at(0) << 8) | (quint8)payload.at(1);
				reason = QString::fromUtf8(payload.mid(2));
			}
			blog(LOG_INFO, "restream-chat: server closed the websocket (code %d, reason %s)", code,
			     QT_TO_UTF8(reason));
			AppendSystem(QTStr("Restream.Chat.ServerClosed").arg(code).arg(reason));
			DisconnectChat();
			return;
		}
		if (opcode == 0x1 || opcode == 0x2 || opcode == 0x0) {
			if (opcode != 0x0) {
				fragmentOpcode = opcode;
				fragment.clear();
			}
			fragment += payload;
			if (fin) {
				QString text = QString::fromUtf8(fragment);
				fragment.clear();
				if (fragmentOpcode == 0x1) {
					HandleText(text);
				}
				fragmentOpcode = 0;
			}
		}
	}
}

void RestreamChatWidget::SendFrame(quint8 opcode, const QByteArray &payload)
{
	if (!socket || !upgraded) {
		return;
	}

	QByteArray frame;
	frame.append((char)(0x80 | opcode));

	const int length = payload.size();
	if (length < 126) {
		frame.append((char)(0x80 | length));
	} else if (length <= 0xFFFF) {
		frame.append((char)(0x80 | 126));
		frame.append((char)((length >> 8) & 0xFF));
		frame.append((char)(length & 0xFF));
	} else {
		frame.append((char)(0x80 | 127));
		for (int i = 7; i >= 0; i--) {
			frame.append((char)((quint64)length >> (i * 8)));
		}
	}

	QByteArray mask(4, 0);
	for (int i = 0; i < 4; i++) {
		mask[i] = (char)(QRandomGenerator::global()->generate() & 0xFF);
	}
	frame.append(mask);

	for (int i = 0; i < length; i++) {
		frame.append(payload.at(i) ^ mask.at(i % 4));
	}

	socket->write(frame);
}

void RestreamChatWidget::HandleText(const QString &text)
{
	QJsonDocument document = QJsonDocument::fromJson(text.toUtf8());
	if (document.isArray()) {
		for (QJsonValue value : document.array()) {
			HandleAction(value.toObject());
		}
	} else if (document.isObject()) {
		HandleAction(document.object());
	} else {
		blog(LOG_INFO, "restream-chat: unparsed message: %s", QT_TO_UTF8(text.left(200)));
	}
}

void RestreamChatWidget::HandleAction(const QJsonObject &action)
{
	QString type = action["action"].toString();
	QJsonObject payload = action["payload"].toObject();

	if (!type.isEmpty()) {
		blog(LOG_INFO, "restream-chat: received action '%s'", QT_TO_UTF8(type));
	}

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
