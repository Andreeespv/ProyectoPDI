#include "database/DatabaseManager.h"
#include "vision/ProtoboardAnalyzer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <iostream>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#define ASSERT_TRUE(cond, msg)                                                        \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::cerr << "[FALLO] " << (msg) << " en linea " << __LINE__ << "\n";     \
            return 1;                                                                 \
        }                                                                             \
    } while (0)

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);

    // 1. Pruebas de mapeo eléctrico de nodos, expansión DIP y cortocircuitos
    ASSERT_TRUE(pdi::ProtoboardAnalyzer::electricalNodeKey("C11") == "TOP_COL_11",
                "C11 debe mapear a TOP_COL_11");
    ASSERT_TRUE(pdi::ProtoboardAnalyzer::electricalNodeKey("H24") == "BOT_COL_24",
                "H24 debe mapear a BOT_COL_24");
    ASSERT_TRUE(pdi::ProtoboardAnalyzer::electricalNodeKey("11") == "COL_11",
                "Consulta de columna '11' debe mapear a COL_11 y no a BOT_COL_1");

    const QStringList dipPins = pdi::ProtoboardAnalyzer::expandPinSpec("E16..E19");
    ASSERT_TRUE(dipPins.size() == 4 && dipPins.contains("E17") && dipPins.contains("E18"),
                "Expansion de pines DIP E16..E19 incorrecta");

    // Verificar detección de cortocircuito en 2 terminales vs inmunidad en IC DIP
    QVector<pdi::ComponentRecord> testComps;
    pdi::ComponentRecord icComp;
    icComp.label = "U1 (IC)";
    icComp.type = "IC [YOLOv8 ONNX]";
    icComp.pinA = "E16..E19";
    icComp.pinB = "F16..F19";
    testComps.append(icComp);

    pdi::ComponentRecord shortedRes;
    shortedRes.label = "R1 (Resistor)";
    shortedRes.type = "Resistor [YOLOv8 ONNX]";
    shortedRes.pinA = "A10";
    shortedRes.pinB = "E10";
    testComps.append(shortedRes);

    const auto topo = pdi::ProtoboardAnalyzer::buildNodeTopology(testComps);
    bool foundShortOn10 = false;
    bool falseShortOnIC = false;
    for (const auto& n : topo) {
        if (n.nodeKey == "TOP_COL_10" && n.hasShortCircuitWarning) {
            foundShortOn10 = true;
        }
        if (n.nodeKey.startsWith("TOP_COL_16") && n.hasShortCircuitWarning) {
            falseShortOnIC = true;
        }
    }
    ASSERT_TRUE(foundShortOn10, "Debe detectar cortocircuito cuando ambos pines de R1 caen en TOP_COL_10");
    ASSERT_TRUE(!falseShortOnIC, "Un IC DIP no debe marcar falso cortocircuito");

    // 2. Prueba de regresión OpenCV Clásico en alta resolución (2400x1500): CERO falsos agujeros
    pdi::ProtoboardAnalyzer analyzer;
    analyzer.generateDemoBoard();
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid(), "Directorio temporal valido");

    const QString hiResPath = tempDir.filePath("hires_board.jpg");
    {
        QImage origImg = analyzer.getOriginalQImage().scaled(2400, 1500, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        ASSERT_TRUE(origImg.save(hiResPath), "Guardar imagen 2400x1500 de prueba");
    }

    ASSERT_TRUE(analyzer.loadImage(hiResPath), "Cargar imagen 2400x1500");
    analyzer.setDetectionMode(pdi::DetectionMode::ClassicalOpenCV);
    pdi::AnalysisResult classicalRes = analyzer.analyzeBoard(1, 1);
    ASSERT_TRUE(classicalRes.success, "Analisis clasico exitoso");
    ASSERT_TRUE(classicalRes.detectedComponents.size() >= 3 && classicalRes.detectedComponents.size() <= 15,
                "OpenCV Clasico no debe detectar cientos de agujeros en alta resolucion");

    // 3. Prueba de inferencia con el modelo entrenado YOLOv8 ONNX (cv::dnn)
    analyzer.setDetectionMode(pdi::DetectionMode::OnnxOnly);
    ASSERT_TRUE(analyzer.loadOnnxModel(), "El modelo entrenado dataset/roboflow_breadboard/best.onnx debe cargar en cv::dnn");

    analyzer.generateDemoBoard();
    pdi::AnalysisResult demoOnnxRes = analyzer.analyzeBoard(1, 1);
    ASSERT_TRUE(demoOnnxRes.success, "Inferencia ONNX en Demo Board exitosa");
    ASSERT_TRUE(demoOnnxRes.detectedComponents.size() >= 5,
                "YOLOv8 ONNX debe detectar los componentes de la protoboard Demo");
    std::cout << "[OK] Demo Board ONNX: " << demoOnnxRes.detectedComponents.size()
              << " componentes en " << demoOnnxRes.inferenceTimeMs << " ms\n";

    const QString rf02Path = analyzer.datasetDirectory() + "/valid/images/rf_02_oscilador_ic555.png";
    if (QFile::exists(rf02Path)) {
        ASSERT_TRUE(analyzer.loadImage(rf02Path), "Carga de rf_02_oscilador_ic555.png");
        pdi::AnalysisResult rf02Res = analyzer.analyzeBoard(1, 2);
        ASSERT_TRUE(rf02Res.success && rf02Res.detectedComponents.size() >= 5,
                    "YOLOv8 ONNX debe detectar los componentes del oscilador IC555");
        std::cout << "[OK] rf_02_oscilador_ic555 ONNX: " << rf02Res.detectedComponents.size()
                  << " componentes y " << rf02Res.detectedConnections.size() << " conexiones\n";
    }

    // 4. Prueba de Calibración Geométrica por Homografía
    pdi::GridCalibrationResult calPersp = analyzer.runGridCalibration(true);
    ASSERT_TRUE(calPersp.success && calPersp.columnsCount == 35 && calPersp.rowsCount == 10,
                "Calibracion geometrica con perspectiva simulada exitosa");
    pdi::GridCalibrationResult calDirect = analyzer.runGridCalibration(false);
    ASSERT_TRUE(calDirect.success && calDirect.detectedHolesCount > 100,
                "Segmentacion morfologica de pines exitosa");

    // 5. Prueba de Persistencia Transaccional SQLite, Integridad de IDs y Exportación
    const QString dbFile = tempDir.filePath("test_pdi.db");
    pdi::DatabaseManager db(dbFile);
    ASSERT_TRUE(db.initialize(), "Inicializacion SQLite");

    int boxId = db.createBox("Caja Test Automatizado", "Inventario de prueba CTest");
    ASSERT_TRUE(boxId > 0, "Creacion de Caja");

    // Insertar una foto previa para desplazar el autoincrement de components.id (> 1)
    int dummyPhoto = db.addBoardPhoto(boxId, "dummy.png", "Dummy");
    pdi::ComponentRecord dummyComp;
    dummyComp.boxId = boxId;
    dummyComp.photoId = dummyPhoto;
    dummyComp.type = "Resistor";
    dummyComp.label = "R_dummy";
    dummyComp.pinA = "A1";
    dummyComp.pinB = "A5";
    dummyComp.confidence = 0.9;
    db.addComponent(dummyComp);

    int realPhotoId = db.addBoardPhoto(boxId, "DEMO_SYNTHETIC_BOARD", "YOLOv8 ONNX");
    ASSERT_TRUE(db.saveAnalysisResult(boxId, realPhotoId, demoOnnxRes),
                "Guardado transaccional de analisis");

    const auto savedComps = db.getComponentsByPhoto(realPhotoId);
    const auto savedConns = db.getConnectionsByPhoto(realPhotoId);
    ASSERT_TRUE(!savedComps.isEmpty(), "Componentes persistidos en SQLite");

    QSet<int> validDbCompIds;
    for (const auto& sc : savedComps) {
        ASSERT_TRUE(sc.id > 1, "ID autoincremental mayor que 1");
        validDbCompIds.insert(sc.id);
    }
    for (const auto& conn : savedConns) {
        ASSERT_TRUE(validDbCompIds.contains(conn.fromComponentId) && validDbCompIds.contains(conn.toComponentId),
                    "Las conexiones deben referenciar IDs reales de la tabla components");
    }

    // Consultas por columna numérica ("18") y exportación
    const auto col18Comps = db.getComponentsByNode(realPhotoId, "18");
    ASSERT_TRUE(!col18Comps.isEmpty(), "Consulta por columna numerica '18' debe encontrar componentes conectados");

    ASSERT_TRUE(db.exportPhotoReportToJson(realPhotoId, tempDir.filePath("out.json")), "Exportacion JSON");
    ASSERT_TRUE(db.exportPhotoReportToCsv(realPhotoId, tempDir.filePath("out.csv")), "Exportacion CSV");
    ASSERT_TRUE(db.exportPhotoNetlistToSpice(realPhotoId, tempDir.filePath("out.cir")), "Exportacion SPICE");

    ASSERT_TRUE(db.deleteBoardPhoto(dummyPhoto), "Eliminacion limpia de foto");
    ASSERT_TRUE(db.getComponentsByPhoto(dummyPhoto).isEmpty(), "Borrado en cascada de componentes");

    std::cout << "[EXITO] Todas las pruebas de vision IA, calibracion, topologia y SQLite pasaron correctamente.\n";
    return 0;
}
