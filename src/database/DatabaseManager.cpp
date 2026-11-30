#include "database/DatabaseManager.h"
#include "vision/ProtoboardAnalyzer.h"

#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QTextStream>
#include <QVariant>

namespace pdi {

namespace {

QString normalizeSpanishType(const QString& rawType)
{
    const QString lower = rawType.section('[', 0, 0).trimmed().toLower();
    if (lower.contains("resistor") || lower.contains("resistencia")) return "Resistencia";
    if (lower.contains("led")) return "LED";
    if (lower.contains("ic") || lower.contains("integrado")) return "Circuito Integrado";
    if (lower.contains("capacitor") || lower.contains("condensador")) return "Condensador";
    if (lower.contains("diode") || lower.contains("diodo")) return "Diodo";
    if (lower.contains("jumper") || lower.contains("cable") || lower.contains("puente")) return "Cable Puente";
    return rawType.section('[', 0, 0).trimmed();
}

QString normalizeComponentLabel(const QString& rawLabel)
{
    QString clean = rawLabel.section('(', 0, 0).trimmed();
    return clean.isEmpty() ? rawLabel.trimmed() : clean;
}

QString defaultValueForType(const QString& espType, const QString& pinA)
{
    if (espType == "Resistencia") return "220 Ω";
    if (espType == "Condensador") return "100 nF";
    if (espType == "LED") return "Rojo (2.0 V)";
    if (espType == "Circuito Integrado") {
        const int pins = std::max(8, static_cast<int>(ProtoboardAnalyzer::expandPinSpec(pinA).size()) * 2);
        return (pins == 8) ? "NE555 (DIP-8)" : QString("DIP-%1").arg(pins);
    }
    if (espType == "Diodo") return "1N4148 (0.7 V)";
    if (espType == "Cable Puente") return "0 Ω (Continuidad)";
    return "Estándar";
}

} // namespace

DatabaseManager::DatabaseManager(const QString& dbPath)
    : m_dbPath(dbPath)
    , m_connectionName(QString("pdi_sqlite_%1").arg(reinterpret_cast<quintptr>(this), 0, 16))
{
}

DatabaseManager::~DatabaseManager()
{
    if (QSqlDatabase::contains(m_connectionName)) {
        {
            QSqlDatabase db = QSqlDatabase::database(m_connectionName);
            if (db.isOpen()) {
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(m_connectionName);
    }
}

bool DatabaseManager::initialize()
{
    QSqlDatabase db;
    if (QSqlDatabase::contains(m_connectionName)) {
        db = QSqlDatabase::database(m_connectionName);
    } else {
        db = QSqlDatabase::addDatabase("QSQLITE", m_connectionName);
        db.setDatabaseName(m_dbPath);
    }

    if (!db.open()) {
        m_lastError = db.lastError().text();
        qWarning() << "Error abriendo SQLite:" << m_lastError;
        return false;
    }

    QSqlQuery pragmaQuery(db);
    pragmaQuery.exec("PRAGMA foreign_keys = ON;");
    pragmaQuery.exec("PRAGMA synchronous = NORMAL;");

    return createTables();
}

bool DatabaseManager::isOpen() const
{
    if (!QSqlDatabase::contains(m_connectionName)) {
        return false;
    }
    return QSqlDatabase::database(m_connectionName).isOpen();
}

QString DatabaseManager::lastError() const
{
    return m_lastError;
}

bool DatabaseManager::createTables()
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);

    const QString createBoxesSql = R"(
        CREATE TABLE IF NOT EXISTS boxes (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            name TEXT NOT NULL UNIQUE,
            description TEXT,
            created_at TEXT NOT NULL
        );
    )";
    if (!query.exec(createBoxesSql)) {
        m_lastError = query.lastError().text();
        return false;
    }

