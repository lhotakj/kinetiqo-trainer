#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

class WorkoutRepository;

class GarminCredentialStore final {
public:
    explicit GarminCredentialStore(WorkoutRepository &repository);

    bool save(const QJsonObject &credentials, QString *error = nullptr);
    bool load(QJsonObject *credentials, QString *error = nullptr);
    bool remove(QString *error = nullptr);
    bool exists(QString *error = nullptr) const;

private:
    bool migrateLegacy(QString *error);
    bool readCurrent(QJsonObject *credentials, bool *found, QString *error) const;
    static bool validate(const QJsonObject &credentials, QString *error);

    WorkoutRepository &m_repository;
};
