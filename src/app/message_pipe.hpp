#pragma once

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <optional>

/// Messages to and from the Python processes: four bytes of length, lowest first, then that much JSON.
/// The other end is class Pipe in python/vale/_host.py.
namespace vale::app::message_pipe {

[[nodiscard]] inline QByteArray pack(const QJsonObject& message) {
    const QByteArray body = QJsonDocument(message).toJson(QJsonDocument::Compact);
    QByteArray out;
    out.reserve(body.size() + 4);
    for (int i = 0; i < 4; ++i) out.append(static_cast<char>((static_cast<quint32>(body.size()) >> (8 * i)) & 0xff));
    return out + body;
}

/// Read the message at `at` and move past it. Nothing if it has not all arrived.
[[nodiscard]] inline std::optional<QJsonObject> unpack(const QByteArray& received, qsizetype& at) {
    if (received.size() - at < 4) return std::nullopt;
    quint32 size = 0;
    for (int i = 0; i < 4; ++i) size |= static_cast<quint32>(static_cast<unsigned char>(received[at + i])) << (8 * i);
    if (received.size() - at - 4 < static_cast<qsizetype>(size)) return std::nullopt;
    const auto message = QJsonDocument::fromJson(received.mid(at + 4, size)).object();
    at += 4 + static_cast<qsizetype>(size);
    return message;
}

} // namespace vale::app::message_pipe
