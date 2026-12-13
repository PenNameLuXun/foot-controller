#include "profile_library.h"

#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QTemporaryDir>
#include <cstdlib>

#define CHECK(condition) do { if (!(condition)) return EXIT_FAILURE; } while (false)

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory(QDir::current().filePath(QStringLiteral("profiles-XXXXXX")));
    CHECK(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("nested/profiles.ini"));
    auto first = foot_profile_default();
    auto second = first;
    second.rotation = 1;
    second.keys[0] = 0x52;
    second.output_enabled = false;
    second.sensor_position = { 100, -100, FOOT_SHAPE_RECTANGLE, 83, 28 };

    using profiles::Result;
    {
        QSettings settings(path, QSettings::IniFormat);
        CHECK(profiles::create(settings, QStringLiteral("  副本／地图  "), first) == Result::Ok);
        const auto key = QStringLiteral("profiles/") + profiles::idForName(QStringLiteral("副本／地图"));
        auto legacy = settings.value(key).toMap();
        auto bytes = legacy.value(QStringLiteral("data")).toByteArray();
        bytes.truncate(FOOT_CONFIG_LEGACY_LEN);
        bytes[18] = 30;
        bytes[20] = 42;
        legacy.insert(QStringLiteral("data"), bytes);
        settings.setValue(key, legacy);
        CHECK(profiles::create(settings, QStringLiteral("Flight"), second) == Result::Ok);
        CHECK(profiles::create(settings, QStringLiteral("flight "), first) == Result::AlreadyExists);
        CHECK(profiles::create(settings, QStringLiteral("  "), first) == Result::InvalidName);
        settings.setValue(QStringLiteral("profiles/corrupt"), 3);
    }
    QSettings restored(path, QSettings::IniFormat);
    const auto loaded = profiles::load(restored);
    CHECK(loaded.size() == 2);
    const auto id = profiles::idForName(QStringLiteral("Flight"));
    bool matched = false;
    for (const auto &entry : loaded) {
        if (entry.id == id) matched = profiles::encode(entry.profile) == profiles::encode(second);
    }
    CHECK(matched);
    CHECK(profiles::update(restored, id, first) == Result::Ok);
    CHECK(profiles::update(restored, QStringLiteral("unknown"), first) == Result::Missing);
    auto invalid = first;
    invalid.rotation = 4;
    CHECK(profiles::update(restored, id, invalid) == Result::InvalidProfile);
    QSettings check(path, QSettings::IniFormat);
    matched = false;
    for (const auto &entry : profiles::load(check)) {
        if (entry.id == id) {
            CHECK(entry.name == QStringLiteral("Flight"));
            CHECK(profiles::encode(entry.profile) == profiles::encode(first));
            matched = true;
        }
    }
    CHECK(matched);
    CHECK(profiles::remove(check, {}) == Result::Missing);
    CHECK(profiles::remove(check, id) == Result::Ok);
    CHECK(profiles::remove(check, id) == Result::Missing);
    QSettings afterDelete(path, QSettings::IniFormat);
    const auto remaining = profiles::load(afterDelete);
    CHECK(remaining.size() == 1);
    CHECK(remaining.front().name == QStringLiteral("副本／地图"));
    CHECK(remaining.front().profile.sensor_position.forward_radius_mm == 210);
    CHECK(remaining.front().profile.sensor_position.forward_percent == 30);
    return EXIT_SUCCESS;
}
