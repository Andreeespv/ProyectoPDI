#include "ui/MainWindow.h"
#include "ui/GridCalibrationDialog.h"
#include "ui_MainWindow.h"

#include <QFileDialog>
#include <QHeaderView>
#include <QInputDialog>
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

    // Pestaña secundaria discreta para la demostración de calibración geométrica y grilla
    m_calibrationTab = new pdi::GridCalibrationDialog(&m_analyzer, this);
    ui->tabViewer->addTab(m_calibrationTab, "Diagnóstico: Grilla / Calibración");

    // Inicializar base de datos SQLite
    if (!m_db.initialize()) {
        QMessageBox::critical(this, "Error de Base de Datos",
                              "No se pudo inicializar SQLite:\n" + m_db.lastError());
    } else {
        statusBar()->showMessage("SQLite conectado (protoboard_data.db) | Dataset Roboflow YOLOv8 activo.");
    }

    // Conectar señales de la interfaz
    connect(ui->btnNewBox, &QPushButton::clicked, this, &MainWindow::onCreateNewBox);
    connect(ui->comboBoxes, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onBoxSelectionChanged);
    connect(ui->comboRoboflowSamples, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onRoboflowSampleSelected);
    connect(ui->btnLoadPhoto, &QPushButton::clicked, this, &MainWindow::onLoadPhoto);
    connect(ui->btnDemoBoard, &QPushButton::clicked, this, &MainWindow::onGenerateDemoBoard);
    connect(ui->btnAnalyze, &QPushButton::clicked, this, &MainWindow::onAnalyzeBoard);
    connect(ui->listPhotos, &QListWidget::itemSelectionChanged, this, &MainWindow::onPhotoHistorySelected);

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

    // Registrar la foto en la base de datos vinculada a esta Caja
    int photoId = m_db.addBoardPhoto(boxId, m_currentImagePath, "Análisis Roboflow + OpenCV");
    if (photoId < 0) {
        QMessageBox::warning(this, "Error BD", "No se pudo registrar la foto:\n" + m_db.lastError());
        return;
    }

    // Ejecutar pipeline de Roboflow YOLOv8 + OpenCV
    pdi::AnalysisResult result = m_analyzer.analyzeBoard(boxId, photoId);
    if (!result.success) {
        QMessageBox::warning(this, "Error de Análisis", result.summaryMessage);
        return;
    }

    // Guardar componentes y conexiones en SQLite
    for (const auto& comp : result.detectedComponents) {
        m_db.addComponent(comp);
    }
    for (const auto& conn : result.detectedConnections) {
        m_db.addConnection(conn);
    }

    updateCanvasImage(m_analyzer.getAnnotatedQImage());
    refreshPhotosForCurrentBox();
    populateAnalysisTables(result.detectedComponents, result.detectedConnections);

    if (m_calibrationTab) {
        m_calibrationTab->refreshCalibration();
    }

    statusBar()->showMessage(result.summaryMessage);
}

void MainWindow::onPhotoHistorySelected()
{
    auto items = ui->listPhotos->selectedItems();
    if (items.isEmpty()) {
        return;
    }

    int photoId = items.first()->data(Qt::UserRole).toInt();
    QString path = items.first()->data(Qt::UserRole + 1).toString();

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

    const auto comps = m_db.getComponentsByPhoto(photoId);
    const auto conns = m_db.getConnectionsByPhoto(photoId);
    populateAnalysisTables(comps, conns);
}

void MainWindow::populateAnalysisTables(const QVector<pdi::ComponentRecord>& components,
                                        const QVector<pdi::ConnectionRecord>& connections)
{
    ui->tableComponents->setRowCount(components.size());
    for (int row = 0; row < components.size(); ++row) {
        const auto& c = components[row];
        ui->tableComponents->setItem(row, 0, new QTableWidgetItem(c.label));
        ui->tableComponents->setItem(row, 1, new QTableWidgetItem(c.type));
        ui->tableComponents->setItem(row, 2, new QTableWidgetItem(c.pinA));
        ui->tableComponents->setItem(row, 3, new QTableWidgetItem(c.pinB));
        ui->tableComponents->setItem(row, 4, new QTableWidgetItem(
            QString::number(c.confidence * 100.0, 'f', 1) + "%"
        ));
    }

    ui->listConnections->clear();
    if (connections.isEmpty()) {
        ui->listConnections->addItem("Sin conexiones directas detectadas entre componentes.");
    } else {
        for (const auto& conn : connections) {
            ui->listConnections->addItem(
                QString("[OK] %1").arg(conn.nodeName)
            );
        }
    }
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
