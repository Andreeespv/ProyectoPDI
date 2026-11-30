#pragma once

#include "models/Types.h"
#include <QMap>
#include <QSqlDatabase>
#include <QString>
#include <QVector>

namespace pdi {

/**
 * @brief Gestiona la persistencia transaccional en SQLite para Cajas, Fotos de Protoboard,
 *        Componentes detectados, Conexiones, Consultas de Topología y Exportación.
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
    bool deleteBox(int boxId);
    QVector<BoxRecord> getAllBoxes() const;
    BoxRecord getBoxById(int boxId) const;

    // Gestión de Fotos de Protoboard vinculadas a una Caja
    int addBoardPhoto(int boxId, const QString& imagePath, const QString& notes = QString());
    bool deleteBoardPhoto(int photoId);
    QVector<BoardPhotoRecord> getPhotosByBox(int boxId) const;
    BoardPhotoRecord getPhotoById(int photoId) const;

    // Guardado transaccional completo de un análisis (corrige mapeo de IDs en conexiones)
    bool saveAnalysisResult(int boxId, int photoId, AnalysisResult& result);

    // Gestión de Componentes detectados en una Foto y Caja
    int addComponent(const ComponentRecord& comp);
    bool updateComponentValue(int componentId, const QString& newValue);
    QVector<ComponentRecord> getComponentsByPhoto(int photoId) const;
    QVector<ComponentRecord> getComponentsByBox(int boxId) const;
    bool clearComponentsForPhoto(int photoId);

    // Gestión de Conexiones detectadas en una Foto
    int addConnection(const ConnectionRecord& conn);
    QVector<ConnectionRecord> getConnectionsByPhoto(int photoId) const;

    // Consultas Avanzadas y Topología de Nodos
    QVector<ComponentRecord> queryComponents(const ComponentQueryFilter& filter) const;
    QVector<ComponentRecord> getComponentsByNode(int photoId, const QString& nodeOrPin) const;
    QVector<NodeTopologyRecord> getNodeTopologyByPhoto(int photoId) const;
    QMap<QString, int> getComponentSummaryByBox(int boxId) const;

    // Exportación de Reportes y Topología (JSON, CSV, Netlist SPICE)
    bool exportPhotoReportToJson(int photoId, const QString& filePath) const;
    bool exportPhotoReportToCsv(int photoId, const QString& filePath) const;
    bool exportPhotoNetlistToSpice(int photoId, const QString& filePath) const;

private:
    bool createTables();

    QString m_dbPath;
    QString m_connectionName;
    mutable QString m_lastError;
};

} // namespace pdi
