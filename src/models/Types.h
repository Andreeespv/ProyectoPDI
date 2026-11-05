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
