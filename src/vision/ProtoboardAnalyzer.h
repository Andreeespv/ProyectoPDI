#pragma once

#include "models/Types.h"
#include <QImage>
#include <QStringList>
#include <opencv2/core.hpp>

namespace pdi {

/**
 * @brief Pipeline de visión por computador con OpenCV y soporte para datasets/modelos
 *        de Roboflow (formato YOLOv8 data.yaml + labels/*.txt y ONNX cv::dnn).
 */
class ProtoboardAnalyzer {
public:
    ProtoboardAnalyzer();

    /**
     * @brief Inicializa o verifica la carpeta local del dataset de Roboflow
     *        (dataset/roboflow_breadboard), lee data.yaml y asegura muestras listas para usar.
     * @return Ruta absoluta del directorio del dataset de Roboflow.
     */
    QString ensureRoboflowDatasetReady();

    /**
     * @brief Devuelve las muestras (imagen + etiqueta YOLO .txt) disponibles en el dataset local.
     */
    QVector<RoboflowSampleItem> getRoboflowSamples() const;

    /**
     * @brief Devuelve la lista de clases cargadas desde data.yaml de Roboflow.
     */
    QStringList getRoboflowClassNames() const { return m_classNames; }

    /**
     * @brief Devuelve la ruta del directorio raíz del dataset de Roboflow activo.
     */
    QString datasetDirectory() const { return m_datasetDir; }

    /**
     * @brief Carga una imagen desde disco en formato cv::Mat y detecta si posee etiqueta YOLO asociada.
     */
    bool loadImage(const QString& filePath);

    /**
     * @brief Genera una imagen sintética de prueba de una protoboard con componentes.
     */
    void generateDemoBoard();

    /**
     * @brief Ejecuta el análisis de la protoboard priorizando anotaciones/modelo de Roboflow
     *        (o pipeline morfológico de OpenCV si es una foto externa sin anotación).
     * @param boxId ID de la caja actual a la que se asociarán los resultados.
     * @param photoId ID del registro de foto actual.
     */
    AnalysisResult analyzeBoard(int boxId, int photoId);

    /**
     * @brief Ejecuta y genera las vistas demostrativas de Calibración Geométrica (Homografía)
     *        y Detección de Grilla / Pines de la protoboard.
     */
    GridCalibrationResult runGridCalibration(bool simulatePerspective = true);

    /**
     * @brief Mapea una coordenada (x, y) en píxeles al nodo correspondiente de la grilla calibrada.
     */
    static QString mapPointToGridPin(int x, int y, int imgW, int imgH);

    /**
     * @brief Extrae la columna e identificador de bloque eléctrico de un pin (ej. "C11" -> "TOP_COL_11").
     */
    static QString electricalNodeKey(const QString& pin);

    /**
     * @brief Devuelve una descripción legible para una clave de nodo eléctrico (ej. "TOP_COL_11" -> "Pista Sup. Col 11 [A11..E11]").
     */
    static QString describeElectricalNode(const QString& nodeKey);

    /**
     * @brief Construye la topología de nodos eléctricos a partir de la lista de componentes detectados,
     *        agrupando terminales por pista/bus, calculando el grado de cada nodo y verificando cortocircuitos.
     */
    static QVector<NodeTopologyRecord> buildNodeTopology(const QVector<ComponentRecord>& components);

    QImage getAnnotatedQImage() const;
    QImage getOriginalQImage() const;
    bool hasImage() const;

    static QImage cvMatToQImage(const cv::Mat& mat);

private:
    void parseDataYaml(const QString& yamlPath);
    void generateDefaultRoboflowSamples(const QString& baseDir);
    QString findMatchingYoloLabelFile(const QString& imagePath) const;
    QString findOnnxModelPath() const;
    bool analyzeWithRoboflowYoloLabels(const QString& labelFile, int boxId, int photoId, AnalysisResult& outResult);
    bool analyzeWithOnnxModel(const QString& modelPath, int boxId, int photoId, AnalysisResult& outResult);
    void buildConnectionsFromPins(int photoId, AnalysisResult& result) const;
    static cv::Mat createBaseBreadboardCanvas();

    cv::Mat m_originalMat;
    cv::Mat m_annotatedMat;
    QString m_currentImagePath;
    QString m_datasetDir;
    QStringList m_classNames;
    int m_lastPinsToReview = 0; // OE3: componentes cuyo mapeo de pines quedó marcado para revisión
};

} // namespace pdi