    const QString createPhotosSql = R"(
        CREATE TABLE IF NOT EXISTS board_photos (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            box_id INTEGER NOT NULL,
            image_path TEXT NOT NULL,
            captured_at TEXT NOT NULL,
            notes TEXT,
            FOREIGN KEY (box_id) REFERENCES boxes(id) ON DELETE CASCADE
        );
    )";
    if (!query.exec(createPhotosSql)) {
        m_lastError = query.lastError().text();
        return false;
    }

    const QString createComponentsSql = R"(
        CREATE TABLE IF NOT EXISTS components (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            box_id INTEGER NOT NULL,
            photo_id INTEGER NOT NULL,
            type TEXT NOT NULL,
            label TEXT,
            value TEXT DEFAULT '',
            bbox_x INTEGER DEFAULT 0,
            bbox_y INTEGER DEFAULT 0,
            bbox_w INTEGER DEFAULT 0,
            bbox_h INTEGER DEFAULT 0,
            pin_a TEXT,
            pin_b TEXT,
            FOREIGN KEY (box_id) REFERENCES boxes(id) ON DELETE CASCADE,
            FOREIGN KEY (photo_id) REFERENCES board_photos(id) ON DELETE CASCADE
        );
    )";
    if (!query.exec(createComponentsSql)) {
        m_lastError = query.lastError().text();
        return false;
    }

    // Migración automática si la tabla components existía sin la columna 'value'
    query.exec("ALTER TABLE components ADD COLUMN value TEXT DEFAULT '';");

    const QString createConnectionsSql = R"(
        CREATE TABLE IF NOT EXISTS connections (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            photo_id INTEGER NOT NULL,
            from_component_id INTEGER,
            to_component_id INTEGER,
            node_name TEXT,
            is_valid INTEGER DEFAULT 1,
            FOREIGN KEY (photo_id) REFERENCES board_photos(id) ON DELETE CASCADE
        );
    )";
    if (!query.exec(createConnectionsSql)) {
        m_lastError = query.lastError().text();
        return false;
    }

    // Limpiar fotos duplicadas de la misma ruta dentro de una misma Caja para que no se sumen componentes
    query.exec(R"(
        DELETE FROM components WHERE photo_id IN (
            SELECT id FROM board_photos WHERE id NOT IN (
                SELECT MAX(id) FROM board_photos GROUP BY box_id, image_path
            )
        );
    )");
    query.exec(R"(
        DELETE FROM connections WHERE photo_id IN (
            SELECT id FROM board_photos WHERE id NOT IN (
                SELECT MAX(id) FROM board_photos GROUP BY box_id, image_path
            )
        );
    )");
    query.exec(R"(
        DELETE FROM board_photos WHERE id NOT IN (
            SELECT MAX(id) FROM board_photos GROUP BY box_id, image_path
        );
    )");

    // Índices para acelerar consultas y filtrado por Caja / Foto
    query.exec("CREATE INDEX IF NOT EXISTS idx_photos_box ON board_photos(box_id);");
    query.exec("CREATE INDEX IF NOT EXISTS idx_components_photo ON components(photo_id);");
    query.exec("CREATE INDEX IF NOT EXISTS idx_components_box ON components(box_id);");
    query.exec("CREATE INDEX IF NOT EXISTS idx_connections_photo ON connections(photo_id);");

    if (getAllBoxes().isEmpty()) {
        createBox("Caja Laboratorio 01", "Kit estándar de resistencias, LEDs, condensadores, circuitos integrados y cables puente");
    }

    return true;
}

int DatabaseManager::createBox(const QString& name, const QString& description)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare("INSERT INTO boxes (name, description, created_at) VALUES (:name, :desc, :created)");
    query.bindValue(":name", name.trimmed());
    query.bindValue(":desc", description.trimmed());
    query.bindValue(":created", QDateTime::currentDateTime().toString(Qt::ISODate));

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

bool DatabaseManager::deleteBox(int boxId)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare("DELETE FROM boxes WHERE id = :id");
    query.bindValue(":id", boxId);
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    if (getAllBoxes().isEmpty()) {
        createBox("Caja Laboratorio 01", "Kit estándar de resistencias, LEDs, condensadores, circuitos integrados y cables puente");
    }
    return true;
}

