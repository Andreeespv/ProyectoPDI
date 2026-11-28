#include "ui/MainWindow.h"
#include "ui/GridCalibrationDialog.h"
#include "ui_MainWindow.h"

#include <QApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPixmap>
#include <QResizeEvent>

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_db("protoboard_data.db")
{
    ui->setupUi(this);

    ui->tableComponents->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);

    m_calibrationTab = new pdi::GridCalibrationDialog(&m_analyzer, this);
    ui->tabViewer->addTab(m_calibrationTab, "Diagnóstico: Grilla / Calibración");

    if (!m_db.initialize()) {
        QMessageBox::critical(this, "Error de Base de Datos",
                              "No se pudo inicializar SQLite:\n" + m_db.lastError());
    } else {
        statusBar()->showMessage("SQLite conectado (protoboard_data.db) | Dataset Roboflow YOLOv8 activo.");
    }

    connect(ui->btnNewBox, &QPushButton::clicked, this, &MainWindow::onCreateNewBox);
    connect(ui->comboBoxes, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onBoxSelectionChanged);
    connect(ui->comboRoboflowSamples, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onRoboflowSampleSelected);
    connect(ui->btnLoadPhoto, &QPushButton::clicked, this, &MainWindow::onLoadPhoto);
    connect(ui->btnDemoBoard, &QPushButton::clicked, this, &MainWindow::onGenerateDemoBoard);
    connect(ui->btnAnalyze, &QPushButton::clicked, this, &MainWindow::onAnalyzeBoard);
    connect(ui->listPhotos, &QListWidget::itemSelectionChanged, this, &MainWindow::onPhotoHistorySelected);

    connect(ui->comboTypeFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onQueryFilterChanged);
    connect(ui->lineEditNodeQuery, &QLineEdit::textChanged,
            this, &MainWindow::onQueryFilterChanged);
    connect(ui->btnClearQuery, &QPushButton::clicked,
            this, &MainWindow::onClearQueryFilter);
    connect(ui->listConnections, &QListWidget::itemDoubleClicked,
            this, &MainWindow::onTopologyItemDoubleClicked);

    connect(ui->btnExport, &QPushButton::clicked, this, &MainWindow::onExportReportDialog);
    connect(ui->actionExportReport, &QAction::triggered, this, &MainWindow::onExportReportDialog);
    connect(ui->actionExportCsv, &QAction::triggered, this, &MainWindow::onExportCsv);
    connect(ui->actionExportJson, &QAction::triggered, this, &MainWindow::onExportJson);
    connect(ui->actionExportSpice, &QAction::triggered, this, &MainWindow::onExportSpice);
    connect(ui->actionExit, &QAction::triggered, qApp, &QApplication::quit);

    refreshTypeFilterCombo();
    refreshBoxesCombo();
    refreshRoboflowSamplesCombo();
}

MainWindow::~MainWindow()
{
    delete ui;
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    if (!m_currentDisplayedImage.isNull()) {
        updateCanvasImage(m_currentDisplayedImage);
    }
}

int MainWindow::currentBoxId() const
{
    if (ui->comboBoxes->currentIndex() < 0) {
        return -1;
    }
    return ui->comboBoxes->currentData().toInt();
}

void MainWindow::refreshTypeFilterCombo()
{
    ui->comboTypeFilter->blockSignals(true);
    ui->comboTypeFilter->clear();
    ui->comboTypeFilter->addItem("Todos los tipos", "");
    const QStringList classes = m_analyzer.getRoboflowClassNames();
    for (const QString& cls : classes) {
        ui->comboTypeFilter->addItem(cls, cls);
    }
    ui->comboTypeFilter->blockSignals(false);
}

void MainWindow::refreshBoxesCombo()
{
    ui->comboBoxes->blockSignals(true);
    ui->comboBoxes->clear();

    const QVector<pdi::BoxRecord> boxes = m_db.getAllBoxes();
    for (const auto& box : boxes) {
        ui->comboBoxes->addItem(QString("[Caja #%1] %2").arg(box.id).arg(box.name), box.id);
    }
    ui->comboBoxes->blockSignals(false);

    if (ui->comboBoxes->count() > 0) {
        ui->comboBoxes->setCurrentIndex(0);
        onBoxSelectionChanged(0);
    }
}

