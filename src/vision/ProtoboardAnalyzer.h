#pragma once

#include "models/Types.h"
#include "vision/BoardCalibrator.h"
#include <QImage>
#include <QPointF>
#include <QStringList>
#include <opencv2/core.hpp>
#include <opencv2/dnn.hpp>

namespace pdi {

struct OverlayRenderOptions {
    bool showBoxes = true;
    bool showLabels = true;
    bool showValues = true;
    bool showBoardOutline = true;
};

/**
 * @brief Pipeline de visión por computador e IA con OpenCV DNN (YOLOv8 ONNX),
 *        soporte de datasets en formato Roboflow YOLOv8 y calibración geométrica.
 */
class ProtoboardAnalyzer {
public:
    ProtoboardAnalyzer();

    /**
     * @brief Inicializa o verifica la carpeta local del dataset (dataset/roboflow_breadboard),
     *        lee data.yaml y carga automáticamente el modelo ONNX si está disponible.
     */
    QString ensureRoboflowDatasetReady();

    /**
     * @brief Intenta cargar el modelo YOLOv8 exportado a ONNX para inferencia con cv::dnn.
     */
    bool loadOnnxModel(const QString& customOnnxPath = QString());
    bool isOnnxModelLoaded() const { return m_onnxLoaded; }
    QString onnxModelPath() const { return m_onnxModelPath; }

    /**
     * @brief Configuración del modo de detección y umbrales de confianza/NMS.
     */
    void setDetectionMode(DetectionMode mode) { m_detectionMode = mode; }
    DetectionMode detectionMode() const { return m_detectionMode; }

    void setConfidenceThreshold(double threshold);
    double confidenceThreshold() const { return m_confidenceThreshold; }

    /**
     * @brief Devuelve las muestras (priorizando circuitos curados de validación) disponibles localmente.
     */
    QVector<RoboflowSampleItem> getRoboflowSamples(int maxPerSplit = 25) const;

    QStringList getRoboflowClassNames() const { return m_classNames; }
    QString datasetDirectory() const { return m_datasetDir; }

    bool loadImage(const QString& filePath);
    void generateDemoBoard();

    /**
     * @brief Ejecuta el análisis de componentes, mapeo de pines y topología eléctrica.
     */
    AnalysisResult analyzeBoard(int boxId, int photoId);

    /**
     * @brief Dibuja sobre la imagen cargada una lista de componentes (ej. historial SQLite)
     *        y opcionalmente resalta un componente seleccionado en la tabla.
     */
    QImage renderComponentsOverlay(const QVector<ComponentRecord>& components,
                                   const QString& bannerText = QString(),
                                   int highlightIndex = -1,
                                   const OverlayRenderOptions& options = OverlayRenderOptions{});

    /**
     * @brief Ejecuta y genera las 4 etapas de Calibración Geométrica (Homografía) y Grilla.
     */
    GridCalibrationResult runGridCalibration(bool simulatePerspective = false);

    /**
     * @brief Esquinas manuales de la placa (P1..P4 en coordenadas de la foto original, P1 = esquina
     *        que quedará arriba a la izquierda y el resto en sentido horario). Reemplazan la detección
     *        automática de la etapa 1 hasta que se cargue otra imagen o se llame a clearManualBoardCorners().
     */
    void setManualBoardCorners(const QVector<QPointF>& corners);
    void clearManualBoardCorners();
    bool hasManualBoardCorners() const { return m_manualCorners.size() == 4; }

    /// Esquinas actuales de la placa (manuales o detectadas) en la foto original.
    QVector<QPointF> currentBoardCorners() const;

    /// Calibración geométrica de la imagen actual (se calcula una vez por imagen y se reutiliza).
    const BoardCalibration& boardCalibration() const;

    static QString mapPointToGridPin(int x, int y, int imgW, int imgH);
    static QStringList expandPinSpec(const QString& pinSpec);
    static QString electricalNodeKey(const QString& pin);
    static QString describeElectricalNode(const QString& nodeKey);
    static QVector<NodeTopologyRecord> buildNodeTopology(const QVector<ComponentRecord>& components);

    QImage getAnnotatedQImage() const;
    QImage getOriginalQImage() const;
    bool saveAnnotatedImage(const QString& filePath) const;
    bool hasImage() const;
    bool isProtoboardDetected() const { return m_boardDetected; }
    QRect detectedProtoboardRect() const { return m_detectedBoardRect; }

    static QImage cvMatToQImage(const cv::Mat& mat);

private:
    void parseDataYaml(const QString& yamlPath);
    static QStringList parseOnnxMetadataClassNames(const QByteArray& onnxBytes);
    void generateDefaultRoboflowSamples(const QString& baseDir);
    QString findMatchingYoloLabelFile(const QString& imagePath) const;

    bool detectProtoboardByHoleGrid(cv::Rect& outBoardRect, std::vector<cv::Point2f>& outQuad) const;
    bool isComponentInsideProtoboard(const cv::Rect& compBox,
                                     const QString& className,
                                     const std::vector<cv::Rect>& detectedLegs) const;
    QString mapBoardPointToGridPin(int x, int y, int imgW, int imgH) const;

    bool analyzeWithOnnxModel(int boxId, int photoId, AnalysisResult& outResult);
    bool analyzeWithRoboflowYoloLabels(const QString& labelFile, int boxId, int photoId, AnalysisResult& outResult);
    bool analyzeWithClassicalVision(int boxId, int photoId, AnalysisResult& outResult);

    void assignComponentPins(ComponentRecord& comp, int imgW, int imgH,
                             const std::vector<cv::Rect>& detectedLegs = {}) const;
    void drawAnnotationsOnMat(cv::Mat& canvas,
                              const QVector<ComponentRecord>& components,
                              const QString& bannerText,
                              int highlightIndex = -1,
                              const OverlayRenderOptions& options = OverlayRenderOptions{}) const;
    void buildConnectionsFromPins(int photoId, AnalysisResult& result) const;
    static bool detectBreadboardQuad(const cv::Mat& bgr, std::vector<cv::Point2f>& outQuad);
    static cv::Mat createBaseBreadboardCanvas();

    cv::Mat m_originalMat;
    cv::Mat m_annotatedMat;
    QString m_currentImagePath;
    QString m_datasetDir;
    QString m_onnxModelPath;
    QStringList m_classNames;
    QStringList m_onnxClassNames;

    bool m_boardDetected = false;
    QRect m_detectedBoardRect;
    std::vector<cv::Point2f> m_detectedBoardQuad;

    // Calibración geométrica real (etapas 1-4) de la imagen actual
    std::vector<cv::Point2f> m_manualCorners;
    mutable BoardCalibration m_calibration;
    mutable bool m_calibrationReady = false;
    void invalidateCalibration();

    cv::dnn::Net m_onnxNet;
    bool m_onnxLoaded = false;
    DetectionMode m_detectionMode = DetectionMode::Auto;
    double m_confidenceThreshold = 0.35;
    double m_nmsThreshold = 0.45;
};

} // namespace pdi
