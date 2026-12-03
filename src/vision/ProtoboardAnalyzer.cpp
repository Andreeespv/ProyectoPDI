#include "vision/ProtoboardAnalyzer.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QTextStream>
#include <algorithm>
#include <cmath>
#include <opencv2/calib3d.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

namespace pdi {

namespace {

bool isBreadboardClassName(const QString& rawName)
{
    const QString lower = rawName.section('[', 0, 0).trimmed().toLower();
    return (lower == "breadboard" || lower.contains("breadboard") || lower.contains("protoboard"));
}

bool isLegClassName(const QString& rawName)
{
    const QString lower = rawName.section('[', 0, 0).trimmed().toLower();
    return (lower.contains("leg") || lower.contains("pata") || lower == "pin" || lower.endsWith(" pin"));
}

QString cleanBaseClassName(const QString& rawType)
{
    QString base = rawType.section('[', 0, 0).trimmed();
    return base.isEmpty() ? rawType.trimmed() : base;
}

bool isIntegratedCircuitType(const QString& rawType)
{
    const QString lower = cleanBaseClassName(rawType).toLower();
    if (isBreadboardClassName(lower) || isLegClassName(lower)) {
        return false;
    }
    if (lower.contains("capacitor") || lower.contains("condensador") ||
        lower.contains("ceramic") || lower.contains("cerámico") || lower.contains("ceramico") ||
        lower.contains("electrolitic") || lower.contains("electrolytic") || lower.contains("electrolítico")) {
        return false;
    }
    return (lower == "ic" || lower.startsWith("ic ") || lower.startsWith("ic_") ||
            lower.startsWith("ic-") || lower.contains("integrado") || lower == "chip" || lower == "ic_chip");
}

cv::Scalar colorForClass(const QString& className)
{
    const QString lower = className.toLower();
    if (lower.contains("resistor") || lower.contains("resistencia")) {
        return cv::Scalar(0, 155, 255); // Naranja intenso
    }
    if (lower.contains("led")) {
        return cv::Scalar(55, 45, 235); // Rojo brillante
    }
    if (lower.contains("ceramic") || lower.contains("cerámico") || lower.contains("ceramico")) {
        return cv::Scalar(160, 75, 215); // Violeta cerámico
    }
    if (lower.contains("electrolitic") || lower.contains("electrolytic") || lower.contains("electrolítico")) {
        return cv::Scalar(195, 55, 140); // Violeta oscuro
    }
    if (lower.contains("capacitor") || lower.contains("condensador")) {
        return cv::Scalar(195, 55, 180); // Violeta
    }
    if (isIntegratedCircuitType(lower)) {
        return cv::Scalar(225, 120, 35); // Azul técnico
    }
    if (lower.contains("diode") || lower.contains("diodo")) {
        return cv::Scalar(185, 175, 0); // Cian oscuro
    }
    if (lower.contains("potentiometer") || lower.contains("potenciometro") || lower.contains("potenciómetro")) {
        return cv::Scalar(210, 140, 50); // Azul acero
    }
    if (lower.contains("button") || lower.contains("boton") || lower.contains("botón") || lower.contains("pulsador")) {
        return cv::Scalar(80, 190, 220); // Ámbar
    }
    if (lower.contains("buzzer") || lower.contains("zumbador")) {
        return cv::Scalar(150, 80, 210); // Magenta
    }
    return cv::Scalar(45, 185, 55); // Verde (Cable Puente / otros)
}

QString shortPrefixForClass(const QString& className)
{
    const QString lower = className.toLower();
    if (lower.contains("resistor") || lower.contains("resistencia")) return "R";
    if (lower.contains("led")) return "LED";
    if (lower.contains("capacitor") || lower.contains("condensador") ||
        lower.contains("ceramic") || lower.contains("electrolitic") || lower.contains("electrolytic")) return "C";
    if (isIntegratedCircuitType(lower)) return "U";
    if (lower.contains("diode") || lower.contains("diodo")) return "D";
    if (lower.contains("jumper") || lower.contains("cable") || lower.contains("puente") ||
        lower.contains("line_area") || lower.contains("line area")) return "W";
    if (lower.contains("potentiometer") || lower.contains("potenciometro") || lower.contains("potenciómetro")) return "RV";
    if (lower.contains("button") || lower.contains("boton") || lower.contains("botón") || lower.contains("pulsador")) return "SW";
    if (lower.contains("buzzer") || lower.contains("zumbador")) return "BZ";
    return "X";
}

QString spanishTypeName(const QString& rawClassName)
{
    const QString lower = rawClassName.section('[', 0, 0).trimmed().toLower();
    if (lower.contains("resistor") || lower.contains("resistencia")) return "Resistencia";
    if (lower.contains("led")) return "LED";
    if (lower.contains("ceramic") || lower.contains("cerámico") || lower.contains("ceramico")) return "Condensador Cerámico";
    if (lower.contains("electrolitic") || lower.contains("electrolytic") || lower.contains("electrolítico") || lower.contains("elec_cap")) return "Condensador Electrolítico";
    if (lower.contains("capacitor") || lower.contains("condensador")) return "Condensador";
    if (isIntegratedCircuitType(lower)) return "Circuito Integrado";
    if (lower.contains("diode") || lower.contains("diodo")) return "Diodo";
    if (lower.contains("jumper") || lower.contains("cable") || lower.contains("puente") ||
        lower.contains("line_area") || lower.contains("line area")) return "Cable Puente";
    if (lower.contains("potentiometer") || lower.contains("potenciometro") || lower.contains("potenciómetro")) return "Potenciómetro";
    if (lower.contains("button") || lower.contains("boton") || lower.contains("botón") || lower.contains("pulsador")) return "Pulsador";
    if (lower.contains("buzzer") || lower.contains("zumbador")) return "Zumbador";
    return rawClassName.section('[', 0, 0).trimmed();
}

QString detectLedColorFromRoi(const cv::Mat& bgrImg, const QRect& bbox)
{
    if (bgrImg.empty() || bbox.width() < 3 || bbox.height() < 3) {
        return "Rojo";
    }

    const int x0 = std::clamp(bbox.x(), 0, bgrImg.cols - 1);
    const int y0 = std::clamp(bbox.y(), 0, bgrImg.rows - 1);
    const int w0 = std::clamp(bbox.width(), 1, bgrImg.cols - x0);
    const int h0 = std::clamp(bbox.height(), 1, bgrImg.rows - y0);

    // Recortar levemente el margen exterior para reducir plástico blanco de la protoboard y patas metálicas
    const int mx = (w0 >= 10) ? static_cast<int>(std::round(w0 * 0.12)) : 0;
    const int my = (h0 >= 10) ? static_cast<int>(std::round(h0 * 0.12)) : 0;
    const cv::Rect coreRect(x0 + mx, y0 + my, std::max(1, w0 - 2 * mx), std::max(1, h0 - 2 * my));

    const cv::Mat roiBgr = bgrImg(coreRect);
    cv::Mat roiHsv;
    cv::cvtColor(roiBgr, roiHsv, cv::COLOR_BGR2HSV);

    auto accumulateVotes = [&](int minSat, double& wRed, double& wYellow, double& wGreen,
                               double& wBlue, int& chromaticCount, double& sumV, int& brightLowSatCount) {
        wRed = wYellow = wGreen = wBlue = 0.0;
        chromaticCount = 0;
        sumV = 0.0;
        brightLowSatCount = 0;

        for (int r = 0; r < roiHsv.rows; ++r) {
            const cv::Vec3b* hsvRow = roiHsv.ptr<cv::Vec3b>(r);
            const cv::Vec3b* bgrRow = roiBgr.ptr<cv::Vec3b>(r);
            for (int c = 0; c < roiHsv.cols; ++c) {
                const int H = hsvRow[c][0]; // [0..179]
                const int S = hsvRow[c][1]; // [0..255]
                const int V = hsvRow[c][2]; // [0..255]
                if (V < 48) {
                    continue; // Ignorar agujeros oscuros y sombras negras
                }
                sumV += V;

                // Descartar reflejo especular quemado puro en el centro de la cúpula
                if (V > 245 && S < 32) {
                    ++brightLowSatCount;
                    continue;
                }

                if (S < minSat) {
                    if (V > 175 && S < 38) {
                        ++brightLowSatCount;
                    }
                    continue;
                }

                const double B = bgrRow[c][0];
                const double G = bgrRow[c][1];
                const double R = bgrRow[c][2];
                // Peso mayor a los píxeles más saturados del encapsulado plástico del LED
                const double weight = (static_cast<double>(S) / 255.0) * (0.5 + 0.5 * (static_cast<double>(V) / 255.0));
                ++chromaticCount;

                // En OpenCV el Rojo envuelve ambos extremos del círculo de Hue (0..10 y 160..179)
                if (H <= 9 || H >= 158) {
                    wRed += weight;
                } else if (H >= 10 && H <= 17) {
                    // Zona frontera rojo-naranja/ámbar: decidir con razón R/G real
                    if (R > G * 1.48 && R > B * 1.55) {
                        wRed += weight;
                    } else {
                        wYellow += weight;
                    }
                } else if (H >= 18 && H <= 35) {
                    wYellow += weight;
                } else if (H >= 36 && H <= 88) {
                    wGreen += weight;
                } else if (H >= 89 && H <= 142) {
                    wBlue += weight;
                } else {
                    // 143..157: magenta/rosado (típico de LED rojo saturado en cámaras de celular)
                    if (R >= B * 0.95) {
                        wRed += weight;
                    } else {
                        wBlue += weight * 0.5;
                    }
                }
            }
        }
    };

    double wRed = 0, wYellow = 0, wGreen = 0, wBlue = 0, sumV = 0;
    int chromaticCount = 0, brightLowSatCount = 0;
    const int totalPx = std::max(1, roiHsv.rows * roiHsv.cols);

    accumulateVotes(65, wRed, wYellow, wGreen, wBlue, chromaticCount, sumV, brightLowSatCount);
    if (chromaticCount < std::max(6, totalPx / 18)) {
        // Cápsula difusa o transparente apagada con tinte suave: relajar umbral de saturación
        accumulateVotes(35, wRed, wYellow, wGreen, wBlue, chromaticCount, sumV, brightLowSatCount);
    }

    if (chromaticCount < std::max(4, totalPx / 30)) {
        if (brightLowSatCount > totalPx / 5 || (sumV / totalPx) > 155.0) {
            return "Blanco";
        }
        return "Transparente";
    }

    const double maxVote = std::max({wRed, wYellow, wGreen, wBlue});
    if (maxVote <= 0.0) {
        return "Blanco";
    }
    if (maxVote == wRed) return "Rojo";
    if (maxVote == wGreen) return "Verde";
    if (maxVote == wYellow) return "Amarillo";
    return "Azul";
}

QString detectResistorValueFromRoi(const cv::Mat& bgrImg, const QRect& bbox, int indexInType)
{
    static const QStringList fallbackValues = {
        "220 Ω", "330 Ω", "1 kΩ", "4.7 kΩ", "10 kΩ", "100 Ω"
    };
    const QString fallback = fallbackValues[(std::max(1, indexInType) - 1) % fallbackValues.size()];

    if (bgrImg.empty() || bbox.width() < 12 || bbox.height() < 6) {
        return fallback;
    }

    const int x0 = std::clamp(bbox.x(), 0, bgrImg.cols - 1);
    const int y0 = std::clamp(bbox.y(), 0, bgrImg.rows - 1);
    const int w0 = std::clamp(bbox.width(), 1, bgrImg.cols - x0);
    const int h0 = std::clamp(bbox.height(), 1, bgrImg.rows - y0);

    cv::Mat roi = bgrImg(cv::Rect(x0, y0, w0, h0));
    // Orientar siempre el eje largo en horizontal
    if (roi.rows > roi.cols) {
        cv::rotate(roi, roi, cv::ROTATE_90_CLOCKWISE);
    }
    if (roi.cols < 18 || roi.rows < 5) {
        return fallback;
    }

    // Recortar franja central del cuerpo (excluyendo extremos de patas metálicas)
    const int xStart = static_cast<int>(std::round(roi.cols * 0.20));
    const int xLen = std::max(8, static_cast<int>(std::round(roi.cols * 0.60)));
    const int yStart = static_cast<int>(std::round(roi.rows * 0.28));
    const int yLen = std::max(3, static_cast<int>(std::round(roi.rows * 0.44)));
    if (xStart + xLen > roi.cols || yStart + yLen > roi.rows) {
        return fallback;
    }

    const cv::Mat stripBgr = roi(cv::Rect(xStart, yStart, xLen, yLen));
    cv::Mat stripHsv;
    cv::cvtColor(stripBgr, stripHsv, cv::COLOR_BGR2HSV);

    // Perfil 1D promediado verticalmente a lo largo de la resistencia
    const int L = stripBgr.cols;
    std::vector<cv::Vec3d> bgrProf(static_cast<size_t>(L));
    std::vector<cv::Vec3d> hsvProf(static_cast<size_t>(L));
    std::vector<double> bVals, gVals, rVals;
    for (int x = 0; x < L; ++x) {
        cv::Scalar mb = cv::mean(stripBgr.col(x));
        cv::Scalar mh = cv::mean(stripHsv.col(x));
        bgrProf[static_cast<size_t>(x)] = cv::Vec3d(mb[0], mb[1], mb[2]);
        hsvProf[static_cast<size_t>(x)] = cv::Vec3d(mh[0], mh[1], mh[2]);
        bVals.push_back(mb[0]);
        gVals.push_back(mb[1]);
        rVals.push_back(mb[2]);
    }

    auto vecMedian = [](std::vector<double>& v) {
        std::nth_element(v.begin(), v.begin() + static_cast<long>(v.size() / 2), v.end());
        return v[v.size() / 2];
    };
    const cv::Vec3d bodyBgr(vecMedian(bVals), vecMedian(gVals), vecMedian(rVals));

    std::vector<double> diff(static_cast<size_t>(L), 0.0);
    for (int x = 0; x < L; ++x) {
        const cv::Vec3d d = bgrProf[static_cast<size_t>(x)] - bodyBgr;
        diff[static_cast<size_t>(x)] = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    }

    // Buscar picos locales correspondientes a bandas de color
    const int minSep = std::max(2, L / 9);
    std::vector<int> peaks;
    for (int x = 1; x + 1 < L; ++x) {
        if (diff[static_cast<size_t>(x)] >= 26.0 &&
            diff[static_cast<size_t>(x)] >= diff[static_cast<size_t>(x - 1)] &&
            diff[static_cast<size_t>(x)] >= diff[static_cast<size_t>(x + 1)]) {
            if (!peaks.empty() && (x - peaks.back()) < minSep) {
                if (diff[static_cast<size_t>(x)] > diff[static_cast<size_t>(peaks.back())]) {
                    peaks.back() = x;
                }
            } else {
                peaks.push_back(x);
            }
        }
    }

    if (peaks.size() < 3) {
        return fallback;
    }

    auto classifyBandDigit = [&](int x) -> int {
        const double H = hsvProf[static_cast<size_t>(x)][0];
        const double S = hsvProf[static_cast<size_t>(x)][1];
        const double V = hsvProf[static_cast<size_t>(x)][2];
        const double R = bgrProf[static_cast<size_t>(x)][2];
        const double G = bgrProf[static_cast<size_t>(x)][1];

        if (V < 58.0) return 0; // Negro
        if (S < 42.0) {
            return (V > 185.0) ? 9 : 8; // Blanco o Gris
        }
        if (V < 125.0 && (H <= 22.0 || H >= 165.0)) return 1; // Café / Marrón
        if (H <= 9.0 || H >= 162.0) return 2; // Rojo
        if (H <= 19.0) return (R > G * 1.45) ? 2 : 3; // Rojo o Naranja
        if (H <= 35.0) return 4; // Amarillo
        if (H <= 86.0) return 5; // Verde
        if (H <= 132.0) return 6; // Azul
        return 7; // Violeta
    };

    const int d1 = classifyBandDigit(peaks[0]);
    const int d2 = classifyBandDigit(peaks[1]);
    const int mult = std::clamp(classifyBandDigit(peaks[2]), 0, 5);
    if (d1 == 0) {
        return fallback;
    }

    const double rawOhms = (d1 * 10 + d2) * std::pow(10.0, mult);
    static const struct { double ohms; const char* text; } kStandardE12[] = {
        {10.0, "10 Ω"}, {22.0, "22 Ω"}, {47.0, "47 Ω"},
        {100.0, "100 Ω"}, {220.0, "220 Ω"}, {330.0, "330 Ω"}, {470.0, "470 Ω"}, {680.0, "680 Ω"},
        {1000.0, "1 kΩ"}, {2200.0, "2.2 kΩ"}, {3300.0, "3.3 kΩ"}, {4700.0, "4.7 kΩ"}, {6800.0, "6.8 kΩ"},
        {10000.0, "10 kΩ"}, {22000.0, "22 kΩ"}, {47000.0, "47 kΩ"}, {100000.0, "100 kΩ"}
    };

    double bestLogDist = 1e9;
    QString bestText = fallback;
    for (const auto& entry : kStandardE12) {
        const double logDist = std::abs(std::log10(std::max(1.0, rawOhms)) - std::log10(entry.ohms));
        if (logDist < bestLogDist) {
            bestLogDist = logDist;
            bestText = QString::fromUtf8(entry.text);
        }
    }
    return bestText;
}

QString estimateComponentValue(const QString& rawClassName, int indexInType, const QRect& bbox,
                               const cv::Mat& bgrImg, const QString& /*pinA*/)
{
    const QString espType = spanishTypeName(rawClassName);
    if (espType == "Resistencia") {
        return detectResistorValueFromRoi(bgrImg, bbox, indexInType);
    }
    if (espType == "LED") {
        return detectLedColorFromRoi(bgrImg, bbox);
    }
    // Para el resto de componentes no se estiman valores numéricos ni etiquetas ficticias
    return QString();
}

std::vector<cv::Point2f> orderQuadCorners(const std::vector<cv::Point2f>& pts)
{
    if (pts.size() != 4) {
        return pts;
    }
    std::vector<cv::Point2f> ordered(4);
    float minSum = 1e9f, maxSum = -1e9f;
    float minDiff = 1e9f, maxDiff = -1e9f;

    for (const auto& p : pts) {
        float s = p.x + p.y;
        float d = p.y - p.x;
        if (s < minSum) { minSum = s; ordered[0] = p; } // Top-Left
        if (s > maxSum) { maxSum = s; ordered[2] = p; } // Bottom-Right
        if (d < minDiff) { minDiff = d; ordered[1] = p; } // Top-Right
        if (d > maxDiff) { maxDiff = d; ordered[3] = p; } // Bottom-Left
    }
    return ordered;
}

} // namespace

ProtoboardAnalyzer::ProtoboardAnalyzer()
{
    m_classNames = {"Capacitor", "Diode", "IC", "Jumper", "LED", "Resistor"};
    m_onnxClassNames = {"Breadboard", "Capacitor", "Component Leg", "Diode", "IC", "Jumper", "LED", "Resistor"};
    ensureRoboflowDatasetReady();
    loadOnnxModel();
}

void ProtoboardAnalyzer::setConfidenceThreshold(double threshold)
{
    m_confidenceThreshold = std::clamp(threshold, 0.05, 0.95);
}

QString ProtoboardAnalyzer::ensureRoboflowDatasetReady()
{
    QStringList candidates = {
#ifdef PDI_SOURCE_DIR
        QStringLiteral(PDI_SOURCE_DIR) + "/dataset/roboflow_breadboard",
#endif
        QDir::currentPath() + "/dataset/roboflow_breadboard",
        QDir::currentPath() + "/../dataset/roboflow_breadboard",
        QDir::currentPath() + "/../../dataset/roboflow_breadboard",
        QCoreApplication::applicationDirPath() + "/dataset/roboflow_breadboard",
        QCoreApplication::applicationDirPath() + "/../dataset/roboflow_breadboard",
        QCoreApplication::applicationDirPath() + "/../../dataset/roboflow_breadboard"
    };

    for (const QString& cand : candidates) {
        QFileInfo fi(cand + "/data.yaml");
        if (fi.exists()) {
            m_datasetDir = QDir(cand).absolutePath();
            break;
        }
    }

    if (m_datasetDir.isEmpty()) {
        m_datasetDir = QDir(QDir::currentPath() + "/dataset/roboflow_breadboard").absolutePath();
    }

    QDir dir(m_datasetDir);
    if (!dir.exists()) {
        dir.mkpath(".");
    }

    const QString yamlPath = m_datasetDir + "/data.yaml";
    if (!QFile::exists(yamlPath)) {
        QFile f(yamlPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream out(&f);
            out << "train: train/images\n"
                << "val: valid/images\n"
                << "test: test/images\n\n"
                << "nc: 6\n"
                << "names: ['Capacitor', 'Diode', 'IC', 'Jumper', 'LED', 'Resistor']\n";
        }
    }

    parseDataYaml(yamlPath);
    generateDefaultRoboflowSamples(m_datasetDir);
    return m_datasetDir;
}

QStringList ProtoboardAnalyzer::parseOnnxMetadataClassNames(const QByteArray& onnxBytes)
{
    if (onnxBytes.isEmpty()) {
        return {};
    }

    const int tailLen = std::min<int>(static_cast<int>(onnxBytes.size()), 32768);
    const QString tailStr = QString::fromLatin1(
        onnxBytes.constData() + (onnxBytes.size() - tailLen), tailLen
    );

    // Buscar diccionario Ultralytics embebido: {0: 'Breadboard', 1: 'Capacitor', ...}
    QRegularExpression reDict(R"(\{(\s*\d+\s*:\s*['"][^'"]+['"]\s*,?\s*)+\})");
    QRegularExpressionMatch dictMatch = reDict.match(tailStr);
    if (!dictMatch.hasMatch()) {
        return {};
    }

    const QString dictBody = dictMatch.captured(0);
    QRegularExpression reEntry(R"((\d+)\s*:\s*['"]([^'"]+)['"])");
    QRegularExpressionMatchIterator it = reEntry.globalMatch(dictBody);

    QMap<int, QString> indexedNames;
    int maxIdx = -1;
    while (it.hasNext()) {
        QRegularExpressionMatch m = it.next();
        int idx = m.captured(1).toInt();
        QString name = m.captured(2).trimmed();
        indexedNames.insert(idx, name);
        maxIdx = std::max(maxIdx, idx);
    }

    if (indexedNames.isEmpty() || maxIdx < 0 || maxIdx > 256) {
        return {};
    }

    QStringList result;
    result.reserve(maxIdx + 1);
    for (int i = 0; i <= maxIdx; ++i) {
        result.append(indexedNames.value(i, QString("Class-%1").arg(i)));
    }
    return result;
}

bool ProtoboardAnalyzer::loadOnnxModel(const QString& customOnnxPath)
{
    QStringList candidates;
    if (!customOnnxPath.trimmed().isEmpty()) {
        candidates << customOnnxPath.trimmed();
    }
#ifdef PDI_SOURCE_DIR
    candidates << (QStringLiteral(PDI_SOURCE_DIR) + "/models/best.onnx");
#endif
    candidates << (QDir::currentPath() + "/models/best.onnx")
               << (QDir::currentPath() + "/../models/best.onnx")
               << (QDir::currentPath() + "/../../models/best.onnx")
               << (QCoreApplication::applicationDirPath() + "/models/best.onnx")
               << (QCoreApplication::applicationDirPath() + "/../models/best.onnx")
               << (QCoreApplication::applicationDirPath() + "/../../models/best.onnx")
               << (QCoreApplication::applicationDirPath() + "/best.onnx")
               << (QDir::currentPath() + "/best.onnx")
               << (QDir::currentPath() + "/../best.onnx")
               << (QDir::currentPath() + "/../../best.onnx");
#ifdef PDI_SOURCE_DIR
    candidates << (QStringLiteral(PDI_SOURCE_DIR) + "/best.onnx");
#endif
    if (!m_datasetDir.isEmpty()) {
        candidates << (m_datasetDir + "/best.onnx");
    }
    candidates << (QDir::currentPath() + "/dataset/roboflow_breadboard/best.onnx")
               << (QDir::currentPath() + "/Resultados/best.onnx")
               << (QCoreApplication::applicationDirPath() + "/dataset/roboflow_breadboard/best.onnx");
#ifdef PDI_SOURCE_DIR
    candidates << (QStringLiteral(PDI_SOURCE_DIR) + "/dataset/roboflow_breadboard/best.onnx")
               << (QStringLiteral(PDI_SOURCE_DIR) + "/Resultados/best.onnx");
#endif

    const QStringList scriptCandidates = {
#ifdef PDI_SOURCE_DIR
        QStringLiteral(PDI_SOURCE_DIR) + "/scripts/infer_onnx.py",
#endif
        QDir::currentPath() + "/scripts/infer_onnx.py",
        QDir::currentPath() + "/../scripts/infer_onnx.py",
        QDir::currentPath() + "/../../scripts/infer_onnx.py",
        QCoreApplication::applicationDirPath() + "/scripts/infer_onnx.py",
        QCoreApplication::applicationDirPath() + "/../scripts/infer_onnx.py",
        QCoreApplication::applicationDirPath() + "/../../scripts/infer_onnx.py"
    };
    bool hasOrtScript = false;
    for (const QString& sc : scriptCandidates) {
        if (QFileInfo::exists(sc)) {
            hasOrtScript = true;
            break;
        }
    }
    bool ortRuntimeAvailable = false;
    if (hasOrtScript) {
        QProcess checkProc;
        const QStringList checkArgs = {"-c", "import onnxruntime"};
        checkProc.start("python3", checkArgs);
        if (!checkProc.waitForStarted(2000)) {
            checkProc.start("python", checkArgs);
        }
        if (checkProc.waitForFinished(5000) && checkProc.exitCode() == 0) {
            ortRuntimeAvailable = true;
        }
    }

    for (const QString& path : candidates) {
        QFileInfo fi(path);
        if (!fi.exists() || fi.size() < 1024) {
            continue;
        }
        QFile onnxFile(fi.absoluteFilePath());
        if (!onnxFile.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QByteArray onnxBytes = onnxFile.readAll();
        const QStringList embeddedNames = parseOnnxMetadataClassNames(onnxBytes);

        try {
            cv::dnn::Net net = cv::dnn::readNetFromONNX(
                onnxBytes.constData(), static_cast<size_t>(onnxBytes.size())
            );
            if (!net.empty()) {
                net.setPreferableBackend(cv::dnn::DNN_BACKEND_OPENCV);
                net.setPreferableTarget(cv::dnn::DNN_TARGET_CPU);
                m_onnxNet = net;
                m_onnxModelPath = fi.absoluteFilePath();
                if (!embeddedNames.isEmpty()) {
                    m_onnxClassNames = embeddedNames;
                }
                m_onnxLoaded = true;
                return true;
            }
        } catch (const cv::Exception&) {
            // En OpenCV 4.6.0 (WSL/Ubuntu 24.04) readNetFromONNX puede fallar; usar fallback ONNX Runtime
            if (hasOrtScript && ortRuntimeAvailable) {
                m_onnxNet = cv::dnn::Net();
                m_onnxModelPath = fi.absoluteFilePath();
                if (!embeddedNames.isEmpty()) {
                    m_onnxClassNames = embeddedNames;
                }
                m_onnxLoaded = true;
                return true;
            }
        }
    }

    m_onnxLoaded = false;
    return false;
}

void ProtoboardAnalyzer::parseDataYaml(const QString& yamlPath)
{
    QFile file(yamlPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return;
    }

    const QString content = QString::fromUtf8(file.readAll());
    QRegularExpression reBracket(R"(names\s*:\s*\[([^\]]+)\])");
    QRegularExpressionMatch match = reBracket.match(content);
    if (match.hasMatch()) {
        const QString rawList = match.captured(1);
        const QStringList parts = rawList.split(',', Qt::SkipEmptyParts);
        QStringList parsed;
        for (QString p : parts) {
            p = p.trimmed();
            p.remove('\'');
            p.remove('"');
            if (!p.isEmpty()) {
                parsed.append(p);
            }
        }
        if (!parsed.isEmpty()) {
            m_classNames = parsed;
        }
    }
}

cv::Mat ProtoboardAnalyzer::createBaseBreadboardCanvas()
{
    cv::Mat board(500, 800, CV_8UC3, cv::Scalar(236, 240, 242));

    // Ranuras divisoras y canal central con relieve sutil
    cv::rectangle(board, cv::Rect(36, 234, 728, 32), cv::Scalar(204, 208, 210), cv::FILLED);
    cv::line(board, cv::Point(36, 235), cv::Point(764, 235), cv::Scalar(165, 170, 172), 2);
    cv::line(board, cv::Point(36, 90), cv::Point(764, 90), cv::Scalar(205, 210, 212), 2);
    cv::line(board, cv::Point(36, 410), cv::Point(764, 410), cv::Scalar(205, 210, 212), 2);

    // Buses de alimentación superior e inferior (+VCC rojo, -GND azul)
    cv::line(board, cv::Point(45, 45), cv::Point(755, 45), cv::Scalar(40, 40, 220), 2, cv::LINE_AA);
    cv::line(board, cv::Point(45, 76), cv::Point(755, 76), cv::Scalar(215, 85, 35), 2, cv::LINE_AA);
    cv::line(board, cv::Point(45, 424), cv::Point(755, 424), cv::Scalar(40, 40, 220), 2, cv::LINE_AA);
    cv::line(board, cv::Point(45, 456), cv::Point(755, 456), cv::Scalar(215, 85, 35), 2, cv::LINE_AA);

    auto drawHole = [&](int px, int py) {
        cv::rectangle(board, cv::Point(px - 4, py - 4), cv::Point(px + 4, py + 4),
                      cv::Scalar(188, 192, 194), cv::FILLED);
        cv::rectangle(board, cv::Point(px - 2, py - 2), cv::Point(px + 2, py + 2),
                      cv::Scalar(68, 68, 70), cv::FILLED);
    };

    for (int col = 60; col <= 740; col += 20) {
        if ((col - 60) % 120 != 100) {
            drawHole(col, 55);
            drawHole(col, 68);
            drawHole(col, 432);
            drawHole(col, 445);
        }
        for (int row = 110; row <= 210; row += 25) {
            drawHole(col, row);
        }
        for (int row = 290; row <= 390; row += 25) {
            drawHole(col, row);
        }
    }

    // Serigrafía de filas y columnas
    const char topLetters[] = {'A', 'B', 'C', 'D', 'E'};
    const char botLetters[] = {'F', 'G', 'H', 'I', 'J'};
    for (int i = 0; i < 5; ++i) {
        cv::putText(board, std::string(1, topLetters[i]), cv::Point(42, 114 + i * 25),
                    cv::FONT_HERSHEY_SIMPLEX, 0.32, cv::Scalar(130, 130, 130), 1, cv::LINE_AA);
        cv::putText(board, std::string(1, botLetters[i]), cv::Point(42, 294 + i * 25),
                    cv::FONT_HERSHEY_SIMPLEX, 0.32, cv::Scalar(130, 130, 130), 1, cv::LINE_AA);
    }
    for (int c = 1; c <= 35; c += 5) {
        int x = 60 + (c - 1) * 20 - 5;
        cv::putText(board, std::to_string(c), cv::Point(x, 101),
                    cv::FONT_HERSHEY_SIMPLEX, 0.28, cv::Scalar(130, 130, 130), 1, cv::LINE_AA);
        cv::putText(board, std::to_string(c), cv::Point(x, 405),
                    cv::FONT_HERSHEY_SIMPLEX, 0.28, cv::Scalar(130, 130, 130), 1, cv::LINE_AA);
    }

    return board;
}

void ProtoboardAnalyzer::generateDefaultRoboflowSamples(const QString& baseDir)
{
    const QString imgDir = baseDir + "/valid/images";
    const QString lblDir = baseDir + "/valid/labels";
    QDir().mkpath(imgDir);
    QDir().mkpath(lblDir);

    // Si ya existen muestras en valid/images, no sobreescribir el dataset entrenado
    QDir checkDir(imgDir);
    if (!checkDir.entryList({"*.png", "*.jpg"}, QDir::Files).isEmpty()) {
        return;
    }

    cv::Mat demo = createBaseBreadboardCanvas();
    cv::line(demo, cv::Point(140, 160), cv::Point(260, 160), cv::Scalar(168, 174, 180), 2, cv::LINE_AA);
    cv::rectangle(demo, cv::Rect(172, 150, 56, 20), cv::Scalar(142, 192, 224), cv::FILLED);
    cv::imwrite((imgDir + "/rf_01_driver_led_capacitor.png").toStdString(), demo);

    QFile f(lblDir + "/rf_01_driver_led_capacitor.txt");
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&f);
        out << "5 0.250000 0.320000 0.150000 0.052000\n";
    }
}

QVector<RoboflowSampleItem> ProtoboardAnalyzer::getRoboflowSamples(int maxPerSplit) const
{
    QVector<RoboflowSampleItem> items;
    if (m_datasetDir.isEmpty()) {
        return items;
    }

    const QStringList splits = {"valid", "test", "train"};
    const QStringList exts = {"*.png", "*.jpg", "*.jpeg", "*.bmp"};

    for (const QString& split : splits) {
        QDir imgDir(m_datasetDir + "/" + split + "/images");
        if (!imgDir.exists()) {
            continue;
        }
        QFileInfoList files = imgDir.entryInfoList(exts, QDir::Files, QDir::Name);

        // Priorizar muestras curadas rf_* al inicio del combo
        std::stable_sort(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
            bool aCurated = a.fileName().startsWith("rf_", Qt::CaseInsensitive);
            bool bCurated = b.fileName().startsWith("rf_", Qt::CaseInsensitive);
            if (aCurated != bCurated) {
                return aCurated;
            }
            return a.fileName() < b.fileName();
        });

        int countInSplit = 0;
        for (const QFileInfo& fi : files) {
            if (maxPerSplit > 0 && countInSplit >= maxPerSplit && !fi.fileName().startsWith("rf_")) {
                continue;
            }
            RoboflowSampleItem item;
            item.splitName = split;
            item.imagePath = fi.absoluteFilePath();
            item.labelPath = findMatchingYoloLabelFile(item.imagePath);
            item.title = QString("[%1] %2").arg(split.toUpper(), fi.completeBaseName());
            items.append(item);
            ++countInSplit;
        }
    }
    return items;
}