void MainWindow::refreshRoboflowSamplesCombo()
{
    ui->comboRoboflowSamples->blockSignals(true);
    ui->comboRoboflowSamples->clear();

    const QVector<pdi::RoboflowSampleItem> samples = m_analyzer.getRoboflowSamples();
    for (const auto& s : samples) {
        ui->comboRoboflowSamples->addItem(s.title, s.imagePath);
    }
    ui->comboRoboflowSamples->blockSignals(false);

    if (ui->comboRoboflowSamples->count() > 0) {
        ui->comboRoboflowSamples->setCurrentIndex(0);
        onRoboflowSampleSelected(0);
    }
}

void MainWindow::refreshPhotosForCurrentBox()
{
    ui->listPhotos->blockSignals(true);
    ui->listPhotos->clear();

    int boxId = currentBoxId();
    if (boxId > 0) {
        const QVector<pdi::BoardPhotoRecord> photos = m_db.getPhotosByBox(boxId);
        for (const auto& photo : photos) {
            auto* item = new QListWidgetItem(
                QString("Foto #%1 | %2 (%3)").arg(photo.id).arg(photo.imagePath, photo.capturedAt)
                );
            item->setData(Qt::UserRole, photo.id);
            item->setData(Qt::UserRole + 1, photo.imagePath);
            ui->listPhotos->addItem(item);
        }
    }
    ui->listPhotos->blockSignals(false);
}

void MainWindow::onCreateNewBox()
{
    bool ok = false;
    QString name = QInputDialog::getText(this, "Nueva Caja de Componentes",
                                         "Nombre o código de la Caja (ej. Caja Grupo 3):",
                                         QLineEdit::Normal, "", &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }

    QString desc = QInputDialog::getText(this, "Descripción de la Caja",
                                         "Descripción opcional del inventario de la caja:",
                                         QLineEdit::Normal, "", &ok);

    int newId = m_db.createBox(name, desc);
    if (newId < 0) {
        QMessageBox::warning(this, "Error", "No se pudo crear la caja:\n" + m_db.lastError());
        return;
    }

    refreshBoxesCombo();
    int idx = ui->comboBoxes->findData(newId);
    if (idx >= 0) {
        ui->comboBoxes->setCurrentIndex(idx);
    }
    statusBar()->showMessage(QString("Caja '%1' creada con ID %2.").arg(name).arg(newId));
}

void MainWindow::onBoxSelectionChanged(int index)
{
    Q_UNUSED(index);
    m_currentPhotoId = -1;
    refreshPhotosForCurrentBox();
    ui->tableComponents->setRowCount(0);
    ui->listConnections->clear();
}

void MainWindow::onRoboflowSampleSelected(int index)
{
    if (index < 0) {
        return;
    }
    QString filePath = ui->comboRoboflowSamples->itemData(index).toString();
    if (filePath.isEmpty()) {
        return;
    }

    if (m_analyzer.loadImage(filePath)) {
        m_currentImagePath = filePath;
        m_currentPhotoId = -1;
        updateCanvasImage(m_analyzer.getOriginalQImage());
        if (m_calibrationTab) {
            m_calibrationTab->refreshCalibration();
        }
        statusBar()->showMessage("Muestra Roboflow cargada (" + ui->comboRoboflowSamples->currentText()
                                 + "). Pulsa 'Analizar y Guardar'.");
    }
}

void MainWindow::onLoadPhoto()
{
    QString startDir = m_analyzer.datasetDirectory();
    QString filePath = QFileDialog::getOpenFileName(
        this, "Seleccionar Foto de Protoboard (o imagen del Dataset Roboflow)", startDir,
        "Imágenes (*.png *.jpg *.jpeg *.bmp)"
        );

    if (filePath.isEmpty()) {
        return;
    }

    if (!m_analyzer.loadImage(filePath)) {
        QMessageBox::warning(this, "Error OpenCV", "No se pudo abrir la imagen seleccionada.");
        return;
    }

    m_currentImagePath = filePath;
    m_currentPhotoId = -1;
    updateCanvasImage(m_analyzer.getOriginalQImage());
    if (m_calibrationTab) {
        m_calibrationTab->refreshCalibration();
    }
    statusBar()->showMessage("Imagen cargada: " + filePath + ". Pulsa 'Analizar y Guardar'.");
}

