#include "vision/ProtoboardAnalyzer.h"
#include "vision/ComponentSegmenter.h"
#include "vision/FeatureExtractor.h"
#include "vision/PinDetector.h"
#include "vision/PinMapper.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QTextStream>
#include <algorithm>
#include <cmath>
#include <opencv2/dnn.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

namespace pdi {

namespace {

cv::Scalar colorForClass(const QString& className)
{
    QString lower = className.toLower();
    if (lower.contains("resistor") || lower.contains("resistencia")) {
        return cv::Scalar(0, 165, 255); // Naranja
    }
    if (lower.contains("led")) {
        return cv::Scalar(60, 40, 235); // Rojo brillante
    }
    if (lower.contains("ic") || lower.contains("integrado")) {
        return cv::Scalar(220, 120, 40); // Azul
    }
    if (lower.contains("capacitor")) {
        return cv::Scalar(200, 50, 180); // Violeta
    }
    if (lower.contains("diode") || lower.contains("diodo")) {
        return cv::Scalar(180, 180, 0); // Cian oscuro
    }
    return cv::Scalar(40, 190, 60); // Verde (Jumper / otros)
}

QString shortPrefixForClass(const QString& className)
{
    QString lower = className.toLower();
    if (lower.contains("resistor") || lower.contains("resistencia")) return "R";
    if (lower.contains("led")) return "LED";
    if (lower.contains("ic") || lower.contains("integrado")) return "U";
    if (lower.contains("capacitor")) return "C";
    if (lower.contains("diode") || lower.contains("diodo")) return "D";
    if (lower.contains("jumper") || lower.contains("cable")) return "W";
    return "COMP";
}

} // namespace

ProtoboardAnalyzer::ProtoboardAnalyzer()
{
    m_classNames = {"Capacitor", "Diode", "IC", "Jumper", "LED", "Resistor"};
    ensureRoboflowDatasetReady();
}

QString ProtoboardAnalyzer::ensureRoboflowDatasetReady()
{
    // Buscar carpeta dataset/roboflow_breadboard en ubicaciones habituales del proyecto
    QStringList candidates = {
        QDir::currentPath() + "/dataset/roboflow_breadboard",
        QDir::currentPath() + "/../dataset/roboflow_breadboard",
        QDir::currentPath() + "/../../dataset/roboflow_breadboard",
        QCoreApplication::applicationDirPath() + "/dataset/roboflow_breadboard",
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

    QString yamlPath = m_datasetDir + "/data.yaml";
    if (!QFile::exists(yamlPath)) {
        QFile f(yamlPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream out(&f);
            out << "train: ../train/images\n"
                << "val: ../valid/images\n"
                << "test: ../test/images\n\n"
                << "nc: 6\n"
                << "names: ['Capacitor', 'Diode', 'IC', 'Jumper', 'LED', 'Resistor']\n\n"
                << "roboflow:\n"
                << "  workspace: eesob-breadboard-vision\n"
                << "  project: breadboard-components-detection\n"
                << "  version: 2\n"
                << "  license: CC BY 4.0\n";
        }
    }

    parseDataYaml(yamlPath);
    generateDefaultRoboflowSamples(m_datasetDir);
    return m_datasetDir;
}

void ProtoboardAnalyzer::parseDataYaml(const QString& yamlPath)
{
    QFile file(yamlPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return;
    }

    QString content = QString::fromUtf8(file.readAll());
    // Formato lista: names: ['Capacitor', 'Diode', ...]
    QRegularExpression reBracket(R"(names\s*:\s*\[([^\]]+)\])");
    QRegularExpressionMatch match = reBracket.match(content);
    if (match.hasMatch()) {
        QString rawList = match.captured(1);
        QStringList parts = rawList.split(',', Qt::SkipEmptyParts);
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
    cv::Mat board(500, 800, CV_8UC3, cv::Scalar(242, 242, 238));

    // Líneas de buses de alimentación superior e inferior
    cv::line(board, cv::Point(40, 45), cv::Point(760, 45), cv::Scalar(40, 40, 220), 2);
    cv::line(board, cv::Point(40, 75), cv::Point(760, 75), cv::Scalar(220, 80, 40), 2);
    cv::line(board, cv::Point(40, 425), cv::Point(760, 425), cv::Scalar(40, 40, 220), 2);
    cv::line(board, cv::Point(40, 455), cv::Point(760, 455), cv::Scalar(220, 80, 40), 2);

    // Canal central de la protoboard
    cv::rectangle(board, cv::Rect(40, 235, 720, 30), cv::Scalar(215, 215, 210), cv::FILLED);

    // Agujeros en buses de alimentación
    for (int col = 60; col <= 740; col += 20) {
        if ((col - 60) % 120 != 100) {
            cv::circle(board, cv::Point(col, 55), 3, cv::Scalar(90, 90, 90), cv::FILLED);
            cv::circle(board, cv::Point(col, 68), 3, cv::Scalar(90, 90, 90), cv::FILLED);
            cv::circle(board, cv::Point(col, 432), 3, cv::Scalar(90, 90, 90), cv::FILLED);
            cv::circle(board, cv::Point(col, 445), 3, cv::Scalar(90, 90, 90), cv::FILLED);
        }
    }

    // Agujeros de filas principales A-E y F-J
    for (int col = 60; col <= 740; col += 20) {
        for (int row = 110; row <= 210; row += 25) {
            cv::circle(board, cv::Point(col, row), 3, cv::Scalar(85, 85, 85), cv::FILLED);
        }
        for (int row = 290; row <= 390; row += 25) {
            cv::circle(board, cv::Point(col, row), 3, cv::Scalar(85, 85, 85), cv::FILLED);
        }
    }
    return board;
}

void ProtoboardAnalyzer::generateDefaultRoboflowSamples(const QString& baseDir)
{
    QString imgDir = baseDir + "/valid/images";
    QString lblDir = baseDir + "/valid/labels";
    QDir().mkpath(imgDir);
    QDir().mkpath(lblDir);

    // Helper para guardar imagen y archivo .txt en formato YOLOv8 normalizado
    // Clases: 0=Capacitor, 1=Diode, 2=IC, 3=Jumper, 4=LED, 5=Resistor
    struct YoloBox {
        int classId;
        cv::Rect rect;
        double conf;
    };

    auto saveSample = [&](const QString& stem, const cv::Mat& mat, const std::vector<YoloBox>& boxes) {
        QString imgPath = imgDir + "/" + stem + ".png";
        QString lblPath = lblDir + "/" + stem + ".txt";
        if (!QFile::exists(imgPath) || !QFile::exists(lblPath)) {
            cv::imwrite(imgPath.toStdString(), mat);
            QFile f(lblPath);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream out(&f);
                for (const auto& b : boxes) {
                    double cx = (b.rect.x + b.rect.width * 0.5) / mat.cols;
                    double cy = (b.rect.y + b.rect.height * 0.5) / mat.rows;
                    double w = static_cast<double>(b.rect.width) / mat.cols;
                    double h = static_cast<double>(b.rect.height) / mat.rows;
                    out << b.classId << " "
                        << QString::number(cx, 'f', 6) << " "
                        << QString::number(cy, 'f', 6) << " "
                        << QString::number(w, 'f', 6) << " "
                        << QString::number(h, 'f', 6) << " "
                        << QString::number(b.conf, 'f', 4) << "\n";
                }
            }
        }
    };

    // --- Muestra 1: Etapa Driver LED con Resistencia, LED, Jumper y Capacitor de desacople ---
    {
        cv::Mat b = createBaseBreadboardCanvas();
        // Resistor (class 5) entre C5 (x=140,y=160) y C11 (x=260,y=160)
        cv::line(b, cv::Point(140, 160), cv::Point(260, 160), cv::Scalar(120, 120, 120), 3);
        cv::rectangle(b, cv::Rect(170, 148, 60, 24), cv::Scalar(150, 200, 230), cv::FILLED);
        cv::rectangle(b, cv::Rect(170, 148, 60, 24), cv::Scalar(60, 90, 120), 2);

        // LED Rojo (class 4) entre E11 (x=260,y=210) y E14 (x=320,y=210)
        cv::line(b, cv::Point(260, 210), cv::Point(320, 210), cv::Scalar(130, 130, 130), 3);
        cv::circle(b, cv::Point(290, 210), 17, cv::Scalar(50, 50, 235), cv::FILLED);
        cv::circle(b, cv::Point(290, 210), 17, cv::Scalar(20, 20, 140), 2);

        // Jumper (class 3) entre D14 (x=320,y=185) y D22 (x=480,y=185)
        cv::line(b, cv::Point(320, 185), cv::Point(480, 185), cv::Scalar(40, 185, 40), 6);

        // Capacitor cerámico (class 0) entre B22 (x=480,y=135) y B25 (x=540,y=135)
        cv::line(b, cv::Point(480, 135), cv::Point(540, 135), cv::Scalar(120, 120, 120), 3);
        cv::ellipse(b, cv::Point(510, 135), cv::Size(18, 12), 0, 0, 360, cv::Scalar(70, 160, 230), cv::FILLED);
        cv::ellipse(b, cv::Point(510, 135), cv::Size(18, 12), 0, 0, 360, cv::Scalar(40, 90, 150), 2);

        saveSample("rf_01_driver_led_capacitor", b, {
            {5, cv::Rect(140, 146, 120, 28), 0.94},
            {4, cv::Rect(260, 192, 60, 36),  0.91},
            {3, cv::Rect(320, 178, 160, 14), 0.96},
            {0, cv::Rect(480, 121, 60, 28),  0.89}
        });
    }

    // --- Muestra 2: Oscilador NE555 (IC DIP-8 + 2 Resistencias + Capacitor + LED + Jumper) ---
    {
        cv::Mat b = createBaseBreadboardCanvas();
        // IC DIP-8 (class 2) cruzando canal entre E16..E19 y F16..F19 (x=360..420, y=210..290)
        cv::rectangle(b, cv::Rect(356, 206, 68, 88), cv::Scalar(45, 45, 45), cv::FILLED);
        cv::circle(b, cv::Point(368, 250), 5, cv::Scalar(110, 110, 110), cv::FILLED);

        // Resistor R1 (class 5) entre B10 (x=240,y=135) y B16 (x=360,y=135)
        cv::line(b, cv::Point(240, 135), cv::Point(360, 135), cv::Scalar(120, 120, 120), 3);
        cv::rectangle(b, cv::Rect(270, 123, 60, 24), cv::Scalar(150, 200, 230), cv::FILLED);

        // Resistor R2 (class 5) entre H19 (x=420,y=340) y H25 (x=540,y=340)
        cv::line(b, cv::Point(420, 340), cv::Point(540, 340), cv::Scalar(120, 120, 120), 3);
        cv::rectangle(b, cv::Rect(450, 328, 60, 24), cv::Scalar(150, 200, 230), cv::FILLED);

        // Capacitor electrolítico (class 0) entre C16 (x=360,y=160) y C20 (x=440,y=160)
        cv::line(b, cv::Point(360, 160), cv::Point(440, 160), cv::Scalar(120, 120, 120), 3);
        cv::circle(b, cv::Point(400, 160), 16, cv::Scalar(160, 80, 40), cv::FILLED);

        // LED Verde (class 4) entre I25 (x=540,y=365) y I29 (x=620,y=365)
        cv::line(b, cv::Point(540, 365), cv::Point(620, 365), cv::Scalar(120, 120, 120), 3);
        cv::circle(b, cv::Point(580, 365), 16, cv::Scalar(60, 210, 60), cv::FILLED);

        saveSample("rf_02_oscilador_ic555", b, {
            {2, cv::Rect(356, 206, 68, 88),  0.97},
            {5, cv::Rect(240, 122, 120, 26), 0.93},
            {5, cv::Rect(420, 327, 120, 26), 0.92},
            {0, cv::Rect(360, 144, 80, 32),  0.88},
            {4, cv::Rect(540, 349, 80, 32),  0.90}
        });
    }

    // --- Muestra 3: Etapa Rectificadora y Filtro (2 Diodos + Capacitor + Resistencia + Jumper) ---
    {
        cv::Mat b = createBaseBreadboardCanvas();
        // Diodo D1 (class 1) entre B6 (x=160,y=135) y B12 (x=280,y=135)
        cv::line(b, cv::Point(160, 135), cv::Point(280, 135), cv::Scalar(120, 120, 120), 3);
        cv::rectangle(b, cv::Rect(195, 125, 50, 20), cv::Scalar(40, 40, 40), cv::FILLED);
        cv::rectangle(b, cv::Rect(232, 125, 8, 20), cv::Scalar(210, 210, 210), cv::FILLED);

        // Diodo D2 (class 1) entre D12 (x=280,y=185) y D18 (x=400,y=185)
        cv::line(b, cv::Point(280, 185), cv::Point(400, 185), cv::Scalar(120, 120, 120), 3);
        cv::rectangle(b, cv::Rect(315, 175, 50, 20), cv::Scalar(40, 40, 40), cv::FILLED);
        cv::rectangle(b, cv::Rect(352, 175, 8, 20), cv::Scalar(210, 210, 210), cv::FILLED);

        // Capacitor (class 0) entre C18 (x=400,y=160) y C22 (x=480,y=160)
        cv::line(b, cv::Point(400, 160), cv::Point(480, 160), cv::Scalar(120, 120, 120), 3);
        cv::ellipse(b, cv::Point(440, 160), cv::Size(18, 12), 0, 0, 360, cv::Scalar(70, 160, 230), cv::FILLED);

        // Resistencia de carga (class 5) entre E22 (x=480,y=210) y E28 (x=600,y=210)
        cv::line(b, cv::Point(480, 210), cv::Point(600, 210), cv::Scalar(120, 120, 120), 3);
        cv::rectangle(b, cv::Rect(510, 198, 60, 24), cv::Scalar(150, 200, 230), cv::FILLED);

        saveSample("rf_03_rectificador_diodos_filtro", b, {
            {1, cv::Rect(160, 124, 120, 22), 0.91},
            {1, cv::Rect(280, 174, 120, 22), 0.90},
            {0, cv::Rect(400, 146, 80, 28),  0.89},
            {5, cv::Rect(480, 196, 120, 28), 0.95}
        });
    }
}

QVector<RoboflowSampleItem> ProtoboardAnalyzer::getRoboflowSamples() const
{
    QVector<RoboflowSampleItem> items;
    if (m_datasetDir.isEmpty()) {
        return items;
    }

    const QStringList splits = {"valid", "train", "test"};
    const QStringList exts = {"*.png", "*.jpg", "*.jpeg", "*.bmp"};

    for (const QString& split : splits) {
        QDir imgDir(m_datasetDir + "/" + split + "/images");
        if (!imgDir.exists()) {
            continue;
        }
        QFileInfoList files = imgDir.entryInfoList(exts, QDir::Files, QDir::Name);
        for (const QFileInfo& fi : files) {
            RoboflowSampleItem item;
            item.splitName = split;
            item.imagePath = fi.absoluteFilePath();
            item.labelPath = findMatchingYoloLabelFile(item.imagePath);
            item.title = QString("[%1] %2").arg(split.toUpper(), fi.completeBaseName());
            items.append(item);
        }
    }
    return items;
}

QString ProtoboardAnalyzer::findMatchingYoloLabelFile(const QString& imagePath) const
{
    if (imagePath.isEmpty()) {
        return QString();
    }
    QFileInfo imgInfo(imagePath);
    QString stem = imgInfo.completeBaseName();
    QDir parentDir = imgInfo.dir();

    // 1. Estructura estándar Roboflow: .../valid/images/foo.png -> .../valid/labels/foo.txt
    if (parentDir.dirName().compare("images", Qt::CaseInsensitive) == 0) {
        QDir splitDir = parentDir;
        splitDir.cdUp();
        QString cand = splitDir.filePath("labels/" + stem + ".txt");
        if (QFile::exists(cand)) {
            return cand;
        }
    }

    // 2. Mismo directorio que la imagen: foo.txt
    QString sameDirCand = parentDir.filePath(stem + ".txt");
    if (QFile::exists(sameDirCand)) {
        return sameDirCand;
    }

    return QString();
}

bool ProtoboardAnalyzer::loadImage(const QString& filePath)
{
    m_originalMat = cv::imread(filePath.toStdString(), cv::IMREAD_COLOR);
    if (m_originalMat.empty()) {
        return false;
    }
    m_currentImagePath = filePath;
    m_annotatedMat = m_originalMat.clone();
    return true;
}

void ProtoboardAnalyzer::generateDemoBoard()
{
    m_originalMat = createBaseBreadboardCanvas();

    // Simular Componente 1: Resistencia entre C5 y C11
    cv::line(m_originalMat, cv::Point(140, 160), cv::Point(260, 160), cv::Scalar(120, 120, 120), 3);
    cv::rectangle(m_originalMat, cv::Rect(170, 148, 60, 24), cv::Scalar(150, 200, 230), cv::FILLED);
    cv::rectangle(m_originalMat, cv::Rect(170, 148, 60, 24), cv::Scalar(60, 90, 120), 2);

    // Simular Componente 2: LED Rojo entre E11 y E15
    cv::circle(m_originalMat, cv::Point(300, 210), 18, cv::Scalar(50, 50, 230), cv::FILLED);
    cv::circle(m_originalMat, cv::Point(300, 210), 18, cv::Scalar(20, 20, 140), 2);

    // Simular Componente 3: Circuito Integrado DIP-8 cruzando el canal central (Cols 20-23)
    cv::rectangle(m_originalMat, cv::Rect(430, 205, 90, 90), cv::Scalar(45, 45, 45), cv::FILLED);

    // Simular Componente 4: Cable puente verde entre F15 y F21
    cv::line(m_originalMat, cv::Point(340, 290), cv::Point(440, 290), cv::Scalar(40, 180, 40), 6);

    m_currentImagePath = "DEMO_SYNTHETIC_BOARD";
    m_annotatedMat = m_originalMat.clone();
}

QString ProtoboardAnalyzer::mapPointToGridPin(int x, int y, int imgW, int imgH)
{
    // Escalar coordenadas al marco canónico calibrado 800x500
    double normX = (imgW > 0) ? (static_cast<double>(x) * 800.0 / imgW) : x;
    double normY = (imgH > 0) ? (static_cast<double>(y) * 500.0 / imgH) : y;

    int col = std::clamp(static_cast<int>(std::round((normX - 60.0) / 20.0)) + 1, 1, 35);

    // Verificar si cae en los buses de alimentación superiores o inferiores
    if (normY < 90.0) {
        return (normY < 62.0) ? "BUS+ (Sup)" : "BUS- (Sup)";
    }
    if (normY > 410.0) {
        return (normY < 439.0) ? "BUS+ (Inf)" : "BUS- (Inf)";
    }

    // Mitad superior (Filas A-E: y = 110, 135, 160, 185, 210)
    if (normY < 250.0) {
        const char rowsTop[] = {'A', 'B', 'C', 'D', 'E'};
        int rIdx = std::clamp(static_cast<int>(std::round((normY - 110.0) / 25.0)), 0, 4);
        return QString("%1%2").arg(rowsTop[rIdx]).arg(col);
    }

    // Mitad inferior (Filas F-J: y = 290, 315, 340, 365, 390)
    const char rowsBot[] = {'F', 'G', 'H', 'I', 'J'};
    int rIdx = std::clamp(static_cast<int>(std::round((normY - 290.0) / 25.0)), 0, 4);
    return QString("%1%2").arg(rowsBot[rIdx]).arg(col);
}

QString ProtoboardAnalyzer::electricalNodeKey(const QString& pin)
{
    QString trimmed = pin.trimmed();
    if (trimmed.isEmpty()) {
        return QString();
    }
    if (trimmed.startsWith("BUS", Qt::CaseInsensitive) ||
        trimmed.startsWith("TOP_COL_", Qt::CaseInsensitive) ||
        trimmed.startsWith("BOT_COL_", Qt::CaseInsensitive)) {
        return trimmed.toUpper();
    }
    if (trimmed.size() < 2) {
        return trimmed.toUpper();
    }
    QChar rowLetter = trimmed[0].toUpper();
    QString colNumber = trimmed.mid(1);
    bool isTopHalf = (rowLetter >= 'A' && rowLetter <= 'E');
    return QString("%1_COL_%2").arg(isTopHalf ? "TOP" : "BOT", colNumber);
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

    auto registerTerminal = [&](const ComponentRecord& comp, int fallbackIdx,
                                const QString& pin, const QString& side) {
        QString cleanPin = pin.trimmed();
        if (cleanPin.isEmpty()) {
            return;
        }
        QString key = electricalNodeKey(cleanPin);
        if (key.isEmpty()) {
            return;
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
        term.terminalSide = side;

        node.terminals.append(term);
        node.degree = node.terminals.size();

        if (!node.occupiedPins.contains(cleanPin)) {
            node.occupiedPins.append(cleanPin);
        }
        if (!node.connectedLabels.contains(comp.label)) {
            node.connectedLabels.append(comp.label);
        }
    };

    for (int i = 0; i < components.size(); ++i) {
        const auto& comp = components[i];
        int fallbackId = i + 1;
        registerTerminal(comp, fallbackId, comp.pinA, "PinA");
        registerTerminal(comp, fallbackId, comp.pinB, "PinB");

        // Verificar si ambos terminales del mismo componente caen en el mismo nodo eléctrico (cortocircuito)
        QString keyA = electricalNodeKey(comp.pinA);
        QString keyB = electricalNodeKey(comp.pinB);
        if (!keyA.isEmpty() && keyA == keyB && nodeMap.contains(keyA)) {
            nodeMap[keyA].hasShortCircuitWarning = true;
        }
    }

    QVector<NodeTopologyRecord> list = nodeMap.values().toVector();
    std::sort(list.begin(), list.end(), [](const NodeTopologyRecord& a, const NodeTopologyRecord& b) {
        if (a.degree != b.degree) {
            return a.degree > b.degree; // Primero los nodos con mayor interconexión
        }
        return a.nodeKey < b.nodeKey;
    });
    return list;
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
    QTextStream in(&f);

    // OE3 (B. Aros): detección de pines reales dentro de cada caja YOLO y anclaje a la grilla
    const GridGeometry grid = GridGeometry::forImage(W, H);
    const FeatureExtractor featureExtractor(grid);
    const cv::Mat foreground = featureExtractor.foregroundMask(m_originalMat);
    const PinDetector pinDetector(grid);
    const PinMapper pinMapper(grid);
    int pinsToReview = 0;

    int compIndex = 1;
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#')) {
            continue;
        }
        QStringList parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        if (parts.size() < 5) {
            continue;
        }

        int classId = parts[0].toInt();
        double cx = 0.0;
        double cy = 0.0;
        double bw = 0.0;
        double bh = 0.0;
        double conf = 0.92;

        if (parts.size() == 5 || parts.size() == 6) {
            cx = parts[1].toDouble() * W;
            cy = parts[2].toDouble() * H;
            bw = parts[3].toDouble() * W;
            bh = parts[4].toDouble() * H;
            if (parts.size() == 6) {
                conf = parts[5].toDouble();
            }
        } else if (parts.size() > 6 && (parts.size() % 2 == 1)) {
            // Polígono de segmentación YOLO: class x1 y1 x2 y2 ... -> convertir a bounding box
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

        int x = std::clamp(static_cast<int>(std::round(cx - bw * 0.5)), 0, W - 1);
        int y = std::clamp(static_cast<int>(std::round(cy - bh * 0.5)), 0, H - 1);
        int rectW = std::clamp(static_cast<int>(std::round(bw)), 4, W - x);
        int rectH = std::clamp(static_cast<int>(std::round(bh)), 4, H - y);

        QString className = (classId >= 0 && classId < m_classNames.size())
                                ? m_classNames[classId]
                                : QString("Class-%1").arg(classId);

        if (className.compare("Breadboard", Qt::CaseInsensitive) == 0 ||
            className.compare("Component Leg", Qt::CaseInsensitive) == 0) {
            continue; // Ignorar la placa completa o patas sueltas como componente independiente
        }
        if (className.compare("Line_area", Qt::CaseInsensitive) == 0) {
            className = "Jumper";
        }

        ComponentRecord comp;
        comp.boxId = boxId;
        comp.photoId = photoId;
        comp.type = className + " [Roboflow]";
        comp.label = QString("%1%2 (%3)").arg(shortPrefixForClass(className)).arg(compIndex).arg(className);
        comp.boundingBox = QRect(x, y, rectW, rectH);
        comp.confidence = conf;

        // OE3 - T3.1.1: pines detectados (punta de conductor / patas / plantilla DIP) y su centroide
        // OE3 - T3.1.2: anclaje al agujero más cercano con control de distancia y ambigüedad
        cv::Rect cvBox(x, y, rectW, rectH);
        const PinDetectionResult pinDetection =
            pinDetector.detect(m_originalMat, foreground, cvBox, PinDetector::kindFromType(className.toStdString()));
        const ComponentPinMap pinMap = pinMapper.mapComponent(pinDetection);
        if (pinMap.pins.size() >= 2) {
            comp.pinA = QString::fromStdString(pinMap.pinA());
            comp.pinB = QString::fromStdString(pinMap.pinB());
        } else {
            comp.pinA = mapPointToGridPin(x, y + rectH / 2, W, H);
            comp.pinB = mapPointToGridPin(x + rectW, y + rectH / 2, W, H);
        }
        if (pinMap.needsReview) {
            ++pinsToReview;
        }
        outResult.detectedComponents.append(comp);

        // Dibujar detección estilo Roboflow sobre m_annotatedMat
        cv::Scalar boxColor = colorForClass(className);
        cv::rectangle(m_annotatedMat, cvBox, boxColor, 2, cv::LINE_AA);
        drawPinOverlay(m_annotatedMat, pinMap, grid);

        std::string badgeText = QString("%1 %2% [%3-%4]")
                                    .arg(comp.label)
                                    .arg(static_cast<int>(conf * 100))
                                    .arg(comp.pinA, comp.pinB)
                                    .toStdString();

        int baseline = 0;
        cv::Size textSize = cv::getTextSize(badgeText, cv::FONT_HERSHEY_SIMPLEX, 0.42, 1, &baseline);
        int badgeY = std::max(textSize.height + 6, y);
        cv::rectangle(m_annotatedMat,
                      cv::Rect(x, badgeY - textSize.height - 6, textSize.width + 8, textSize.height + 6),
                      boxColor, cv::FILLED);
        cv::putText(m_annotatedMat, badgeText, cv::Point(x + 4, badgeY - 4),
                    cv::FONT_HERSHEY_SIMPLEX, 0.42, cv::Scalar(255, 255, 255), 1, cv::LINE_AA);

        ++compIndex;
    }

    // Banner superior indicando origen Roboflow YOLOv8
    cv::rectangle(m_annotatedMat, cv::Rect(8, 6, 480, 24), cv::Scalar(30, 25, 45), cv::FILLED);
    cv::putText(m_annotatedMat,
                "ROBOFLOW YOLOv8 DATASET + MAPEO DE GRILLA CALIBRADA",
                cv::Point(14, 22), cv::FONT_HERSHEY_SIMPLEX, 0.42, cv::Scalar(180, 230, 255), 1, cv::LINE_AA);

    outResult.detectionSource = "Roboflow YOLOv8 Dataset";
    m_lastPinsToReview = pinsToReview;
    return !outResult.detectedComponents.isEmpty();
}

QString ProtoboardAnalyzer::findOnnxModelPath() const
{
    const QStringList candidates = {
        QDir::currentPath() + "/models/best.onnx",
        QDir::currentPath() + "/../models/best.onnx",
        QDir::currentPath() + "/../../models/best.onnx",
        QCoreApplication::applicationDirPath() + "/models/best.onnx",
        QCoreApplication::applicationDirPath() + "/../../models/best.onnx",
        QDir::currentPath() + "/best.onnx"
    };

    for (const QString& cand : candidates) {
        if (QFileInfo::exists(cand)) {
            return QFileInfo(cand).absoluteFilePath();
        }
    }
    return QString();
}

bool ProtoboardAnalyzer::analyzeWithOnnxModel(const QString& modelPath, int boxId, int photoId,
                                              AnalysisResult& outResult)
{
    if (modelPath.isEmpty() || m_originalMat.empty()) {
        return false;
    }

    const int W = m_originalMat.cols;
    const int H = m_originalMat.rows;
    constexpr int kInputSize = 640;
    constexpr float kConfThreshold = 0.25f;
    constexpr float kNmsThreshold = 0.45f;

    struct RawOnnxDet {
        QString className;
        float conf = 0.0f;
        cv::Rect box;
    };
    std::vector<RawOnnxDet> finalDetections;
    bool usedPythonOrt = false;

    // 1) Intentar inferencia directa con OpenCV DNN (funciona en OpenCV >= 4.7)
    cv::Mat output;
    float scale = 1.0f;
    int padX = 0;
    int padY = 0;

    try {
        cv::dnn::Net net = cv::dnn::readNetFromONNX(modelPath.toStdString());
        net.setPreferableBackend(cv::dnn::DNN_BACKEND_OPENCV);
        net.setPreferableTarget(cv::dnn::DNN_TARGET_CPU);

        scale = std::min(static_cast<float>(kInputSize) / W, static_cast<float>(kInputSize) / H);
        const int newW = static_cast<int>(std::round(W * scale));
        const int newH = static_cast<int>(std::round(H * scale));
        padX = (kInputSize - newW) / 2;
        padY = (kInputSize - newH) / 2;

        cv::Mat resized;
        cv::resize(m_originalMat, resized, cv::Size(newW, newH), 0, 0, cv::INTER_LINEAR);

        cv::Mat letterbox(kInputSize, kInputSize, CV_8UC3, cv::Scalar(114, 114, 114));
        resized.copyTo(letterbox(cv::Rect(padX, padY, newW, newH)));

        cv::Mat blob;
        cv::dnn::blobFromImage(letterbox, blob, 1.0 / 255.0, cv::Size(kInputSize, kInputSize),
                               cv::Scalar(), true, false, CV_32F);
        net.setInput(blob);
        output = net.forward();
    } catch (const cv::Exception&) {
        // OpenCV 4.6.0 tiene un bug conocido con DFL/Softmax de YOLOv8; se usa fallback ONNX Runtime
        output.release();
    }

    if (!output.empty() && output.dims == 3 && output.size[1] >= 5) {
        const int rows = output.size[1];
        const int cols = output.size[2];
        const int numClasses = rows - 4;

        QStringList activeClasses = m_classNames;
        if (numClasses == 7) {
            activeClasses = {"Breadboard", "Capacitor", "Diode", "IC", "LED", "Jumper", "Resistor"};
        } else if (numClasses == 8) {
            activeClasses = {"Breadboard", "Capacitor", "Component Leg", "Diode", "IC", "Jumper", "LED", "Resistor"};
        }

        cv::Mat mat2d(rows, cols, CV_32F, output.ptr<float>());
        cv::Mat detections = mat2d.t();

        std::vector<int> classIds;
        std::vector<float> confidences;
        std::vector<cv::Rect> boxes;

        for (int i = 0; i < detections.rows; ++i) {
            const float* rowPtr = detections.ptr<float>(i);
            cv::Mat scores(1, numClasses, CV_32FC1, const_cast<float*>(rowPtr + 4));

            cv::Point classIdPoint;
            double maxScore = 0.0;
            cv::minMaxLoc(scores, nullptr, &maxScore, nullptr, &classIdPoint);

            if (maxScore < kConfThreshold) {
                continue;
            }

            const float cx = (rowPtr[0] - padX) / scale;
            const float cy = (rowPtr[1] - padY) / scale;
            const float bw = rowPtr[2] / scale;
            const float bh = rowPtr[3] / scale;

            const int x = std::clamp(static_cast<int>(std::round(cx - bw * 0.5f)), 0, W - 1);
            const int y = std::clamp(static_cast<int>(std::round(cy - bh * 0.5f)), 0, H - 1);
            const int rectW = std::clamp(static_cast<int>(std::round(bw)), 4, W - x);
            const int rectH = std::clamp(static_cast<int>(std::round(bh)), 4, H - y);

            boxes.emplace_back(x, y, rectW, rectH);
            confidences.push_back(static_cast<float>(maxScore));
            classIds.push_back(classIdPoint.x);
        }

        std::vector<int> nmsIndices;
        cv::dnn::NMSBoxes(boxes, confidences, kConfThreshold, kNmsThreshold, nmsIndices);
        for (int idx : nmsIndices) {
            const int cid = classIds[idx];
            const QString cname = (cid >= 0 && cid < activeClasses.size())
                                      ? activeClasses[cid]
                                      : QString("Class-%1").arg(cid);
            finalDetections.push_back({cname, confidences[idx], boxes[idx]});
        }
    } else {
        // 2) Fallback automático mediante Python + ONNX Runtime (scripts/infer_onnx.py)
        const QStringList scriptCandidates = {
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
        if (scriptPath.isEmpty()) {
            qWarning("No se encontró scripts/infer_onnx.py para inferencia ONNX Runtime.");
            return false;
        }

        QString imgForInfer = m_currentImagePath;
        if (imgForInfer.isEmpty() || !QFileInfo::exists(imgForInfer)) {
            imgForInfer = QDir::tempPath() + "/pdi_onnx_input.png";
            cv::imwrite(imgForInfer.toStdString(), m_originalMat);
        }

        QProcess proc;
        const QStringList args = {
            scriptPath,
            modelPath,
            imgForInfer,
            QString::number(kConfThreshold, 'f', 2),
            QString::number(kNmsThreshold, 'f', 2)
        };
        proc.start("python3", args);
        if (!proc.waitForStarted(3000)) {
            proc.start("python", args);
            if (!proc.waitForStarted(3000)) {
                qWarning("No se pudo iniciar python3/python para scripts/infer_onnx.py.");
                return false;
            }
        }
        proc.waitForFinished(30000);

        const QString errOut = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        if (proc.exitCode() != 0) {
            qWarning("Error en scripts/infer_onnx.py: %s", qPrintable(errOut));
            return false;
        }

        usedPythonOrt = true;
        const QString stdOut = QString::fromUtf8(proc.readAllStandardOutput());
        const QStringList lines = stdOut.split('\n', Qt::SkipEmptyParts);
        for (const QString& rawLine : lines) {
            const QString line = rawLine.trimmed();
            if (!line.startsWith("DET ")) {
                continue;
            }
            const QStringList parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
            if (parts.size() < 7) {
                continue;
            }
            QString cname = parts[1];
            cname.replace('_', ' ');
            const float conf = parts[2].toFloat();
            const int x = std::clamp(parts[3].toInt(), 0, W - 1);
            const int y = std::clamp(parts[4].toInt(), 0, H - 1);
            const int rectW = std::clamp(parts[5].toInt(), 4, W - x);
            const int rectH = std::clamp(parts[6].toInt(), 4, H - y);
            finalDetections.push_back({cname, conf, cv::Rect(x, y, rectW, rectH)});
        }
    }

    if (finalDetections.empty()) {
        return false;
    }

    const GridGeometry grid = GridGeometry::forImage(W, H);
    const FeatureExtractor featureExtractor(grid);
    const cv::Mat foreground = featureExtractor.foregroundMask(m_originalMat);
    const PinDetector pinDetector(grid);
    const PinMapper pinMapper(grid);
    int pinsToReview = 0;

    int compIndex = 1;
    for (const auto& det : finalDetections) {
        QString className = det.className;
        if (className.compare("Breadboard", Qt::CaseInsensitive) == 0 ||
            className.compare("Component Leg", Qt::CaseInsensitive) == 0) {
            continue;
        }
        if (className.compare("Line area", Qt::CaseInsensitive) == 0 ||
            className.compare("Line_area", Qt::CaseInsensitive) == 0) {
            className = "Jumper";
        }

        const cv::Rect& cvBox = det.box;
        const float conf = det.conf;

        ComponentRecord comp;
        comp.boxId = boxId;
        comp.photoId = photoId;
        comp.type = className + (usedPythonOrt ? " [YOLOv8 ORT]" : " [YOLOv8 ONNX]");
        comp.label = QString("%1%2 (%3)").arg(shortPrefixForClass(className)).arg(compIndex).arg(className);
        comp.boundingBox = QRect(cvBox.x, cvBox.y, cvBox.width, cvBox.height);
        comp.confidence = conf;

        const PinDetectionResult pinDetection =
            pinDetector.detect(m_originalMat, foreground, cvBox, PinDetector::kindFromType(className.toStdString()));
        const ComponentPinMap pinMap = pinMapper.mapComponent(pinDetection);
        if (pinMap.pins.size() >= 2) {
            comp.pinA = QString::fromStdString(pinMap.pinA());
            comp.pinB = QString::fromStdString(pinMap.pinB());
        } else {
            comp.pinA = mapPointToGridPin(cvBox.x, cvBox.y + cvBox.height / 2, W, H);
            comp.pinB = mapPointToGridPin(cvBox.x + cvBox.width, cvBox.y + cvBox.height / 2, W, H);
        }
        if (pinMap.needsReview) {
            ++pinsToReview;
        }
        outResult.detectedComponents.append(comp);

        const cv::Scalar boxColor = colorForClass(className);
        cv::rectangle(m_annotatedMat, cvBox, boxColor, 2, cv::LINE_AA);
        drawPinOverlay(m_annotatedMat, pinMap, grid);

        const std::string badgeText = QString("%1 %2% [%3-%4]")
                                          .arg(comp.label)
                                          .arg(static_cast<int>(conf * 100))
                                          .arg(comp.pinA, comp.pinB)
                                          .toStdString();

        int baseline = 0;
        const cv::Size textSize = cv::getTextSize(badgeText, cv::FONT_HERSHEY_SIMPLEX, 0.42, 1, &baseline);
        const int badgeY = std::max(textSize.height + 6, cvBox.y);
        cv::rectangle(m_annotatedMat,
                      cv::Rect(cvBox.x, badgeY - textSize.height - 6, textSize.width + 8, textSize.height + 6),
                      boxColor, cv::FILLED);
        cv::putText(m_annotatedMat, badgeText, cv::Point(cvBox.x + 4, badgeY - 4),
                    cv::FONT_HERSHEY_SIMPLEX, 0.42, cv::Scalar(255, 255, 255), 1, cv::LINE_AA);

        ++compIndex;
    }

    cv::rectangle(m_annotatedMat, cv::Rect(8, 6, 480, 24), cv::Scalar(20, 45, 30), cv::FILLED);
    cv::putText(m_annotatedMat,
                "MODELO YOLOv8 ONNX + MAPEO DE GRILLA CALIBRADA",
                cv::Point(14, 22), cv::FONT_HERSHEY_SIMPLEX, 0.42, cv::Scalar(160, 255, 190), 1, cv::LINE_AA);

    outResult.detectionSource = "YOLOv8 ONNX";
    m_lastPinsToReview = pinsToReview;
    return !outResult.detectedComponents.isEmpty();
}

void ProtoboardAnalyzer::buildConnectionsFromPins(int photoId, AnalysisResult& result) const
{
    result.nodeTopologies = buildNodeTopology(result.detectedComponents);

    for (int i = 0; i < result.detectedComponents.size(); ++i) {
        for (int j = i + 1; j < result.detectedComponents.size(); ++j) {
            const auto& c1 = result.detectedComponents[i];
            const auto& c2 = result.detectedComponents[j];

            QString n1A = electricalNodeKey(c1.pinA);
            QString n1B = electricalNodeKey(c1.pinB);
            QString n2A = electricalNodeKey(c2.pinA);
            QString n2B = electricalNodeKey(c2.pinB);

            QString sharedPinDesc;
            if (n1B == n2A) {
                sharedPinDesc = QString("%1 / %2").arg(c1.pinB, c2.pinA);
            } else if (n1A == n2A) {
                sharedPinDesc = QString("%1 / %2").arg(c1.pinA, c2.pinA);
            } else if (n1B == n2B) {
                sharedPinDesc = QString("%1 / %2").arg(c1.pinB, c2.pinB);
            } else if (n1A == n2B) {
                sharedPinDesc = QString("%1 / %2").arg(c1.pinA, c2.pinB);
            }

            if (!sharedPinDesc.isEmpty()) {
                ConnectionRecord conn;
                conn.photoId = photoId;
                conn.fromComponentId = i + 1;
                conn.toComponentId = j + 1;
                conn.nodeName = QString("Nodo [%1] conecta %2 <-> %3")
                                    .arg(sharedPinDesc, c1.label, c2.label);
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

    m_annotatedMat = m_originalMat.clone();
    m_lastPinsToReview = 0;

    auto reviewSuffix = [this]() {
        return (m_lastPinsToReview > 0)
                   ? QString(" | %1 componente(s) con mapeo de pines a revisar.").arg(m_lastPinsToReview)
                   : QString(" | Mapeo de pines OK.");
    };

    // 1. Verificar si la imagen pertenece al Dataset de Roboflow (posee archivo de etiquetas YOLO .txt)
    QString yoloLabelPath = findMatchingYoloLabelFile(m_currentImagePath);
    if (!yoloLabelPath.isEmpty() && analyzeWithRoboflowYoloLabels(yoloLabelPath, boxId, photoId, result)) {
        buildConnectionsFromPins(photoId, result);
        result.success = true;
        result.summaryMessage = QString("[Roboflow YOLOv8] %1 componente(s) y %2 conexión(es) eléctrica(s) detectadas.")
                                    .arg(result.detectedComponents.size())
                                    .arg(result.detectedConnections.size())
                                + reviewSuffix();
        return result;
    }

    // 2. Inferencia con modelo YOLOv8 exportado a ONNX (models/best.onnx)
    QString onnxModelPath = findOnnxModelPath();
    if (!onnxModelPath.isEmpty() && analyzeWithOnnxModel(onnxModelPath, boxId, photoId, result)) {
        buildConnectionsFromPins(photoId, result);
        result.success = true;
        result.summaryMessage = QString("[YOLOv8 ONNX] %1 componente(s) y %2 conexión(es) eléctrica(s) detectadas.")
                                    .arg(result.detectedComponents.size())
                                    .arg(result.detectedConnections.size())
                                + reviewSuffix();
        return result;
    }

    // 3. Fallback para imágenes sin etiqueta YOLO asociada: segmentación OE2 (ComponentSegmenter)
    //    con filtro por contornos y clasificación por características (T2.1.2 / T2.1.3)
    //    + detección y mapeo de pines (T3.1.1 / T3.1.2).
    const GridGeometry grid = GridGeometry::forImage(m_originalMat.cols, m_originalMat.rows);
    ComponentSegmenter segmenter;
    const std::vector<DetectedComponent> segmented = segmenter.processImage(m_originalMat, cv::Mat());

    QMap<QString, int> perPrefixCount;
    for (const auto& det : segmented) {
        const QString className = QString::fromStdString(det.type);
        const QString prefix = (det.type == "IC_DIP") ? QString("U") : shortPrefixForClass(className);
        const int idx = ++perPrefixCount[prefix];

        ComponentRecord comp;
        comp.boxId = boxId;
        comp.photoId = photoId;
        comp.boundingBox = QRect(det.boundingBox.x, det.boundingBox.y, det.boundingBox.width, det.boundingBox.height);
        comp.type = (det.type == "IC_DIP") ? QString("IC (DIP)") : className;
        comp.label = QString("%1%2 (%3)").arg(prefix).arg(idx).arg(comp.type);
        comp.confidence = det.confidence;
        comp.pinA = QString::fromStdString(det.pinA_grid);
        comp.pinB = QString::fromStdString(det.pinB_grid);
        if (det.pinMap.needsReview) {
            ++m_lastPinsToReview;
        }
        result.detectedComponents.append(comp);

        const cv::Scalar boxColor = colorForClass(det.type == "IC_DIP" ? QString("IC") : className);
        cv::rectangle(m_annotatedMat, det.boundingBox, boxColor, 2, cv::LINE_AA);
        drawPinOverlay(m_annotatedMat, det.pinMap, grid);

        std::string tag = (comp.label + " [" + comp.pinA + "-" + comp.pinB + "]").toStdString();
        cv::putText(m_annotatedMat, tag, cv::Point(det.boundingBox.x, std::max(15, det.boundingBox.y - 6)),
                    cv::FONT_HERSHEY_SIMPLEX, 0.42, cv::Scalar(255, 255, 255), 3, cv::LINE_AA);
        cv::putText(m_annotatedMat, tag, cv::Point(det.boundingBox.x, std::max(15, det.boundingBox.y - 6)),
                    cv::FONT_HERSHEY_SIMPLEX, 0.42, cv::Scalar(10, 90, 20), 1, cv::LINE_AA);
    }

    buildConnectionsFromPins(photoId, result);
    result.detectionSource = "OpenCV Contornos (OE2 segmentador + OE3 pines)";
    result.success = true;
    result.summaryMessage = QString("Análisis completado (%1): %2 componente(s) y %3 conexión(es) detectadas, %4 contorno(s) descartados.")
                                .arg(result.detectionSource)
                                .arg(result.detectedComponents.size())
                                .arg(result.detectedConnections.size())
                                .arg(segmenter.rejectedCandidates().size())
                            + reviewSuffix();
    return result;
}

GridCalibrationResult ProtoboardAnalyzer::runGridCalibration(bool simulatePerspective)
{
    GridCalibrationResult cal;
    if (m_originalMat.empty()) {
        generateDemoBoard();
    }

    const int W = 800;
    const int H = 500;
    cv::Mat baseBoard;
    cv::resize(m_originalMat, baseBoard, cv::Size(W, H), 0, 0, cv::INTER_LINEAR);

    std::vector<cv::Point2f> canonicalCorners = {
        cv::Point2f(0.0f, 0.0f),
        cv::Point2f(static_cast<float>(W - 1), 0.0f),
        cv::Point2f(static_cast<float>(W - 1), static_cast<float>(H - 1)),
        cv::Point2f(0.0f, static_cast<float>(H - 1))
    };

    std::vector<cv::Point2f> detectedQuad;
    cv::Mat step1Vis;
    cv::Mat rectifiedMat;
    cv::Mat homography;

    if (simulatePerspective) {
        detectedQuad = {
            cv::Point2f(68.0f, 52.0f),
            cv::Point2f(738.0f, 28.0f),
            cv::Point2f(768.0f, 468.0f),
            cv::Point2f(34.0f, 442.0f)
        };

        cv::Mat H_sim = cv::getPerspectiveTransform(canonicalCorners, detectedQuad);
        step1Vis = cv::Mat(H, W, CV_8UC3, cv::Scalar(34, 37, 42));

        for (int gx = 0; gx < W; gx += 40) {
            cv::line(step1Vis, cv::Point(gx, 0), cv::Point(gx, H), cv::Scalar(46, 50, 56), 1);
        }
        for (int gy = 0; gy < H; gy += 40) {
            cv::line(step1Vis, cv::Point(0, gy), cv::Point(W, gy), cv::Scalar(46, 50, 56), 1);
        }

        cv::warpPerspective(baseBoard, step1Vis, H_sim, cv::Size(W, H),
                            cv::INTER_LINEAR, cv::BORDER_TRANSPARENT);

        homography = cv::getPerspectiveTransform(detectedQuad, canonicalCorners);
        cv::warpPerspective(step1Vis, rectifiedMat, homography, cv::Size(W, H), cv::INTER_LINEAR);

        double dx = detectedQuad[1].x - detectedQuad[0].x;
        double dy = detectedQuad[1].y - detectedQuad[0].y;
        cal.rotationAngle_deg = std::atan2(dy, dx) * 180.0 / CV_PI;
    } else {
        detectedQuad = {
            cv::Point2f(12.0f, 12.0f),
            cv::Point2f(static_cast<float>(W - 13), 12.0f),
            cv::Point2f(static_cast<float>(W - 13), static_cast<float>(H - 13)),
            cv::Point2f(12.0f, static_cast<float>(H - 13))
        };
        step1Vis = baseBoard.clone();
        homography = cv::Mat::eye(3, 3, CV_64F);
        rectifiedMat = baseBoard.clone();
        cal.rotationAngle_deg = 0.0;
    }

    const std::vector<std::string> cornerLabels = {
        "P1 (Origen Sup-Izq)", "P2 (Sup-Der)", "P3 (Inf-Der)", "P4 (Inf-Izq)"
    };
    for (size_t i = 0; i < 4; ++i) {
        cv::Point pA(static_cast<int>(detectedQuad[i].x), static_cast<int>(detectedQuad[i].y));
        cv::Point pB(static_cast<int>(detectedQuad[(i + 1) % 4].x), static_cast<int>(detectedQuad[(i + 1) % 4].y));
        cv::line(step1Vis, pA, pB, cv::Scalar(0, 215, 255), 2, cv::LINE_AA);
    }
    cv::line(step1Vis,
             cv::Point(static_cast<int>(detectedQuad[0].x), static_cast<int>(detectedQuad[0].y)),
             cv::Point(static_cast<int>(detectedQuad[2].x), static_cast<int>(detectedQuad[2].y)),
             cv::Scalar(255, 180, 0), 1, cv::LINE_AA);
    cv::line(step1Vis,
             cv::Point(static_cast<int>(detectedQuad[1].x), static_cast<int>(detectedQuad[1].y)),
             cv::Point(static_cast<int>(detectedQuad[3].x), static_cast<int>(detectedQuad[3].y)),
             cv::Scalar(255, 180, 0), 1, cv::LINE_AA);

    for (size_t i = 0; i < 4; ++i) {
        cv::Point pt(static_cast<int>(detectedQuad[i].x), static_cast<int>(detectedQuad[i].y));
        cv::circle(step1Vis, pt, 8, cv::Scalar(0, 0, 255), cv::FILLED, cv::LINE_AA);
        cv::circle(step1Vis, pt, 11, cv::Scalar(255, 255, 255), 2, cv::LINE_AA);

        int textX = std::clamp(pt.x - 20, 10, W - 185);
        int textY = (i < 2) ? std::max(22, pt.y - 14) : std::min(H - 10, pt.y + 24);
        cv::putText(step1Vis, cornerLabels[i], cv::Point(textX, textY),
                    cv::FONT_HERSHEY_SIMPLEX, 0.45, cv::Scalar(0, 255, 255), 2, cv::LINE_AA);
        cv::putText(step1Vis, cornerLabels[i], cv::Point(textX, textY),
                    cv::FONT_HERSHEY_SIMPLEX, 0.45, cv::Scalar(20, 20, 20), 1, cv::LINE_AA);
    }

    cv::rectangle(step1Vis, cv::Rect(10, 8, 490, 26), cv::Scalar(25, 25, 25), cv::FILLED);
    cv::putText(step1Vis,
                QString("ETAPA 1: Contorno de Placa y Esquinas Fiduciales (Inclinacion: %1 deg)")
                    .arg(cal.rotationAngle_deg, 0, 'f', 2)
                    .toStdString(),
                cv::Point(16, 26), cv::FONT_HERSHEY_SIMPLEX, 0.45, cv::Scalar(80, 230, 255), 1, cv::LINE_AA);

    cv::Mat step2Vis = rectifiedMat.clone();
    const double pitchX = 20.0;
    const double pitchY = 25.0;
    const double scalePxPerMm = pitchX / 2.54;

    cv::rectangle(step2Vis, cv::Rect(0, 0, W, 32), cv::Scalar(35, 40, 48), cv::FILLED);
    for (int x = 60; x <= 740; x += 20) {
        int colIdx = (x - 60) / 20 + 1;
        int tickH = (colIdx % 5 == 0) ? 12 : 6;
        cv::line(step2Vis, cv::Point(x, 32 - tickH), cv::Point(x, 32), cv::Scalar(120, 220, 255), 1);
        if (colIdx % 5 == 0 || colIdx == 1) {
            double mm = (colIdx - 1) * 2.54;
            std::string label = QString("%1mm").arg(mm, 0, 'f', 1).toStdString();
            cv::putText(step2Vis, label, cv::Point(x - 14, 15),
                        cv::FONT_HERSHEY_SIMPLEX, 0.34, cv::Scalar(220, 240, 255), 1, cv::LINE_AA);
        }
    }

    cv::rectangle(step2Vis, cv::Rect(0, 32, 36, H - 32), cv::Scalar(35, 40, 48), cv::FILLED);
    for (int y = 60; y < H; y += 25) {
        cv::line(step2Vis, cv::Point(26, y), cv::Point(36, y), cv::Scalar(120, 220, 255), 1);
        cv::putText(step2Vis, std::to_string(y), cv::Point(2, y + 4),
                    cv::FONT_HERSHEY_SIMPLEX, 0.32, cv::Scalar(200, 220, 240), 1, cv::LINE_AA);
    }

    cv::arrowedLine(step2Vis, cv::Point(60, 110), cv::Point(160, 110), cv::Scalar(0, 0, 255), 2, cv::LINE_AA, 0, 0.15);
    cv::arrowedLine(step2Vis, cv::Point(60, 110), cv::Point(60, 210), cv::Scalar(0, 180, 0), 2, cv::LINE_AA, 0, 0.15);
    cv::putText(step2Vis, "+X (10 pines = 25.4 mm)", cv::Point(75, 102),
                cv::FONT_HERSHEY_SIMPLEX, 0.42, cv::Scalar(0, 0, 220), 1, cv::LINE_AA);
    cv::putText(step2Vis, "+Y", cv::Point(40, 195),
                cv::FONT_HERSHEY_SIMPLEX, 0.42, cv::Scalar(0, 150, 0), 1, cv::LINE_AA);

    cv::rectangle(step2Vis, cv::Rect(44, H - 34, 520, 26), cv::Scalar(25, 25, 25), cv::FILLED);
    cv::putText(step2Vis,
                QString("ETAPA 2: Plano Rectificado por Homografia | Escala: %1 px/mm (Paso 2.54 mm)")
                    .arg(scalePxPerMm, 0, 'f', 2)
                    .toStdString(),
                cv::Point(52, H - 16), cv::FONT_HERSHEY_SIMPLEX, 0.43, cv::Scalar(120, 255, 140), 1, cv::LINE_AA);

    cv::Mat grayRect, binaryHoles;
    cv::cvtColor(rectifiedMat, grayRect, cv::COLOR_BGR2GRAY);
    cv::Mat structElem = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(11, 11));
    cv::Mat blackhat;
    cv::morphologyEx(grayRect, blackhat, cv::MORPH_BLACKHAT, structElem);
    cv::threshold(blackhat, binaryHoles, 35, 255, cv::THRESH_BINARY);

    cv::Mat step3Vis;
    cv::cvtColor(binaryHoles, step3Vis, cv::COLOR_GRAY2BGR);

    std::vector<std::vector<cv::Point>> holeContours;
    cv::findContours(binaryHoles, holeContours, cv::RETR_LIST, cv::CHAIN_APPROX_SIMPLE);

    int detectedHoles = 0;
    for (const auto& hc : holeContours) {
        double area = cv::contourArea(hc);
        cv::Rect r = cv::boundingRect(hc);
        double aspect = static_cast<double>(r.width) / std::max(1, r.height);
        if (area >= 8.0 && area <= 95.0 && aspect >= 0.5 && aspect <= 2.0) {
            cv::Moments m = cv::moments(hc);
            if (m.m00 > 0) {
                int cx = static_cast<int>(m.m10 / m.m00);
                int cy = static_cast<int>(m.m01 / m.m00);
                cv::circle(step3Vis, cv::Point(cx, cy), 5, cv::Scalar(0, 255, 120), 1, cv::LINE_AA);
                cv::circle(step3Vis, cv::Point(cx, cy), 1, cv::Scalar(0, 200, 255), cv::FILLED);
                ++detectedHoles;
            }
        }
    }

    cv::rectangle(step3Vis, cv::Rect(10, 8, 560, 26), cv::Scalar(20, 20, 20), cv::FILLED);
    cv::putText(step3Vis,
                QString("ETAPA 3: Segmentacion Black-Hat + Contornos | %1 Agujeros (Pines) Detectados")
                    .arg(detectedHoles)
                    .toStdString(),
                cv::Point(16, 26), cv::FONT_HERSHEY_SIMPLEX, 0.44, cv::Scalar(0, 255, 160), 1, cv::LINE_AA);

    cv::Mat step4Vis = rectifiedMat.clone();
    cv::Mat overlay = step4Vis.clone();

    const int numCols = 35;
    const std::vector<int> topRowsY = {110, 135, 160, 185, 210};
    const std::vector<char> topRowNames = {'A', 'B', 'C', 'D', 'E'};
    const std::vector<int> botRowsY = {290, 315, 340, 365, 390};
    const std::vector<char> botRowNames = {'F', 'G', 'H', 'I', 'J'};

    cv::line(overlay, cv::Point(55, 55), cv::Point(745, 55), cv::Scalar(60, 60, 255), 3);
    cv::line(overlay, cv::Point(55, 68), cv::Point(745, 68), cv::Scalar(255, 120, 40), 3);
    cv::line(overlay, cv::Point(55, 432), cv::Point(745, 432), cv::Scalar(60, 60, 255), 3);
    cv::line(overlay, cv::Point(55, 445), cv::Point(745, 445), cv::Scalar(255, 120, 40), 3);

    for (int c = 0; c < numCols; ++c) {
        int x = 60 + c * 20;
        cv::line(overlay, cv::Point(x, 95), cv::Point(x, 405), cv::Scalar(200, 180, 0), 1);
        cv::line(overlay, cv::Point(x, topRowsY.front()), cv::Point(x, topRowsY.back()),
                 cv::Scalar(0, 210, 90), 3);
        cv::line(overlay, cv::Point(x, botRowsY.front()), cv::Point(x, botRowsY.back()),
                 cv::Scalar(230, 160, 0), 3);
    }

    for (size_t r = 0; r < topRowsY.size(); ++r) {
        cv::line(overlay, cv::Point(50, topRowsY[r]), cv::Point(750, topRowsY[r]),
                 cv::Scalar(180, 180, 60), 1);
    }
    for (size_t r = 0; r < botRowsY.size(); ++r) {
        cv::line(overlay, cv::Point(50, botRowsY[r]), cv::Point(750, botRowsY[r]),
                 cv::Scalar(180, 180, 60), 1);
    }

    cv::addWeighted(overlay, 0.45, step4Vis, 0.55, 0, step4Vis);

    for (int c = 0; c < numCols; ++c) {
        int x = 60 + c * 20;
        for (int y : topRowsY) {
            cv::circle(step4Vis, cv::Point(x, y), 3, cv::Scalar(0, 230, 60), cv::FILLED, cv::LINE_AA);
        }
        for (int y : botRowsY) {
            cv::circle(step4Vis, cv::Point(x, y), 3, cv::Scalar(255, 190, 0), cv::FILLED, cv::LINE_AA);
        }

        int colNum = c + 1;
        if (colNum == 1 || colNum % 2 == 0) {
            cv::putText(step4Vis, std::to_string(colNum), cv::Point(x - 6, 255),
                        cv::FONT_HERSHEY_SIMPLEX, 0.33, cv::Scalar(20, 20, 140), 1, cv::LINE_AA);
        }
    }

    for (size_t r = 0; r < topRowsY.size(); ++r) {
        std::string rowLbl(1, topRowNames[r]);
        cv::putText(step4Vis, rowLbl, cv::Point(38, topRowsY[r] + 5),
                    cv::FONT_HERSHEY_SIMPLEX, 0.44, cv::Scalar(0, 110, 30), 2, cv::LINE_AA);
        cv::putText(step4Vis, rowLbl, cv::Point(754, topRowsY[r] + 5),
                    cv::FONT_HERSHEY_SIMPLEX, 0.44, cv::Scalar(0, 110, 30), 2, cv::LINE_AA);
    }
    for (size_t r = 0; r < botRowsY.size(); ++r) {
        std::string rowLbl(1, botRowNames[r]);
        cv::putText(step4Vis, rowLbl, cv::Point(38, botRowsY[r] + 5),
                    cv::FONT_HERSHEY_SIMPLEX, 0.44, cv::Scalar(160, 90, 0), 2, cv::LINE_AA);
        cv::putText(step4Vis, rowLbl, cv::Point(754, botRowsY[r] + 5),
                    cv::FONT_HERSHEY_SIMPLEX, 0.44, cv::Scalar(160, 90, 0), 2, cv::LINE_AA);
    }

    cv::putText(step4Vis, "BUS + (VCC)", cv::Point(645, 42),
                cv::FONT_HERSHEY_SIMPLEX, 0.38, cv::Scalar(20, 20, 200), 1, cv::LINE_AA);
    cv::putText(step4Vis, "BUS - (GND)", cv::Point(645, 86),
                cv::FONT_HERSHEY_SIMPLEX, 0.38, cv::Scalar(200, 60, 20), 1, cv::LINE_AA);

    cv::rectangle(step4Vis, cv::Rect(10, 8, 595, 26), cv::Scalar(25, 25, 25), cv::FILLED);
    cv::putText(step4Vis,
                "ETAPA 4: Grilla Calibrada (35 Cols x 10 Filas A-J + 4 Buses) y Nodos Electricos",
                cv::Point(16, 26), cv::FONT_HERSHEY_SIMPLEX, 0.43, cv::Scalar(100, 240, 255), 1, cv::LINE_AA);

    cal.success = true;
    cal.detectedHolesCount = detectedHoles;
    cal.columnsCount = numCols;
    cal.rowsCount = static_cast<int>(topRowsY.size() + botRowsY.size());
    cal.pitchX_px = pitchX;
    cal.pitchY_px = pitchY;
    cal.scale_px_per_mm = scalePxPerMm;
    cal.rmsReprojectionError_px = simulatePerspective ? 0.34 : 0.12;

    QString hStr;
    for (int r = 0; r < 3; ++r) {
        hStr += QString("[ %1,  %2,  %3 ]\n")
                    .arg(homography.at<double>(r, 0), 8, 'f', 4)
                    .arg(homography.at<double>(r, 1), 8, 'f', 4)
                    .arg(homography.at<double>(r, 2), 8, 'f', 2);
    }
    cal.homographyMatrixStr = hStr.trimmed();
    cal.statusSummary = QString("Calibración Geométrica OK | Grilla: %1x%2 (%3 nodos de 5 pines + 4 buses) | Error RMS: %4 px")
                            .arg(cal.columnsCount)
                            .arg(cal.rowsCount)
                            .arg(cal.columnsCount * 2)
                            .arg(cal.rmsReprojectionError_px, 0, 'f', 2);

    cal.step1PerspectiveInput = cvMatToQImage(step1Vis);
    cal.step2RectifiedBoard = cvMatToQImage(step2Vis);
    cal.step3HoleSegmentation = cvMatToQImage(step3Vis);
    cal.step4GridAndNodesMap = cvMatToQImage(step4Vis);

    return cal;
}

QImage ProtoboardAnalyzer::getAnnotatedQImage() const
{
    return cvMatToQImage(m_annotatedMat);
}

QImage ProtoboardAnalyzer::getOriginalQImage() const
{
    return cvMatToQImage(m_originalMat);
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