QString ProtoboardAnalyzer::findMatchingYoloLabelFile(const QString& imagePath) const
{
    if (imagePath.isEmpty() || imagePath == "DEMO_SYNTHETIC_BOARD") {
        return QString();
    }
    QFileInfo imgInfo(imagePath);
    const QString stem = imgInfo.completeBaseName();
    QDir parentDir = imgInfo.dir();

    if (parentDir.dirName().compare("images", Qt::CaseInsensitive) == 0) {
        QDir splitDir = parentDir;
        splitDir.cdUp();
        const QString cand = splitDir.filePath("labels/" + stem + ".txt");
        if (QFile::exists(cand)) {
            return cand;
        }
    }

    const QString sameDirCand = parentDir.filePath(stem + ".txt");
    if (QFile::exists(sameDirCand)) {
        return sameDirCand;
    }

    return QString();
}

bool ProtoboardAnalyzer::loadImage(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray bytes = file.readAll();
    if (bytes.isEmpty()) {
        return false;
    }
    std::vector<uchar> buf(bytes.begin(), bytes.end());
    m_originalMat = cv::imdecode(buf, cv::IMREAD_COLOR);
    if (m_originalMat.empty()) {
        return false;
    }
    m_currentImagePath = filePath;
    m_annotatedMat = m_originalMat.clone();
    m_boardDetected = false;
    m_detectedBoardRect = QRect();
    m_detectedBoardQuad.clear();
    m_manualCorners.clear();
    invalidateCalibration();
    return true;
}