void MainWindow::onGenerateDemoBoard()
{
    m_analyzer.generateDemoBoard();
    m_currentImagePath = "DEMO_SYNTHETIC_BOARD";
    m_currentPhotoId = -1;
    updateCanvasImage(m_analyzer.getOriginalQImage());
    if (m_calibrationTab) {
        m_calibrationTab->refreshCalibration();
    }
    statusBar()->showMessage("Protoboard sintética generada con OpenCV. Pulsa 'Analizar y Guardar'.");
}

void MainWindow::onAnalyzeBoard()
{
    int boxId = currentBoxId();
    if (boxId < 0) {
        QMessageBox::warning(this, "Sin Caja", "Primero selecciona o crea una Caja de componentes.");
        return;
    }

    if (!m_analyzer.hasImage()) {
        QMessageBox::information(this, "Sin Imagen",
                                 "Primero selecciona una muestra de Roboflow, carga una foto o pulsa 'Generar Demo'.");
        return;
    }

    int photoId = m_db.addBoardPhoto(boxId, m_currentImagePath, "Análisis Roboflow + OpenCV");
    if (photoId < 0) {
        QMessageBox::warning(this, "Error BD", "No se pudo registrar la foto:\n" + m_db.lastError());
        return;
    }

    pdi::AnalysisResult result = m_analyzer.analyzeBoard(boxId, photoId);
    if (!result.success) {
        QMessageBox::warning(this, "Error de Análisis", result.summaryMessage);
        return;
    }

    // --- CORRECCIÓN SEGURA PARA EVITAR CIERRES (CRASH) ---
    // Obtenemos la QImage directamente del analizador
    QImage qImg = m_analyzer.getOriginalQImage();
    if (!qImg.isNull()) {
        // Aseguramos formato estándar RGB32 / ARGB32 para una conversión limpia a cv::Mat
        QImage convImg = qImg.convertToFormat(QImage::Format_RGB888);
        cv::Mat rgbView(convImg.height(), convImg.width(), CV_8UC3,
                        const_cast<uchar*>(convImg.bits()), convImg.bytesPerLine());
        // QImage entrega RGB; OpenCV (y los descriptores de color del segmentador) esperan BGR
        cv::Mat currentImg;
        cv::cvtColor(rgbView, currentImg, cv::COLOR_RGB2BGR);

        // Creamos una máscara de las mismas dimensiones de la imagen para evitar fallos de memoria
        cv::Mat boardMask = cv::Mat::ones(currentImg.size(), CV_8UC1) * 255;

        if (!currentImg.empty()) {
            // Ejecutamos la segmentación de manera segura
            m_currentDetectedComponents = m_segmenter.processImage(currentImg, boardMask);
        }
    }

    for (const auto& comp : result.detectedComponents) {
        m_db.addComponent(comp);
    }
    for (const auto& conn : result.detectedConnections) {
        m_db.addConnection(conn);
    }

    m_currentPhotoId = photoId;
    updateCanvasImage(m_analyzer.getAnnotatedQImage());
    refreshPhotosForCurrentBox();
    onQueryFilterChanged();

    if (m_calibrationTab) {
        m_calibrationTab->refreshCalibration();
    }

    statusBar()->showMessage(result.summaryMessage + QString(" | OE2 Segmentados: %1 comp.").arg(m_currentDetectedComponents.size()));
}
void MainWindow::onPhotoHistorySelected()
{
    auto items = ui->listPhotos->selectedItems();
    if (items.isEmpty()) {
        return;
    }

    int photoId = items.first()->data(Qt::UserRole).toInt();
    QString path = items.first()->data(Qt::UserRole + 1).toString();
    m_currentPhotoId = photoId;

    if (path == "DEMO_SYNTHETIC_BOARD") {
        m_analyzer.generateDemoBoard();
        m_analyzer.analyzeBoard(currentBoxId(), photoId);
        updateCanvasImage(m_analyzer.getAnnotatedQImage());
    } else if (m_analyzer.loadImage(path)) {
        m_analyzer.analyzeBoard(currentBoxId(), photoId);
        updateCanvasImage(m_analyzer.getAnnotatedQImage());
    }

    if (m_calibrationTab) {
        m_calibrationTab->refreshCalibration();
    }

    onQueryFilterChanged();
}

