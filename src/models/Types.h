#pragma once

#include <QImage>
#include <QString>
#include <QStringList>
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
    QString type;        // Ej: "Resistor", "LED", "Capacitor", "IC", "Jumper", "Diode"
    QString label;       // Ej: "R1 (Resistor)", "LED1"
    QRect boundingBox;   // Coordenadas (x, y, width, height) en la imagen
    QString pinA;        // Nodo/fila en la protoboard (ej. "C5")
    QString pinB;        // Nodo/fila en la protoboard (ej. "C11")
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
    QString nodeName;    // Ej: "Nodo Columna 11 (R1 <-> LED1)"
    bool isValid = true;
};

/**
 * @brief Referencia a un terminal específico de un componente conectado a un nodo eléctrico.
 */
struct NodeTerminalRef {
    int componentId = -1;
    QString componentLabel; // Ej: "R1 (Resistor)"
    QString componentType;  // Ej: "Resistor"
    QString pinName;        // Pin físico donde inserta (ej. "C11", "E11")
    QString terminalSide;   // "PinA" o "PinB"
};

/**
 * @brief Representa la topología de un nodo eléctrico (pista vertical de 5 pines o bus de alimentación).
 */
struct NodeTopologyRecord {
    QString nodeKey;                     // Clave canónica: ej. "TOP_COL_11", "BOT_COL_19", "BUS+ (Sup)"
    QString displayName;                 // Nombre legible: ej. "Pista Sup. Col 11 [A11..E11]"
    bool isPowerBus = false;             // true si pertenece a un riel VCC/GND
    bool hasShortCircuitWarning = false; // true si un mismo componente tiene ambos pines en el mismo nodo
    int degree = 0;                      // Número de terminales de componentes conectados a este nodo
    QStringList occupiedPins;            // Lista de agujeros ocupados en este nodo (ej. {"C11", "E11"})
    QStringList connectedLabels;         // Etiquetas de componentes que convergen en este nodo
    QVector<NodeTerminalRef> terminals;  // Detalle de cada terminal conectado al nodo
};

/**
 * @brief Criterios de filtrado para consultas avanzadas de componentes y nodos en SQLite.
 */
struct ComponentQueryFilter {
    int boxId = -1;              // -1 = cualquier caja
    int photoId = -1;            // -1 = cualquier foto
    QString typeSubstring;       // Filtro por tipo (ej. "Resistor", "LED")
    QString nodeOrPinFilter;     // Filtro por pin o nodo eléctrico (ej. "C11", "TOP_COL_11", "11")
    double minConfidence = 0.0;  // Confianza mínima [0.0 .. 1.0]
};

/**
 * @brief Elemento de muestra perteneciente al dataset local exportado de Roboflow.
 */
struct RoboflowSampleItem {
    QString title;
    QString imagePath;
    QString labelPath;
    QString splitName;   // "train", "valid", "test"
};

/**
 * @brief Resultado de la ejecución del pipeline de visión por computador sobre una foto.
 */
struct AnalysisResult {
    bool success = false;
    QString detectionSource; // Ej: "Roboflow YOLOv8 Dataset", "Roboflow ONNX (cv::dnn)", "OpenCV Contornos"
    QString summaryMessage;
    QVector<ComponentRecord> detectedComponents;
    QVector<ConnectionRecord> detectedConnections;
    QVector<NodeTopologyRecord> nodeTopologies;
};

/**
 * @brief Datos y vistas generadas durante la demostración de calibración geométrica y detección de grilla.
 */
struct GridCalibrationResult {
    bool success = false;
    int detectedHolesCount = 0;
    int columnsCount = 0;
    int rowsCount = 0;
    double pitchX_px = 0.0;
    double pitchY_px = 0.0;
    double scale_px_per_mm = 0.0;
    double rotationAngle_deg = 0.0;
    double rmsReprojectionError_px = 0.0;
    QString homographyMatrixStr;
    QString statusSummary;

    QImage step1PerspectiveInput;   // Etapa 1: Captura con detección de bordes/esquinas de la placa
    QImage step2RectifiedBoard;     // Etapa 2: Imagen rectificada mediante Homografía y reglas métricas
    QImage step3HoleSegmentation;   // Etapa 3: Segmentación morfológica y detección de agujeros (pines)
    QImage step4GridAndNodesMap;    // Etapa 4: Reconstrucción de grilla lógica (Filas A-J, Columnas 1-35 y Buses)
};

} // namespace pdi