QVector<BoxRecord> DatabaseManager::getAllBoxes() const
{
    QVector<BoxRecord> list;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query("SELECT id, name, description, created_at FROM boxes ORDER BY id ASC", db);

    while (query.next()) {
        BoxRecord rec;
        rec.id = query.value(0).toInt();
        rec.name = query.value(1).toString();
        rec.description = query.value(2).toString();
        rec.createdAt = query.value(3).toString();
        list.append(rec);
    }
    return list;
}

BoxRecord DatabaseManager::getBoxById(int boxId) const
{
    BoxRecord rec;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare("SELECT id, name, description, created_at FROM boxes WHERE id = :id");
    query.bindValue(":id", boxId);
    if (query.exec() && query.next()) {
        rec.id = query.value(0).toInt();
        rec.name = query.value(1).toString();
        rec.description = query.value(2).toString();
        rec.createdAt = query.value(3).toString();
    }
    return rec;
}

int DatabaseManager::addBoardPhoto(int boxId, const QString& imagePath, const QString& /*notes*/)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    const QString nowIso = QDateTime::currentDateTime().toString(Qt::ISODate);

    // Si la foto ya fue analizada antes en esta misma Caja, reutilizar su ID para no duplicar ni sumar componentes
    QSqlQuery checkQuery(db);
    checkQuery.prepare("SELECT id FROM board_photos WHERE box_id = :box_id AND image_path = :path ORDER BY id DESC LIMIT 1");
    checkQuery.bindValue(":box_id", boxId);
    checkQuery.bindValue(":path", imagePath);
    if (checkQuery.exec() && checkQuery.next()) {
        const int existingId = checkQuery.value(0).toInt();
        QSqlQuery updQuery(db);
        updQuery.prepare("UPDATE board_photos SET captured_at = :captured, notes = '' WHERE id = :id");
        updQuery.bindValue(":captured", nowIso);
        updQuery.bindValue(":id", existingId);
        updQuery.exec();
        clearComponentsForPhoto(existingId);
        return existingId;
    }

    QSqlQuery query(db);
    query.prepare("INSERT INTO board_photos (box_id, image_path, captured_at, notes) "
                  "VALUES (:box_id, :path, :captured, '')");
    query.bindValue(":box_id", boxId);
    query.bindValue(":path", imagePath);
    query.bindValue(":captured", nowIso);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

bool DatabaseManager::deleteBoardPhoto(int photoId)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    if (!clearComponentsForPhoto(photoId)) {
        return false;
    }
    QSqlQuery query(db);
    query.prepare("DELETE FROM board_photos WHERE id = :id");
    query.bindValue(":id", photoId);
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

QVector<BoardPhotoRecord> DatabaseManager::getPhotosByBox(int boxId) const
{
    QVector<BoardPhotoRecord> list;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare("SELECT id, box_id, image_path, captured_at, notes "
                  "FROM board_photos WHERE box_id = :box_id ORDER BY id DESC");
    query.bindValue(":box_id", boxId);

    if (query.exec()) {
        while (query.next()) {
            BoardPhotoRecord rec;
            rec.id = query.value(0).toInt();
            rec.boxId = query.value(1).toInt();
            rec.imagePath = query.value(2).toString();
            rec.capturedAt = query.value(3).toString();
            rec.notes = query.value(4).toString();
            list.append(rec);
        }
    }
    return list;
}

BoardPhotoRecord DatabaseManager::getPhotoById(int photoId) const
{
    BoardPhotoRecord rec;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare("SELECT id, box_id, image_path, captured_at, notes FROM board_photos WHERE id = :id");
    query.bindValue(":id", photoId);
    if (query.exec() && query.next()) {
        rec.id = query.value(0).toInt();
        rec.boxId = query.value(1).toInt();
        rec.imagePath = query.value(2).toString();
        rec.capturedAt = query.value(3).toString();
        rec.notes = query.value(4).toString();
    }
    return rec;
}