void ProtoboardAnalyzer::invalidateCalibration()
{
    m_calibrationReady = false;
    m_calibration = BoardCalibration();
}

void ProtoboardAnalyzer::setManualBoardCorners(const QVector<QPointF>& corners)
{
    if (corners.size() != 4) {
        return;
    }
    m_manualCorners.clear();
    for (const QPointF& p : corners) {
        m_manualCorners.emplace_back(static_cast<float>(p.x()), static_cast<float>(p.y()));
    }
    invalidateCalibration();
}

void ProtoboardAnalyzer::clearManualBoardCorners()
{
    m_manualCorners.clear();
    invalidateCalibration();
}

const BoardCalibration& ProtoboardAnalyzer::boardCalibration() const
{
    if (!m_calibrationReady && !m_originalMat.empty()) {
        m_calibration = BoardCalibrator::calibrate(m_originalMat, m_manualCorners);
        m_calibrationReady = true;
    }
    return m_calibration;
}

QVector<QPointF> ProtoboardAnalyzer::currentBoardCorners() const
{
    QVector<QPointF> out;
    const BoardCalibration& cal = boardCalibration();
    for (const auto& p : cal.quad) {
        out.append(QPointF(p.x, p.y));
    }
    return out;
}

void ProtoboardAnalyzer::generateDemoBoard()
{
    m_originalMat = createBaseBreadboardCanvas();

    // 1. Jumper rojo desde BUS+ (Sup, col 5 -> x=140,y=55) hasta A5 (x=140,y=110)
    cv::line(m_originalMat, cv::Point(142, 59), cv::Point(142, 114), cv::Scalar(90, 90, 90), 6, cv::LINE_AA);
    cv::line(m_originalMat, cv::Point(140, 55), cv::Point(140, 110), cv::Scalar(35, 45, 225), 6, cv::LINE_AA);
    cv::circle(m_originalMat, cv::Point(140, 55), 3, cv::Scalar(165, 170, 175), cv::FILLED);
    cv::circle(m_originalMat, cv::Point(140, 110), 3, cv::Scalar(165, 170, 175), cv::FILLED);

    // 2. Resistencia R1 con bandas de color entre C5 (x=140,y=160) y C11 (x=260,y=160)
    cv::line(m_originalMat, cv::Point(140, 160), cv::Point(260, 160), cv::Scalar(168, 174, 180), 2, cv::LINE_AA);
    cv::rectangle(m_originalMat, cv::Rect(174, 152, 54, 19), cv::Scalar(110, 110, 110), cv::FILLED);
    cv::rectangle(m_originalMat, cv::Rect(171, 149, 54, 19), cv::Scalar(142, 192, 224), cv::FILLED);
    cv::rectangle(m_originalMat, cv::Rect(171, 149, 54, 19), cv::Scalar(80, 115, 145), 1);
    cv::line(m_originalMat, cv::Point(180, 150), cv::Point(180, 167), cv::Scalar(30, 65, 125), 3);
    cv::line(m_originalMat, cv::Point(191, 150), cv::Point(191, 167), cv::Scalar(25, 25, 25), 3);
    cv::line(m_originalMat, cv::Point(202, 150), cv::Point(202, 167), cv::Scalar(30, 30, 210), 3);
    cv::line(m_originalMat, cv::Point(215, 150), cv::Point(215, 167), cv::Scalar(45, 175, 215), 3);

    // 3. LED Rojo 5mm entre E11 (x=260,y=210) y E15 (x=340,y=210)
    cv::line(m_originalMat, cv::Point(260, 210), cv::Point(340, 210), cv::Scalar(168, 174, 180), 2, cv::LINE_AA);
    cv::circle(m_originalMat, cv::Point(300, 210), 18, cv::Scalar(20, 20, 145), cv::FILLED, cv::LINE_AA);
    cv::circle(m_originalMat, cv::Point(300, 210), 16, cv::Scalar(45, 45, 238), cv::FILLED, cv::LINE_AA);
    cv::circle(m_originalMat, cv::Point(295, 205), 4, cv::Scalar(175, 175, 255), cv::FILLED, cv::LINE_AA);

    // 4. Circuito Integrado NE555P DIP-8 entre E18..E21 y F18..F21 (x=400..460)
    for (int px = 400; px <= 460; px += 20) {
        cv::rectangle(m_originalMat, cv::Point(px - 3, 208), cv::Point(px + 3, 218), cv::Scalar(185, 192, 198), cv::FILLED);
        cv::rectangle(m_originalMat, cv::Point(px - 3, 282), cv::Point(px + 3, 292), cv::Scalar(185, 192, 198), cv::FILLED);
    }
    cv::rectangle(m_originalMat, cv::Rect(393, 215, 74, 70), cv::Scalar(40, 40, 44), cv::FILLED);
    cv::ellipse(m_originalMat, cv::Point(395, 250), cv::Size(7, 9), 0, -90, 90, cv::Scalar(85, 85, 90), cv::FILLED);
    cv::circle(m_originalMat, cv::Point(406, 272), 3, cv::Scalar(120, 120, 125), cv::FILLED);
    cv::putText(m_originalMat, "NE555P", cv::Point(404, 254),
                cv::FONT_HERSHEY_SIMPLEX, 0.34, cv::Scalar(150, 152, 156), 1, cv::LINE_AA);

    // 5. Jumper verde entre C15 (x=340,y=160) y C18 (x=400,y=160) acoplando LED -> IC Pin 1
    cv::line(m_originalMat, cv::Point(342, 164), cv::Point(402, 164), cv::Scalar(90, 90, 90), 6, cv::LINE_AA);
    cv::line(m_originalMat, cv::Point(340, 160), cv::Point(400, 160), cv::Scalar(40, 185, 40), 6, cv::LINE_AA);

    // 6. Capacitor cerámico entre H21 (x=460,y=340) y H25 (x=540,y=340)
    cv::line(m_originalMat, cv::Point(460, 340), cv::Point(540, 340), cv::Scalar(168, 174, 180), 2, cv::LINE_AA);
    cv::ellipse(m_originalMat, cv::Point(500, 340), cv::Size(19, 12), 0, 0, 360, cv::Scalar(68, 158, 228), cv::FILLED, cv::LINE_AA);
    cv::ellipse(m_originalMat, cv::Point(500, 340), cv::Size(19, 12), 0, 0, 360, cv::Scalar(40, 88, 145), 2, cv::LINE_AA);

    // 7. Diodo 1N4007 entre I25 (x=540,y=365) y I31 (x=660,y=365)
    cv::line(m_originalMat, cv::Point(540, 365), cv::Point(660, 365), cv::Scalar(168, 174, 180), 2, cv::LINE_AA);
    cv::rectangle(m_originalMat, cv::Rect(578, 356, 44, 18), cv::Scalar(38, 38, 42), cv::FILLED);
    cv::rectangle(m_originalMat, cv::Rect(611, 356, 7, 18), cv::Scalar(215, 220, 225), cv::FILLED);

    m_currentImagePath = "DEMO_SYNTHETIC_BOARD";
    m_annotatedMat = m_originalMat.clone();
    m_manualCorners.clear();
    invalidateCalibration();
    m_boardDetected = true;
    m_detectedBoardRect = QRect(0, 0, m_originalMat.cols, m_originalMat.rows);
    m_detectedBoardQuad = {
        cv::Point2f(0.0f, 0.0f),
        cv::Point2f(static_cast<float>(m_originalMat.cols - 1), 0.0f),
        cv::Point2f(static_cast<float>(m_originalMat.cols - 1), static_cast<float>(m_originalMat.rows - 1)),
        cv::Point2f(0.0f, static_cast<float>(m_originalMat.rows - 1))
    };
}

bool ProtoboardAnalyzer::detectProtoboardByHoleGrid(cv::Rect& outBoardRect,
                                                    std::vector<cv::Point2f>& outQuad) const
{
    if (m_originalMat.empty()) {
        return false;
    }

    const int origW = m_originalMat.cols;
    const int origH = m_originalMat.rows;

    // Calibración geométrica real (contorno detectado o esquinas manuales del usuario): si la
    // grilla se ajustó a los agujeros, su contorno es la región más precisa de la placa.
    {
        const BoardCalibration& cal = boardCalibration();
        if (cal.valid && cal.lattice.valid && cal.quad.size() == 4) {
            const cv::Rect r = cv::boundingRect(cal.quad) & cv::Rect(0, 0, origW, origH);
            if (r.area() > 0) {
                outBoardRect = r;
                outQuad = cal.quad;
                return true;
            }
        }
    }

    const int workW = 800;
    const int workH = std::max(200, static_cast<int>(std::round(static_cast<double>(origH) * workW / origW)));

    cv::Mat workBgr, gray;
    cv::resize(m_originalMat, workBgr, cv::Size(workW, workH), 0, 0, cv::INTER_AREA);
    cv::cvtColor(workBgr, gray, cv::COLOR_BGR2GRAY);

    // Detectar cavidades oscuras regulares de inserción (firma física única de una protoboard)
    cv::Mat blackhat, binHoles;
    cv::Mat bhKernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(11, 11));
    cv::morphologyEx(gray, blackhat, cv::MORPH_BLACKHAT, bhKernel);

    cv::Mat holeMask = cv::Mat::zeros(workH, workW, CV_8UC1);
    std::vector<cv::Point> validCentroids;

    for (int bhThresh : {26, 14}) {
        cv::threshold(blackhat, binHoles, bhThresh, 255, cv::THRESH_BINARY);
        std::vector<std::vector<cv::Point>> holeContours;
        cv::findContours(binHoles, holeContours, cv::RETR_LIST, cv::CHAIN_APPROX_SIMPLE);

        holeMask.setTo(cv::Scalar(0));
        validCentroids.clear();
        validCentroids.reserve(holeContours.size());

        for (const auto& hc : holeContours) {
            double area = cv::contourArea(hc);
            cv::Rect r = cv::boundingRect(hc);
            double aspect = static_cast<double>(r.width) / std::max(1, r.height);
            if (area >= 4.0 && area <= 150.0 && aspect >= 0.42 && aspect <= 2.35) {
                cv::Point center(r.x + r.width / 2, r.y + r.height / 2);
                validCentroids.push_back(center);
                cv::circle(holeMask, center, 6, cv::Scalar(255), cv::FILLED);
            }
        }
        if (validCentroids.size() >= 25) {
            break;
        }
    }

    if (validCentroids.size() < 25) {
        return false;
    }

    // Agrupar la matriz periódica de agujeros en una sola región conexa de placa
    cv::Mat clusterK = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(56, 46));
    cv::Mat clustered;
    cv::morphologyEx(holeMask, clustered, cv::MORPH_CLOSE, clusterK);
    cv::dilate(clustered, clustered, cv::getStructuringElement(cv::MORPH_RECT, cv::Size(18, 18)));

    std::vector<std::vector<cv::Point>> regionContours;
    cv::findContours(clustered, regionContours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

    int bestClusterIdx = -1;
    int maxHolesInCluster = 0;
    cv::Rect bestWorkRect;

    for (size_t i = 0; i < regionContours.size(); ++i) {
        cv::Rect candRect = cv::boundingRect(regionContours[i]);
        int count = 0;
        for (const auto& pt : validCentroids) {
            if (candRect.contains(pt)) {
                ++count;
            }
        }
        if (count > maxHolesInCluster) {
            maxHolesInCluster = count;
            bestClusterIdx = static_cast<int>(i);
            bestWorkRect = candRect;
        }
    }

    if (bestClusterIdx < 0 || maxHolesInCluster < 25) {
        return false;
    }

    // Expandir margen plástico exterior de la protoboard alrededor de la grilla de agujeros
    const int padX = static_cast<int>(std::round(bestWorkRect.width * 0.055));
    const int padY = static_cast<int>(std::round(bestWorkRect.height * 0.085));
    int wx1 = std::max(0, bestWorkRect.x - padX);
    int wy1 = std::max(0, bestWorkRect.y - padY);
    int wx2 = std::min(workW, bestWorkRect.x + bestWorkRect.width + padX);
    int wy2 = std::min(workH, bestWorkRect.y + bestWorkRect.height + padY);

    const double sx = static_cast<double>(origW) / workW;
    const double sy = static_cast<double>(origH) / workH;

    int ox1 = std::clamp(static_cast<int>(std::round(wx1 * sx)), 0, origW - 1);
    int oy1 = std::clamp(static_cast<int>(std::round(wy1 * sy)), 0, origH - 1);
    int ox2 = std::clamp(static_cast<int>(std::round(wx2 * sx)), ox1 + 20, origW);
    int oy2 = std::clamp(static_cast<int>(std::round(wy2 * sy)), oy1 + 20, origH);

    outBoardRect = cv::Rect(ox1, oy1, ox2 - ox1, oy2 - oy1);

    cv::RotatedRect rotRect = cv::minAreaRect(regionContours[bestClusterIdx]);
    cv::Point2f rPts[4];
    rotRect.points(rPts);
    std::vector<cv::Point2f> scaledPts;
    for (int k = 0; k < 4; ++k) {
        float px = std::clamp(static_cast<float>(rPts[k].x * sx), 0.0f, static_cast<float>(origW - 1));
        float py = std::clamp(static_cast<float>(rPts[k].y * sy), 0.0f, static_cast<float>(origH - 1));
        scaledPts.emplace_back(px, py);
    }
    outQuad = orderQuadCorners(scaledPts);
    return true;
}

