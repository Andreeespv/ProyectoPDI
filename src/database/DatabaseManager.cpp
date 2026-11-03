#include "database/DatabaseManager.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <QDateTime>
#include <QDebug>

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

} // namespace pdi