bool DatabaseManager::saveAnalysisResult(int boxId, int photoId, AnalysisResult& result)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    db.transaction();

    if (!clearComponentsForPhoto(photoId)) {
        db.rollback();
        return false;
    }

    QMap<int, int> localIdxToDbId;
    for (int i = 0; i < result.detectedComponents.size(); ++i) {
        result.detectedComponents[i].boxId = boxId;
        result.detectedComponents[i].photoId = photoId;
        int realId = addComponent(result.detectedComponents[i]);
        if (realId < 0) {
            db.rollback();
            return false;
        }
        result.detectedComponents[i].id = realId;
        localIdxToDbId.insert(i + 1, realId);
    }

    for (auto& conn : result.detectedConnections) {
        conn.photoId = photoId;
        if (localIdxToDbId.contains(conn.fromComponentId)) {
            conn.fromComponentId = localIdxToDbId.value(conn.fromComponentId);
        }
        if (localIdxToDbId.contains(conn.toComponentId)) {
            conn.toComponentId = localIdxToDbId.value(conn.toComponentId);
        }
        int connId = addConnection(conn);
        if (connId < 0) {
            db.rollback();
            return false;
        }
        conn.id = connId;
    }

    result.nodeTopologies = ProtoboardAnalyzer::buildNodeTopology(result.detectedComponents);
    return db.commit();
}

int DatabaseManager::addComponent(const ComponentRecord& comp)
{
    const QString cleanType = normalizeSpanishType(comp.type);
    const QString cleanLabel = normalizeComponentLabel(comp.label);
    const QString cleanValue = comp.value.trimmed().isEmpty()
                                   ? defaultValueForType(cleanType, comp.pinA)
                                   : comp.value.trimmed();

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(R"(
        INSERT INTO components
        (box_id, photo_id, type, label, value, bbox_x, bbox_y, bbox_w, bbox_h, pin_a, pin_b)
        VALUES (:box_id, :photo_id, :type, :label, :value, :x, :y, :w, :h, :pin_a, :pin_b)
    )");
    query.bindValue(":box_id", comp.boxId);
    query.bindValue(":photo_id", comp.photoId);
    query.bindValue(":type", cleanType);
    query.bindValue(":label", cleanLabel);
    query.bindValue(":value", cleanValue);
    query.bindValue(":x", comp.boundingBox.x());
    query.bindValue(":y", comp.boundingBox.y());
    query.bindValue(":w", comp.boundingBox.width());
    query.bindValue(":h", comp.boundingBox.height());
    query.bindValue(":pin_a", comp.pinA);
    query.bindValue(":pin_b", comp.pinB);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

bool DatabaseManager::updateComponentValue(int componentId, const QString& newValue)
{
    if (componentId <= 0) {
        return false;
    }
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare("UPDATE components SET value = :val WHERE id = :id");
    query.bindValue(":val", newValue.trimmed());
    query.bindValue(":id", componentId);
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

QVector<ComponentRecord> DatabaseManager::getComponentsByPhoto(int photoId) const
{
    QVector<ComponentRecord> list;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(R"(
        SELECT id, box_id, photo_id, type, label, value, bbox_x, bbox_y, bbox_w, bbox_h, pin_a, pin_b
        FROM components WHERE photo_id = :photo_id ORDER BY id ASC
    )");
    query.bindValue(":photo_id", photoId);

    if (query.exec()) {
        while (query.next()) {
            ComponentRecord rec;
            rec.id = query.value(0).toInt();
            rec.boxId = query.value(1).toInt();
            rec.photoId = query.value(2).toInt();
            rec.type = normalizeSpanishType(query.value(3).toString());
            rec.label = normalizeComponentLabel(query.value(4).toString());
            rec.value = query.value(5).toString().trimmed();
            rec.boundingBox = QRect(
                query.value(6).toInt(),
                query.value(7).toInt(),
                query.value(8).toInt(),
                query.value(9).toInt()
            );
            rec.pinA = query.value(10).toString();
            rec.pinB = query.value(11).toString();
            if (rec.value.isEmpty()) {
                rec.value = defaultValueForType(rec.type, rec.pinA);
            }
            list.append(rec);
        }
    }
    return list;
}

QVector<ComponentRecord> DatabaseManager::getComponentsByBox(int boxId) const
{
    QVector<ComponentRecord> list;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(R"(
        SELECT id, box_id, photo_id, type, label, value, bbox_x, bbox_y, bbox_w, bbox_h, pin_a, pin_b
        FROM components WHERE box_id = :box_id ORDER BY id ASC
    )");
    query.bindValue(":box_id", boxId);

    if (query.exec()) {
        while (query.next()) {
            ComponentRecord rec;
            rec.id = query.value(0).toInt();
            rec.boxId = query.value(1).toInt();
            rec.photoId = query.value(2).toInt();
            rec.type = normalizeSpanishType(query.value(3).toString());
            rec.label = normalizeComponentLabel(query.value(4).toString());
            rec.value = query.value(5).toString().trimmed();
            rec.boundingBox = QRect(
                query.value(6).toInt(),
                query.value(7).toInt(),
                query.value(8).toInt(),
                query.value(9).toInt()
            );
            rec.pinA = query.value(10).toString();
            rec.pinB = query.value(11).toString();
            if (rec.value.isEmpty()) {
                rec.value = defaultValueForType(rec.type, rec.pinA);
            }
            list.append(rec);
        }
    }
    return list;
}

bool DatabaseManager::clearComponentsForPhoto(int photoId)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare("DELETE FROM components WHERE photo_id = :photo_id");
    query.bindValue(":photo_id", photoId);
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return false;
    }

    QSqlQuery connQuery(db);
    connQuery.prepare("DELETE FROM connections WHERE photo_id = :photo_id");
    connQuery.bindValue(":photo_id", photoId);
    if (!connQuery.exec()) {
        m_lastError = connQuery.lastError().text();
        return false;
    }
    return true;
}

