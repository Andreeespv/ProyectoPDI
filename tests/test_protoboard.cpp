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

    // 3. Prueba de inferencia con el modelo entrenado best.onnx (cv::dnn) y filtrado de protoboard
    ASSERT_TRUE(analyzer.loadOnnxModel(), "El modelo entrenado best.onnx debe cargar en cv::dnn");

    // 3a. Imagen sin protoboard: NO debe reconocer componentes falsos en una mesa vacía
    {
        cv::Mat emptyDesk(600, 800, CV_8UC3, cv::Scalar(160, 162, 165));
        cv::rectangle(emptyDesk, cv::Rect(80, 70, 60, 22), cv::Scalar(40, 60, 220), cv::FILLED);
        const QString noBoardPath = tempDir.filePath("no_protoboard.jpg");
        cv::imwrite(noBoardPath.toStdString(), emptyDesk);

        analyzer.setDetectionMode(pdi::DetectionMode::OnnxOnly);
        ASSERT_TRUE(analyzer.loadImage(noBoardPath), "Cargar imagen sin protoboard");
        pdi::AnalysisResult noBoardRes = analyzer.analyzeBoard(1, 1);
        ASSERT_TRUE(!noBoardRes.boardDetected && noBoardRes.detectedComponents.isEmpty(),
                    "Imagen sin protoboard no debe detectar componentes sueltos");
    }

    // 3b. Protoboard sobre mesa con objetos fuera de la placa y cortados en el borde de la imagen
    {
        analyzer.generateDemoBoard();
        QImage boardImg = analyzer.getOriginalQImage();
        QImage deskScene(1200, 900, QImage::Format_RGB888);
        deskScene.fill(QColor(145, 148, 152));
        {
            // Incrustar protoboard en (200, 200, 800, 500) y dibujar objetos falsos fuera y en el borde
            cv::Mat sceneMat(900, 1200, CV_8UC3, cv::Scalar(145, 148, 152));
            cv::Mat rgbBoard(boardImg.height(), boardImg.width(), CV_8UC3,
                             const_cast<uchar*>(boardImg.bits()), static_cast<size_t>(boardImg.bytesPerLine()));
            cv::Mat bgrBoard;
            cv::cvtColor(rgbBoard, bgrBoard, cv::COLOR_RGB2BGR);
            bgrBoard.copyTo(sceneMat(cv::Rect(200, 200, 800, 500)));

            // Componente suelto arriba a la derecha en la mesa (fuera de la protoboard)
            cv::rectangle(sceneMat, cv::Rect(1040, 60, 65, 22), cv::Scalar(30, 50, 220), cv::FILLED);
            // Objeto cortado en el borde izquierdo fuera de la imagen
            cv::rectangle(sceneMat, cv::Rect(0, 420, 70, 24), cv::Scalar(30, 190, 40), cv::FILLED);

            const QString scenePath = tempDir.filePath("desk_with_out_of_board_items.png");
            cv::imwrite(scenePath.toStdString(), sceneMat);

            analyzer.setDetectionMode(pdi::DetectionMode::ClassicalOpenCV);
            ASSERT_TRUE(analyzer.loadImage(scenePath), "Cargar escena con componentes fuera de la protoboard");
            pdi::AnalysisResult sceneRes = analyzer.analyzeBoard(1, 1);
            ASSERT_TRUE(sceneRes.boardDetected, "Debe detectar la protoboard dentro de la mesa");
            for (const auto& comp : sceneRes.detectedComponents) {
                ASSERT_TRUE(comp.boundingBox.center().x() >= 170 && comp.boundingBox.center().x() <= 1030 &&
                            comp.boundingBox.center().y() >= 170 && comp.boundingBox.center().y() <= 730,
                            "Ningun componente fuera de la protoboard o en el borde debe ser reconocido");
            }
        }
    }

    // 3c. Verificación directa con fotografías reales si están disponibles en Documentos (Windows o Docker)
    const QStringList realTestPhotos = {
        "C:/Users/andre/Documents/IMG_5395.jpg",
        "C:/Users/andre/Documents/dasas.jpg",
        "C:/Users/andre/Documents/image.png",
        "C:/Users/andre/Documents/imagdsdsdse.png",
        "/C/Users/andre/Documents/IMG_5395.jpg",
        "/C/Users/andre/Documents/dasas.jpg",
        "/C/Users/andre/Documents/image.png",
        "/C/Users/andre/Documents/imagdsdsdse.png"
    };
    analyzer.setDetectionMode(pdi::DetectionMode::OnnxOnly);
    for (const QString& realPhoto : realTestPhotos) {
        if (!QFile::exists(realPhoto)) {
            continue;
        }
        ASSERT_TRUE(analyzer.loadImage(realPhoto), "Carga de foto real");
        pdi::AnalysisResult realRes = analyzer.analyzeBoard(1, 1);
        ASSERT_TRUE(realRes.success && realRes.boardDetected,
                    "El nuevo modelo best.onnx debe detectar la protoboard en fotos reales");
        ASSERT_TRUE(!realRes.detectedComponents.isEmpty(),
                    "El nuevo modelo best.onnx debe detectar componentes reales sobre la protoboard");
        std::cout << "[OK] Foto real " << realPhoto.toStdString()
                  << " -> Protoboard: [" << realRes.detectedBoardRect.x() << "," << realRes.detectedBoardRect.y()
                  << " " << realRes.detectedBoardRect.width() << "x" << realRes.detectedBoardRect.height() << "] | "
                  << realRes.detectedComponents.size() << " componentes | "
                  << realRes.detectedConnections.size() << " conexiones (" << realRes.inferenceTimeMs << " ms)\n";
        for (const auto& c : realRes.detectedComponents) {
            std::cout << "     - " << c.label.toStdString() << " (" << c.type.toStdString()
                      << ") [" << c.pinA.toStdString() << " - " << c.pinB.toStdString() << "]\n";
            if (realPhoto.endsWith("imagdsdsdse.png")) {
                // El diodo suelto arriba a la derecha en la mesa NO debe incluirse
                ASSERT_TRUE(c.boundingBox.bottom() > realRes.detectedBoardRect.top() - 15,
                            "No debe reconocer el diodo suelto fuera de la protoboard en imagdsdsdse.png");
            }
        }
    }

    // 3d. Demo Board en modo Auto para validar topología y persistencia SQLite
    analyzer.setDetectionMode(pdi::DetectionMode::Auto);
    analyzer.generateDemoBoard();
    pdi::AnalysisResult demoOnnxRes = analyzer.analyzeBoard(1, 1);
    ASSERT_TRUE(demoOnnxRes.success && demoOnnxRes.detectedComponents.size() >= 5,
                "Analisis en modo Auto sobre Demo Board exitoso");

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
