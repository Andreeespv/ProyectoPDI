// =====================================================================
// Prueba de validación OE2 (T2.1.2/T2.1.3) y OE3 (T3.1.1/T3.1.2) - B. Aros
// ---------------------------------------------------------------------
// Ejecuta el pipeline sobre las 3 muestras sintéticas del dataset, cuyos
// pines reales se conocen (ver generateDefaultRoboflowSamples), por dos
// caminos:
//   A) cajas YOLO de Roboflow + detección de pines (PinDetector/PinMapper)
//   B) sin etiquetas: segmentador OE2 (filtro por contornos + clasificador)
// y compara con el método anterior (puntos medios del borde del recuadro).
// Guarda las imágenes anotadas en el directorio de salida.
//
// Uso: test_oe2_oe3 [directorio_salida]
// Código de salida 0 si la precisión de pines (camino A y B) es >= 95 % (RNF2).
// =====================================================================

#include "vision/ComponentSegmenter.h"
#include "vision/FeatureExtractor.h"
#include "vision/PinDetector.h"
#include "vision/PinMapper.h"
#include "vision/ProtoboardAnalyzer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTextStream>

#include <opencv2/imgcodecs.hpp>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace pdi;

namespace {

struct Expected {
    std::string type;  // Resistor, LED, Jumper, Capacitor, Diode, IC
    std::string pinA;
    std::string pinB;
};

// Verdad conocida de las muestras sintéticas (mismo orden que las etiquetas YOLO)
const std::map<std::string, std::vector<Expected>> kGroundTruth = {
    {"rf_01_driver_led_capacitor",
     {{"Resistor", "C5", "C11"}, {"LED", "E11", "E14"}, {"Jumper", "D14", "D22"}, {"Capacitor", "B22", "B25"}}},
    {"rf_02_oscilador_ic555",
     {{"IC", "F16", "E16"}, {"Resistor", "B10", "B16"}, {"Resistor", "H19", "H25"},
      {"Capacitor", "C16", "C20"}, {"LED", "I25", "I29"}}},
    {"rf_03_rectificador_diodos_filtro",
     {{"Diode", "B6", "B12"}, {"Diode", "D12", "D18"}, {"Capacitor", "C18", "C22"}, {"Resistor", "E22", "E28"}}},
};

std::string normType(const QString& t)
{
    const QString l = t.toLower();
    if (l.contains("ic")) {
        // "capacitor" no contiene "ic"; "IC_DIP", "IC (DIP)", "IC [Roboflow]" sí
        return "IC";
    }
    if (l.contains("resistor")) return "Resistor";
    if (l.contains("led")) return "LED";
    if (l.contains("jumper")) return "Jumper";
    if (l.contains("capacitor")) return "Capacitor";
    if (l.contains("diode")) return "Diode";
    return t.toStdString();
}

struct Score {
    int pins = 0, pinsOk = 0;
    int oldPinsOk = 0;
    int inflOldOk = 0, inflNewOk = 0;
    int comps = 0, typeOk = 0;
    double pinAcc() const { return pins ? 100.0 * pinsOk / pins : 0.0; }
};

bool samePinSet(const std::string& a1, const std::string& b1, const std::string& a2, const std::string& b2,
                int& matches)
{
    matches = 0;
    std::multiset<std::string> s1{a1, b1};
    for (const auto& p : {a2, b2}) {
        auto it = s1.find(p);
        if (it != s1.end()) {
            ++matches;
            s1.erase(it);
        }
    }
    return matches == 2;
}

} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    const QString outDir = QDir(argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString("oe3_output")).absolutePath();
    QDir().mkpath(outDir + "/sin_etiquetas");

    ProtoboardAnalyzer analyzer;
    std::cout << "Dataset: " << analyzer.datasetDirectory().toStdString() << "\n";
    std::cout << "Salida:  " << outDir.toStdString() << "\n\n";

    Score yolo, contour;

    for (const auto& [stem, expected] : kGroundTruth) {
        const QString imgPath = analyzer.datasetDirectory() + "/valid/images/" + QString::fromStdString(stem) + ".png";
        if (!QFileInfo::exists(imgPath)) {
            std::cerr << "No existe " << imgPath.toStdString() << "\n";
            return 2;
        }

        // ------------------- A) Camino YOLO -------------------
        analyzer.loadImage(imgPath);
        AnalysisResult res = analyzer.analyzeBoard(1, 1);
        analyzer.getAnnotatedQImage().save(outDir + "/" + QString::fromStdString(stem) + "_yolo.png");
        std::cout << "=== " << stem << " ===\n[A] " << res.summaryMessage.toStdString() << "\n";

        for (size_t i = 0; i < expected.size() && i < static_cast<size_t>(res.detectedComponents.size()); ++i) {
            const auto& e = expected[i];
            const auto& c = res.detectedComponents[static_cast<int>(i)];
            int m = 0;
            samePinSet(e.pinA, e.pinB, c.pinA.toStdString(), c.pinB.toStdString(), m);
            yolo.pins += 2;
            yolo.pinsOk += m;

            // Método anterior: puntos medios del borde del recuadro
            const QRect b = c.boundingBox;
            const int W = 800, H = 500;
            QString oA, oB;
            if (normType(c.type) == "IC") {
                oA = ProtoboardAnalyzer::mapPointToGridPin(b.x() + 6, b.y() + 6, W, H);
                oB = ProtoboardAnalyzer::mapPointToGridPin(b.x() + b.width() - 6, b.y() + b.height() - 6, W, H);
            } else {
                oA = ProtoboardAnalyzer::mapPointToGridPin(b.x(), b.y() + b.height() / 2, W, H);
                oB = ProtoboardAnalyzer::mapPointToGridPin(b.x() + b.width(), b.y() + b.height() / 2, W, H);
            }
            int mOld = 0;
            samePinSet(e.pinA, e.pinB, oA.toStdString(), oB.toStdString(), mOld);
            yolo.oldPinsOk += mOld;

            std::cout << "    " << c.label.toStdString() << ": " << c.pinA.toStdString() << "-" << c.pinB.toStdString()
                      << "  (esperado " << e.pinA << "-" << e.pinB << ", antes " << oA.toStdString() << "-"
                      << oB.toStdString() << ")" << (m == 2 ? "  OK" : "  FALLA") << "\n";

            // Robustez: caja inflada ~0,6 paso por lado (cajas imprecisas de un detector real)
            const int pad = 12;
            const cv::Rect infl(b.x() - pad, b.y() - pad, b.width() + 2 * pad, b.height() + 2 * pad);
            QString iA, iB;
            if (normType(c.type) == "IC") {
                iA = ProtoboardAnalyzer::mapPointToGridPin(infl.x + 6, infl.y + 6, W, H);
                iB = ProtoboardAnalyzer::mapPointToGridPin(infl.x + infl.width - 6, infl.y + infl.height - 6, W, H);
            } else {
                iA = ProtoboardAnalyzer::mapPointToGridPin(infl.x, infl.y + infl.height / 2, W, H);
                iB = ProtoboardAnalyzer::mapPointToGridPin(infl.x + infl.width, infl.y + infl.height / 2, W, H);
            }
            int mInflOld = 0;
            samePinSet(e.pinA, e.pinB, iA.toStdString(), iB.toStdString(), mInflOld);
            yolo.inflOldOk += mInflOld;

            cv::Mat img = cv::imread(imgPath.toStdString());
            const GridGeometry grid = GridGeometry::forImage(img.cols, img.rows);
            const cv::Mat fg = FeatureExtractor(grid).foregroundMask(img);
            const ComponentPinMap pm = PinMapper(grid).mapComponent(
                PinDetector(grid).detect(img, fg, infl, PinDetector::kindFromType(normType(c.type))));
            int mInflNew = 0;
            samePinSet(e.pinA, e.pinB, pm.pinA(), pm.pinB(), mInflNew);
            yolo.inflNewOk += mInflNew;
            if (mInflNew < 2) {
                std::cout << "      [caja inflada] " << c.label.toStdString() << " -> " << pm.summary()
                          << " (" << pm.detectionNote << ")\n";
            }
        }

        // ------------------- B) Camino sin etiquetas -------------------
        const QString copyPath = outDir + "/sin_etiquetas/" + QString::fromStdString(stem) + ".png";
        QFile::remove(copyPath);
        QFile::copy(imgPath, copyPath);
        analyzer.loadImage(copyPath);
        AnalysisResult res2 = analyzer.analyzeBoard(1, 2);
        analyzer.getAnnotatedQImage().save(outDir + "/" + QString::fromStdString(stem) + "_contornos.png");
        std::cout << "[B] " << res2.summaryMessage.toStdString() << "\n";

        std::vector<bool> used(static_cast<size_t>(res2.detectedComponents.size()), false);
        for (const auto& e : expected) {
            contour.comps++;
            contour.pins += 2;
            int bestM = 0, bestIdx = -1;
            for (int j = 0; j < res2.detectedComponents.size(); ++j) {
                if (used[static_cast<size_t>(j)]) continue;
                const auto& c = res2.detectedComponents[j];
                int m = 0;
                samePinSet(e.pinA, e.pinB, c.pinA.toStdString(), c.pinB.toStdString(), m);
                if (m > bestM) {
                    bestM = m;
                    bestIdx = j;
                }
            }
            contour.pinsOk += bestM;
            std::string got = "(no encontrado)";
            bool typeMatch = false;
            if (bestIdx >= 0) {
                used[static_cast<size_t>(bestIdx)] = true;
                const auto& c = res2.detectedComponents[bestIdx];
                typeMatch = normType(c.type) == e.type;
                contour.typeOk += typeMatch ? 1 : 0;
                got = c.label.toStdString() + ": " + c.pinA.toStdString() + "-" + c.pinB.toStdString();
            }
            std::cout << "    " << e.type << " " << e.pinA << "-" << e.pinB << " -> " << got
                      << (bestM == 2 ? "  pines OK" : "  pines FALLA") << (typeMatch ? ", tipo OK" : ", tipo FALLA")
                      << "\n";
        }
        int extra = 0;
        for (bool u : used) extra += u ? 0 : 1;
        if (extra) std::cout << "    (" << extra << " deteccion(es) extra / falsos positivos)\n";
        std::cout << "\n";
    }

    // ------------------- C) IC: los 8 pines del DIP -------------------
    {
        const QString imgPath = analyzer.datasetDirectory() + "/valid/images/rf_02_oscilador_ic555.png";
        cv::Mat img = cv::imread(imgPath.toStdString());
        ComponentSegmenter seg;
        const auto dets = seg.processImage(img, cv::Mat());
        for (const auto& d : dets) {
            if (d.type == "IC_DIP") {
                const std::string got = d.pinMap.summary();
                const std::string exp = "1:F16 2:F17 3:F18 4:F19 5:E19 6:E18 7:E17 8:E16";
                std::cout << "[C] IC DIP pines: " << got << (got == exp ? "  OK" : "  (esperado " + exp + ")")
                          << "\n    " << d.pinMap.detectionNote << "\n";
            }
        }
        std::cout << "    Contornos descartados por el filtro: " << seg.rejectedCandidates().size() << "\n";
        std::map<std::string, int> reasons;
        for (const auto& r : seg.rejectedCandidates()) reasons[r.rejectReason]++;
        for (const auto& [why, n] : reasons) std::cout << "      - " << n << " x " << why << "\n";
    }

    // ------------------- D) Placa demo (sin verdad conocida) -------------------
    analyzer.generateDemoBoard();
    AnalysisResult demo = analyzer.analyzeBoard(1, 3);
    analyzer.getAnnotatedQImage().save(outDir + "/demo_board_contornos.png");
    std::cout << "\n[D] Demo: " << demo.summaryMessage.toStdString() << "\n";
    for (const auto& c : demo.detectedComponents) {
        std::cout << "    " << c.label.toStdString() << ": " << c.pinA.toStdString() << "-" << c.pinB.toStdString()
                  << "\n";
    }

    std::cout << "\n================ RESUMEN ================\n";
    std::cout << "A) YOLO + pines detectados : " << yolo.pinsOk << "/" << yolo.pins << " pines ("
              << yolo.pinAcc() << " %)\n";
    std::cout << "   Metodo anterior (bordes): " << yolo.oldPinsOk << "/" << yolo.pins << " pines ("
              << (yolo.pins ? 100.0 * yolo.oldPinsOk / yolo.pins : 0.0) << " %)\n";
    std::cout << "   Cajas infladas 0,6 paso -> anterior: " << yolo.inflOldOk << "/" << yolo.pins
              << ", nuevo: " << yolo.inflNewOk << "/" << yolo.pins << "\n";
    std::cout << "B) Segmentador OE2 + pines : " << contour.pinsOk << "/" << contour.pins << " pines ("
              << contour.pinAcc() << " %), tipos " << contour.typeOk << "/" << contour.comps << "\n";

    const bool pass = yolo.pinAcc() >= 95.0 && contour.pinAcc() >= 95.0;
    std::cout << (pass ? "RESULTADO: OK (>= 95 %, RNF2)\n" : "RESULTADO: bajo el 95 % (RNF2)\n");
    return pass ? 0 : 1;
}