int DatabaseManager::addConnection(const ConnectionRecord& conn)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(R"(
        INSERT INTO connections (photo_id, from_component_id, to_component_id, node_name, is_valid)
        VALUES (:photo_id, :from_id, :to_id, :node, :valid)
    )");
    query.bindValue(":photo_id", conn.photoId);
    query.bindValue(":from_id", conn.fromComponentId);
    query.bindValue(":to_id", conn.toComponentId);
    query.bindValue(":node", conn.nodeName);
    query.bindValue(":valid", conn.isValid ? 1 : 0);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

QVector<ConnectionRecord> DatabaseManager::getConnectionsByPhoto(int photoId) const
{
    QVector<ConnectionRecord> list;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(R"(
        SELECT id, photo_id, from_component_id, to_component_id, node_name, is_valid
        FROM connections WHERE photo_id = :photo_id ORDER BY id ASC
    )");
    query.bindValue(":photo_id", photoId);

    if (query.exec()) {
        while (query.next()) {
            ConnectionRecord rec;
            rec.id = query.value(0).toInt();
            rec.photoId = query.value(1).toInt();
            rec.fromComponentId = query.value(2).toInt();
            rec.toComponentId = query.value(3).toInt();
            rec.nodeName = query.value(4).toString();
            rec.isValid = query.value(5).toInt() != 0;
            list.append(rec);
        }
    }
    return list;
}

