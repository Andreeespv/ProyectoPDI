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

DatabaseManager::DatabaseManager(const QString& dbPath)
    : m_dbPath(dbPath)
    , m_connectionName("pdi_sqlite_connection")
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

    // Activar claves foráneas en SQLite
    QSqlQuery pragmaQuery(db);
    pragmaQuery.exec("PRAGMA foreign_keys = ON;");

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

    // 1. Tabla de Cajas (Boxes)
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

    // 2. Tabla de Fotos de Protoboards (asociadas a qué Caja pertenecen)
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

    // 3. Tabla de Componentes reconocidos
    const QString createComponentsSql = R"(
        CREATE TABLE IF NOT EXISTS components (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            box_id INTEGER NOT NULL,
            photo_id INTEGER NOT NULL,
            type TEXT NOT NULL,
            label TEXT,
            bbox_x INTEGER DEFAULT 0,
            bbox_y INTEGER DEFAULT 0,
            bbox_w INTEGER DEFAULT 0,
            bbox_h INTEGER DEFAULT 0,
            pin_a TEXT,
            pin_b TEXT,
            confidence REAL DEFAULT 0.0,
            FOREIGN KEY (box_id) REFERENCES boxes(id) ON DELETE CASCADE,
            FOREIGN KEY (photo_id) REFERENCES board_photos(id) ON DELETE CASCADE
        );
    )";
    if (!query.exec(createComponentsSql)) {
        m_lastError = query.lastError().text();
        return false;
    }

    // 4. Tabla de Conexiones en la protoboard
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

    // Crear una caja de ejemplo inicial si la base de datos está vacía
    if (getAllBoxes().isEmpty()) {
        createBox("Caja Laboratorio 01", "Kit estándar de resistencias, LEDs y cables puente");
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

int DatabaseManager::addBoardPhoto(int boxId, const QString& imagePath, const QString& notes)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare("INSERT INTO board_photos (box_id, image_path, captured_at, notes) "
                  "VALUES (:box_id, :path, :captured, :notes)");
    query.bindValue(":box_id", boxId);
    query.bindValue(":path", imagePath);
    query.bindValue(":captured", QDateTime::currentDateTime().toString(Qt::ISODate));
    query.bindValue(":notes", notes);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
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

int DatabaseManager::addComponent(const ComponentRecord& comp)
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(R"(
        INSERT INTO components
        (box_id, photo_id, type, label, bbox_x, bbox_y, bbox_w, bbox_h, pin_a, pin_b, confidence)
        VALUES (:box_id, :photo_id, :type, :label, :x, :y, :w, :h, :pin_a, :pin_b, :conf)
    )");
    query.bindValue(":box_id", comp.boxId);
    query.bindValue(":photo_id", comp.photoId);
    query.bindValue(":type", comp.type);
    query.bindValue(":label", comp.label);
    query.bindValue(":x", comp.boundingBox.x());
    query.bindValue(":y", comp.boundingBox.y());
    query.bindValue(":w", comp.boundingBox.width());
    query.bindValue(":h", comp.boundingBox.height());
    query.bindValue(":pin_a", comp.pinA);
    query.bindValue(":pin_b", comp.pinB);
    query.bindValue(":conf", comp.confidence);

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}