bool ProtoboardAnalyzer::isComponentInsideProtoboard(const cv::Rect& compBox,
                                                     const QString& className,
                                                     const std::vector<cv::Rect>& detectedLegs) const
{
    if (!m_boardDetected || m_detectedBoardRect.isEmpty() || m_originalMat.empty()) {
        return false;
    }

    const int origW = m_originalMat.cols;
    const int origH = m_originalMat.rows;
    const cv::Rect boardRect(
        m_detectedBoardRect.x(),
        m_detectedBoardRect.y(),
        m_detectedBoardRect.width(),
        m_detectedBoardRect.height()
    );

    const QString lowerCls = className.toLower();
    const bool isJumper = (lowerCls.contains("jumper") || lowerCls.contains("cable") ||
                           lowerCls.contains("puente") || lowerCls.contains("line_area") ||
                           lowerCls.contains("line area"));
    const bool isTall3D = (lowerCls.contains("capacitor") || lowerCls.contains("condensador") ||
                           lowerCls.contains("led") || lowerCls.contains("potentiometer") ||
                           lowerCls.contains("potenciometro") || lowerCls.contains("potenciómetro") ||
                           lowerCls.contains("buzzer") || lowerCls.contains("zumbador"));

    // 1. Descartar objetos cortados por el borde exterior de la imagen (ej. cables de fuente externos)
    const int edgeMargin = std::max(3, std::min(origW, origH) / 180);
    const bool touchesImgLeft   = (compBox.x <= edgeMargin);
    const bool touchesImgTop    = (compBox.y <= edgeMargin);
    const bool touchesImgRight  = (compBox.x + compBox.width >= origW - edgeMargin);
    const bool touchesImgBottom = (compBox.y + compBox.height >= origH - edgeMargin);
    const bool touchesAnyImgEdge = (touchesImgLeft || touchesImgTop || touchesImgRight || touchesImgBottom);

    if (touchesImgLeft && boardRect.x > edgeMargin * 5) return false;
    if (touchesImgTop && boardRect.y > edgeMargin * 5) return false;
    if (touchesImgRight && (boardRect.x + boardRect.width) < (origW - edgeMargin * 5)) return false;
    if (touchesImgBottom && (boardRect.y + boardRect.height) < (origH - edgeMargin * 5)) return false;

    const int tolX = std::max(6, boardRect.width / 45);
    const int tolY = std::max(6, boardRect.height / 35);
    const cv::Rect paddedBoard(
        std::max(0, boardRect.x - tolX),
        std::max(0, boardRect.y - tolY),
        std::min(origW - std::max(0, boardRect.x - tolX), boardRect.width + 2 * tolX),
        std::min(origH - std::max(0, boardRect.y - tolY), boardRect.height + 2 * tolY)
    );

    const double compArea = std::max(1.0, static_cast<double>(compBox.area()));
    const double interArea = static_cast<double>((compBox & paddedBoard).area());
    const double overlapFrac = interArea / compArea;

    if (touchesAnyImgEdge && (isJumper || overlapFrac < 0.75)) {
        return false;
    }

    // 2. Verificar patas metálicas (Component Leg) asociadas al cuerpo del componente
    const int legPad = std::max(8, std::min(origW, origH) / 55);
    const cv::Rect legSearchBox(
        std::max(0, compBox.x - legPad),
        std::max(0, compBox.y - legPad),
        std::min(origW - std::max(0, compBox.x - legPad), compBox.width + 2 * legPad),
        std::min(origH - std::max(0, compBox.y - legPad), compBox.height + 2 * legPad)
    );

    int legsInsideBoard = 0;
    int legsOutsideBoard = 0;
    for (const auto& leg : detectedLegs) {
        if ((leg & legSearchBox).area() > 0) {
            const double legInBoard = static_cast<double>((leg & paddedBoard).area()) / std::max(1, leg.area());
            if (legInBoard >= 0.35) {
                ++legsInsideBoard;
            } else {
                ++legsOutsideBoard;
            }
        }
    }

    // Si tiene patas detectadas y todas están fuera de la protoboard (ej. diodo suelto en la mesa), descartar
    if (legsInsideBoard == 0 && legsOutsideBoard > 0 && overlapFrac < 0.45) {
        return false;
    }

    const cv::Point centerPt(compBox.x + compBox.width / 2, compBox.y + compBox.height / 2);
    const cv::Point basePt(compBox.x + compBox.width / 2,
                           compBox.y + compBox.height - std::max(2, compBox.height / 8));

    if (isJumper) {
        // Cables puente deben permanecer mayoritariamente dentro de la protoboard
        return (overlapFrac >= 0.50 && (paddedBoard.contains(centerPt) || legsInsideBoard >= 2));
    }

    if (isTall3D) {
        // Condensadores electrolíticos altos o LEDs pueden sobresalir arriba en perspectiva 3D,
        // pero su base o sus patas deben insertar dentro de la protoboard
        if (paddedBoard.contains(centerPt) && overlapFrac >= 0.35) {
            return true;
        }
        if (paddedBoard.contains(basePt) && overlapFrac >= 0.14) {
            return true;
        }
        if (legsInsideBoard >= 1 && overlapFrac >= 0.08 &&
            centerPt.x >= paddedBoard.x && centerPt.x <= (paddedBoard.x + paddedBoard.width)) {
            return true;
        }
        return false;
    }

    // Resistencias, Diodos e ICs planos montados sobre la protoboard
    if (paddedBoard.contains(centerPt) && overlapFrac >= 0.40) {
        return true;
    }
    if (legsInsideBoard >= 1 && overlapFrac >= 0.20) {
        return true;
    }
    return false;
}

QString ProtoboardAnalyzer::mapBoardPointToGridPin(int x, int y, int imgW, int imgH) const
{
    // 1. Grilla real ajustada a los agujeros detectados (homografía + agujero más cercano)
    if (!m_originalMat.empty() && imgW == m_originalMat.cols && imgH == m_originalMat.rows) {
        const BoardCalibration& cal = boardCalibration();
        if (cal.valid && cal.lattice.valid) {
            const LatticeHit hit = cal.mapImagePoint(cv::Point2f(static_cast<float>(x), static_cast<float>(y)));
            if (hit.valid) {
                return QString::fromStdString(hit.hole);
            }
        }
    }

    // 2. Respaldo: rectángulo de la placa estirado al modelo canónico 800x500
    if (!m_boardDetected || m_detectedBoardRect.isEmpty()) {
        return mapPointToGridPin(x, y, imgW, imgH);
    }

    const double bx = m_detectedBoardRect.x();
    const double by = m_detectedBoardRect.y();
    const double bw = std::max(1, m_detectedBoardRect.width());
    const double bh = std::max(1, m_detectedBoardRect.height());

    // Si es el tablero sintético de demostración, mantener su mapeo directo de 35 columnas
    if (m_currentImagePath == "DEMO_SYNTHETIC_BOARD") {
        return mapPointToGridPin(x, y, imgW, imgH);
    }

    // Respaldo geométrico adaptado al estándar comercial de protoboards (11, 17, 30 o 63 columnas)
    const double longSide = std::max(bw, bh);
    const double shortSide = std::max(1.0, std::min(bw, bh));
    const double boardAspect = longSide / shortSide;

    int stdCols = 30;
    bool hasPowerBuses = true;
    if (boardAspect < 1.15) {
        stdCols = 11;
        hasPowerBuses = false;
    } else if (boardAspect < 1.95) {
        stdCols = 17;
        hasPowerBuses = false;
    } else if (boardAspect < 3.60) {
        stdCols = 30;
        hasPowerBuses = true;
    } else {
        stdCols = 63;
        hasPowerBuses = true;
    }

    double relAlong = (bw >= bh) ? ((x - bx) / bw) : ((y - by) / bh);
    double relAcross = (bw >= bh) ? ((y - by) / bh) : ((x - bx) / bw);
    relAlong = std::clamp((relAlong - 0.045) / 0.91, 0.0, 1.0);
    relAcross = std::clamp(relAcross, 0.0, 1.0);

    const int col = std::clamp(static_cast<int>(std::round(relAlong * (stdCols - 1))) + 1, 1, stdCols);

    if (hasPowerBuses) {
        if (relAcross < 0.18) {
            return (relAcross < 0.115) ? "BUS+ (Sup)" : "BUS- (Sup)";
        }
        if (relAcross > 0.82) {
            return (relAcross < 0.885) ? "BUS+ (Inf)" : "BUS- (Inf)";
        }
        if (relAcross < 0.50) {
            static const char rowsTop[] = {'A', 'B', 'C', 'D', 'E'};
            const int rIdx = std::clamp(static_cast<int>(std::round(((relAcross - 0.22) / 0.24) * 4.0)), 0, 4);
            return QString("%1%2").arg(rowsTop[rIdx]).arg(col);
        }
        static const char rowsBot[] = {'F', 'G', 'H', 'I', 'J'};
        const int rIdx = std::clamp(static_cast<int>(std::round(((relAcross - 0.54) / 0.24) * 4.0)), 0, 4);
        return QString("%1%2").arg(rowsBot[rIdx]).arg(col);
    } else {
        if (relAcross < 0.50) {
            static const char rowsTop[] = {'A', 'B', 'C', 'D', 'E'};
            const int rIdx = std::clamp(static_cast<int>(std::round(((relAcross - 0.08) / 0.36) * 4.0)), 0, 4);
            return QString("%1%2").arg(rowsTop[rIdx]).arg(col);
        }
        static const char rowsBot[] = {'F', 'G', 'H', 'I', 'J'};
        const int rIdx = std::clamp(static_cast<int>(std::round(((relAcross - 0.56) / 0.36) * 4.0)), 0, 4);
        return QString("%1%2").arg(rowsBot[rIdx]).arg(col);
    }
}

QString ProtoboardAnalyzer::mapPointToGridPin(int x, int y, int imgW, int imgH)
{
    double normX = (imgW > 0) ? (static_cast<double>(x) * 800.0 / imgW) : x;
    double normY = (imgH > 0) ? (static_cast<double>(y) * 500.0 / imgH) : y;

    int col = std::clamp(static_cast<int>(std::round((normX - 60.0) / 20.0)) + 1, 1, 35);

    if (normY < 90.0) {
        return (normY < 62.0) ? "BUS+ (Sup)" : "BUS- (Sup)";
    }
    if (normY > 410.0) {
        return (normY < 439.0) ? "BUS+ (Inf)" : "BUS- (Inf)";
    }

    if (normY < 250.0) {
        const char rowsTop[] = {'A', 'B', 'C', 'D', 'E'};
        int rIdx = std::clamp(static_cast<int>(std::round((normY - 110.0) / 25.0)), 0, 4);
        return QString("%1%2").arg(rowsTop[rIdx]).arg(col);
    }

    const char rowsBot[] = {'F', 'G', 'H', 'I', 'J'};
    int rIdx = std::clamp(static_cast<int>(std::round((normY - 290.0) / 25.0)), 0, 4);
    return QString("%1%2").arg(rowsBot[rIdx]).arg(col);
}

QStringList ProtoboardAnalyzer::expandPinSpec(const QString& pinSpec)
{
    const QString trimmed = pinSpec.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }

    // Soportar rangos multi-pin de circuitos integrados DIP, ej: "E16..E19"
    static const QRegularExpression reRange(R"(^([A-Ja-j])(\d{1,2})\.\.([A-Ja-j])?(\d{1,2})$)");
    QRegularExpressionMatch m = reRange.match(trimmed);
    if (m.hasMatch()) {
        const QString rowChar = m.captured(1).toUpper();
        int cStart = m.captured(2).toInt();
        int cEnd = m.captured(4).toInt();
        if (cStart > cEnd) {
            std::swap(cStart, cEnd);
        }
        cEnd = std::min(cEnd, cStart + 15);
        QStringList expanded;
        for (int c = cStart; c <= cEnd; ++c) {
            expanded.append(QString("%1%2").arg(rowChar).arg(c));
        }
        return expanded;
    }

    return {trimmed};
}

QString ProtoboardAnalyzer::electricalNodeKey(const QString& pin)
{
    const QString trimmed = pin.trimmed();
    if (trimmed.isEmpty()) {
        return QString();
    }
    if (trimmed.startsWith("BUS", Qt::CaseInsensitive) ||
        trimmed.startsWith("TOP_COL_", Qt::CaseInsensitive) ||
        trimmed.startsWith("BOT_COL_", Qt::CaseInsensitive) ||
        trimmed.startsWith("COL_", Qt::CaseInsensitive)) {
        return trimmed.toUpper();
    }

    // Rango de pines IC: ej. "E16..E19" -> "TOP_COL_16..19"
    static const QRegularExpression reRange(R"(^([A-Ja-j])(\d{1,2})\.\.([A-Ja-j])?(\d{1,2})$)");
    QRegularExpressionMatch mr = reRange.match(trimmed);
    if (mr.hasMatch()) {
        QChar rowLetter = mr.captured(1)[0].toUpper();
        bool isTop = (rowLetter >= 'A' && rowLetter <= 'E');
        return QString("%1_COL_%2..%3").arg(isTop ? "TOP" : "BOT", mr.captured(2), mr.captured(4));
    }

    // Pin estándar de grilla: ej. "C11", "F24"
    static const QRegularExpression rePin(R"(^([A-Ja-j])(\d{1,2})$)");
    QRegularExpressionMatch mp = rePin.match(trimmed);
    if (mp.hasMatch()) {
        QChar rowLetter = mp.captured(1)[0].toUpper();
        QString colNum = QString::number(mp.captured(2).toInt());
        bool isTopHalf = (rowLetter >= 'A' && rowLetter <= 'E');
        return QString("%1_COL_%2").arg(isTopHalf ? "TOP" : "BOT", colNum);
    }

    // Consulta numérica pura de columna: ej. "11" -> "COL_11"
    static const QRegularExpression rePureCol(R"(^\d{1,2}$)");
    if (rePureCol.match(trimmed).hasMatch()) {
        return QString("COL_%1").arg(trimmed.toInt());
    }

    return trimmed.toUpper();
}

QString ProtoboardAnalyzer::describeElectricalNode(const QString& nodeKey)
{
    if (nodeKey.startsWith("BUS+", Qt::CaseInsensitive)) {
        return QString("Riel de Alimentación Positivo (%1)").arg(nodeKey);
    }
    if (nodeKey.startsWith("BUS-", Qt::CaseInsensitive)) {
        return QString("Riel de Tierra / GND (%1)").arg(nodeKey);
    }
    if (nodeKey.startsWith("TOP_COL_")) {
        QString col = nodeKey.mid(8);
        return QString("Pista Sup. Columna %1 [A%1..E%1]").arg(col);
    }
    if (nodeKey.startsWith("BOT_COL_")) {
        QString col = nodeKey.mid(8);
        return QString("Pista Inf. Columna %1 [F%1..J%1]").arg(col);
    }
    return nodeKey;
}

