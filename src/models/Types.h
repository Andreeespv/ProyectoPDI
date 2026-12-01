#pragma once

#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVector>

namespace pdi {

/**
 * @brief Modo de inferencia/detección seleccionable en el pipeline de visión.
 */
enum class DetectionMode {
    Auto = 0,          // Prioriza YOLOv8 ONNX (cv::dnn) -> Etiquetas YOLO (.txt) -> OpenCV Morfológico
    OnnxOnly = 1,      // Fuerza inferencia neuronal con el modelo entrenado best.onnx
    DatasetLabels = 2, // Usa anotaciones YOLOv8 (.txt) del dataset si existen
    ClassicalOpenCV = 3 // Usa segmentación morfológica + color HSV de OpenCV
};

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
    QString type;        // Ej: "Resistencia", "LED", "Condensador", "Circuito Integrado", "Cable Puente", "Diodo"
    QString label;       // Ej: "R1", "LED1", "C1", "U1"
    QString value;       // Ej: "220 Ω", "1 kΩ", "100 nF", "Rojo (2.0 V)", "NE555 (DIP-8)"
    QRect boundingBox;   // Coordenadas (x, y, width, height) en la imagen
    QString pinA;        // Nodo/fila en la protoboard (ej. "C5" o "E16..E19" para IC DIP)
    QString pinB;        // Nodo/fila en la protoboard (ej. "C11" o "F16..F19" para IC DIP)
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
    QString nodeName;    // Ej: "Nodo [C11 / E11] conecta R1 <-> LED1"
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
    QString terminalSide;   // "PinA", "PinB" o "DIP"
};

/**
 * @brief Representa la topología de un nodo eléctrico (pista vertical de 5 pines o bus de alimentación).
 */
struct NodeTopologyRecord {
    QString nodeKey;                     // Clave canónica: ej. "TOP_COL_11", "BOT_COL_19", "BUS+ (SUP)"
    QString displayName;                 // Nombre legible: ej. "Pista Sup. Col 11 [A11..E11]"
    bool isPowerBus = false;             // true si pertenece a un riel VCC/GND
    bool hasShortCircuitWarning = false; // true si un componente de 2 terminales cae en el mismo nodo
    int degree = 0;                      // Número de terminales conectados a este nodo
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
 * @brief Elemento de muestra perteneciente al dataset local en formato YOLOv8.
 */
struct RoboflowSampleItem {
    QString title;
    QString imagePath;
    QString labelPath;
    QString splitName;   // "valid", "train", "test"
};

/**
 * @brief Resultado de la ejecución del pipeline de visión por computador sobre una foto.
 */
struct AnalysisResult {
    bool success = false;
    bool boardDetected = false;
    QRect detectedBoardRect;
    QString detectionSource; // Ej: "YOLOv8 ONNX (cv::dnn)", "Roboflow YOLOv8 Dataset", "OpenCV Morfológico"
    QString summaryMessage;
    double inferenceTimeMs = 0.0;
    QVector<ComponentRecord> detectedComponents;
    QVector<ConnectionRecord> detectedConnections;
    QVector<NodeTopologyRecord> nodeTopologies;
};

/**
 * @brief Datos y vistas generadas durante la calibración geométrica y detección de grilla.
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

    // Calibración real ajustada a los agujeros detectados
    bool gridFitted = false;        // la grilla lógica se ajustó a los agujeros (etapa 4)
    bool manualCorners = false;     // esquinas de la placa definidas por el usuario
    bool refinedByGrid = false;     // homografía corregida con las esquinas de la grilla
    QString cornersMethod;          // cómo se obtuvieron las esquinas (etapa 1)
    QString gridFailReason;         // motivo si la grilla no se pudo ajustar
    int busRowsCount = 0;           // rieles de alimentación encontrados (0..4)
    int matchedHolesCount = 0;      // agujeros explicados por la grilla ajustada
    QVector<QPointF> boardCorners;  // P1..P4 en la foto original

    QImage step1PerspectiveInput;   // Etapa 1: Captura con detección de bordes/esquinas de la placa
    QImage step2RectifiedBoard;     // Etapa 2: Imagen rectificada mediante Homografía y reglas métricas
    QImage step3HoleSegmentation;   // Etapa 3: Segmentación morfológica y detección de agujeros (pines)
    QImage step4GridAndNodesMap;    // Etapa 4: Reconstrucción de grilla lógica (Filas A-J, Columnas 1-35 y Buses)
};

} // namespace pdi
