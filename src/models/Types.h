#pragma once

#include <QString>
#include <QRect>
#include <QPoint>
#include <QVector>

namespace pdi {

/**
 * @brief Representa una "Caja" o kit físico de componentes asociado a una o más protoboards.
 */
struct BoxRecord {
    int id = -1;
    QString name;
    QString description;
    QString createdAt;
};

/**
 * @brief Representa una foto de una protoboard tomada para una caja específica.
 */
struct BoardPhotoRecord {
    int id = -1;
    int boxId = -1;
    QString imagePath;
    QString capturedAt;
    QString notes;
};

/**
 * @brief Representa un componente electrónico detectado o registrado en una foto/caja.
 */
struct ComponentRecord {
    int id = -1;
    int boxId = -1;
    int photoId = -1;
    QString type;        // Ej: "Resistencia", "LED", "Capacitor", "IC", "Cable"
    QString label;       // Ej: "R1 (220 Ohm)", "LED Rojo"
    QRect boundingBox;   // Coordenadas (x, y, width, height) en la imagen
    QString pinA;        // Nodo/fila en la protoboard (ej. "A12")
    QString pinB;        // Nodo/fila en la protoboard (ej. "A17")
    double confidence = 0.0;
};

/**
 * @brief Representa una conexión eléctrica detectada entre dos componentes o nodos.
 */
struct ConnectionRecord {
    int id = -1;
    int photoId = -1;
    int fromComponentId = -1;
    int toComponentId = -1;
    QString nodeName;    // Ej: "Fila 15", "Bus GND"
    bool isValid = true;
};

/**
 * @brief Resultado de la ejecución del pipeline de visión por computador sobre una foto.
 */
struct AnalysisResult {
    bool success = false;
    QString summaryMessage;
    QVector<ComponentRecord> detectedComponents;
    QVector<ConnectionRecord> detectedConnections;
};

} // namespace pdi