QVector<NodeTopologyRecord> ProtoboardAnalyzer::buildNodeTopology(const QVector<ComponentRecord>& components)
{
    QMap<QString, NodeTopologyRecord> nodeMap;

    auto registerPinList = [&](const ComponentRecord& comp, int fallbackIdx,
                               const QStringList& pins, const QString& sideLabel) {
        for (const QString& rawPin : pins) {
            const QString cleanPin = rawPin.trimmed();
            if (cleanPin.isEmpty()) {
                continue;
            }
            const QString key = electricalNodeKey(cleanPin);
            if (key.isEmpty()) {
                continue;
            }

            NodeTopologyRecord& node = nodeMap[key];
            if (node.nodeKey.isEmpty()) {
                node.nodeKey = key;
                node.displayName = describeElectricalNode(key);
                node.isPowerBus = key.startsWith("BUS", Qt::CaseInsensitive);
            }

            NodeTerminalRef term;
            term.componentId = (comp.id > 0) ? comp.id : fallbackIdx;
            term.componentLabel = comp.label;
            term.componentType = comp.type;
            term.pinName = cleanPin;
            term.terminalSide = sideLabel;

            node.terminals.append(term);
            node.degree = node.terminals.size();

            if (!node.occupiedPins.contains(cleanPin)) {
                node.occupiedPins.append(cleanPin);
            }
            if (!node.connectedLabels.contains(comp.label)) {
                node.connectedLabels.append(comp.label);
            }
        }
    };

    for (int i = 0; i < components.size(); ++i) {
        const auto& comp = components[i];
        const int fallbackId = i + 1;
        const QStringList pinsA = expandPinSpec(comp.pinA);
        const QStringList pinsB = expandPinSpec(comp.pinB);

        const bool isMultiPinIC = (pinsA.size() > 1 || pinsB.size() > 1 ||
                                   isIntegratedCircuitType(comp.type));

        registerPinList(comp, fallbackId, pinsA, isMultiPinIC ? "DIP-Sup" : "PinA");
        registerPinList(comp, fallbackId, pinsB, isMultiPinIC ? "DIP-Inf" : "PinB");

        // Cortocircuito: componente de 2 terminales cuyos dos extremos caen en el mismo nodo eléctrico
        if (!isMultiPinIC && pinsA.size() == 1 && pinsB.size() == 1) {
            const QString keyA = electricalNodeKey(pinsA.first());
            const QString keyB = electricalNodeKey(pinsB.first());
            if (!keyA.isEmpty() && keyA == keyB && nodeMap.contains(keyA)) {
                nodeMap[keyA].hasShortCircuitWarning = true;
            }
        }
    }

    QVector<NodeTopologyRecord> list = nodeMap.values().toVector();
    std::sort(list.begin(), list.end(), [](const NodeTopologyRecord& a, const NodeTopologyRecord& b) {
        if (a.hasShortCircuitWarning != b.hasShortCircuitWarning) {
            return a.hasShortCircuitWarning; // Primero alertas críticas de corto
        }
        if (a.degree != b.degree) {
            return a.degree > b.degree;
        }
        return a.nodeKey < b.nodeKey;
    });
    return list;
}

void ProtoboardAnalyzer::assignComponentPins(ComponentRecord& comp, int imgW, int imgH,
                                             const std::vector<cv::Rect>& detectedLegs) const
{
    const QRect& box = comp.boundingBox;

    if (isIntegratedCircuitType(comp.type)) {
        // Con la grilla real: columnas cuyo eje cae dentro del cuerpo del IC (en la placa rectificada)
        if (!m_originalMat.empty() && imgW == m_originalMat.cols && imgH == m_originalMat.rows) {
            const BoardCalibration& cal = boardCalibration();
            if (cal.valid && cal.lattice.valid) {
                const HoleLattice& L = cal.lattice;
                const std::vector<cv::Point2f> corners = {
                    cv::Point2f(static_cast<float>(box.left()), static_cast<float>(box.top())),
                    cv::Point2f(static_cast<float>(box.right()), static_cast<float>(box.top())),
                    cv::Point2f(static_cast<float>(box.right()), static_cast<float>(box.bottom())),
                    cv::Point2f(static_cast<float>(box.left()), static_cast<float>(box.bottom()))};
                std::vector<cv::Point2f> rc;
                cv::perspectiveTransform(corners, rc, cal.H);
                const cv::Rect2f rr = cv::boundingRect(rc);
                const double margin = 0.2 * L.pitchX;
                int first = -1, last = -1, nearest = 0;
                double nearestD = 1e18;
                for (int c = 0; c < L.numCols; ++c) {
                    const double cx = 0.5 * (L.node(4, c).x + L.node(5, c).x);
                    if (cx >= rr.x + margin && cx <= rr.x + rr.width - margin) {
                        if (first < 0) first = c;
                        last = c;
                    }
                    const double d = std::abs(cx - (rr.x + rr.width * 0.5));
                    if (d < nearestD) {
                        nearestD = d;
                        nearest = c;
                    }
                }
                if (first < 0) first = last = nearest;
                if (first == last) {
                    comp.pinA = QString("E%1").arg(first + 1);
                    comp.pinB = QString("F%1").arg(first + 1);
                } else {
                    comp.pinA = QString("E%1..E%2").arg(first + 1).arg(last + 1);
                    comp.pinB = QString("F%1..F%2").arg(first + 1).arg(last + 1);
                }
                return;
            }
        }

        double normX1 = box.x() + 7;
        double normX2 = box.x() + box.width() - 7;
        if (m_boardDetected && !m_detectedBoardRect.isEmpty()) {
            const double bx = m_detectedBoardRect.x();
            const double bw = std::max(1, m_detectedBoardRect.width());
            if (bw >= 0.92 * imgW && bx <= 0.04 * imgW) {
                normX1 = (imgW > 0) ? (normX1 * 800.0 / imgW) : normX1;
                normX2 = (imgW > 0) ? (normX2 * 800.0 / imgW) : normX2;
            } else {
                normX1 = 36.0 + std::clamp((normX1 - bx) / bw, 0.0, 1.0) * 728.0;
                normX2 = 36.0 + std::clamp((normX2 - bx) / bw, 0.0, 1.0) * 728.0;
            }
        } else if (imgW > 0) {
            normX1 = normX1 * 800.0 / imgW;
            normX2 = normX2 * 800.0 / imgW;
        }

        int colStart = std::clamp(static_cast<int>(std::round((normX1 - 60.0) / 20.0)) + 1, 1, 35);
        int colEnd = std::clamp(static_cast<int>(std::round((normX2 - 60.0) / 20.0)) + 1, colStart, 35);

        if (colStart == colEnd) {
            comp.pinA = QString("E%1").arg(colStart);
            comp.pinB = QString("F%1").arg(colStart);
        } else {
            comp.pinA = QString("E%1..E%2").arg(colStart).arg(colEnd);
            comp.pinB = QString("F%1..F%2").arg(colStart).arg(colEnd);
        }
        return;
    }

    const int x = box.x();
    const int y = box.y();
    const int w = box.width();
    const int h = box.height();
    const cv::Rect cRect(x, y, w, h);
    const cv::Point2d bodyCenter(x + w * 0.5, y + h * 0.5);

    cv::Rect paddedBoard(0, 0, std::max(1, imgW), std::max(1, imgH));
    if (m_boardDetected && !m_detectedBoardRect.isEmpty()) {
        int tolX = std::max(6, m_detectedBoardRect.width() / 45);
        int tolY = std::max(6, m_detectedBoardRect.height() / 35);
        int px1 = std::max(0, m_detectedBoardRect.x() - tolX);
        int py1 = std::max(0, m_detectedBoardRect.y() - tolY);
        int px2 = std::min(imgW, m_detectedBoardRect.x() + m_detectedBoardRect.width() + tolX);
        int py2 = std::min(imgH, m_detectedBoardRect.y() + m_detectedBoardRect.height() + tolY);
        paddedBoard = cv::Rect(px1, py1, std::max(1, px2 - px1), std::max(1, py2 - py1));
    }

    // 1. Intentar localizar los puntos exactos de inserción mediante las patas detectadas (Component Leg)
    std::vector<cv::Point> legTips;
    if (!detectedLegs.empty()) {
        const int legPad = std::max(8, std::min(imgW, imgH) / 55);
        const cv::Rect searchRect(
            std::max(0, x - legPad),
            std::max(0, y - legPad),
            std::min(imgW - std::max(0, x - legPad), w + 2 * legPad),
            std::min(imgH - std::max(0, y - legPad), h + 2 * legPad)
        );

        for (const auto& leg : detectedLegs) {
            if ((leg & searchRect).area() <= 0) {
                continue;
            }
            // Evaluar candidatos en los extremos del recuadro de la pata y elegir el más alejado del cuerpo
            const int inX = std::min(3, std::max(1, leg.width / 6));
            const int inY = std::min(3, std::max(1, leg.height / 6));
            const std::vector<cv::Point> candidates = {
                cv::Point(leg.x + inX, leg.y + leg.height / 2),
                cv::Point(leg.x + leg.width - inX, leg.y + leg.height / 2),
                cv::Point(leg.x + leg.width / 2, leg.y + inY),
                cv::Point(leg.x + leg.width / 2, leg.y + leg.height - inY),
                cv::Point(leg.x + inX, leg.y + inY),
                cv::Point(leg.x + leg.width - inX, leg.y + leg.height - inY),
                cv::Point(leg.x + leg.width - inX, leg.y + inY),
                cv::Point(leg.x + inX, leg.y + leg.height - inY)
            };

            double bestDist2 = -1.0;
            cv::Point bestTip(leg.x + leg.width / 2, leg.y + leg.height / 2);
            for (const auto& pt : candidates) {
                if (!paddedBoard.contains(pt)) {
                    continue;
                }
                double dx = pt.x - bodyCenter.x;
                double dy = pt.y - bodyCenter.y;
                double d2 = dx * dx + dy * dy;
                if (d2 > bestDist2) {
                    bestDist2 = d2;
                    bestTip = pt;
                }
            }
            if (bestDist2 >= 0.0) {
                legTips.push_back(bestTip);
            }
        }
    }

    cv::Point termA, termB;
    bool assignedFromLegs = false;

    if (legTips.size() >= 2) {
        double maxSep2 = -1.0;
        size_t bestI = 0, bestJ = 1;
        for (size_t i = 0; i < legTips.size(); ++i) {
            for (size_t j = i + 1; j < legTips.size(); ++j) {
                double dx = legTips[i].x - legTips[j].x;
                double dy = legTips[i].y - legTips[j].y;
                double sep2 = dx * dx + dy * dy;
                if (sep2 > maxSep2) {
                    maxSep2 = sep2;
                    bestI = i;
                    bestJ = j;
                }
            }
        }
        if (maxSep2 >= 36.0) {
            termA = legTips[bestI];
            termB = legTips[bestJ];
            if (termA.x > termB.x || (std::abs(termA.x - termB.x) <= 4 && termA.y > termB.y)) {
                std::swap(termA, termB);
            }
            assignedFromLegs = true;
        }
    }

    if (!assignedFromLegs) {
        cv::Rect validBox = (cRect & paddedBoard).area() > 0 ? (cRect & paddedBoard) : cRect;
        const bool isTallProtruding = (m_boardDetected && !m_detectedBoardRect.isEmpty() &&
                                       y < m_detectedBoardRect.y() &&
                                       (comp.type.startsWith("Condensador") || comp.type == "LED"));
        if (isTallProtruding) {
            // Componente cilíndrico alto en perspectiva 3D: los terminales insertan en su base inferior
            int baseY = std::min(paddedBoard.y + paddedBoard.height - 2, y + h - std::max(2, h / 14));
            termA = cv::Point(validBox.x + std::max(2, validBox.width / 3), baseY);
            termB = cv::Point(validBox.x + validBox.width - std::max(2, validBox.width / 3), baseY);
        } else if (validBox.height > static_cast<int>(validBox.width * 1.28)) {
            int marginY = std::min(5, std::max(1, validBox.height / 12));
            termA = cv::Point(validBox.x + validBox.width / 2, validBox.y + marginY);
            termB = cv::Point(validBox.x + validBox.width / 2, validBox.y + validBox.height - marginY);
        } else {
            int marginX = std::min(5, std::max(1, validBox.width / 14));
            termA = cv::Point(validBox.x + marginX, validBox.y + validBox.height / 2);
            termB = cv::Point(validBox.x + validBox.width - marginX, validBox.y + validBox.height / 2);
        }
    }

    comp.pinA = mapBoardPointToGridPin(termA.x, termA.y, imgW, imgH);
    comp.pinB = mapBoardPointToGridPin(termB.x, termB.y, imgW, imgH);
}

