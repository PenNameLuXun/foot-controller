#include "profile_library.h"

#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QSettings>
#include <QVariantMap>

#include <algorithm>

namespace {
const auto group = QStringLiteral("profiles/");

bool validName(const QString &name)
{
    return !name.isEmpty() && name.size() <= 48 &&
        std::none_of(name.begin(), name.end(), [](QChar character) {
            return character.category() == QChar::Other_Control;
        });
}

QVariantMap entryData(const QString &name, const FootProfile &profile)
{
    return {
        { QStringLiteral("version"), 1 },
        { QStringLiteral("name"), name },
        { QStringLiteral("data"), profiles::encode(profile) },
    };
}

profiles::Result write(QSettings &settings, const QString &id, const QString &newName,
                       const FootProfile &profile)
{
    using profiles::Result;
    if (!foot_profile_valid(&profile)) return Result::InvalidProfile;
    if (!QDir().mkpath(QFileInfo(settings.fileName()).absolutePath())) return Result::StorageError;
    QLockFile lock(settings.fileName() + QStringLiteral(".profiles-lock"));
    if (!lock.tryLock(150)) return Result::StorageError;

    settings.sync();
    if (settings.status() != QSettings::NoError) return Result::StorageError;
    const auto key = group + id;
    QString name = newName;
    if (!name.isEmpty()) {
        if (settings.contains(key)) return Result::AlreadyExists;
    } else {
        name = settings.value(key).toMap().value(QStringLiteral("name")).toString();
        if (!validName(name) || profiles::idForName(name) != id) return Result::Missing;
    }
    settings.setValue(key, entryData(name, profile));
    settings.sync();
    return settings.status() == QSettings::NoError ? Result::Ok : Result::StorageError;
}
}

QString profiles::idForName(const QString &name)
{
    return QString::fromLatin1(name.trimmed().normalized(QString::NormalizationForm_C)
                                   .toCaseFolded().toUtf8().toHex());
}

QByteArray profiles::encode(const FootProfile &profile)
{
    QByteArray bytes(FOOT_CONFIG_LEN, '\0');
    foot_profile_encode(&profile, reinterpret_cast<uint8_t *>(bytes.data()));
    return bytes;
}

QList<profiles::Entry> profiles::load(QSettings &settings)
{
    settings.sync();
    QList<Entry> entries;
    settings.beginGroup(QStringLiteral("profiles"));
    for (const auto &id : settings.childKeys()) {
        const auto record = settings.value(id).toMap();
        const auto name = record.value(QStringLiteral("name")).toString();
        auto bytes = record.value(QStringLiteral("data")).toByteArray();
        if (record.value(QStringLiteral("version")).toInt() != 1 || !validName(name) ||
            idForName(name) != id || (bytes.size() != FOOT_CONFIG_LEN && bytes.size() != FOOT_CONFIG_LEGACY_LEN)) continue;
        bytes.resize(FOOT_CONFIG_LEN, '\0');
        auto profile = foot_profile_decode(reinterpret_cast<const uint8_t *>(bytes.constData()));
        if (foot_profile_valid(&profile)) entries.append({id, name, profile});
    }
    settings.endGroup();
    std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    return entries;
}

profiles::Result profiles::create(QSettings &settings, const QString &name, const FootProfile &profile)
{
    const auto clean = name.trimmed().normalized(QString::NormalizationForm_C);
    if (!validName(clean)) return Result::InvalidName;
    return write(settings, idForName(clean), clean, profile);
}

profiles::Result profiles::update(QSettings &settings, const QString &id, const FootProfile &profile)
{
    if (id.isEmpty()) return Result::Missing;
    return write(settings, id, {}, profile);
}

profiles::Result profiles::remove(QSettings &settings, const QString &id)
{
    if (id.isEmpty() || !QFileInfo::exists(settings.fileName())) return Result::Missing;
    QLockFile lock(settings.fileName() + QStringLiteral(".profiles-lock"));
    if (!lock.tryLock(150)) return Result::StorageError;

    settings.sync();
    if (settings.status() != QSettings::NoError) return Result::StorageError;
    const auto key = group + id;
    const auto name = settings.value(key).toMap().value(QStringLiteral("name")).toString();
    if (!validName(name) || idForName(name) != id) return Result::Missing;
    settings.remove(key);
    settings.sync();
    return settings.status() == QSettings::NoError ? Result::Ok : Result::StorageError;
}