QVector<ComponentRecord> DatabaseManager::queryComponents(const ComponentQueryFilter& filter) const
{
    QVector<ComponentRecord> results;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);

    QString sql = R"(
        SELECT id, box_id, photo_id, type, label, value, bbox_x, bbox_y, bbox_w, bbox_h, pin_a, pin_b
        FROM components
        WHERE 1 = 1
    )";

    if (filter.boxId > 0) {
        sql += " AND box_id = :box_id";
    }
    if (filter.photoId > 0) {
        sql += " AND photo_id = :photo_id";
    }
    sql += " ORDER BY id ASC";

    query.prepare(sql);
    if (filter.boxId > 0) {
        query.bindValue(":box_id", filter.boxId);
    }
    if (filter.photoId > 0) {
        query.bindValue(":photo_id", filter.photoId);
    }

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return results;
    }

    const QString typeFilter = filter.typeSubstring.trimmed();
    const QString nodeQuery = filter.nodeOrPinFilter.trimmed();
    const QString targetNodeKey = nodeQuery.isEmpty()
                                      ? QString()
                                      : ProtoboardAnalyzer::electricalNodeKey(nodeQuery);

    while (query.next()) {
        ComponentRecord rec;
        rec.id = query.value(0).toInt();
        rec.boxId = query.value(1).toInt();
        rec.photoId = query.value(2).toInt();
        rec.type = normalizeSpanishType(query.value(3).toString());
        rec.label = normalizeComponentLabel(query.value(4).toString());
        rec.value = query.value(5).toString().trimmed();
        rec.boundingBox = QRect(
            query.value(6).toInt(),
            query.value(7).toInt(),
            query.value(8).toInt(),
            query.value(9).toInt()
        );
        rec.pinA = query.value(10).toString();
        rec.pinB = query.value(11).toString();
        if (rec.value.isEmpty()) {
            rec.value = defaultValueForType(rec.type, rec.pinA);
        }

        if (!typeFilter.isEmpty()) {
            if (!rec.type.contains(typeFilter, Qt::CaseInsensitive) &&
                !rec.label.contains(typeFilter, Qt::CaseInsensitive)) {
                continue;
            }
        }

        if (!nodeQuery.isEmpty()) {
            bool matched = false;
            const QStringList allPins = ProtoboardAnalyzer::expandPinSpec(rec.pinA)
                                        + ProtoboardAnalyzer::expandPinSpec(rec.pinB);
            for (const QString& p : allPins) {
                const QString pKey = ProtoboardAnalyzer::electricalNodeKey(p);
                if (p.compare(nodeQuery, Qt::CaseInsensitive) == 0 ||
                    pKey.compare(targetNodeKey, Qt::CaseInsensitive) == 0) {
                    matched = true;
                    break;
                }
                if (targetNodeKey.startsWith("COL_")) {
                    const QString colNum = targetNodeKey.mid(4);
                    if (pKey == ("TOP_COL_" + colNum) || pKey == ("BOT_COL_" + colNum)) {
                        matched = true;
                        break;
                    }
                } else if (p.contains(nodeQuery, Qt::CaseInsensitive) ||
                           pKey.contains(nodeQuery, Qt::CaseInsensitive) ||
                           rec.label.contains(nodeQuery, Qt::CaseInsensitive) ||
                           rec.value.contains(nodeQuery, Qt::CaseInsensitive)) {
                    matched = true;
                    break;
                }
            }
            if (!matched) {
                continue;
            }
        }

        results.append(rec);
    }
    return results;
}

QVector<ComponentRecord> DatabaseManager::getComponentsByNode(int photoId, const QString& nodeOrPin) const
{
    ComponentQueryFilter filter;
    filter.photoId = photoId;
    filter.nodeOrPinFilter = nodeOrPin;
    return queryComponents(filter);
}

QVector<NodeTopologyRecord> DatabaseManager::getNodeTopologyByPhoto(int photoId) const
{
    const QVector<ComponentRecord> comps = getComponentsByPhoto(photoId);
    return ProtoboardAnalyzer::buildNodeTopology(comps);
}

QMap<QString, int> DatabaseManager::getComponentSummaryByBox(int boxId) const
{
    QMap<QString, int> summary;
    const QVector<ComponentRecord> comps = getComponentsByBox(boxId);
    for (const auto& c : comps) {
        summary[c.type] += 1;
    }
    return summary;
}

