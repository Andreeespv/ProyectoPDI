#pragma once

#include "models/Types.h"
#include <QImage>
#include <opencv2/core.hpp>

namespace pdi {

/**
 * @brief Pipeline de visión por computador con OpenCV para detectar
 *        la cuadrícula de la protoboard, componentes y sus conexiones.
 */
class ProtoboardAnalyzer {
public:
    ProtoboardAnalyzer() = default;

    /**
     * @brief Carga una imagen desde disco en formato cv::Mat.
     */
    bool loadImage(const QString& filePath);

    /**
     * @brief Genera una imagen sintética de prueba de una protoboard con componentes
     *        para poder probar todo el flujo sin necesidad de tener una foto real a mano.
     */
    void generateDemoBoard();

    /**
     * @brief Ejecuta el análisis de la protoboard (detección de contornos/componentes y nodos).
     * @param boxId ID de la caja actual a la que se asociarán los resultados.
     * @param photoId ID del registro de foto actual.
     */
    AnalysisResult analyzeBoard(int boxId, int photoId);

    /**
     * @brief Devuelve la imagen anotada con los bounding boxes y nodos en formato QImage para Qt.
     */
    QImage getAnnotatedQImage() const;

    /**
     * @brief Devuelve la imagen original en formato QImage.
     */
    QImage getOriginalQImage() const;

    bool hasImage() const;

    static QImage cvMatToQImage(const cv::Mat& mat);

private:
    cv::Mat m_originalMat;
    cv::Mat m_annotatedMat;
};

} // namespace pdi