bool ProtoboardAnalyzer::analyzeWithOnnxModel(int boxId, int photoId, AnalysisResult& outResult)
{
    if (!m_onnxLoaded && !loadOnnxModel()) {
        return false;
    }

    const int origW = m_originalMat.cols;
    const int origH = m_originalMat.rows;
    const int inputSize = 640;

    // Preprocesamiento Letterbox 640x640 preservando relación de aspecto
    const double scale = std::min(static_cast<double>(inputSize) / origW,
                                  static_cast<double>(inputSize) / origH);
    const int newW = static_cast<int>(std::round(origW * scale));
    const int newH = static_cast<int>(std::round(origH * scale));
    const int padX = (inputSize - newW) / 2;
    const int padY = (inputSize - newH) / 2;

    cv::Mat resized;
    cv::resize(m_originalMat, resized, cv::Size(newW, newH), 0, 0, cv::INTER_LINEAR);

    cv::Mat letterboxed(inputSize, inputSize, CV_8UC3, cv::Scalar(114, 114, 114));
    resized.copyTo(letterboxed(cv::Rect(padX, padY, newW, newH)));

    const float auxFloor = 0.18f; // Umbral auxiliar para detectar Breadboard y Component Leg con robustez
    const float compFloor = static_cast<float>(m_confidenceThreshold);

    std::vector<cv::Rect> boardCandBoxes;
    std::vector<float> boardCandScores;

    std::vector<cv::Rect> legCandBoxes;
    std::vector<float> legCandScores;

    std::vector<cv::Rect> rawBoxes;
    std::vector<float> rawScores;
    std::vector<int> rawClassIds;
    QStringList activeNames = !m_onnxClassNames.isEmpty() ? m_onnxClassNames : m_classNames;
    bool usedOrtFallback = false;

    cv::Mat outTensor;
    bool dnnSuccess = false;
    if (!m_onnxNet.empty()) {
        try {
            cv::Mat blob = cv::dnn::blobFromImage(
                letterboxed, 1.0 / 255.0, cv::Size(inputSize, inputSize), cv::Scalar(), true, false, CV_32F
            );
            m_onnxNet.setInput(blob);
            outTensor = m_onnxNet.forward();
            dnnSuccess = !outTensor.empty();
        } catch (const cv::Exception&) {
            dnnSuccess = false;
        }
    }

    if (dnnSuccess) {
        cv::Mat detMat;
        if (outTensor.dims == 3) {
            int d1 = outTensor.size[1];
            int d2 = outTensor.size[2];
            cv::Mat raw(d1, d2, CV_32F, outTensor.ptr<float>());
            if (d1 < d2) {
                cv::transpose(raw, detMat); // [8400, 4 + nc]
            } else {
                detMat = raw.clone();
            }
        } else if (outTensor.dims == 2) {
            if (outTensor.rows < outTensor.cols) {
                cv::transpose(outTensor, detMat);
            } else {
                detMat = outTensor;
            }
        }

        const int numCols = detMat.cols;
        if (numCols >= 5) {
            const int numClasses = numCols - 4;
            if (m_onnxClassNames.size() == numClasses) {
                activeNames = m_onnxClassNames;
            } else if (m_classNames.size() == numClasses) {
                activeNames = m_classNames;
            }

            QSet<int> breadboardClassIds;
            QSet<int> legClassIds;
            for (int c = 0; c < activeNames.size(); ++c) {
                if (isBreadboardClassName(activeNames[c])) {
                    breadboardClassIds.insert(c);
                } else if (isLegClassName(activeNames[c])) {
                    legClassIds.insert(c);
                }
            }

            auto decodeBox = [&](const float* rowPtr) -> cv::Rect {
                float cx = rowPtr[0];
                float cy = rowPtr[1];
                float bw = rowPtr[2];
                float bh = rowPtr[3];
                if (cx <= 2.0f && cy <= 2.0f && bw <= 2.0f && bh <= 2.0f) {
                    cx *= inputSize;
                    cy *= inputSize;
                    bw *= inputSize;
                    bh *= inputSize;
                }
                double x1 = (cx - bw * 0.5 - padX) / scale;
                double y1 = (cy - bh * 0.5 - padY) / scale;
                double x2 = (cx + bw * 0.5 - padX) / scale;
                double y2 = (cy + bh * 0.5 - padY) / scale;

                int ix1 = std::clamp(static_cast<int>(std::round(x1)), 0, origW - 1);
                int iy1 = std::clamp(static_cast<int>(std::round(y1)), 0, origH - 1);
                int ix2 = std::clamp(static_cast<int>(std::round(x2)), ix1 + 4, origW);
                int iy2 = std::clamp(static_cast<int>(std::round(y2)), iy1 + 4, origH);
                return cv::Rect(ix1, iy1, ix2 - ix1, iy2 - iy1);
            };

            for (int r = 0; r < detMat.rows; ++r) {
                const float* rowPtr = detMat.ptr<float>(r);
                int bestClass = 0;
                float bestScore = rowPtr[4];
                for (int c = 1; c < numClasses; ++c) {
                    if (rowPtr[4 + c] > bestScore) {
                        bestScore = rowPtr[4 + c];
                        bestClass = c;
                    }
                }

                if (breadboardClassIds.contains(bestClass)) {
                    if (bestScore >= auxFloor) {
                        boardCandBoxes.push_back(decodeBox(rowPtr));
                        boardCandScores.push_back(bestScore);
                    }
                    continue;
                }

                if (legClassIds.contains(bestClass)) {
                    if (bestScore >= auxFloor) {
                        legCandBoxes.push_back(decodeBox(rowPtr));
                        legCandScores.push_back(bestScore);
                    }
                    continue;
                }

                if (bestScore < compFloor) {
                    continue;
                }

                rawBoxes.push_back(decodeBox(rowPtr));
                rawScores.push_back(bestScore);
                rawClassIds.push_back(bestClass);
            }
        } else {
            dnnSuccess = false;
        }
    }

    // Fallback automático con Python + ONNX Runtime cuando OpenCV 4.6.0 falla en Linux/WSL
    if (!dnnSuccess) {
        const QStringList scriptCandidates = {
#ifdef PDI_SOURCE_DIR
            QStringLiteral(PDI_SOURCE_DIR) + "/scripts/infer_onnx.py",
#endif
            QDir::currentPath() + "/scripts/infer_onnx.py",
            QDir::currentPath() + "/../scripts/infer_onnx.py",
            QDir::currentPath() + "/../../scripts/infer_onnx.py",
            QCoreApplication::applicationDirPath() + "/scripts/infer_onnx.py",
            QCoreApplication::applicationDirPath() + "/../scripts/infer_onnx.py",
            QCoreApplication::applicationDirPath() + "/../../scripts/infer_onnx.py"
        };
        QString scriptPath;
        for (const QString& cand : scriptCandidates) {
            if (QFileInfo::exists(cand)) {
                scriptPath = QFileInfo(cand).absoluteFilePath();
                break;
            }
        }
        if (scriptPath.isEmpty() || m_onnxModelPath.isEmpty()) {
            return false;
        }

        QString imgForInfer = m_currentImagePath;
        if (imgForInfer.isEmpty() || !QFileInfo::exists(imgForInfer)) {
            imgForInfer = QDir::tempPath() + "/pdi_onnx_input.png";
            cv::imwrite(imgForInfer.toStdString(), m_originalMat);
        }

        QProcess proc;
        const float minReqConf = std::min(auxFloor, compFloor);
        const QStringList args = {
            scriptPath,
            m_onnxModelPath,
            imgForInfer,
            QString::number(minReqConf, 'f', 2),
            QString::number(m_nmsThreshold, 'f', 2)
        };
        proc.start("python3", args);
        if (!proc.waitForStarted(3000)) {
            proc.start("python", args);
            if (!proc.waitForStarted(3000)) {
                return false;
            }
        }
        proc.waitForFinished(30000);
        if (proc.exitCode() != 0) {
            const QString errOut = QString::fromUtf8(proc.readAllStandardError()).trimmed();
            qWarning("Error en scripts/infer_onnx.py: %s", qPrintable(errOut));
            return false;
        }

        usedOrtFallback = true;
        const QString stdOut = QString::fromUtf8(proc.readAllStandardOutput());
        const QStringList lines = stdOut.split('\n', Qt::SkipEmptyParts);
        for (const QString& rawLine : lines) {
            const QString line = rawLine.trimmed();
            if (line.startsWith("CLASSES ")) {
                const QStringList parsed = line.mid(8).split('|', Qt::KeepEmptyParts);
                if (!parsed.isEmpty()) {
                    activeNames = parsed;
                    m_onnxClassNames = parsed;
                }
                continue;
            }
            if (!line.startsWith("DET ")) {
                continue;
            }
            const QStringList parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
            if (parts.size() < 8) {
                continue;
            }
            const int cid = parts[1].toInt();
            QString cname = parts[2];
            cname.replace('_', ' ');
            const float score = parts[3].toFloat();
            const int bx = std::clamp(parts[4].toInt(), 0, origW - 1);
            const int by = std::clamp(parts[5].toInt(), 0, origH - 1);
            const int bw = std::clamp(parts[6].toInt(), 4, origW - bx);
            const int bh = std::clamp(parts[7].toInt(), 4, origH - by);
            const cv::Rect rect(bx, by, bw, bh);

            if (isBreadboardClassName(cname)) {
                if (score >= auxFloor) {
                    boardCandBoxes.push_back(rect);
                    boardCandScores.push_back(score);
                }
            } else if (isLegClassName(cname)) {
                if (score >= auxFloor) {
                    legCandBoxes.push_back(rect);
                    legCandScores.push_back(score);
                }
            } else if (score >= compFloor) {
                rawBoxes.push_back(rect);
                rawScores.push_back(score);
                rawClassIds.push_back(cid);
            }
        }
    }

    // 1. Determinar región exacta de la Protoboard (Breadboard ONNX -> respaldo por grilla de agujeros)
    m_boardDetected = false;
    m_detectedBoardRect = QRect();
    m_detectedBoardQuad.clear();

    std::vector<int> keepBoards;
    if (!boardCandBoxes.empty()) {
        cv::dnn::NMSBoxes(boardCandBoxes, boardCandScores, auxFloor, 0.45f, keepBoards);
    }

    const double minValidBoardArea = static_cast<double>(origW) * origH * 0.04;
    cv::Rect mergedBoardRect;
    bool foundOnnxBoard = false;

    for (int bIdx : keepBoards) {
        const cv::Rect& cand = boardCandBoxes[bIdx];
        if (cand.area() < minValidBoardArea) {
            continue;
        }
        mergedBoardRect = cand;
        foundOnnxBoard = true;
        break; // Tomar la detección principal de mayor confianza
    }

    cv::Rect holeGridRect;
    std::vector<cv::Point2f> holeGridQuad;
    const bool foundHoleGrid = detectProtoboardByHoleGrid(holeGridRect, holeGridQuad);

    if (foundOnnxBoard) {
        // Si la grilla física de agujeros delimita con mayor ajuste una caja ONNX que se extendió al fondo/cables, refinarla
        if (foundHoleGrid && holeGridRect.area() > minValidBoardArea) {
            const double interWithHoles = static_cast<double>((mergedBoardRect & holeGridRect).area());
            if (interWithHoles >= 0.65 * holeGridRect.area() &&
                mergedBoardRect.height > static_cast<int>(holeGridRect.height * 1.28)) {
                int rx1 = std::max(mergedBoardRect.x, holeGridRect.x - holeGridRect.width / 25);
                int ry1 = std::max(mergedBoardRect.y, holeGridRect.y - holeGridRect.height / 18);
                int rx2 = std::min(mergedBoardRect.x + mergedBoardRect.width,
                                   holeGridRect.x + holeGridRect.width + holeGridRect.width / 25);
                int ry2 = std::min(mergedBoardRect.y + mergedBoardRect.height,
                                   holeGridRect.y + holeGridRect.height + holeGridRect.height / 18);
                if (rx2 > rx1 + 20 && ry2 > ry1 + 20) {
                    mergedBoardRect = cv::Rect(rx1, ry1, rx2 - rx1, ry2 - ry1);
                }
            }
        }

        m_boardDetected = true;
        m_detectedBoardRect = QRect(mergedBoardRect.x, mergedBoardRect.y,
                                    mergedBoardRect.width, mergedBoardRect.height);
        m_detectedBoardQuad = {
            cv::Point2f(static_cast<float>(mergedBoardRect.x), static_cast<float>(mergedBoardRect.y)),
            cv::Point2f(static_cast<float>(mergedBoardRect.x + mergedBoardRect.width), static_cast<float>(mergedBoardRect.y)),
            cv::Point2f(static_cast<float>(mergedBoardRect.x + mergedBoardRect.width), static_cast<float>(mergedBoardRect.y + mergedBoardRect.height)),
            cv::Point2f(static_cast<float>(mergedBoardRect.x), static_cast<float>(mergedBoardRect.y + mergedBoardRect.height))
        };
    } else if (foundHoleGrid) {
        m_boardDetected = true;
        m_detectedBoardRect = QRect(holeGridRect.x, holeGridRect.y,
                                    holeGridRect.width, holeGridRect.height);
        m_detectedBoardQuad = holeGridQuad;
    }

    outResult.boardDetected = m_boardDetected;
    outResult.detectedBoardRect = m_detectedBoardRect;
    outResult.detectionSource = usedOrtFallback ? "YOLOv8 ONNX (ORT)" : "YOLOv8 ONNX (cv::dnn)";

    // Si no existe protoboard en la fotografía, no reconocer falsos componentes sueltos
    if (!m_boardDetected) {
        return true;
    }

    // 2. NMS para las patas metálicas detectadas (Component Leg)
    std::vector<cv::Rect> nmsLegs;
    if (!legCandBoxes.empty()) {
        std::vector<int> keepLegs;
        cv::dnn::NMSBoxes(legCandBoxes, legCandScores, auxFloor, 0.50f, keepLegs);
        nmsLegs.reserve(keepLegs.size());
        for (int lIdx : keepLegs) {
            nmsLegs.push_back(legCandBoxes[lIdx]);
        }
    }

    // 3. NMS por clase para componentes electrónicos reales
    std::vector<cv::Rect> offsetBoxes;
    offsetBoxes.reserve(rawBoxes.size());
    const int classOffsetStride = std::max(origW, origH) * 2;
    for (size_t i = 0; i < rawBoxes.size(); ++i) {
        cv::Rect b = rawBoxes[i];
        b.x += rawClassIds[i] * classOffsetStride;
        b.y += rawClassIds[i] * classOffsetStride;
        offsetBoxes.push_back(b);
    }

    std::vector<int> nmsIndices;
    if (!offsetBoxes.empty()) {
        cv::dnn::NMSBoxes(offsetBoxes, rawScores,
                          compFloor,
                          static_cast<float>(m_nmsThreshold),
                          nmsIndices);
    }

    // Suprimir duplicados anidados de la misma clase y colisiones multi-clase sobre el mismo objeto físico
    std::vector<int> keepIndices;
    keepIndices.reserve(nmsIndices.size());
    for (int candIdx : nmsIndices) {
        const cv::Rect& candBox = rawBoxes[candIdx];
        if (!isComponentInsideProtoboard(candBox,
                                         (rawClassIds[candIdx] >= 0 && rawClassIds[candIdx] < activeNames.size())
                                             ? activeNames[rawClassIds[candIdx]]
                                             : QString(),
                                         nmsLegs)) {
            continue;
        }

        bool duplicatePhysicalObj = false;
        for (int prevIdx : keepIndices) {
            const cv::Rect& prevBox = rawBoxes[prevIdx];
            const double inter = static_cast<double>((candBox & prevBox).area());
            if (inter <= 0.0) {
                continue;
            }
            const double unionA = static_cast<double>(candBox.area() + prevBox.area()) - inter;
            const double minA = static_cast<double>(std::min(candBox.area(), prevBox.area()));
            const double iou = (unionA > 0.0) ? (inter / unionA) : 0.0;
            const double containment = (minA > 0.0) ? (inter / minA) : 0.0;

            if (iou > 0.50 || (rawClassIds[candIdx] == rawClassIds[prevIdx] && containment > 0.65)) {
                duplicatePhysicalObj = true;
                break;
            }
        }
        if (!duplicatePhysicalObj) {
            keepIndices.push_back(candIdx);
        }
    }

    // Ordenar detecciones espacialmente (arriba->abajo, izquierda->derecha) para etiquetas consistentes
    std::sort(keepIndices.begin(), keepIndices.end(), [&](int a, int b) {
        if (std::abs(rawBoxes[a].y - rawBoxes[b].y) > 35) {
            return rawBoxes[a].y < rawBoxes[b].y;
        }
        return rawBoxes[a].x < rawBoxes[b].x;
    });

    QMap<QString, int> prefixCounters;
    for (int idx : keepIndices) {
        const int clsId = rawClassIds[idx];
        const QString className = (clsId >= 0 && clsId < activeNames.size())
                                      ? activeNames[clsId]
                                      : QString("Class-%1").arg(clsId);
        if (isBreadboardClassName(className) || isLegClassName(className)) {
            continue;
        }
        if (m_currentImagePath != "DEMO_SYNTHETIC_BOARD" && isIntegratedCircuitType(className)) {
            continue;
        }
        const cv::Rect& b = rawBoxes[idx];

        const QString prefix = shortPrefixForClass(className);
        const int num = ++prefixCounters[prefix];

        ComponentRecord comp;
        comp.boxId = boxId;
        comp.photoId = photoId;
        comp.type = spanishTypeName(className);
        comp.label = QString("%1%2").arg(prefix).arg(num);
        comp.boundingBox = QRect(b.x, b.y, b.width, b.height);
        comp.confidence = static_cast<double>(rawScores[idx]);
        assignComponentPins(comp, origW, origH, nmsLegs);
        comp.value = estimateComponentValue(className, num, comp.boundingBox, m_originalMat, comp.pinA);

        outResult.detectedComponents.append(comp);
    }

    return true;
}

bool ProtoboardAnalyzer::analyzeWithRoboflowYoloLabels(const QString& labelFile, int boxId, int photoId,
                                                       AnalysisResult& outResult)
{
    QFile f(labelFile);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }

    const int W = m_originalMat.cols;
    const int H = m_originalMat.rows;

    if (!m_boardDetected) {
        cv::Rect fbRect;
        std::vector<cv::Point2f> fbQuad;
        if (detectProtoboardByHoleGrid(fbRect, fbQuad)) {
            m_boardDetected = true;
            m_detectedBoardRect = QRect(fbRect.x, fbRect.y, fbRect.width, fbRect.height);
            m_detectedBoardQuad = fbQuad;
        } else {
            m_boardDetected = true;
            m_detectedBoardRect = QRect(0, 0, W, H);
        }
    }
    outResult.boardDetected = m_boardDetected;
    outResult.detectedBoardRect = m_detectedBoardRect;

    QTextStream in(&f);

    QMap<QString, int> prefixCounters;
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#')) {
            continue;
        }
        const QStringList parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        if (parts.size() < 5) {
            continue;
        }

        const int classId = parts[0].toInt();
        double cx = 0.0;
        double cy = 0.0;
        double bw = 0.0;
        double bh = 0.0;
        double conf = 0.96;

        if (parts.size() == 5 || parts.size() == 6) {
            cx = parts[1].toDouble() * W;
            cy = parts[2].toDouble() * H;
            bw = parts[3].toDouble() * W;
            bh = parts[4].toDouble() * H;
            if (parts.size() == 6) {
                conf = parts[5].toDouble();
            }
        } else if (parts.size() > 6 && (parts.size() % 2 == 1)) {
            double minX = 1.0, minY = 1.0, maxX = 0.0, maxY = 0.0;
            for (int p = 1; p + 1 < parts.size(); p += 2) {
                const double px = parts[p].toDouble();
                const double py = parts[p + 1].toDouble();
                minX = std::min(minX, px);
                minY = std::min(minY, py);
                maxX = std::max(maxX, px);
                maxY = std::max(maxY, py);
            }
            cx = ((minX + maxX) * 0.5) * W;
            cy = ((minY + maxY) * 0.5) * H;
            bw = (maxX - minX) * W;
            bh = (maxY - minY) * H;
        } else {
            continue;
        }

        if (conf < m_confidenceThreshold) {
            continue;
        }

        const int x = std::clamp(static_cast<int>(std::round(cx - bw * 0.5)), 0, W - 1);
        const int y = std::clamp(static_cast<int>(std::round(cy - bh * 0.5)), 0, H - 1);
        const int rectW = std::clamp(static_cast<int>(std::round(bw)), 4, W - x);
        const int rectH = std::clamp(static_cast<int>(std::round(bh)), 4, H - y);

        const QString className = (classId >= 0 && classId < m_classNames.size())
                                      ? m_classNames[classId]
                                      : QString("Class-%1").arg(classId);
        if (className.compare("Breadboard", Qt::CaseInsensitive) == 0 ||
            className.contains("Leg", Qt::CaseInsensitive)) {
            continue;
        }

        if (!isComponentInsideProtoboard(cv::Rect(x, y, rectW, rectH), className, {})) {
            continue;
        }

        const QString prefix = shortPrefixForClass(className);
        const int num = ++prefixCounters[prefix];

        ComponentRecord comp;
        comp.boxId = boxId;
        comp.photoId = photoId;
        comp.type = spanishTypeName(className);
        comp.label = QString("%1%2").arg(prefix).arg(num);
        comp.boundingBox = QRect(x, y, rectW, rectH);
        comp.confidence = conf;
        assignComponentPins(comp, W, H);
        comp.value = estimateComponentValue(className, num, comp.boundingBox, m_originalMat, comp.pinA);

        outResult.detectedComponents.append(comp);
    }

    outResult.detectionSource = "Dataset YOLOv8 (.txt)";
    return !outResult.detectedComponents.isEmpty();
}