void MainWindow::onQueryFilterChanged()
{
    if (m_currentPhotoId <= 0) {
        return;
    }

    pdi::ComponentQueryFilter filter;
    filter.boxId = currentBoxId();
    filter.photoId = m_currentPhotoId;
    filter.typeSubstring = ui->comboTypeFilter->currentData().toString();
    filter.nodeOrPinFilter = ui->lineEditNodeQuery->text().trimmed();

    const QVector<pdi::ComponentRecord> filteredComps = m_db.queryComponents(filter);
    const QVector<pdi::ConnectionRecord> allConns = m_db.getConnectionsByPhoto(m_currentPhotoId);
    const QVector<pdi::NodeTopologyRecord> topologies = pdi::ProtoboardAnalyzer::buildNodeTopology(filteredComps);

    populateAnalysisTables(filteredComps, allConns, topologies);
}

void MainWindow::onClearQueryFilter()
{
    ui->comboTypeFilter->blockSignals(true);
    ui->lineEditNodeQuery->blockSignals(true);
    ui->comboTypeFilter->setCurrentIndex(0);
    ui->lineEditNodeQuery->clear();
    ui->comboTypeFilter->blockSignals(false);
    ui->lineEditNodeQuery->blockSignals(false);

    onQueryFilterChanged();
}

void MainWindow::onTopologyItemDoubleClicked(QListWidgetItem* item)
{
    if (!item) {
        return;
    }
    QString nodeKey = item->data(Qt::UserRole).toString();
    if (!nodeKey.isEmpty()) {
        ui->lineEditNodeQuery->setText(nodeKey);
        statusBar()->showMessage("Filtrando componentes conectados al nodo eléctrico: " + nodeKey);
    }
}

void MainWindow::populateAnalysisTables(const QVector<pdi::ComponentRecord>& components,
                                        const QVector<pdi::ConnectionRecord>& connections,
                                        const QVector<pdi::NodeTopologyRecord>& topologies)
{
    ui->tableComponents->setRowCount(components.size());
    for (int row = 0; row < components.size(); ++row) {
        const auto& c = components[row];
        ui->tableComponents->setItem(row, 0, new QTableWidgetItem(c.label));
        ui->tableComponents->setItem(row, 1, new QTableWidgetItem(c.type));
        ui->tableComponents->setItem(row, 2, new QTableWidgetItem(
                                                 QString("%1 (%2)").arg(c.pinA, pdi::ProtoboardAnalyzer::electricalNodeKey(c.pinA))
                                                 ));
        ui->tableComponents->setItem(row, 3, new QTableWidgetItem(
                                                 QString("%1 (%2)").arg(c.pinB, pdi::ProtoboardAnalyzer::electricalNodeKey(c.pinB))
                                                 ));
        ui->tableComponents->setItem(row, 4, new QTableWidgetItem(
                                                 QString::number(c.confidence * 100.0, 'f', 1) + "%"
                                                 ));
    }

    ui->listConnections->clear();

    if (!topologies.isEmpty()) {
        auto* headerNodes = new QListWidgetItem(
            QString("=== TOPOLOGÍA DE NODOS (%1 nodos activos) ===").arg(topologies.size())
            );
        headerNodes->setForeground(QColor("#1565c0"));
        ui->listConnections->addItem(headerNodes);

        for (const auto& node : topologies) {
            QString statusTag = node.hasShortCircuitWarning
                                    ? "[ALERTA CORTO]"
                                    : (node.degree >= 2 ? "[NODO INTERCONEXIÓN]" : "[TERMINAL LIBRE]");
            QString text = QString("%1 %2 | Grado: %3 | Pines: [%4] -> %5")
                               .arg(statusTag,
                                    node.nodeKey,
                                    QString::number(node.degree),
                                    node.occupiedPins.join(", "),
                                    node.connectedLabels.join(" <-> "));
            auto* item = new QListWidgetItem(text);
            item->setData(Qt::UserRole, node.nodeKey);
            if (node.hasShortCircuitWarning) {
                item->setForeground(QColor("#c62828"));
            } else if (node.degree >= 2) {
                item->setForeground(QColor("#2e7d32"));
            }
            ui->listConnections->addItem(item);
        }
    }

    auto* headerConns = new QListWidgetItem("=== CONEXIONES ENTRE COMPONENTES ===");
    headerConns->setForeground(QColor("#1565c0"));
    ui->listConnections->addItem(headerConns);

    if (connections.isEmpty()) {
        ui->listConnections->addItem("Sin conexiones directas detectadas entre componentes.");
    } else {
        for (const auto& conn : connections) {
            ui->listConnections->addItem(QString("[OK] %1").arg(conn.nodeName));
        }
    }
}

