#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

extern "C" {
#include "profile.h"
}

class QSettings;

namespace profiles {
struct Entry {
    QString id;
    QString name;
    FootProfile profile;
};

enum class Result { Ok, InvalidName, InvalidProfile, AlreadyExists, Missing, StorageError };

QList<Entry> load(QSettings &settings);
QString idForName(const QString &name);
QByteArray encode(const FootProfile &profile);
Result create(QSettings &settings, const QString &name, const FootProfile &profile);
Result update(QSettings &settings, const QString &id, const FootProfile &profile);
Result remove(QSettings &settings, const QString &id);
}