bool DatabaseManager::exportPhotoReportToJson(int photoId, const QString& filePath) const
{
    const BoardPhotoRecord photo = getPhotoById(photoId);
    if (photo.id < 0) {
        m_lastError = "No se encontró el registro de foto indicado para exportar.";
        return false;
    }

    const BoxRecord box = getBoxById(photo.boxId);
    const QVector<ComponentRecord> comps = getComponentsByPhoto(photoId);
    const QVector<ConnectionRecord> conns = getConnectionsByPhoto(photoId);
    const QVector<NodeTopologyRecord> nodes = ProtoboardAnalyzer::buildNodeTopology(comps);

    QJsonObject root;
    root["exportedAt"] = QDateTime::currentDateTime().toString(Qt::ISODate);

    QJsonObject boxObj;
    boxObj["id"] = box.id;
    boxObj["name"] = box.name;
    boxObj["description"] = box.description;
    root["box"] = boxObj;

    QJsonObject photoObj;
    photoObj["id"] = photo.id;
    photoObj["imagePath"] = photo.imagePath;
    photoObj["capturedAt"] = photo.capturedAt;
    root["photo"] = photoObj;

    QJsonArray compsArray;
    for (const auto& c : comps) {
        QJsonObject cObj;
        cObj["id"] = c.id;
        cObj["component"] = c.label;
        cObj["type"] = c.type;
        cObj["value"] = c.value;
        cObj["pinA"] = c.pinA;
        cObj["pinB"] = c.pinB;
        cObj["nodeA"] = ProtoboardAnalyzer::electricalNodeKey(c.pinA);
        cObj["nodeB"] = ProtoboardAnalyzer::electricalNodeKey(c.pinB);
        compsArray.append(cObj);
    }
    root["components"] = compsArray;

    QJsonArray nodesArray;
    for (const auto& n : nodes) {
        QJsonObject nObj;
        nObj["nodeKey"] = n.nodeKey;
        nObj["displayName"] = n.displayName;
        nObj["degree"] = n.degree;
        nObj["isPowerBus"] = n.isPowerBus;
        nObj["hasShortCircuitWarning"] = n.hasShortCircuitWarning;
        nObj["occupiedPins"] = QJsonArray::fromStringList(n.occupiedPins);
        nObj["connectedComponents"] = QJsonArray::fromStringList(n.connectedLabels);
        nodesArray.append(nObj);
    }
    root["nodeTopology"] = nodesArray;

    QJsonArray connsArray;
    for (const auto& conn : conns) {
        QJsonObject connObj;
        connObj["id"] = conn.id;
        connObj["fromComponentId"] = conn.fromComponentId;
        connObj["toComponentId"] = conn.toComponentId;
        connObj["connection"] = conn.nodeName;
        connsArray.append(connObj);
    }
    root["connections"] = connsArray;

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        m_lastError = "No se pudo abrir el archivo JSON para escritura: " + filePath;
        return false;
    }

    QJsonDocument doc(root);
    file.write(doc.toJson(QJsonDocument::Indented));
    return true;
}

bool DatabaseManager::exportPhotoReportToCsv(int photoId, const QString& filePath) const
{
    const BoardPhotoRecord photo = getPhotoById(photoId);
    if (photo.id < 0) {
        m_lastError = "No se encontró el registro de foto indicado para exportar.";
        return false;
    }

    const BoxRecord box = getBoxById(photo.boxId);
    const QVector<ComponentRecord> comps = getComponentsByPhoto(photoId);
    const QVector<ConnectionRecord> conns = getConnectionsByPhoto(photoId);

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        m_lastError = "No se pudo abrir el archivo CSV para escritura: " + filePath;
        return false;
    }

    auto escapeCsv = [](QString val) -> QString {
        val.replace('"', "\"\"");
        return QString("\"%1\"").arg(val);
    };

    QTextStream out(&file);
    out << "# REPORTE DE COMPONENTES Y CONEXIONES EN PROTOBOARD\n";
    out << "Caja," << escapeCsv(box.name) << ",Foto ID," << photo.id
        << ",Imagen," << escapeCsv(photo.imagePath)
        << ",Fecha," << escapeCsv(photo.capturedAt) << "\n\n";

    out << "[1. COMPONENTES]\n";
    out << "Componente,Tipo,Valor,Conexiones_Pines\n";
    for (const auto& c : comps) {
        out << escapeCsv(c.label) << ","
            << escapeCsv(c.type) << ","
            << escapeCsv(c.value) << ","
            << escapeCsv(QString("%1 <-> %2").arg(c.pinA, c.pinB)) << "\n";
    }

    out << "\n[2. CONEXIONES]\n";
    out << "Detalle_Conexion\n";
    for (const auto& conn : conns) {
        out << escapeCsv(conn.nodeName) << "\n";
    }

    return true;
}

