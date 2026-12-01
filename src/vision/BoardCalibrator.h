#pragma once

// =====================================================================
// BoardCalibrator - Calibración geométrica real de la protoboard
// (OE1 etapas 1, 2 y 4 + mapeo de proximidad OE3) - B. Aros
// ---------------------------------------------------------------------
// Etapa 1: detecta el contorno de la placa en la foto:
//   a) localiza los agujeros (Black-Hat) y se queda solo con los que forman
//      una red periódica (vecinos a un paso y alineados en 2 direcciones);
//   b) usa la envolvente de esa red como semilla de GrabCut para segmentar
//      el plástico de la placa y ajusta una recta robusta a cada lado;
//   c) si GrabCut no es consistente, usa la envolvente de los agujeros
//      ampliada un margen.
//   También acepta esquinas manuales del usuario.
// Etapa 2: homografía real entre las 4 esquinas y un rectángulo que
//   conserva la proporción de la placa (lado largo horizontal).
// Etapa 3: agujeros en la imagen rectificada con kernel adaptado al paso.
// Etapa 4: ajusta la grilla lógica A-J x N columnas + buses a los agujeros
//   detectados (canal central, bandas de 5 filas, rectas por fila/columna)
//   y la usa para mapear puntos de la foto al agujero/nodo más cercano.
// =====================================================================

#include <opencv2/core.hpp>
#include <string>
#include <vector>

namespace pdi {

/// Resultado del mapeo de un punto al agujero más cercano de la grilla ajustada.
struct LatticeHit {
    bool valid = false;
    std::string hole;          ///< "C11", "BUS+ (Sup)", ...
    std::string nodeKey;       ///< "TOP_COL_11", "BUS+ (SUP)", ...
    double distancePitches = 0.0;
    bool outOfGrid = false;    ///< a más de medio paso del agujero
    bool ambiguous = false;    ///< casi equidistante a otro nodo eléctrico
    std::string alternativeHole;
};

/// Grilla lógica ajustada a los agujeros detectados (coordenadas de la imagen rectificada).
struct HoleLattice {
    bool valid = false;
    std::string failReason;

    double pitchX = 0.0;
    double pitchY = 0.0;
    int numCols = 0;

    /// La grilla se ajusta en un marco girado "theta" (rad) en torno a "center" para que las
    /// filas queden horizontales; rowA/colA/bus* están en ese marco.
    double theta = 0.0;
    cv::Point2f center;
    cv::Point2f toFrame(const cv::Point2f& p) const;
    cv::Point2f fromFrame(const cv::Point2f& q) const;

    /// Rectas de cada fila principal A..J (marco):  y = rowA[i] + rowB[i] * x
    std::vector<double> rowA, rowB;
    std::vector<bool> rowObserved;     ///< fila respaldada por agujeros detectados
    /// Rectas de cada columna 1..N:  x = colA[c] + colB[c] * y
    std::vector<double> colA, colB;
    std::vector<bool> colObserved;

    /// Buses: 0 = BUS+ (Sup, exterior), 1 = BUS- (Sup, interior), 2 = BUS+ (Inf, interior), 3 = BUS- (Inf, exterior)
    double busY[4] = {0, 0, 0, 0};   ///< y del bus en x = center.x (marco)
    double busB[4] = {0, 0, 0, 0};   ///< inclinación dy/dx del bus
    bool busPresent[4] = {false, false, false, false};
    double busX0[4] = {0, 0, 0, 0};
    double busX1[4] = {0, 0, 0, 0};

    std::vector<cv::Point2f> holes;        ///< agujeros detectados (red periódica)
    std::vector<cv::Point2f> rejected;     ///< candidatos descartados (ruido / textura)
    std::vector<int> holeMatch;            ///< índice de nodo (fila*numCols+col), -2 = bus, -1 = sin asignar
    int matchedHoles = 0;
    double rmsPx = 0.0;

    cv::Point2f node(int row, int col) const;   ///< intersección fila/columna (0-based), coords. rectificadas
    cv::Point2f nodeFrame(int row, int col) const;
    cv::Point2f busEnd(int bus, bool rightEnd) const; ///< extremo del bus en coords. rectificadas
    LatticeHit map(const cv::Point2f& rectifiedPt) const;
};

struct BoardCalibration {
    bool valid = false;
    bool manual = false;
    bool refinedByGrid = false;            ///< homografía corregida con las esquinas de la grilla ajustada
    std::string method;                    ///< descripción de cómo se obtuvieron las esquinas
    std::vector<cv::Point2f> quad;         ///< P1..P4 en la foto original (P1 -> esquina sup-izq rectificada)
    std::vector<cv::Point2f> holeHullImage;///< envolvente de la red de agujeros en la foto (diagnóstico)
    cv::Mat H;                             ///< foto -> rectificada
    cv::Mat Hinv;
    cv::Size rectifiedSize;
    cv::Mat rectified;
    cv::Mat holesBinary;                   ///< máscara Black-Hat de la etapa 3
    HoleLattice lattice;

    cv::Point2f toRectified(const cv::Point2f& imagePt) const;
    cv::Point2f toImage(const cv::Point2f& rectifiedPt) const;
    LatticeHit mapImagePoint(const cv::Point2f& imagePt) const;
};

class BoardCalibrator {
public:
    /// Ejecuta las etapas 1-4. Si manualQuad tiene 4 puntos se usan como esquinas (P1..P4).
    static BoardCalibration calibrate(const cv::Mat& bgr, const std::vector<cv::Point2f>& manualQuad = {});

    /// Etapa 1 automática. Devuelve P1..P4 ordenadas con el lado largo como borde superior.
    static bool detectBoardQuad(const cv::Mat& bgr, std::vector<cv::Point2f>& quad, std::string& method,
                                std::vector<cv::Point2f>* holeHull = nullptr);

    /// Ordena 4 puntos (sup-izq, sup-der, inf-der, inf-izq) dejando el lado largo arriba.
    static std::vector<cv::Point2f> orientQuad(const std::vector<cv::Point2f>& pts);

    /// Etapa 3: agujeros (centroides) en una imagen. expectedPitch <= 0 lo estima solo.
    static std::vector<cv::Point2f> detectHoles(const cv::Mat& bgr, double expectedPitch,
                                                cv::Mat* binaryOut, double* pitchOut,
                                                std::vector<cv::Point2f>* rejectedOut = nullptr);

    /// Etapa 4: ajusta la grilla lógica a los agujeros (imagen rectificada, lado largo horizontal).
    static HoleLattice fitLattice(const std::vector<cv::Point2f>& holes, const cv::Size& size, double pitchHint);

    /// Dibuja las vistas de diagnóstico de las 4 etapas (BGR).
    static void renderStages(const cv::Mat& bgr, const BoardCalibration& cal,
                             cv::Mat& step1, cv::Mat& step2, cv::Mat& step3, cv::Mat& step4);
};

} // namespace pdi