bool ProtoboardAnalyzer::analyzeWithClassicalVision(int boxId, int photoId, AnalysisResult& outResult)
{
    const int origW = m_originalMat.cols;
    const int origH = m_originalMat.rows;

    if (m_currentImagePath != "DEMO_SYNTHETIC_BOARD") {
        cv::Rect fbRect;
        std::vector<cv::Point2f> fbQuad;
        if (detectProtoboardByHoleGrid(fbRect, fbQuad)) {
            m_boardDetected = true;
            m_detectedBoardRect = QRect(fbRect.x, fbRect.y, fbRect.width, fbRect.height);
            m_detectedBoardQuad = fbQuad;
        } else {
            m_boardDetected = false;
            m_detectedBoardRect = QRect();
            m_detectedBoardQuad.clear();
        }
    }

    outResult.boardDetected = m_boardDetected;
    outResult.detectedBoardRect = m_detectedBoardRect;
    outResult.detectionSource = "OpenCV Morfológico + HSV";

    if (!m_boardDetected) {
        return true;
    }

    // Escalar a resolución canónica 800x500 para invarianza de escala en fotos reales de alta resolución
    const int workW = 800;
    const int workH = 500;
    cv::Mat workBgr;
    cv::resize(m_originalMat, workBgr, cv::Size(workW, workH), 0, 0, cv::INTER_AREA);

    // Suprimir agujeros periódicos de inserción mediante cierre morfológico previo
    cv::Mat closedBgr;
    cv::Mat holeCloseKernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(9, 9));
    cv::morphologyEx(workBgr, closedBgr, cv::MORPH_CLOSE, holeCloseKernel);

    cv::Mat hsv;
    cv::cvtColor(closedBgr, hsv, cv::COLOR_BGR2HSV);
    std::vector<cv::Mat> hsvChannels;
    cv::split(hsv, hsvChannels);
    const cv::Mat& H = hsvChannels[0];
    const cv::Mat& S = hsvChannels[1];
    const cv::Mat& V = hsvChannels[2];

    // 1. Máscara cromática: cuerpos con color (resistencias, LEDs, capacitores cerámicos, jumpers de color)
    cv::Mat maskChromatic;
    cv::threshold(S, maskChromatic, 52, 255, cv::THRESH_BINARY);

    // 2. Máscara oscura no-agujero: encapsulados DIP negros, diodos 1N4007, electrolíticos negros, jumpers negros
    cv::Mat maskDark;
    cv::threshold(V, maskDark, 98, 255, cv::THRESH_BINARY_INV);
    // Eliminar bordes exteriores si hay marco de mesa oscuro alrededor
    cv::rectangle(maskDark, cv::Rect(0, 0, workW, 25), cv::Scalar(0), cv::FILLED);
    cv::rectangle(maskDark, cv::Rect(0, workH - 25, workW, 25), cv::Scalar(0), cv::FILLED);
    cv::rectangle(maskDark, cv::Rect(0, 0, 28, workH), cv::Scalar(0), cv::FILLED);
    cv::rectangle(maskDark, cv::Rect(workW - 28, 0, 28, workH), cv::Scalar(0), cv::FILLED);

    cv::Mat fgMask;
    cv::bitwise_or(maskChromatic, maskDark, fgMask);

    // Suprimir líneas impresas de los rieles de alimentación (franjas muy delgadas en la zona de buses)
    for (int busLineY : {45, 76, 424, 456}) {
        cv::rectangle(fgMask, cv::Rect(30, busLineY - 5, workW - 60, 10), cv::Scalar(0), cv::FILLED);
    }

    // Limpieza morfológica para eliminar cualquier artefacto puntual residual y unir cuerpos
    cv::Mat openK = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(5, 5));
    cv::Mat closeK = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(7, 5));
    cv::morphologyEx(fgMask, fgMask, cv::MORPH_OPEN, openK);
    cv::morphologyEx(fgMask, fgMask, cv::MORPH_CLOSE, closeK);

    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(fgMask, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

    struct CandComp {
        cv::Rect workRect;
        QString className;
        double conf;
    };
    std::vector<CandComp> cands;

    for (const auto& contour : contours) {
        cv::Rect r = cv::boundingRect(contour);
        double area = r.area();
        double contourA = cv::contourArea(contour);

        // Descartar ruido/agujeros pequeños y también franjas globales del canal o rieles
        if (contourA < 180.0 || area < 240.0 || area > (workW * workH * 0.28)) {
            continue;
        }
        if (r.width > static_cast<int>(workW * 0.65) && r.height < static_cast<int>(workH * 0.09)) {
            continue;
        }

        cv::Mat roiV = V(r);
        cv::Mat roiS = S(r);
        cv::Mat roiH = H(r);
        cv::Mat roiMask = fgMask(r);
        double meanV = cv::mean(roiV, roiMask)[0];
        double meanS = cv::mean(roiS, roiMask)[0];
        double meanH = cv::mean(roiH, roiMask)[0];

        double longSide = std::max(r.width, r.height);
        double shortSide = std::max(1, std::min(r.width, r.height));
        double elongation = longSide / shortSide;
        bool straddlesCenter = (r.y < 240 && (r.y + r.height) > 260);

        QString clsName;
        double conf = 0.78;
        if (straddlesCenter && meanV < 95.0 && r.width >= 35 && r.height >= 45) {
            clsName = "IC";
            conf = 0.89;
        } else if (elongation >= 3.3 && meanS > 95.0) {
            clsName = "Jumper";
            conf = 0.85;
        } else if (elongation >= 1.9 && meanV < 85.0 && meanS < 65.0) {
            clsName = "Diode";
            conf = 0.81;
        } else if (elongation >= 1.8) {
            clsName = "Resistor";
            conf = 0.83;
        } else if (meanS > 120.0 && (meanH < 12.0 || meanH > 165.0 || (meanH >= 42.0 && meanH <= 85.0))) {
            clsName = "LED";
            conf = 0.82;
        } else {
            clsName = "Capacitor";
            conf = 0.78;
        }

        if (conf >= m_confidenceThreshold) {
            cands.push_back({r, clsName, conf});
        }
    }

    std::sort(cands.begin(), cands.end(), [](const CandComp& a, const CandComp& b) {
        if (std::abs(a.workRect.y - b.workRect.y) > 35) {
            return a.workRect.y < b.workRect.y;
        }
        return a.workRect.x < b.workRect.x;
    });

    const double scaleX = static_cast<double>(origW) / workW;
    const double scaleY = static_cast<double>(origH) / workH;
    QMap<QString, int> prefixCounters;

    for (const auto& c : cands) {
        int ox = std::clamp(static_cast<int>(std::round(c.workRect.x * scaleX)), 0, origW - 1);
        int oy = std::clamp(static_cast<int>(std::round(c.workRect.y * scaleY)), 0, origH - 1);
        int ow = std::clamp(static_cast<int>(std::round(c.workRect.width * scaleX)), 4, origW - ox);
        int oh = std::clamp(static_cast<int>(std::round(c.workRect.height * scaleY)), 4, origH - oy);

        if (!isComponentInsideProtoboard(cv::Rect(ox, oy, ow, oh), c.className, {})) {
            continue;
        }

        const QString prefix = shortPrefixForClass(c.className);
        const int num = ++prefixCounters[prefix];

        ComponentRecord comp;
        comp.boxId = boxId;
        comp.photoId = photoId;
        comp.type = spanishTypeName(c.className);
        comp.label = QString("%1%2").arg(prefix).arg(num);
        comp.boundingBox = QRect(ox, oy, ow, oh);
        comp.confidence = c.conf;
        assignComponentPins(comp, origW, origH);
        comp.value = estimateComponentValue(c.className, num, comp.boundingBox, m_originalMat, comp.pinA);

        outResult.detectedComponents.append(comp);
    }

    outResult.detectionSource = "OpenCV Morfológico + HSV";
    return true;
}

void ProtoboardAnalyzer::drawAnnotationsOnMat(cv::Mat& canvas,
                                              const QVector<ComponentRecord>& components,
                                              const QString& bannerText,
                                              int highlightIndex,
                                              const OverlayRenderOptions& options) const
{
    if (canvas.empty()) {
        return;
    }

    const double resScale = std::clamp(canvas.cols / 800.0, 0.75, 2.8);
    const int boxThick = std::max(2, static_cast<int>(std::round(2.0 * resScale)));
    const double fontScale = 0.42 * resScale;

    // Dibujar delimitación de la Protoboard detectada
    if (options.showBoardOutline && m_boardDetected && !m_detectedBoardRect.isEmpty()) {
        int bx1 = std::clamp(m_detectedBoardRect.x(), 2, canvas.cols - 3);
        int by1 = std::clamp(m_detectedBoardRect.y(), 2, canvas.rows - 3);
        int bx2 = std::clamp(m_detectedBoardRect.x() + m_detectedBoardRect.width(), bx1 + 4, canvas.cols - 3);
        int by2 = std::clamp(m_detectedBoardRect.y() + m_detectedBoardRect.height(), by1 + 4, canvas.rows - 3);
        cv::Rect bRect(bx1, by1, bx2 - bx1, by2 - by1);

        const cv::Scalar boardColor(85, 195, 50); // Verde sobrio para el contorno de la protoboard
        cv::rectangle(canvas, bRect, boardColor, std::max(2, boxThick), cv::LINE_AA);

        // Escuadras en las 4 esquinas de la protoboard detectada
        const int cornerLen = std::min({28, bRect.width / 8, bRect.height / 8});
        const int cThick = std::max(3, boxThick + 1);
        cv::line(canvas, cv::Point(bx1, by1), cv::Point(bx1 + cornerLen, by1), boardColor, cThick, cv::LINE_AA);
        cv::line(canvas, cv::Point(bx1, by1), cv::Point(bx1, by1 + cornerLen), boardColor, cThick, cv::LINE_AA);
        cv::line(canvas, cv::Point(bx2, by1), cv::Point(bx2 - cornerLen, by1), boardColor, cThick, cv::LINE_AA);
        cv::line(canvas, cv::Point(bx2, by1), cv::Point(bx2, by1 + cornerLen), boardColor, cThick, cv::LINE_AA);
        cv::line(canvas, cv::Point(bx1, by2), cv::Point(bx1 + cornerLen, by2), boardColor, cThick, cv::LINE_AA);
        cv::line(canvas, cv::Point(bx1, by2), cv::Point(bx1, by2 - cornerLen), boardColor, cThick, cv::LINE_AA);
        cv::line(canvas, cv::Point(bx2, by2), cv::Point(bx2 - cornerLen, by2), boardColor, cThick, cv::LINE_AA);
        cv::line(canvas, cv::Point(bx2, by2), cv::Point(bx2, by2 - cornerLen), boardColor, cThick, cv::LINE_AA);

        if (options.showLabels) {
            const std::string protoTag = "Protoboard";
            int bBase = 0;
            cv::Size ptSz = cv::getTextSize(protoTag, cv::FONT_HERSHEY_SIMPLEX, fontScale, 1, &bBase);
            int tagH = ptSz.height + static_cast<int>(8 * resScale);
            int tagY = (by1 > tagH + 40) ? (by1 - tagH) : (by2 - tagH - 4);
            int tagX = std::clamp(bx1, 4, std::max(4, canvas.cols - ptSz.width - 16));
            cv::rectangle(canvas, cv::Rect(tagX, tagY, ptSz.width + 12, tagH), cv::Scalar(40, 115, 25), cv::FILLED);
            cv::putText(canvas, protoTag, cv::Point(tagX + 6, tagY + tagH - static_cast<int>(4 * resScale)),
                        cv::FONT_HERSHEY_SIMPLEX, fontScale, cv::Scalar(255, 255, 255),
                        std::max(1, static_cast<int>(std::round(resScale))), cv::LINE_AA);
        }
    }

    for (int i = 0; i < components.size(); ++i) {
        const auto& comp = components[i];
        const QRect& qbox = comp.boundingBox;
        const QString baseClass = cleanBaseClassName(comp.type);
        const bool isSelected = (i == highlightIndex);

        cv::Rect cvBox(
            std::clamp(qbox.x(), 0, canvas.cols - 1),
            std::clamp(qbox.y(), 0, canvas.rows - 1),
            std::clamp(qbox.width(), 2, canvas.cols - std::clamp(qbox.x(), 0, canvas.cols - 1)),
            std::clamp(qbox.height(), 2, canvas.rows - std::clamp(qbox.y(), 0, canvas.rows - 1))
        );

        cv::Scalar boxColor = isSelected ? cv::Scalar(0, 255, 255) : colorForClass(baseClass);
        if (isSelected) {
            cv::rectangle(canvas,
                          cv::Rect(std::max(0, cvBox.x - 4), std::max(0, cvBox.y - 4),
                                   std::min(canvas.cols - std::max(0, cvBox.x - 4), cvBox.width + 8),
                                   std::min(canvas.rows - std::max(0, cvBox.y - 4), cvBox.height + 8)),
                          cv::Scalar(255, 255, 0), boxThick + 2, cv::LINE_AA);
        }
        if (options.showBoxes || isSelected) {
            cv::rectangle(canvas, cvBox, boxColor, boxThick, cv::LINE_AA);

            // Dibujar marcadores de inserción de terminales
            cv::Point termA, termB;
            if (isIntegratedCircuitType(baseClass)) {
                termA = cv::Point(cvBox.x + 6, cvBox.y + 6);
                termB = cv::Point(cvBox.x + cvBox.width - 6, cvBox.y + cvBox.height - 6);
            } else if (cvBox.height > static_cast<int>(cvBox.width * 1.28)) {
                termA = cv::Point(cvBox.x + cvBox.width / 2, cvBox.y + 3);
                termB = cv::Point(cvBox.x + cvBox.width / 2, cvBox.y + cvBox.height - 3);
            } else {
                termA = cv::Point(cvBox.x + 3, cvBox.y + cvBox.height / 2);
                termB = cv::Point(cvBox.x + cvBox.width - 3, cvBox.y + cvBox.height / 2);
            }

            int pinRadius = std::max(4, static_cast<int>(std::round(4.0 * resScale)));
            cv::circle(canvas, termA, pinRadius, cv::Scalar(255, 40, 0), cv::FILLED, cv::LINE_AA);
            cv::circle(canvas, termB, pinRadius, cv::Scalar(255, 40, 0), cv::FILLED, cv::LINE_AA);
        }

        QString asciiVal;
        if (options.showValues) {
            asciiVal = comp.value.section('(', 0, 0).trimmed();
            asciiVal.replace("Ω", "Ohm");
            asciiVal.replace("µF", "uF");
        }

        QString badgeLabel;
        if (options.showLabels && !asciiVal.isEmpty()) {
            badgeLabel = QString("%1 | %2 [%3-%4]").arg(comp.label, asciiVal, comp.pinA, comp.pinB);
        } else if (options.showLabels) {
            badgeLabel = QString("%1 [%2-%3]").arg(comp.label, comp.pinA, comp.pinB);
        } else if (!asciiVal.isEmpty()) {
            badgeLabel = asciiVal;
        }

        if (!badgeLabel.isEmpty()) {
            const std::string badgeText = badgeLabel.toStdString();

            int baseline = 0;
            cv::Size textSize = cv::getTextSize(badgeText, cv::FONT_HERSHEY_SIMPLEX, fontScale, 1, &baseline);
            int padH = std::max(6, static_cast<int>(6 * resScale));
            int badgeY = std::max(textSize.height + padH + 28, cvBox.y);
            int badgeX = std::clamp(cvBox.x, 4, std::max(4, canvas.cols - textSize.width - 12));

            cv::Scalar bgBadge = isSelected ? cv::Scalar(15, 95, 115) : boxColor;
            cv::rectangle(canvas,
                          cv::Rect(badgeX, badgeY - textSize.height - padH, textSize.width + 10, textSize.height + padH),
                          bgBadge, cv::FILLED);
            cv::putText(canvas, badgeText, cv::Point(badgeX + 5, badgeY - padH / 2 - 1),
                        cv::FONT_HERSHEY_SIMPLEX, fontScale, cv::Scalar(255, 255, 255),
                        std::max(1, static_cast<int>(std::round(resScale))), cv::LINE_AA);
        }
    }

    if (!bannerText.isEmpty() && options.showLabels) {
        const std::string bStr = bannerText.toStdString();
        int baseline = 0;
        cv::Size bSize = cv::getTextSize(bStr, cv::FONT_HERSHEY_SIMPLEX, fontScale, 1, &baseline);
        int barH = bSize.height + static_cast<int>(12 * resScale);
        cv::rectangle(canvas, cv::Rect(8, 6, std::min(canvas.cols - 16, bSize.width + 24), barH),
                      cv::Scalar(28, 25, 40), cv::FILLED);
        cv::putText(canvas, bStr, cv::Point(16, 6 + barH - static_cast<int>(6 * resScale)),
                    cv::FONT_HERSHEY_SIMPLEX, fontScale, cv::Scalar(160, 235, 255),
                    std::max(1, static_cast<int>(std::round(resScale))), cv::LINE_AA);
    }
}

