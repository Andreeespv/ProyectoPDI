#pragma once

#include "models/Types.h"
#include <QSqlDatabase>
#include <QString>
#include <QVector>

namespace pdi {

/**
 * @brief Gestiona la persistencia en SQLite para Cajas, Fotos de Protoboard,
 *        Componentes detectados y Conexiones.
 */
class DatabaseManager {
public:
    explicit DatabaseManager(const QString& dbPath = "protoboard_data.db");
    ~DatabaseManager();

    bool initialize();
    bool isOpen() const;
    QString lastError() const;

    // Gestión de Cajas (Boxes)
    int createBox(const QString& name, const QString& description);
    QVector<BoxRecord> getAllBoxes() const;

    // Gestión de Fotos de Protoboard vinculadas a una Caja
    int addBoardPhoto(int boxId, const QString& imagePath, const QString& notes = QString());
    QVector<BoardPhotoRecord> getPhotosByBox(int boxId) const;

    // Gestión de Componentes detectados en una Foto y Caja
    int addComponent(const ComponentRecord& comp);
    QVector<ComponentRecord> getComponentsByPhoto(int photoId) const;
    QVector<ComponentRecord> getComponentsByBox(int boxId) const;
    bool clearComponentsForPhoto(int photoId);

    // Gestión de Conexiones detectadas en una Foto
    int addConnection(const ConnectionRecord& conn);
    QVector<ConnectionRecord> getConnectionsByPhoto(int photoId) const;

private:
    bool createTables();

    QString m_dbPath;
    QString m_connectionName;
    mutable QString m_lastError;
};

} // namespace pdi