bool DatabaseManager::exportPhotoNetlistToSpice(int photoId, const QString& filePath) const
{
    const BoardPhotoRecord photo = getPhotoById(photoId);
    if (photo.id < 0) {
        m_lastError = "No se encontró el registro de foto indicado para exportar.";
        return false;
    }

    const BoxRecord box = getBoxById(photo.boxId);
    const QVector<ComponentRecord> comps = getComponentsByPhoto(photoId);
    const QVector<NodeTopologyRecord> nodes = ProtoboardAnalyzer::buildNodeTopology(comps);

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        m_lastError = "No se pudo abrir el archivo Netlist SPICE para escritura: " + filePath;
        return false;
    }

    auto sanitizeToken = [](QString s) -> QString {
        s = s.trimmed();
        s.replace(' ', '_');
        s.replace('(', '_');
        s.replace(')', '_');
        s.replace('+', "POS");
        s.replace('-', "NEG");
        s.replace('.', '_');
        return s;
    };

    QTextStream out(&file);
    out << "* PDI Protoboard Analyzer - SPICE Netlist Export\n";
    out << "* Caja: " << box.name << " | Foto ID: " << photo.id << "\n";
    out << "* Imagen: " << photo.imagePath << "\n";
    out << "* Topologia: " << comps.size() << " componentes en " << nodes.size() << " nodos electricos\n\n";

    for (int i = 0; i < comps.size(); ++i) {
        const auto& c = comps[i];
        QString refDes = c.label.section(' ', 0, 0).trimmed();
        if (refDes.isEmpty()) {
            refDes = QString("X%1").arg(i + 1);
        }

        const QStringList pinsA = ProtoboardAnalyzer::expandPinSpec(c.pinA);
        const QStringList pinsB = ProtoboardAnalyzer::expandPinSpec(c.pinB);

        if (pinsA.size() > 1 || pinsB.size() > 1) {
            QStringList netTokens;
            for (const QString& p : (pinsA + pinsB)) {
                netTokens.append(sanitizeToken(ProtoboardAnalyzer::electricalNodeKey(p)));
            }
            QString subcktRef = refDes.startsWith('X', Qt::CaseInsensitive) ? refDes : ("X" + refDes);
            out << sanitizeToken(subcktRef) << " " << netTokens.join(" ")
                << " " << sanitizeToken(c.value) << " ; " << c.type << " [" << c.pinA << " / " << c.pinB << "]\n";
        } else {
            const QString netA = sanitizeToken(ProtoboardAnalyzer::electricalNodeKey(c.pinA));
            const QString netB = sanitizeToken(ProtoboardAnalyzer::electricalNodeKey(c.pinB));
            out << sanitizeToken(refDes) << " " << netA << " " << netB
                << " " << sanitizeToken(c.value) << " ; " << c.type << " [" << c.pinA << " -> " << c.pinB << "]\n";
        }
    }

    out << "\n* Resumen de Nodos Electricos:\n";
    for (const auto& n : nodes) {
        out << "* " << n.nodeKey << " (Grado " << n.degree << "): "
            << n.connectedLabels.join(", ") << " en pines [" << n.occupiedPins.join(", ") << "]\n";
    }
    out << ".END\n";
    return true;
}

} // namespace pdi