int MainWindow::ensureActivePhotoAnalyzed()
{
    if (m_currentPhotoId > 0) {
        return m_currentPhotoId;
    }
    if (m_analyzer.hasImage() && currentBoxId() > 0) {
        onAnalyzeBoard();
        return m_currentPhotoId;
    }
    return -1;
}

void MainWindow::onExportReportDialog()
{
    performExportWithFilter(
        "json",
        "Reporte JSON (*.json);;Tabla CSV para Excel (*.csv);;Netlist SPICE (*.cir *.net)"
        );
}

void MainWindow::onExportCsv()
{
    performExportWithFilter("csv", "Tabla CSV para Excel (*.csv)");
}

void MainWindow::onExportJson()
{
    performExportWithFilter("json", "Reporte JSON (*.json)");
}

void MainWindow::onExportSpice()
{
    performExportWithFilter("cir", "Netlist SPICE (*.cir *.net)");
}

void MainWindow::performExportWithFilter(const QString& defaultExt, const QString& fileFilter)
{
    int photoId = ensureActivePhotoAnalyzed();
    if (photoId <= 0) {
        QMessageBox::warning(this, "Exportación",
                             "Primero analiza una protoboard o selecciona una foto del historial.");
        return;
    }

    QString defaultFileName = QString("reporte_protoboard_foto_%1.%2").arg(photoId).arg(defaultExt);
    QString selectedFilter;
    QString filePath = QFileDialog::getSaveFileName(
        this,
        "Exportar Topología de Nodos y Componentes",
        defaultFileName,
        fileFilter,
        &selectedFilter
        );

    if (filePath.isEmpty()) {
        return;
    }

    QString ext = QFileInfo(filePath).suffix().toLower();
    if (ext.isEmpty()) {
        if (selectedFilter.contains("csv", Qt::CaseInsensitive)) {
            ext = "csv";
        } else if (selectedFilter.contains("cir", Qt::CaseInsensitive) ||
                   selectedFilter.contains("spice", Qt::CaseInsensitive)) {
            ext = "cir";
        } else {
            ext = defaultExt;
        }
        filePath += "." + ext;
    }

    bool ok = false;
    if (ext == "csv") {
        ok = m_db.exportPhotoReportToCsv(photoId, filePath);
    } else if (ext == "cir" || ext == "net" || ext == "spice") {
        ok = m_db.exportPhotoNetlistToSpice(photoId, filePath);
    } else {
        ok = m_db.exportPhotoReportToJson(photoId, filePath);
    }

    if (!ok) {
        QMessageBox::critical(this, "Error de Exportación",
                              "No se pudo exportar el archivo:\n" + m_db.lastError());
        return;
    }

    statusBar()->showMessage("Reporte y topología exportados correctamente en: " + filePath);
    QMessageBox::information(
        this,
        "Exportación Completada",
        QString("El reporte y la topología de nodos se han exportado con éxito en:\n%1").arg(filePath)
        );
}

void MainWindow::updateCanvasImage(const QImage& img)
{
    m_currentDisplayedImage = img;
    if (img.isNull()) {
        return;
    }

    QPixmap pix = QPixmap::fromImage(img);
    ui->labelImageCanvas->setPixmap(
        pix.scaled(ui->labelImageCanvas->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)
        );
}