/******************************************************************************
    Copyright (C) 2026 cl0udly

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
******************************************************************************/

#include "TikTokIngest.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStringList>

namespace {

constexpr int StreamTypeLiveRtmp = 1;
constexpr int StreamTypeLiveByteRtmp = 6;
constexpr int StreamTypeLiveByteRtmpq = 7;
constexpr int StreamTypeLiveByteRtmps = 8;
constexpr int StreamTypeAnchorNet = 12;
constexpr int AbrStrategyCommon = 1;
constexpr int AudioTrack0 = 0;
constexpr int TikTokStudioPcAid = 8311;

struct PushProtocolConfig {
	int retryTimes;
	int retryInterval;
	bool disabled;
};

PushProtocolConfig ProtocolConfig(const QString &scheme)
{
	if (scheme == QStringLiteral("rtmp")) {
		return {5, 5, false};
	}
	if (scheme == QStringLiteral("rtmps")) {
		return {1, 5, true};
	}
	if (scheme == QStringLiteral("rtmpq")) {
		return {1, 5, false};
	}
	return {0, 0, true};
}

QString ExtractScheme(const QString &rawUrl)
{
	const int index = rawUrl.indexOf(QStringLiteral("://"));
	if (index <= 0) {
		return QString();
	}
	return rawUrl.left(index).toLower();
}

QString ReplaceOrAppendPriParam(const QString &rawUrl, const QString &priValue)
{
	const int hashIndex = rawUrl.indexOf(QLatin1Char('#'));
	const QString beforeHash = hashIndex >= 0 ? rawUrl.left(hashIndex) : rawUrl;
	const QString hashPart = hashIndex >= 0 ? rawUrl.mid(hashIndex) : QString();

	const int queryIndex = beforeHash.indexOf(QLatin1Char('?'));
	if (queryIndex < 0) {
		return beforeHash + QStringLiteral("?pri=") + priValue + hashPart;
	}

	const QString base = beforeHash.left(queryIndex);
	const QString query = beforeHash.mid(queryIndex + 1);

	QStringList kept;
	for (const QString &pair : query.split(QLatin1Char('&'))) {
		if (pair.isEmpty()) {
			continue;
		}
		const int eq = pair.indexOf(QLatin1Char('='));
		const QString key = eq >= 0 ? pair.left(eq) : pair;
		if (key != QStringLiteral("pri")) {
			kept.append(pair);
		}
	}
	kept.append(QStringLiteral("pri=") + priValue);

	return base + QLatin1Char('?') + kept.join(QLatin1Char('&')) + hashPart;
}

QString ToJson(const QJsonObject &object)
{
	return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

} // namespace

namespace TikTokIngest {

QString BuildHttpDnsRequest(const QString &hostname, const QString &semicolonIps)
{
	const QString host = hostname.trimmed();

	QSet<QString> seen;
	QStringList uniqueIps;
	for (const QString &part : semicolonIps.split(QLatin1Char(';'))) {
		const QString ip = part.trimmed();
		if (!ip.isEmpty() && !seen.contains(ip)) {
			seen.insert(ip);
			uniqueIps.append(ip);
		}
	}

	QJsonObject ipsMap;
	if (!host.isEmpty()) {
		ipsMap.insert(host, QJsonArray::fromStringList(uniqueIps));
	}

	QJsonObject httpDns;
	httpDns.insert(QStringLiteral("Enabled"), true);
	httpDns.insert(QStringLiteral("DomainNames"),
		       host.isEmpty() ? QJsonArray() : QJsonArray{host});
	httpDns.insert(QStringLiteral("IsNeedIPV6"), true);

	QJsonObject selectNode;
	selectNode.insert(QStringLiteral("Enabled"), true);
	selectNode.insert(QStringLiteral("IsNeedIPV6"), true);
	selectNode.insert(QStringLiteral("IPs"), ipsMap);

	QJsonObject domainInfos;
	domainInfos.insert(QStringLiteral("Enabled"), true);

	QJsonObject businessInfo;
	businessInfo.insert(QStringLiteral("ProjectKeys"), QJsonArray{QStringLiteral("mediasdk")});

	QJsonObject recommend;
	recommend.insert(QStringLiteral("Enabled"), true);
	recommend.insert(QStringLiteral("BusinessInfo"), businessInfo);

	QJsonObject root;
	root.insert(QStringLiteral("HTTPDNSRequest"), httpDns);
	root.insert(QStringLiteral("SelectNodeRequest"), selectNode);
	root.insert(QStringLiteral("GetDomainInfosRequest"), domainInfos);
	root.insert(QStringLiteral("RecommendSettingsRequest"), recommend);

	return ToJson(root);
}

QString ClassifyPushUrl(const QString &rawUrl, int netMode, qint64 nowMs,
			const QString &cdnIpsSemicolon)
{
	const QString trimmed = rawUrl.trimmed();
	if (trimmed.isEmpty()) {
		return QString();
	}

	const QString scheme = ExtractScheme(trimmed);
	if (scheme != QStringLiteral("rtmp") && scheme != QStringLiteral("rtmps") &&
	    scheme != QStringLiteral("rtmpq")) {
		return QString();
	}

	const PushProtocolConfig config = ProtocolConfig(scheme);
	if (config.disabled) {
		return QString();
	}

	QString finalUrl = trimmed;
	int streamType = StreamTypeLiveByteRtmp;

	if (scheme == QStringLiteral("rtmp")) {
		streamType = StreamTypeLiveRtmp;
		finalUrl = ReplaceOrAppendPriParam(trimmed, QString::number(nowMs));
	} else if (scheme == QStringLiteral("rtmps")) {
		streamType = netMode == 1 ? StreamTypeAnchorNet : StreamTypeLiveByteRtmps;
	} else if (scheme == QStringLiteral("rtmpq")) {
		streamType = StreamTypeLiveByteRtmpq;
	}

	const QStringList parts = finalUrl.split(QLatin1Char('/'));
	if (parts.size() < 4) {
		return QString();
	}

	const QString key = parts.last();
	QStringList baseParts = parts;
	baseParts.removeLast();
	const QString baseUrl = baseParts.join(QLatin1Char('/'));

	QJsonObject object;
	object.insert(QStringLiteral("fullUrl"), finalUrl);
	object.insert(QStringLiteral("url"), baseUrl);
	object.insert(QStringLiteral("key"), key);
	object.insert(QStringLiteral("reconnectCount"), config.retryTimes);
	object.insert(QStringLiteral("reconnectTime"), config.retryInterval);
	object.insert(QStringLiteral("type"), streamType);
	object.insert(QStringLiteral("cdnIps"), cdnIpsSemicolon);

	return ToJson(object);
}

QString BuildSeiPayload(const QString &uid, const QString &roomId, qint64 nowMs)
{
	QJsonObject object;
	object.insert(QStringLiteral("uid"), uid);
	object.insert(QStringLiteral("roomId"), roomId);
	object.insert(QStringLiteral("aid"), TikTokStudioPcAid);
	object.insert(QStringLiteral("timestamp"), QString::number(qRound64(nowMs / 1000.0)));
	return ToJson(object);
}

QString BuildStartStreamConfig(const QString &inputJson)
{
	const QJsonObject input = QJsonDocument::fromJson(inputJson.toUtf8()).object();
	if (input.isEmpty() || input.value(QStringLiteral("streamId")).toString().isEmpty()) {
		return QString();
	}

	const QString streamId = input.value(QStringLiteral("streamId")).toString();
	const QString roomId = input.value(QStringLiteral("roomId")).toString();
	const QString uid = input.value(QStringLiteral("uid")).toString();
	const qint64 nowMs = (qint64)input.value(QStringLiteral("nowMs")).toDouble();
	const int netMode = (int)input.value(QStringLiteral("netMode")).toInteger();
	const QString cdnIps = input.value(QStringLiteral("cdnIps")).toString();

	const QString primaryRaw = ClassifyPushUrl(input.value(QStringLiteral("primaryPushUrl")).toString(),
						   netMode, nowMs, cdnIps);
	const QString fallbackRaw =
		ClassifyPushUrl(input.value(QStringLiteral("fallbackRtmpUrl")).toString(), 0, nowMs, cdnIps);

	const QJsonObject primaryObj = QJsonDocument::fromJson(primaryRaw.toUtf8()).object();
	const QJsonObject fallbackObj = QJsonDocument::fromJson(fallbackRaw.toUtf8()).object();

	const QJsonObject chosenPrimary = !primaryObj.isEmpty() ? primaryObj : fallbackObj;
	if (chosenPrimary.isEmpty()) {
		return QString();
	}

	QJsonObject urlParams;
	const QString urlParamsJson = input.value(QStringLiteral("rtmpPushUrlParams")).toString();
	if (!urlParamsJson.isEmpty()) {
		urlParams = QJsonDocument::fromJson(urlParamsJson.toUtf8()).object();
	}

	const QJsonObject quic = urlParams.value(QStringLiteral("quic")).toObject();
	const QString vpaasConfig =
		quic.isEmpty() ? QStringLiteral("{}") : ToJson(quic);

	const QString plainText = BuildSeiPayload(uid, roomId, nowMs);

	const double bitrateInput = input.value(QStringLiteral("bitrateKbps")).toDouble();
	const int bitrateKbps = bitrateInput > 0 ? qRound(bitrateInput) : 8000;
	const int minBitrateKbps = qRound(qMax(bitrateKbps / 2.0, 500.0));

	const double audioBitrateInput = input.value(QStringLiteral("audioBitrateKbps")).toDouble();
	const int audioBitrateKbps = audioBitrateInput > 0 ? qRound(audioBitrateInput) : 160;

	QString audioCodecName = input.value(QStringLiteral("audioCodecName")).toString();
	if (audioCodecName.isEmpty()) {
		audioCodecName = QStringLiteral("aac");
	}

	const int width = input.contains(QStringLiteral("width"))
				  ? input.value(QStringLiteral("width")).toInt()
				  : 1920;
	const int height = input.contains(QStringLiteral("height"))
				   ? input.value(QStringLiteral("height")).toInt()
				   : 1080;
	const bool isPortrait = height > width;
	const int topicType = input.value(QStringLiteral("isGameTopic")).toBool() ? 1 : 0;

	QJsonObject streamInfo;
	streamInfo.insert(QStringLiteral("fullUrl"), chosenPrimary.value(QStringLiteral("fullUrl")));
	streamInfo.insert(QStringLiteral("url"), chosenPrimary.value(QStringLiteral("url")));
	streamInfo.insert(QStringLiteral("key"), chosenPrimary.value(QStringLiteral("key")));
	streamInfo.insert(QStringLiteral("reconnectCount"),
			  chosenPrimary.value(QStringLiteral("reconnectCount")));
	streamInfo.insert(QStringLiteral("reconnectTime"),
			  chosenPrimary.value(QStringLiteral("reconnectTime")));
	streamInfo.insert(QStringLiteral("type"), chosenPrimary.value(QStringLiteral("type")));
	streamInfo.insert(QStringLiteral("cdnIps"), chosenPrimary.value(QStringLiteral("cdnIps")));
	streamInfo.insert(QStringLiteral("cipher"), roomId);
	streamInfo.insert(QStringLiteral("plainText"), plainText);
	streamInfo.insert(QStringLiteral("delay"), 0);
	streamInfo.insert(QStringLiteral("vpaasConfig"), vpaasConfig);

	const QJsonObject pushBase = urlParams.value(QStringLiteral("PushBase")).toObject();
	if (pushBase.value(QStringLiteral("support_low_latency")).toBool() &&
	    pushBase.contains(QStringLiteral("rtp_token_map"))) {
		streamInfo.insert(QStringLiteral("rtpTokenMap"),
				  ToJson(pushBase.value(QStringLiteral("rtp_token_map")).toObject()));
	}

	const bool isPrimaryAlreadyPlainRtmp =
		chosenPrimary.value(QStringLiteral("type")).toInt() == StreamTypeLiveRtmp;

	QJsonValue fallbackStreamInfo = QJsonValue::Null;
	if (!isPrimaryAlreadyPlainRtmp && !fallbackObj.isEmpty()) {
		QJsonObject fallback;
		fallback.insert(QStringLiteral("fullUrl"), fallbackObj.value(QStringLiteral("fullUrl")));
		fallback.insert(QStringLiteral("url"), fallbackObj.value(QStringLiteral("url")));
		fallback.insert(QStringLiteral("key"), fallbackObj.value(QStringLiteral("key")));
		fallback.insert(QStringLiteral("reconnectCount"),
				fallbackObj.value(QStringLiteral("reconnectCount")));
		fallback.insert(QStringLiteral("reconnectTime"),
				fallbackObj.value(QStringLiteral("reconnectTime")));
		fallback.insert(QStringLiteral("type"), fallbackObj.value(QStringLiteral("type")));
		fallback.insert(QStringLiteral("cdnIps"), fallbackObj.value(QStringLiteral("cdnIps")));
		fallback.insert(QStringLiteral("cipher"), streamId);
		fallback.insert(QStringLiteral("plainText"), plainText);
		fallback.insert(QStringLiteral("delay"), 0);
		fallback.insert(QStringLiteral("vpaasConfig"), vpaasConfig);
		fallbackStreamInfo = fallback;
	}

	QJsonObject videoCodec;
	videoCodec.insert(QStringLiteral("bitrate"), bitrateKbps);

	QJsonObject audioCodec;
	audioCodec.insert(QStringLiteral("codecName"), audioCodecName);
	audioCodec.insert(QStringLiteral("bitrate"), audioBitrateKbps);

	QJsonObject strategy;
	strategy.insert(QStringLiteral("strategy"), AbrStrategyCommon);
	strategy.insert(QStringLiteral("minBitrate"), minBitrateKbps);

	QJsonObject root;
	root.insert(QStringLiteral("streamId"), streamId);
	root.insert(QStringLiteral("streamInfo"), streamInfo);
	root.insert(QStringLiteral("topicType"), topicType);
	root.insert(QStringLiteral("videoModelId"), 0);
	root.insert(QStringLiteral("videoCodec"), videoCodec);
	root.insert(QStringLiteral("audioCodec"), audioCodec);
	root.insert(QStringLiteral("strategy"), strategy);
	root.insert(QStringLiteral("audioTrack"), AudioTrack0);
	root.insert(QStringLiteral("fallbackStreamInfo"), fallbackStreamInfo);
	root.insert(QStringLiteral("flvMetadataOrientation"),
		    isPortrait ? QStringLiteral("vertical") : QStringLiteral("horizontal"));

	return ToJson(root);
}

} // namespace TikTokIngest