QVector<ComponentRecord> DatabaseManager::getComponentsByPhoto(int photoId) const
{
    QVector<ComponentRecord> list;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(R"(
        SELECT id, box_id, photo_id, type, label, bbox_x, bbox_y, bbox_w, bbox_h, pin_a, pin_b, confidence
        FROM components WHERE photo_id = :photo_id ORDER BY id ASC
    )");
    query.bindValue(":photo_id", photoId);

    if (query.exec()) {
        while (query.next()) {
            ComponentRecord rec;
            rec.id = query.value(0).toInt();
            rec.boxId = query.value(1).toInt();
            rec.photoId = query.value(2).toInt();
            rec.type = query.value(3).toString();
            rec.label = query.value(4).toString();
            rec.boundingBox = QRect(
                query.value(5).toInt(),
                query.value(6).toInt(),
                query.value(7).toInt(),
                query.value(8).toInt()
            );
            rec.pinA = query.value(9).toString();
            rec.pinB = query.value(10).toString();
            rec.confidence = query.value(11).toDouble();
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
        SELECT id, box_id, photo_id, type, label, bbox_x, bbox_y, bbox_w, bbox_h, pin_a, pin_b, confidence
        FROM components WHERE box_id = :box_id ORDER BY id ASC
    )");
    query.bindValue(":box_id", boxId);

    if (query.exec()) {
        while (query.next()) {
            ComponentRecord rec;
            rec.id = query.value(0).toInt();
            rec.boxId = query.value(1).toInt();
            rec.photoId = query.value(2).toInt();
            rec.type = query.value(3).toString();
            rec.label = query.value(4).toString();
            rec.boundingBox = QRect(
                query.value(5).toInt(),
                query.value(6).toInt(),
                query.value(7).toInt(),
                query.value(8).toInt()
            );
            rec.pinA = query.value(9).toString();
            rec.pinB = query.value(10).toString();
            rec.confidence = query.value(11).toDouble();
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
    return connQuery.exec();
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
        SELECT id, box_id, photo_id, type, label, bbox_x, bbox_y, bbox_w, bbox_h, pin_a, pin_b, confidence
        FROM components
        WHERE confidence >= :min_conf
    )";

    if (filter.boxId > 0) {
        sql += " AND box_id = :box_id";
    }
    if (filter.photoId > 0) {
        sql += " AND photo_id = :photo_id";
    }
    if (!filter.typeSubstring.trimmed().isEmpty()) {
        sql += " AND (LOWER(type) LIKE :type_filter OR LOWER(label) LIKE :type_filter)";
    }
    sql += " ORDER BY id ASC";

    query.prepare(sql);
    query.bindValue(":min_conf", filter.minConfidence);
    if (filter.boxId > 0) {
        query.bindValue(":box_id", filter.boxId);
    }
    if (filter.photoId > 0) {
        query.bindValue(":photo_id", filter.photoId);
    }
    if (!filter.typeSubstring.trimmed().isEmpty()) {
        query.bindValue(":type_filter", "%" + filter.typeSubstring.trimmed().toLower() + "%");
    }

    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return results;
    }

    const QString nodeQuery = filter.nodeOrPinFilter.trimmed();
    const QString targetNodeKey = nodeQuery.isEmpty()
                                      ? QString()
                                      : ProtoboardAnalyzer::electricalNodeKey(nodeQuery);

    while (query.next()) {
        ComponentRecord rec;
        rec.id = query.value(0).toInt();
        rec.boxId = query.value(1).toInt();
        rec.photoId = query.value(2).toInt();
        rec.type = query.value(3).toString();
        rec.label = query.value(4).toString();
        rec.boundingBox = QRect(
            query.value(5).toInt(),
            query.value(6).toInt(),
            query.value(7).toInt(),
            query.value(8).toInt()
        );
        rec.pinA = query.value(9).toString();
        rec.pinB = query.value(10).toString();
        rec.confidence = query.value(11).toDouble();

        if (!nodeQuery.isEmpty()) {
            const QString keyA = ProtoboardAnalyzer::electricalNodeKey(rec.pinA);
            const QString keyB = ProtoboardAnalyzer::electricalNodeKey(rec.pinB);
            const bool pinMatch = rec.pinA.contains(nodeQuery, Qt::CaseInsensitive) ||
                                  rec.pinB.contains(nodeQuery, Qt::CaseInsensitive);
            const bool nodeMatch = (keyA.compare(targetNodeKey, Qt::CaseInsensitive) == 0) ||
                                   (keyB.compare(targetNodeKey, Qt::CaseInsensitive) == 0) ||
                                   keyA.contains(nodeQuery, Qt::CaseInsensitive) ||
                                   keyB.contains(nodeQuery, Qt::CaseInsensitive);
            if (!pinMatch && !nodeMatch) {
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
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare("SELECT type, COUNT(*) FROM components WHERE box_id = :box_id GROUP BY type ORDER BY COUNT(*) DESC");
    query.bindValue(":box_id", boxId);
    if (query.exec()) {
        while (query.next()) {
            summary.insert(query.value(0).toString(), query.value(1).toInt());
        }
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
    photoObj["notes"] = photo.notes;
    root["photo"] = photoObj;

    QJsonArray compsArray;
    for (const auto& c : comps) {
        QJsonObject cObj;
        cObj["id"] = c.id;
        cObj["label"] = c.label;
        cObj["type"] = c.type;
        cObj["pinA"] = c.pinA;
        cObj["pinB"] = c.pinB;
        cObj["nodeA"] = ProtoboardAnalyzer::electricalNodeKey(c.pinA);
        cObj["nodeB"] = ProtoboardAnalyzer::electricalNodeKey(c.pinB);
        cObj["confidence"] = c.confidence;
        QJsonObject bboxObj;
        bboxObj["x"] = c.boundingBox.x();
        bboxObj["y"] = c.boundingBox.y();
        bboxObj["width"] = c.boundingBox.width();
        bboxObj["height"] = c.boundingBox.height();
        cObj["boundingBox"] = bboxObj;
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

        QJsonArray termsArray;
        for (const auto& t : n.terminals) {
            QJsonObject tObj;
            tObj["componentId"] = t.componentId;
            tObj["componentLabel"] = t.componentLabel;
            tObj["componentType"] = t.componentType;
            tObj["pinName"] = t.pinName;
            tObj["terminalSide"] = t.terminalSide;
            termsArray.append(tObj);
        }
        nObj["terminals"] = termsArray;
        nodesArray.append(nObj);
    }
    root["nodeTopology"] = nodesArray;

    QJsonArray connsArray;
    for (const auto& conn : conns) {
        QJsonObject connObj;
        connObj["id"] = conn.id;
        connObj["fromComponentId"] = conn.fromComponentId;
        connObj["toComponentId"] = conn.toComponentId;
        connObj["nodeName"] = conn.nodeName;
        connObj["isValid"] = conn.isValid;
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
    const QVector<NodeTopologyRecord> nodes = ProtoboardAnalyzer::buildNodeTopology(comps);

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
    out << "# REPORTE DE PROTOBOARD Y TOPOLOGIA DE NODOS\n";
    out << "Caja," << escapeCsv(box.name) << ",Foto ID," << photo.id
        << ",Imagen," << escapeCsv(photo.imagePath)
        << ",Fecha," << escapeCsv(photo.capturedAt) << "\n\n";

    out << "[1. COMPONENTES DETECTADOS]\n";
    out << "ID,Etiqueta,Tipo,Pin_A,Nodo_Electrico_A,Pin_B,Nodo_Electrico_B,Confianza_Pct,BBox_X,BBox_Y,BBox_W,BBox_H\n";
    for (const auto& c : comps) {
        out << c.id << ","
            << escapeCsv(c.label) << ","
            << escapeCsv(c.type) << ","
            << escapeCsv(c.pinA) << ","
            << escapeCsv(ProtoboardAnalyzer::electricalNodeKey(c.pinA)) << ","
            << escapeCsv(c.pinB) << ","
            << escapeCsv(ProtoboardAnalyzer::electricalNodeKey(c.pinB)) << ","
            << QString::number(c.confidence * 100.0, 'f', 1) << ","
            << c.boundingBox.x() << ","
            << c.boundingBox.y() << ","
            << c.boundingBox.width() << ","
            << c.boundingBox.height() << "\n";
    }

    out << "\n[2. TOPOLOGIA DE NODOS ELECTRICOS]\n";
    out << "Clave_Nodo,Descripcion_Pista,Grado_Terminales,Tipo_Nodo,Pines_Ocupados,Componentes_Conectados,Alerta_Corto\n";
    for (const auto& n : nodes) {
        out << escapeCsv(n.nodeKey) << ","
            << escapeCsv(n.displayName) << ","
            << n.degree << ","
            << escapeCsv(n.isPowerBus ? "BUS_ALIMENTACION" : (n.degree >= 2 ? "NODO_INTERCONEXION" : "TERMINAL_LIBRE")) << ","
            << escapeCsv(n.occupiedPins.join(" | ")) << ","
            << escapeCsv(n.connectedLabels.join(" <-> ")) << ","
            << (n.hasShortCircuitWarning ? "ALERTA_CORTOCIRCUITO" : "OK") << "\n";
    }

    out << "\n[3. CONEXIONES ENTRE COMPONENTES]\n";
    out << "ID,Comp_Origen,Comp_Destino,Detalle_Conexion,Valida\n";
    for (const auto& conn : conns) {
        out << conn.id << ","
            << conn.fromComponentId << ","
            << conn.toComponentId << ","
            << escapeCsv(conn.nodeName) << ","
            << (conn.isValid ? "SI" : "NO") << "\n";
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
        QString netA = sanitizeToken(ProtoboardAnalyzer::electricalNodeKey(c.pinA));
        QString netB = sanitizeToken(ProtoboardAnalyzer::electricalNodeKey(c.pinB));
        out << sanitizeToken(refDes) << " " << netA << " " << netB
            << " ; " << c.type << " [" << c.pinA << " -> " << c.pinB << "]\n";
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