void ProtoboardAnalyzer::buildConnectionsFromPins(int photoId, AnalysisResult& result) const
{
    result.nodeTopologies = buildNodeTopology(result.detectedComponents);

    // Construir conexiones par-a-par usando todos los pines expandidos (incluye pines intermedios de ICs DIP)
    for (int i = 0; i < result.detectedComponents.size(); ++i) {
        const auto& c1 = result.detectedComponents[i];
        QStringList pins1 = expandPinSpec(c1.pinA) + expandPinSpec(c1.pinB);

        for (int j = i + 1; j < result.detectedComponents.size(); ++j) {
            const auto& c2 = result.detectedComponents[j];
            QStringList pins2 = expandPinSpec(c2.pinA) + expandPinSpec(c2.pinB);

            QStringList sharedDescriptions;
            QSet<QString> seenNodes;

            for (const QString& p1 : pins1) {
                const QString n1 = electricalNodeKey(p1);
                if (n1.isEmpty()) {
                    continue;
                }
                for (const QString& p2 : pins2) {
                    const QString n2 = electricalNodeKey(p2);
                    if (n1 == n2 && !seenNodes.contains(n1)) {
                        seenNodes.insert(n1);
                        sharedDescriptions.append(QString("%1 (%2 / %3)").arg(n1, p1, p2));
                    }
                }
            }

            for (const QString& desc : sharedDescriptions) {
                ConnectionRecord conn;
                conn.photoId = photoId;
                // Nota: aquí guardamos índice 0-based temporalmente o ID si ya existe;
                // DatabaseManager::saveAnalysisResult actualiza a los IDs reales de SQLite.
                conn.fromComponentId = (c1.id > 0) ? c1.id : (i + 1);
                conn.toComponentId = (c2.id > 0) ? c2.id : (j + 1);
                conn.nodeName = QString("Nodo [%1] conecta %2 <-> %3").arg(desc, c1.label, c2.label);
                conn.isValid = true;
                result.detectedConnections.append(conn);
            }
        }
    }
}

AnalysisResult ProtoboardAnalyzer::analyzeBoard(int boxId, int photoId)
{
    AnalysisResult result;
    if (m_originalMat.empty()) {
        result.success = false;
        result.summaryMessage = "No hay ninguna imagen cargada para analizar.";
        return result;
    }

    QElapsedTimer timer;
    timer.start();
    m_annotatedMat = m_originalMat.clone();

    bool ranSuccessfully = false;
    const QString yoloLabelPath = findMatchingYoloLabelFile(m_currentImagePath);

    if (m_detectionMode == DetectionMode::OnnxOnly) {
        ranSuccessfully = analyzeWithOnnxModel(boxId, photoId, result);
        if (!ranSuccessfully) {
            result.success = false;
            result.summaryMessage = "No se encontró el modelo entrenado models/best.onnx o falló el motor ONNX.";
            return result;
        }
    } else if (m_detectionMode == DetectionMode::DatasetLabels) {
        if (yoloLabelPath.isEmpty() || !analyzeWithRoboflowYoloLabels(yoloLabelPath, boxId, photoId, result)) {
            result.success = false;
            result.summaryMessage = "La imagen actual no posee archivo de etiquetas YOLO (.txt) asociado.";
            return result;
        }
        ranSuccessfully = true;
    } else if (m_detectionMode == DetectionMode::ClassicalOpenCV) {
        ranSuccessfully = analyzeWithClassicalVision(boxId, photoId, result);
    } else {
        // Modo Auto: 1° Modelo entrenado YOLOv8 ONNX -> 2° Etiquetas .txt -> 3° OpenCV Morfológico
        const bool isSyntheticDemo = (m_currentImagePath == "DEMO_SYNTHETIC_BOARD");
        const bool onnxRanOk = !isSyntheticDemo && analyzeWithOnnxModel(boxId, photoId, result);
        if (onnxRanOk && !result.detectedComponents.isEmpty()) {
            ranSuccessfully = true;
        } else if (!yoloLabelPath.isEmpty() && analyzeWithRoboflowYoloLabels(yoloLabelPath, boxId, photoId, result)) {
            ranSuccessfully = true;
        } else if (onnxRanOk) {
            ranSuccessfully = true;
        } else {
            result = AnalysisResult{};
            ranSuccessfully = analyzeWithClassicalVision(boxId, photoId, result);
        }
    }

    result.boardDetected = m_boardDetected;
    result.detectedBoardRect = m_detectedBoardRect;
    result.inferenceTimeMs = timer.nsecsElapsed() / 1e6;
    buildConnectionsFromPins(photoId, result);

    int shortCircuitCount = 0;
    for (const auto& n : result.nodeTopologies) {
        if (n.hasShortCircuitWarning) {
            ++shortCircuitCount;
        }
    }

    const QString banner = m_boardDetected
                               ? QString("PROTOBOARD DETECTADA | COMPONENTES: %1 | CONEXIONES: %2")
                                     .arg(result.detectedComponents.size())
                                     .arg(result.detectedConnections.size())
                               : QString("SIN PROTOBOARD DETECTADA EN LA IMAGEN");
    drawAnnotationsOnMat(m_annotatedMat, result.detectedComponents, banner, -1);

    result.success = ranSuccessfully;
    if (!m_boardDetected) {
        result.summaryMessage = "No se detectó ninguna protoboard válida en la fotografía.";
    } else {
        QString alertSuffix = (shortCircuitCount > 0)
                                  ? QString(" | ALERTA: %1 cortocircuito(s) detectado(s).").arg(shortCircuitCount)
                                  : QString();
        result.summaryMessage = QString("Protoboard detectada: %1 componente(s), %2 nodo(s) y %3 conexión(es)%4")
                                    .arg(result.detectedComponents.size())
                                    .arg(result.nodeTopologies.size())
                                    .arg(result.detectedConnections.size())
                                    .arg(alertSuffix);
    }
    return result;
}

QImage ProtoboardAnalyzer::renderComponentsOverlay(const QVector<ComponentRecord>& components,
                                                   const QString& bannerText,
                                                   int highlightIndex,
                                                   const OverlayRenderOptions& options)
{
    if (m_originalMat.empty()) {
        return QImage();
    }
    if (!m_boardDetected && !components.isEmpty()) {
        cv::Rect fbRect;
        std::vector<cv::Point2f> fbQuad;
        if (detectProtoboardByHoleGrid(fbRect, fbQuad)) {
            m_boardDetected = true;
            m_detectedBoardRect = QRect(fbRect.x, fbRect.y, fbRect.width, fbRect.height);
            m_detectedBoardQuad = fbQuad;
        }
    }
    m_annotatedMat = m_originalMat.clone();
    drawAnnotationsOnMat(m_annotatedMat, components, bannerText, highlightIndex, options);
    return cvMatToQImage(m_annotatedMat);
}

bool ProtoboardAnalyzer::detectBreadboardQuad(const cv::Mat& bgr, std::vector<cv::Point2f>& outQuad)
{
    if (bgr.empty()) {
        return false;
    }

    cv::Mat gray, blurred, bin;
    cv::cvtColor(bgr, gray, cv::COLOR_BGR2GRAY);
    cv::GaussianBlur(gray, blurred, cv::Size(7, 7), 1.5);
    cv::threshold(blurred, bin, 0, 255, cv::THRESH_BINARY | cv::THRESH_OTSU);

    cv::Mat closeK = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(15, 15));
    cv::morphologyEx(bin, bin, cv::MORPH_CLOSE, closeK);

    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(bin, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

    const double imgArea = static_cast<double>(bgr.cols) * bgr.rows;
    double bestArea = 0.0;
    std::vector<cv::Point2f> bestQuad;

    for (const auto& c : contours) {
        double a = cv::contourArea(c);
        if (a < imgArea * 0.25 || a > imgArea * 0.985) {
            continue;
        }
        double peri = cv::arcLength(c, true);
        std::vector<cv::Point> approx;
        cv::approxPolyDP(c, approx, 0.03 * peri, true);
        if (approx.size() == 4 && a > bestArea) {
            bestArea = a;
            bestQuad.clear();
            for (const auto& pt : approx) {
                bestQuad.emplace_back(static_cast<float>(pt.x), static_cast<float>(pt.y));
            }
        }
    }

    if (bestQuad.size() == 4) {
        outQuad = orderQuadCorners(bestQuad);
        return true;
    }
    return false;
}

GridCalibrationResult ProtoboardAnalyzer::runGridCalibration(bool simulatePerspective)
{
    GridCalibrationResult res;
    if (m_originalMat.empty()) {
        generateDemoBoard();
    }

    // Entrada: la foto real, o (modo demostración) la foto deformada con una perspectiva simulada
    // para mostrar que el sistema la detecta y la corrige por sí solo.
    cv::Mat input = m_originalMat;
    BoardCalibration simulated;
    const BoardCalibration* cal = nullptr;
    if (simulatePerspective) {
        const int W = 1000;
        const int H = std::max(300, static_cast<int>(std::round(W * static_cast<double>(m_originalMat.rows) /
                                                                 std::max(1, m_originalMat.cols))));
        const std::vector<cv::Point2f> src = {
            cv::Point2f(0.0f, 0.0f), cv::Point2f(static_cast<float>(m_originalMat.cols - 1), 0.0f),
            cv::Point2f(static_cast<float>(m_originalMat.cols - 1), static_cast<float>(m_originalMat.rows - 1)),
            cv::Point2f(0.0f, static_cast<float>(m_originalMat.rows - 1))};
        const std::vector<cv::Point2f> dst = {
            cv::Point2f(0.085f * W, 0.10f * H), cv::Point2f(0.92f * W, 0.05f * H),
            cv::Point2f(0.96f * W, 0.94f * H), cv::Point2f(0.04f * W, 0.88f * H)};
        cv::Mat sim(H, W, CV_8UC3, cv::Scalar(42, 37, 34));
        cv::warpPerspective(m_originalMat, sim, cv::getPerspectiveTransform(src, dst), sim.size(),
                            cv::INTER_LINEAR, cv::BORDER_TRANSPARENT);
        input = sim;
        simulated = BoardCalibrator::calibrate(input);
        cal = &simulated;
    } else {
        cal = &boardCalibration();
    }

    cv::Mat s1, s2, s3, s4;
    BoardCalibrator::renderStages(input, *cal, s1, s2, s3, s4);

    const HoleLattice& L = cal->lattice;
    res.success = cal->valid;
    res.gridFitted = L.valid;
    res.manualCorners = cal->manual;
    res.refinedByGrid = cal->refinedByGrid;
    res.cornersMethod = QString::fromStdString(cal->method);
    res.gridFailReason = QString::fromStdString(L.failReason);
    res.detectedHolesCount = static_cast<int>(L.holes.size());
    res.matchedHolesCount = L.matchedHoles;
    res.columnsCount = L.valid ? L.numCols : 0;
    res.rowsCount = L.valid ? 10 : 0;
    for (bool b : L.busPresent) {
        res.busRowsCount += (L.valid && b) ? 1 : 0;
    }
    res.pitchX_px = L.pitchX;
    res.pitchY_px = L.pitchY;
    res.scale_px_per_mm = L.pitchX / 2.54;
    res.rmsReprojectionError_px = L.rmsPx;
    if (cal->quad.size() == 4) {
        res.rotationAngle_deg = std::atan2(cal->quad[1].y - cal->quad[0].y, cal->quad[1].x - cal->quad[0].x) *
                                180.0 / CV_PI;
        if (!simulatePerspective) {
            for (const auto& p : cal->quad) {
                res.boardCorners.append(QPointF(p.x, p.y));
            }
        }
    }

    QString hStr;
    if (!cal->H.empty()) {
        for (int r = 0; r < 3; ++r) {
            hStr += QString("[ %1,  %2,  %3 ]\n")
                        .arg(cal->H.at<double>(r, 0), 9, 'f', 4)
                        .arg(cal->H.at<double>(r, 1), 9, 'f', 4)
                        .arg(cal->H.at<double>(r, 2), 9, 'f', 2);
        }
    }
    res.homographyMatrixStr = hStr.trimmed();

    const QString origin = cal->manual ? "Esquinas manuales" : "Esquinas automáticas";
    if (L.valid) {
        res.statusSummary = QString("%1 | Grilla ajustada: %2 cols x 10 filas + %3 buses | %4 de %5 agujeros "
                                    "asignados | Error RMS: %6 px")
                                .arg(origin)
                                .arg(L.numCols)
                                .arg(res.busRowsCount)
                                .arg(L.matchedHoles)
                                .arg(L.holes.size())
                                .arg(L.rmsPx, 0, 'f', 2);
    } else {
        res.statusSummary = QString("%1 | No se pudo ajustar la grilla: %2. Use 'Ajustar esquinas...' para "
                                    "corregir el contorno de la placa.")
                                .arg(origin, res.gridFailReason);
    }

    res.step1PerspectiveInput = cvMatToQImage(s1);
    res.step2RectifiedBoard = cvMatToQImage(s2);
    res.step3HoleSegmentation = cvMatToQImage(s3);
    res.step4GridAndNodesMap = cvMatToQImage(s4);
    return res;
}

QImage ProtoboardAnalyzer::getAnnotatedQImage() const
{
    return cvMatToQImage(m_annotatedMat);
}

QImage ProtoboardAnalyzer::getOriginalQImage() const
{
    return cvMatToQImage(m_originalMat);
}

bool ProtoboardAnalyzer::saveAnnotatedImage(const QString& filePath) const
{
    if (m_annotatedMat.empty() || filePath.trimmed().isEmpty()) {
        return false;
    }
    QString ext = QFileInfo(filePath).suffix().toLower();
    if (ext.isEmpty()) {
        ext = "png";
    }
    std::vector<uchar> encoded;
    if (!cv::imencode("." + ext.toStdString(), m_annotatedMat, encoded)) {
        return false;
    }
    QFile out(filePath);
    if (!out.open(QIODevice::WriteOnly)) {
        return false;
    }
    return out.write(reinterpret_cast<const char*>(encoded.data()),
                     static_cast<qint64>(encoded.size())) == static_cast<qint64>(encoded.size());
}

bool ProtoboardAnalyzer::hasImage() const
{
    return !m_originalMat.empty();
}

QImage ProtoboardAnalyzer::cvMatToQImage(const cv::Mat& mat)
{
    if (mat.empty()) {
        return QImage();
    }

    if (mat.type() == CV_8UC3) {
        cv::Mat rgb;
        cv::cvtColor(mat, rgb, cv::COLOR_BGR2RGB);
        return QImage(rgb.data, rgb.cols, rgb.rows, static_cast<int>(rgb.step), QImage::Format_RGB888).copy();
    } else if (mat.type() == CV_8UC1) {
        return QImage(mat.data, mat.cols, mat.rows, static_cast<int>(mat.step), QImage::Format_Grayscale8).copy();
    }
    return QImage();
}

} // namespace pdi
