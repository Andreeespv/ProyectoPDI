#include "ui/MainWindow.h"
#include "ui/GridCalibrationDialog.h"
#include "ui_MainWindow.h"

#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCursor>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QListWidgetItem>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QResizeEvent>
#include <QSet>
#include <QSizePolicy>
#include <QStandardPaths>
#include <QTableWidgetItem>
#include <QToolButton>
#include <QToolTip>
#include <QUrl>
#include <QWheelEvent>

namespace {

bool componentMatchesNodeFilter(const pdi::ComponentRecord& comp, const QString& rawQuery)
{
    const QString q = rawQuery.trimmed().toUpper();
    if (q.isEmpty()) {
        return true;
    }

    if (comp.pinA.toUpper().contains(q) || comp.pinB.toUpper().contains(q)
        || comp.label.toUpper().contains(q) || comp.type.toUpper().contains(q)
        || comp.value.toUpper().contains(q)) {
        return true;
    }

    const QString targetNode = pdi::ProtoboardAnalyzer::electricalNodeKey(q);
    const QStringList allPins = pdi::ProtoboardAnalyzer::expandPinSpec(comp.pinA)
                                + pdi::ProtoboardAnalyzer::expandPinSpec(comp.pinB);

    for (const QString& p : allPins) {
        const QString pUp = p.toUpper();
        const QString pNode = pdi::ProtoboardAnalyzer::electricalNodeKey(pUp);
        if (pUp == q || pNode == q) {
            return true;
        }
        if (!targetNode.isEmpty()) {
            if (targetNode.startsWith("COL_")) {
                const QString colNum = targetNode.mid(4);
                if (pNode == ("TOP_COL_" + colNum) || pNode == ("BOT_COL_" + colNum)) {
                    return true;
                }
            } else if (pNode == targetNode) {
                return true;
            }
        }
    }
    return false;
}

bool isSupportedImageFile(const QString& path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    return (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "bmp");
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_db("protoboard_data.db")
{
    ui->setupUi(this);
    setAcceptDrops(true);
    applyDesktopTheme();
    setupTopMenus();
    setupViewerControls();

    ui->tableComponents->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    ui->tableComponents->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    ui->tableComponents->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    ui->tableComponents->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    ui->tableComponents->verticalHeader()->setVisible(false);

    ui->labelImageCanvas->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    ui->labelImageCanvas->setMouseTracking(true);
    ui->labelImageCanvas->installEventFilter(this);

    m_calibrationDialog = new pdi::GridCalibrationDialog(&m_analyzer, this);
    m_calibrationDialog->setWindowFlags(Qt::Window);
    m_calibrationDialog->setWindowTitle("Diagnóstico de Grilla y Calibración Geométrica (Homografía)");
    m_calibrationDialog->resize(1080, 680);
    // Al corregir las esquinas de la placa, el mapeo de pines usa la nueva grilla
    connect(m_calibrationDialog, &pdi::GridCalibrationDialog::boardCornersChanged, this, [this]() {
        runLivePreviewIfEnabled();
        statusBar()->showMessage("Esquinas de la placa actualizadas: los pines se mapean con la nueva grilla. "
                                 "Pulse 'Analizar' para guardar el resultado.");
    });

    if (!m_db.initialize()) {
        QMessageBox::critical(this, "Error de Base de Datos",
                              "No se pudo inicializar SQLite:\n" + m_db.lastError());
    } else {
        statusBar()->showMessage("Listo.");
    }

    // Gestión de Cajas y Fotos
    connect(ui->btnNewBox, &QPushButton::clicked, this, &MainWindow::onCreateNewBox);
    connect(ui->btnDeleteBox, &QPushButton::clicked, this, &MainWindow::onDeleteCurrentBox);
    connect(ui->comboBoxes, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onBoxSelectionChanged);

    // Acciones principales de carga de foto y análisis
    connect(ui->btnLoadPhoto, &QPushButton::clicked, this, &MainWindow::onLoadPhoto);
    connect(ui->actionLoadPhoto, &QAction::triggered, this, &MainWindow::onLoadPhoto);
    connect(ui->btnAnalyze, &QPushButton::clicked, this, &MainWindow::onAnalyzeBoard);
    connect(ui->actionAnalyzeNow, &QAction::triggered, this, &MainWindow::onAnalyzeBoard);
    connect(ui->listPhotos, &QListWidget::itemSelectionChanged, this, &MainWindow::onPhotoHistorySelected);
    connect(ui->btnDeletePhoto, &QPushButton::clicked, this, &MainWindow::onDeleteSelectedPhoto);

    // Consultas, edición de valor, selección interactiva y topología
    connect(ui->comboTypeFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onQueryFilterChanged);
    connect(ui->lineEditNodeQuery, &QLineEdit::textChanged,
            this, &MainWindow::onQueryFilterChanged);
    connect(ui->btnClearQuery, &QPushButton::clicked,
            this, &MainWindow::onClearQueryFilter);
    connect(ui->tableComponents, &QTableWidget::itemSelectionChanged,
            this, &MainWindow::onComponentRowSelected);
    connect(ui->tableComponents, &QTableWidget::itemChanged,
            this, &MainWindow::onComponentTableItemChanged);
    connect(ui->listConnections, &QListWidget::itemDoubleClicked,
            this, &MainWindow::onTopologyItemDoubleClicked);

    // Controles del visor interactivo y ayuda
    connect(ui->chkShowOriginal, &QCheckBox::toggled,
            this, &MainWindow::onToggleShowOriginal);
    connect(ui->btnClearSelection, &QPushButton::clicked,
            this, &MainWindow::onClearComponentSelection);
    connect(ui->actionQuickHelp, &QAction::triggered,
            this, &MainWindow::onShowQuickHelp);

    // Exportación
    connect(ui->btnExport, &QPushButton::clicked, this, &MainWindow::onExportReportDialog);
    connect(ui->actionExportReport, &QAction::triggered, this, &MainWindow::onExportReportDialog);
    connect(ui->actionExportCsv, &QAction::triggered, this, &MainWindow::onExportCsv);
    connect(ui->actionExportJson, &QAction::triggered, this, &MainWindow::onExportJson);
    connect(ui->actionExportSpice, &QAction::triggered, this, &MainWindow::onExportSpice);
    connect(ui->actionExportImage, &QAction::triggered, this, &MainWindow::onExportAnnotatedImage);
    connect(ui->actionExit, &QAction::triggered, qApp, &QApplication::quit);

    refreshTypeFilterCombo();
    refreshBoxesCombo();
}

MainWindow::~MainWindow()
{
    delete ui;
}

void MainWindow::setupTopMenus()
{
    connect(ui->actionOpenCalibration, &QAction::triggered,
            this, &MainWindow::onOpenCalibrationDialog);

    m_modeActionGroup = new QActionGroup(this);
    m_modeActionGroup->setExclusive(true);

    ui->actionModeAuto->setData(static_cast<int>(pdi::DetectionMode::Auto));
    ui->actionModeOnnx->setData(static_cast<int>(pdi::DetectionMode::OnnxOnly));
    ui->actionModeDataset->setData(static_cast<int>(pdi::DetectionMode::DatasetLabels));
    ui->actionModeOpenCV->setData(static_cast<int>(pdi::DetectionMode::ClassicalOpenCV));

    m_modeActionGroup->addAction(ui->actionModeAuto);
    m_modeActionGroup->addAction(ui->actionModeOnnx);
    m_modeActionGroup->addAction(ui->actionModeDataset);
    m_modeActionGroup->addAction(ui->actionModeOpenCV);
    ui->actionModeAuto->setChecked(true);

    m_analyzer.setDetectionMode(pdi::DetectionMode::Auto);
    m_analyzer.setConfidenceThreshold(m_confidencePercent / 100.0);

    connect(m_modeActionGroup, &QActionGroup::triggered, this, [this](QAction*) {
        onDetectionModeActionTriggered();
    });
    connect(ui->actionSetConfidence, &QAction::triggered,
            this, &MainWindow::onConfidenceDialogRequested);
    connect(ui->actionAutoPreview, &QAction::toggled, this, [this](bool checked) {
        if (checked && m_analyzer.hasImage()) {
            runLivePreviewIfEnabled();
        }
    });
}

void MainWindow::applyDesktopTheme()
{
    // Tema clásico sobrio de escritorio técnico (estilo aplicación nativa Windows / CAD)
    setStyleSheet(R"(
        QMainWindow, QWidget#centralwidget {
            background-color: #ebebeb;
            color: #1f1f1f;
        }
        QLabel, QCheckBox {
            color: #1f1f1f;
        }
        QMenuBar {
            background-color: #f6f6f6;
            color: #1f1f1f;
            border-bottom: 1px solid #c4c4c4;
            padding: 1px 4px;
        }
        QMenuBar::item {
            padding: 4px 10px;
            background: transparent;
            color: #1f1f1f;
        }
        QMenuBar::item:selected {
            background-color: #dcdcdc;
            color: #1f1f1f;
        }
        QMenu {
            background-color: #ffffff;
            color: #1f1f1f;
            border: 1px solid #b8b8b8;
        }
        QMenu::item {
            padding: 5px 22px;
            color: #1f1f1f;
        }
        QMenu::item:disabled {
            color: #888888;
        }
        QMenu::item:selected {
            background-color: #3a546b;
            color: #ffffff;
        }
        QFrame#frameTopWorkflow {
            background-color: #f5f5f5;
            border: 1px solid #c4c4c4;
            border-radius: 2px;
        }
        QGroupBox {
            background-color: #f5f5f5;
            border: 1px solid #c4c4c4;
            border-radius: 2px;
            margin-top: 8px;
            padding-top: 6px;
            font-weight: bold;
            color: #262626;
        }
        QGroupBox::title {
            subcontrol-origin: margin;
            subcontrol-position: top left;
            left: 8px;
            padding: 0 4px;
            color: #262626;
            background-color: #f5f5f5;
        }
        QComboBox, QLineEdit, QSpinBox {
            background-color: #ffffff;
            border: 1px solid #b5b5b5;
            border-radius: 2px;
            padding: 3px 6px;
            min-height: 20px;
            color: #1f1f1f;
        }
        QComboBox QAbstractItemView {
            background-color: #ffffff;
            color: #1f1f1f;
            selection-background-color: #3a546b;
            selection-color: #ffffff;
            border: 1px solid #b5b5b5;
        }
        QComboBox:focus, QLineEdit:focus, QSpinBox:focus {
            border: 1px solid #3a546b;
        }
        QPushButton {
            background-color: #fdfdfd;
            border: 1px solid #b0b0b0;
            border-radius: 2px;
            padding: 4px 12px;
            min-height: 20px;
            color: #1f1f1f;
        }
        QPushButton:hover {
            background-color: #e8e8e8;
            border-color: #8f8f8f;
        }
        QPushButton:pressed {
            background-color: #d8d8d8;
        }
        QPushButton:disabled {
            color: #888888;
        }
        QPushButton#btnAnalyze {
            background-color: #34495e;
            border: 1px solid #253544;
            color: #ffffff;
            font-weight: bold;
            padding: 4px 16px;
        }
        QPushButton#btnAnalyze:hover {
            background-color: #283949;
        }
        QLabel#labelBoxSummary {
            color: #444444;
            padding: 2px 6px;
        }
        QLabel#labelCurrentImageInfo {
            color: #333333;
            padding: 2px 6px;
        }
        QTabWidget::pane {
            border: 1px solid #c0c0c0;
            background-color: #ffffff;
        }
        QTabBar::tab {
            background-color: #e1e1e1;
            border: 1px solid #c0c0c0;
            border-bottom: none;
            padding: 5px 12px;
            margin-right: 2px;
            color: #333333;
        }
        QTabBar::tab:selected {
            background-color: #ffffff;
            color: #111111;
            font-weight: bold;
        }
        QTableWidget {
            background-color: #ffffff;
            alternate-background-color: #f7f7f7;
            color: #1f1f1f;
            border: 1px solid #bfbfbf;
            gridline-color: #e0e0e0;
            selection-background-color: #3a546b;
            selection-color: #ffffff;
        }
        QTableWidget::item:selected {
            background-color: #3a546b;
            color: #ffffff;
        }
        QHeaderView::section {
            background-color: #e9e9e9;
            color: #222222;
            font-weight: bold;
            padding: 4px 6px;
            border: none;
            border-bottom: 1px solid #bfbfbf;
            border-right: 1px solid #d4d4d4;
        }
        QListWidget {
            background-color: #ffffff;
            color: #1f1f1f;
            border: 1px solid #bfbfbf;
            selection-background-color: #3a546b;
            selection-color: #ffffff;
        }
        QListWidget::item {
            padding: 4px 6px;
        }
        QListWidget::item:selected {
            background-color: #3a546b;
            color: #ffffff;
        }
        QLabel#labelImageCanvas {
            background-color: #232323;
            color: #cccccc;
            border: 1px solid #999999;
        }
        QLabel#labelViewerHint {
            color: #505050;
        }
        QFrame#frameSelectedComponentCard {
            background-color: #ffffff;
            color: #1f1f1f;
            border: 1px solid #c4c4c4;
            border-radius: 2px;
        }
        QFrame#frameSelectedComponentCard QLabel {
            color: #1f1f1f;
        }
        QToolTip {
            background-color: #ffffdc;
            color: #1f1f1f;
            border: 1px solid #999999;
        }
        QStatusBar {
            background-color: #f5f5f5;
            border-top: 1px solid #c4c4c4;
            color: #333333;
        }
    )");

    ui->labelColorLegend->setText(
        "<b>Leyenda de clases:</b> "
        "<span style='color:#d97706;'>■ Resistencia</span> &nbsp; "
        "<span style='color:#c62828;'>■ LED</span> &nbsp; "
        "<span style='color:#8e24aa;'>■ Condensador</span> &nbsp; "
        "<span style='color:#00838f;'>■ Diodo</span> &nbsp; "
        "<span style='color:#b7791f;'>■ Pulsador</span> &nbsp; "
        "<span style='color:#1d6fa5;'>■ Potenciómetro</span> &nbsp; "
        "<span style='color:#2e7d32;'>■ Cable Puente</span>"
    );
}

void MainWindow::setupViewerControls()
{
    ui->labelViewerHint->setText("Rueda: Zoom | Arrastrar: Mover | Clic: Seleccionar");

    m_btnZoomOut = new QPushButton("−", this);
    m_btnZoomOut->setFixedWidth(28);
    m_btnZoomOut->setToolTip("Alejar vista (Rueda abajo)");

    m_btnZoomReset = new QPushButton("100%", this);
    m_btnZoomReset->setMinimumWidth(54);
    m_btnZoomReset->setToolTip("Restablecer zoom y centrar protoboard (Doble clic en visor)");

    m_btnZoomIn = new QPushButton("+", this);
    m_btnZoomIn->setFixedWidth(28);
    m_btnZoomIn->setToolTip("Acercar vista (Rueda arriba)");

    // Insertar controles de zoom antes de 'Mostrar imagen original' / 'Quitar selección'
    int idxOrig = ui->horizontalLayoutViewerToolbar->indexOf(ui->chkShowOriginal);
    if (idxOrig < 0) {
        idxOrig = ui->horizontalLayoutViewerToolbar->count();
    }
    ui->horizontalLayoutViewerToolbar->insertWidget(idxOrig, m_btnZoomOut);
    ui->horizontalLayoutViewerToolbar->insertWidget(idxOrig + 1, m_btnZoomReset);
    ui->horizontalLayoutViewerToolbar->insertWidget(idxOrig + 2, m_btnZoomIn);

    // Segunda fila de barra de herramientas del visor: filtro por clases y casillas de capas visuales
    auto* filterBarLayout = new QHBoxLayout();
    filterBarLayout->setSpacing(10);
    filterBarLayout->setContentsMargins(0, 0, 0, 0);

    m_btnClassVisibility = new QToolButton(this);
    m_btnClassVisibility->setText("Filtrar Clases Visibles (Todas) ▾");
    m_btnClassVisibility->setPopupMode(QToolButton::InstantPopup);
    m_btnClassVisibility->setStyleSheet(
        "QToolButton { background-color: #fdfdfd; color: #1f1f1f; border: 1px solid #b0b0b0; border-radius: 2px; padding: 3px 8px; }"
        "QToolButton:hover { background-color: #e8e8e8; }"
        "QToolButton::menu-indicator { image: none; }"
    );
    m_menuClassVisibility = new QMenu(this);
    m_btnClassVisibility->setMenu(m_menuClassVisibility);

    m_chkShowBoxes = new QCheckBox("Cajas", this);
    m_chkShowBoxes->setChecked(true);
    m_chkShowBoxes->setToolTip("Mostrar u ocultar los recuadros delimitadores y pines");

    m_chkShowLabels = new QCheckBox("Nombres", this);
    m_chkShowLabels->setChecked(true);
    m_chkShowLabels->setToolTip("Mostrar u ocultar el nombre y coordenadas de cada componente (ej. R1 [A1-A5])");

    m_chkShowValues = new QCheckBox("Características", this);
    m_chkShowValues->setChecked(true);
    m_chkShowValues->setToolTip("Mostrar u ocultar el valor de resistencias y color de LEDs");

    ui->chkShowOriginal->setText("Solo original");
    ui->chkShowOriginal->setToolTip("Ocultar todas las anotaciones y ver la foto limpia");
    ui->horizontalLayoutViewerToolbar->removeWidget(ui->chkShowOriginal);

    filterBarLayout->addWidget(m_btnClassVisibility);
    filterBarLayout->addStretch(1);
    filterBarLayout->addWidget(m_chkShowBoxes);
    filterBarLayout->addWidget(m_chkShowLabels);
    filterBarLayout->addWidget(m_chkShowValues);
    filterBarLayout->addWidget(ui->chkShowOriginal);

    ui->verticalLayoutViewer->insertLayout(1, filterBarLayout, 0);
    ui->verticalLayoutViewer->setStretch(0, 0);
    ui->verticalLayoutViewer->setStretch(1, 0);
    ui->verticalLayoutViewer->setStretch(2, 1); // labelImageCanvas
    ui->verticalLayoutViewer->setStretch(3, 0);

    connect(m_btnZoomIn, &QPushButton::clicked, this, &MainWindow::onZoomIn);
    connect(m_btnZoomOut, &QPushButton::clicked, this, &MainWindow::onZoomOut);
    connect(m_btnZoomReset, &QPushButton::clicked, this, &MainWindow::onZoomReset);
    connect(m_chkShowBoxes, &QCheckBox::toggled, this, &MainWindow::onOverlayOptionsChanged);
    connect(m_chkShowLabels, &QCheckBox::toggled, this, &MainWindow::onOverlayOptionsChanged);
    connect(m_chkShowValues, &QCheckBox::toggled, this, &MainWindow::onOverlayOptionsChanged);

    rebuildClassVisibilityMenu({});
}

void MainWindow::rebuildClassVisibilityMenu(const QVector<pdi::ComponentRecord>& allComponents)
{
    if (!m_menuClassVisibility) {
        return;
    }
    m_menuClassVisibility->clear();

    QAction* actShowAll = m_menuClassVisibility->addAction("Mostrar todas las clases");
    connect(actShowAll, &QAction::triggered, this, [this]() {
        m_hiddenComponentTypes.clear();
        onQueryFilterChanged();
    });

    QAction* actHideJumpers = m_menuClassVisibility->addAction("Ocultar solo Cables Puente");
    connect(actHideJumpers, &QAction::triggered, this, [this]() {
        m_hiddenComponentTypes.clear();
        m_hiddenComponentTypes.insert("Cable Puente");
        onQueryFilterChanged();
    });

    m_menuClassVisibility->addSeparator();

    QStringList orderedTypes = {
        "Resistencia",
        "LED",
        "Diodo",
        "Condensador Cerámico",
        "Condensador Electrolítico",
        "Condensador",
        "Pulsador",
        "Potenciómetro",
        "Zumbador",
        "Cable Puente"
    };
    for (const auto& c : allComponents) {
        if (!c.type.isEmpty() && !orderedTypes.contains(c.type)) {
            orderedTypes.append(c.type);
        }
    }

    QMap<QString, int> counts;
    for (const auto& c : allComponents) {
        counts[c.type]++;
    }

    for (const QString& t : orderedTypes) {
        if (!allComponents.isEmpty() && !counts.contains(t) && !m_hiddenComponentTypes.contains(t)) {
            continue;
        }
        const QString text = counts.contains(t)
                                 ? QString("%1 (%2)").arg(t).arg(counts.value(t))
                                 : t;
        QAction* act = m_menuClassVisibility->addAction(text);
        act->setCheckable(true);
        act->setChecked(!m_hiddenComponentTypes.contains(t));
        connect(act, &QAction::toggled, this, [this, t](bool checked) {
            if (checked) {
                m_hiddenComponentTypes.remove(t);
            } else {
                m_hiddenComponentTypes.insert(t);
            }
            onQueryFilterChanged();
        });
    }

    if (m_hiddenComponentTypes.isEmpty()) {
        m_btnClassVisibility->setText("Filtrar Clases Visibles (Todas) ▾");
    } else {
        m_btnClassVisibility->setText(
            QString("Filtrar Clases (%1 oculta%2) ▾")
                .arg(m_hiddenComponentTypes.size())
                .arg(m_hiddenComponentTypes.size() == 1 ? "" : "s")
        );
    }
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    if (!m_currentDisplayedImage.isNull()) {
        updateCanvasImage(m_currentDisplayedImage);
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls()) {
        for (const QUrl& url : event->mimeData()->urls()) {
            if (url.isLocalFile() && isSupportedImageFile(url.toLocalFile())) {
                event->acceptProposedAction();
                return;
            }
        }
    }
}

void MainWindow::dropEvent(QDropEvent* event)
{
    if (!event->mimeData()->hasUrls()) {
        return;
    }
    for (const QUrl& url : event->mimeData()->urls()) {
        const QString localPath = url.toLocalFile();
        if (!localPath.isEmpty() && isSupportedImageFile(localPath)) {
            loadPhotoFromFilePath(localPath);
            event->acceptProposedAction();
            return;
        }
    }
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == ui->labelImageCanvas && m_analyzer.hasImage() && !m_currentDisplayedImage.isNull()) {
        if (event->type() == QEvent::Wheel) {
            auto* wheelEv = static_cast<QWheelEvent*>(event);
            const int delta = wheelEv->angleDelta().y();
            if (delta != 0) {
                const double factor = (delta > 0) ? 1.22 : (1.0 / 1.22);
                const QPoint anchor = wheelEv->position().toPoint();
                setZoomFactor(m_zoomFactor * factor, &anchor);
            }
            return true;
        } else if (event->type() == QEvent::MouseButtonDblClick) {
            onZoomReset();
            return true;
        } else if (event->type() == QEvent::MouseButtonPress) {
            auto* mouseEv = static_cast<QMouseEvent*>(event);
            if (mouseEv->button() == Qt::LeftButton || mouseEv->button() == Qt::MiddleButton) {
                m_isPanning = true;
                m_panMoved = false;
                m_panStartPos = mouseEv->pos();
                m_panStartCenterNorm = m_viewCenterNorm;
                if (m_zoomFactor > 1.001) {
                    ui->labelImageCanvas->setCursor(Qt::ClosedHandCursor);
                }
                return true;
            }
        } else if (event->type() == QEvent::MouseMove) {
            auto* mouseEv = static_cast<QMouseEvent*>(event);
            if (m_isPanning && m_zoomFactor > 1.001) {
                const QPoint deltaPx = mouseEv->pos() - m_panStartPos;
                if (m_panMoved || deltaPx.manhattanLength() >= 4) {
                    m_panMoved = true;
                    ui->labelImageCanvas->setCursor(Qt::ClosedHandCursor);
                    QToolTip::hideText();

                    const QSize lblSize = ui->labelImageCanvas->size();
                    const QSize imgSize = m_currentDisplayedImage.size();
                    if (imgSize.width() > 0 && imgSize.height() > 0 && lblSize.width() > 0 && lblSize.height() > 0) {
                        const double baseScale = std::min(static_cast<double>(lblSize.width()) / imgSize.width(),
                                                          static_cast<double>(lblSize.height()) / imgSize.height());
                        const double effScale = baseScale * m_zoomFactor;
                        m_viewCenterNorm = QPointF(
                            m_panStartCenterNorm.x() - (deltaPx.x() / (effScale * imgSize.width())),
                            m_panStartCenterNorm.y() - (deltaPx.y() / (effScale * imgSize.height()))
                        );
                        updateCanvasImage(m_currentDisplayedImage);
                    }
                    return true;
                }
            }

            if (!m_displayedComponents.isEmpty()) {
                int idx = findComponentAtCanvasPos(mouseEv->pos());
                if (idx >= 0 && idx < m_displayedComponents.size()) {
                    ui->labelImageCanvas->setCursor(Qt::PointingHandCursor);
                    const auto& c = m_displayedComponents[idx];
                    const QString connSummary = formatComponentConnectionsSummary(c, m_displayedTopologies);
                    const QString valLine = c.value.isEmpty()
                                                ? QString()
                                                : QString("Valor: %1<br>").arg(c.value);
                    const QString tip = QString(
                        "<b>%1</b> (%2)<br>%3Conexiones: %4"
                    ).arg(c.label, c.type, valLine, connSummary);
                    QToolTip::showText(mouseEv->globalPosition().toPoint(), tip, ui->labelImageCanvas);
                } else {
                    ui->labelImageCanvas->setCursor(m_zoomFactor > 1.001 ? Qt::OpenHandCursor : Qt::ArrowCursor);
                    QToolTip::hideText();
                }
            } else {
                ui->labelImageCanvas->setCursor(m_zoomFactor > 1.001 ? Qt::OpenHandCursor : Qt::ArrowCursor);
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            auto* mouseEv = static_cast<QMouseEvent*>(event);
            if (mouseEv->button() == Qt::LeftButton || mouseEv->button() == Qt::MiddleButton) {
                const bool wasClick = !m_panMoved && (mouseEv->button() == Qt::LeftButton);
                m_isPanning = false;
                m_panMoved = false;
                ui->labelImageCanvas->setCursor(m_zoomFactor > 1.001 ? Qt::OpenHandCursor : Qt::ArrowCursor);

                if (wasClick && !m_displayedComponents.isEmpty()) {
                    int idx = findComponentAtCanvasPos(mouseEv->pos());
                    if (idx >= 0 && idx < ui->tableComponents->rowCount()) {
                        ui->tableComponents->selectRow(idx);
                        ui->tableComponents->scrollToItem(ui->tableComponents->item(idx, 0));
                    } else {
                        onClearComponentSelection();
                    }
                }
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

bool MainWindow::mapCanvasPosToImagePoint(const QPoint& labelPos, QPointF& outImgPt) const
{
    if (m_currentDisplayedImage.isNull()) {
        return false;
    }

    const QSize lblSize = ui->labelImageCanvas->size();
    const QSize imgSize = m_currentDisplayedImage.size();
    if (imgSize.width() <= 0 || imgSize.height() <= 0 || lblSize.width() <= 0 || lblSize.height() <= 0) {
        return false;
    }

    const double baseScale = std::min(static_cast<double>(lblSize.width()) / imgSize.width(),
                                      static_cast<double>(lblSize.height()) / imgSize.height());
    const double effScale = baseScale * m_zoomFactor;

    const double visW = std::min(static_cast<double>(imgSize.width()), lblSize.width() / effScale);
    const double visH = std::min(static_cast<double>(imgSize.height()), lblSize.height() / effScale);

    const double cx = m_viewCenterNorm.x() * imgSize.width();
    const double cy = m_viewCenterNorm.y() * imgSize.height();
    const double srcX = std::clamp(cx - visW * 0.5, 0.0, std::max(0.0, imgSize.width() - visW));
    const double srcY = std::clamp(cy - visH * 0.5, 0.0, std::max(0.0, imgSize.height() - visH));

    const double drawnW = visW * effScale;
    const double drawnH = visH * effScale;
    const double dstX = (lblSize.width() - drawnW) * 0.5;
    const double dstY = (lblSize.height() - drawnH) * 0.5;

    const double imgX = srcX + (labelPos.x() - dstX) / effScale;
    const double imgY = srcY + (labelPos.y() - dstY) / effScale;
    if (imgX < 0.0 || imgY < 0.0 || imgX >= imgSize.width() || imgY >= imgSize.height()) {
        return false;
    }

    outImgPt = QPointF(imgX, imgY);
    return true;
}

void MainWindow::setZoomFactor(double newZoom, const QPoint* anchorLabelPos)
{
    const double clampedZoom = std::clamp(newZoom, 1.0, 8.0);
    if (m_currentDisplayedImage.isNull()) {
        m_zoomFactor = clampedZoom;
        if (m_btnZoomReset) {
            m_btnZoomReset->setText(QString("%1%").arg(static_cast<int>(std::round(m_zoomFactor * 100.0))));
        }
        return;
    }

    QPointF anchorImgPt;
    const bool hasAnchor = (anchorLabelPos != nullptr) && mapCanvasPosToImagePoint(*anchorLabelPos, anchorImgPt);

    m_zoomFactor = clampedZoom;
    if (m_zoomFactor <= 1.001) {
        m_zoomFactor = 1.0;
        m_viewCenterNorm = QPointF(0.5, 0.5);
    } else if (hasAnchor) {
        const QSize lblSize = ui->labelImageCanvas->size();
        const QSize imgSize = m_currentDisplayedImage.size();
        const double baseScale = std::min(static_cast<double>(lblSize.width()) / imgSize.width(),
                                          static_cast<double>(lblSize.height()) / imgSize.height());
        const double effScale = baseScale * m_zoomFactor;
        const double visW = std::min(static_cast<double>(imgSize.width()), lblSize.width() / effScale);
        const double visH = std::min(static_cast<double>(imgSize.height()), lblSize.height() / effScale);
        const double drawnW = visW * effScale;
        const double drawnH = visH * effScale;
        const double dstX = (lblSize.width() - drawnW) * 0.5;
        const double dstY = (lblSize.height() - drawnH) * 0.5;

        const double newSrcX = std::clamp(anchorImgPt.x() - (anchorLabelPos->x() - dstX) / effScale,
                                          0.0, std::max(0.0, imgSize.width() - visW));
        const double newSrcY = std::clamp(anchorImgPt.y() - (anchorLabelPos->y() - dstY) / effScale,
                                          0.0, std::max(0.0, imgSize.height() - visH));
        m_viewCenterNorm = QPointF((newSrcX + visW * 0.5) / imgSize.width(),
                                   (newSrcY + visH * 0.5) / imgSize.height());
    }

    if (m_btnZoomReset) {
        m_btnZoomReset->setText(QString("%1%").arg(static_cast<int>(std::round(m_zoomFactor * 100.0))));
    }
    updateCanvasImage(m_currentDisplayedImage);
}

int MainWindow::findComponentAtCanvasPos(const QPoint& labelPos) const
{
    if (m_currentDisplayedImage.isNull() || m_displayedComponents.isEmpty()) {
        return -1;
    }

    QPointF imgPt;
    if (!mapCanvasPosToImagePoint(labelPos, imgPt)) {
        return -1;
    }

    const QPoint pt(static_cast<int>(std::round(imgPt.x())), static_cast<int>(std::round(imgPt.y())));

    int bestIdx = -1;
    int smallestArea = INT_MAX;
    for (int i = 0; i < m_displayedComponents.size(); ++i) {
        const QRect box = m_displayedComponents[i].boundingBox.adjusted(-4, -4, 4, 4);
        if (box.contains(pt)) {
            int area = box.width() * box.height();
            if (area < smallestArea) {
                smallestArea = area;
                bestIdx = i;
            }
        }
    }
    return bestIdx;
}

int MainWindow::currentBoxId() const
{
    if (ui->comboBoxes->currentIndex() < 0) {
        return -1;
    }
    return ui->comboBoxes->currentData().toInt();
}

void MainWindow::onDetectionModeActionTriggered()
{
    QAction* act = m_modeActionGroup ? m_modeActionGroup->checkedAction() : nullptr;
    if (!act) {
        return;
    }
    int modeVal = act->data().toInt();
    m_analyzer.setDetectionMode(static_cast<pdi::DetectionMode>(modeVal));

    if (m_analyzer.hasImage() && ui->actionAutoPreview->isChecked()) {
        runLivePreviewIfEnabled();
    } else {
        statusBar()->showMessage("Modo de análisis actualizado.");
    }
}

void MainWindow::onConfidenceDialogRequested()
{
    bool ok = false;
    int newConf = QInputDialog::getInt(
        this,
        "Sensibilidad de Detección",
        "Sensibilidad para detectar componentes (10% - 95%):",
        m_confidencePercent,
        10,
        95,
        5,
        &ok
    );
    if (!ok) {
        return;
    }

    m_confidencePercent = newConf;
    ui->actionSetConfidence->setText(
        QString("Sensibilidad de Detección (%1%)...").arg(m_confidencePercent)
    );
    m_analyzer.setConfidenceThreshold(m_confidencePercent / 100.0);

    if (m_analyzer.hasImage() && ui->actionAutoPreview->isChecked()) {
        runLivePreviewIfEnabled();
    } else {
        statusBar()->showMessage(
            QString("Sensibilidad actualizada a %1%.").arg(m_confidencePercent)
        );
    }
}

void MainWindow::onOpenCalibrationDialog()
{
    if (!m_calibrationDialog) {
        return;
    }
    m_calibrationDialog->refreshCalibration();
    m_calibrationDialog->show();
    m_calibrationDialog->raise();
    m_calibrationDialog->activateWindow();
}

void MainWindow::refreshTypeFilterCombo()
{
    ui->comboTypeFilter->blockSignals(true);
    ui->comboTypeFilter->clear();
    ui->comboTypeFilter->addItem("Todos", "");
    ui->comboTypeFilter->addItem("Resistencia", "Resistencia");
    ui->comboTypeFilter->addItem("LED", "LED");
    ui->comboTypeFilter->addItem("Diodo", "Diodo");
    ui->comboTypeFilter->addItem("Condensador (Todos)", "Condensador");
    ui->comboTypeFilter->addItem("Condensador Cerámico", "Condensador Cerámico");
    ui->comboTypeFilter->addItem("Condensador Electrolítico", "Condensador Electrolítico");
    ui->comboTypeFilter->addItem("Pulsador", "Pulsador");
    ui->comboTypeFilter->addItem("Potenciómetro", "Potenciómetro");
    ui->comboTypeFilter->addItem("Zumbador", "Zumbador");
    ui->comboTypeFilter->addItem("Cable Puente", "Cable Puente");
    ui->comboTypeFilter->blockSignals(false);
}

void MainWindow::refreshBoxesCombo()
{
    ui->comboBoxes->blockSignals(true);
    ui->comboBoxes->clear();

    const QVector<pdi::BoxRecord> boxes = m_db.getAllBoxes();
    for (const auto& box : boxes) {
        ui->comboBoxes->addItem(QString("%1 (#%2)").arg(box.name).arg(box.id), box.id);
    }
    ui->comboBoxes->blockSignals(false);

    if (ui->comboBoxes->count() > 0) {
        ui->comboBoxes->setCurrentIndex(0);
        onBoxSelectionChanged(0);
    }
}

void MainWindow::refreshBoxSummaryBanner()
{
    int boxId = currentBoxId();
    if (boxId <= 0) {
        ui->labelBoxSummary->setText("Sin caja seleccionada");
        return;
    }

    const QVector<pdi::BoardPhotoRecord> photos = m_db.getPhotosByBox(boxId);
    const QMap<QString, int> summary = m_db.getComponentSummaryByBox(boxId);

    int totalComps = 0;
    for (auto it = summary.constBegin(); it != summary.constEnd(); ++it) {
        totalComps += it.value();
    }

    ui->labelBoxSummary->setText(
        QString("Caja: %1 foto(s) | %2 componente(s)")
            .arg(photos.size())
            .arg(totalComps)
    );
}

void MainWindow::refreshPhotosForCurrentBox()
{
    ui->listPhotos->blockSignals(true);
    ui->listPhotos->clear();

    int boxId = currentBoxId();
    int photoCount = 0;
    if (boxId > 0) {
        const QVector<pdi::BoardPhotoRecord> photos = m_db.getPhotosByBox(boxId);
        photoCount = photos.size();
        for (const auto& photo : photos) {
            QString shortName = QFileInfo(photo.imagePath).fileName();
            if (shortName.isEmpty()) {
                shortName = photo.imagePath;
            }
            auto* item = new QListWidgetItem(
                QString("Foto #%1 - %2 (%3)").arg(photo.id).arg(shortName, photo.capturedAt)
            );
            item->setToolTip(photo.imagePath);
            item->setData(Qt::UserRole, photo.id);
            item->setData(Qt::UserRole + 1, photo.imagePath);
            ui->listPhotos->addItem(item);
        }
    }
    ui->listPhotos->blockSignals(false);
    ui->tabBottomInspector->setTabText(1, QString("Fotos Guardadas (%1)").arg(photoCount));
    refreshBoxSummaryBanner();
}

void MainWindow::updateActiveImageBanner(const QString& displayName)
{
    const QImage orig = m_analyzer.getOriginalQImage();
    const QString dimStr = orig.isNull()
                               ? QString()
                               : QString(" (%1x%2)").arg(orig.width()).arg(orig.height());
    ui->labelCurrentImageInfo->setText(displayName + dimStr);
}

bool MainWindow::loadPhotoFromFilePath(const QString& filePath)
{
    if (filePath.isEmpty()) {
        return false;
    }

    if (!m_analyzer.loadImage(filePath)) {
        QMessageBox::warning(this, "Error al Cargar Imagen",
                             "No se pudo abrir el archivo de imagen:\n" + filePath);
        return false;
    }

    m_currentImagePath = filePath;
    m_currentPhotoId = -1;
    m_zoomFactor = 1.0;
    m_viewCenterNorm = QPointF(0.5, 0.5);
    if (m_btnZoomReset) {
        m_btnZoomReset->setText("100%");
    }
    ui->listPhotos->clearSelection();

    updateActiveImageBanner(QFileInfo(filePath).fileName());
    runLivePreviewIfEnabled();

    if (m_calibrationDialog && m_calibrationDialog->isVisible()) {
        m_calibrationDialog->refreshCalibration();
    }
    return true;
}

void MainWindow::runLivePreviewIfEnabled()
{
    if (!m_analyzer.hasImage()) {
        return;
    }

    if (!ui->actionAutoPreview->isChecked()) {
        m_livePreviewResult = pdi::AnalysisResult{};
        m_displayedComponents.clear();
        m_displayedTopologies.clear();
        ui->tableComponents->setRowCount(0);
        ui->listConnections->clear();
        updateSelectedComponentCard(-1);
        updateCanvasImage(m_analyzer.getOriginalQImage());
        statusBar()->showMessage("Imagen cargada. Pulse 'Analizar' para procesar.");
        return;
    }

    int boxId = std::max(1, currentBoxId());
    m_livePreviewResult = m_analyzer.analyzeBoard(boxId, -1);
    if (!m_livePreviewResult.boardDetected) {
        m_lastBannerText = "SIN PROTOBOARD DETECTADA";
        onQueryFilterChanged();
        statusBar()->showMessage("No se detectó ninguna protoboard en la imagen cargada.");
        return;
    }

    m_lastBannerText = QString("PROTOBOARD DETECTADA | COMPONENTES: %1 | CONEXIONES: %2")
                           .arg(m_livePreviewResult.detectedComponents.size())
                           .arg(m_livePreviewResult.detectedConnections.size());

    onQueryFilterChanged();
    statusBar()->showMessage(
        QString("Protoboard detectada: %1 componentes y %2 conexiones. Pulse 'Analizar' para guardar en la caja.")
            .arg(m_livePreviewResult.detectedComponents.size())
            .arg(m_livePreviewResult.detectedConnections.size())
    );
}

void MainWindow::onCreateNewBox()
{
    bool ok = false;
    QString name = QInputDialog::getText(this, "Nueva Caja",
                                         "Nombre de la caja:",
                                         QLineEdit::Normal, "", &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }

    QString desc = QInputDialog::getText(this, "Descripción",
                                         "Descripción opcional:",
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
    statusBar()->showMessage(QString("Caja '%1' creada.").arg(name));
}

void MainWindow::onDeleteCurrentBox()
{
    int boxId = currentBoxId();
    if (boxId <= 0) {
        return;
    }

    const pdi::BoxRecord box = m_db.getBoxById(boxId);
    auto reply = QMessageBox::question(
        this,
        "Eliminar Caja",
        QString("¿Eliminar la caja '%1' y sus registros asociados?").arg(box.name),
        QMessageBox::Yes | QMessageBox::No
    );
    if (reply != QMessageBox::Yes) {
        return;
    }

    if (!m_db.deleteBox(boxId)) {
        QMessageBox::warning(this, "Error", "No se pudo eliminar la caja:\n" + m_db.lastError());
        return;
    }

    refreshBoxesCombo();
    statusBar()->showMessage(QString("Caja '%1' eliminada.").arg(box.name));
}

void MainWindow::onBoxSelectionChanged(int index)
{
    Q_UNUSED(index);
    refreshPhotosForCurrentBox();
    if (m_currentPhotoId > 0) {
        m_currentPhotoId = -1;
        if (m_analyzer.hasImage()) {
            runLivePreviewIfEnabled();
        }
    }
}

void MainWindow::onLoadPhoto()
{
    QString defaultDocs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (defaultDocs.isEmpty()) {
        defaultDocs = QDir::homePath();
    }
    const QString startDir = m_currentImagePath.isEmpty()
                                 ? defaultDocs
                                 : QFileInfo(m_currentImagePath).absolutePath();
    const QString filePath = QFileDialog::getOpenFileName(
        this, "Seleccionar Fotografía de Protoboard", startDir,
        "Imágenes (*.png *.jpg *.jpeg *.bmp);;Todos los archivos (*.*)"
    );

    if (filePath.isEmpty()) {
        return;
    }

    loadPhotoFromFilePath(filePath);
}

void MainWindow::onAnalyzeBoard()
{
    int boxId = currentBoxId();
    if (boxId < 0) {
        QMessageBox::warning(this, "Sin Caja",
                             "Seleccione o cree una caja antes de analizar.");
        return;
    }

    if (!m_analyzer.hasImage()) {
        QMessageBox::information(this, "Sin Imagen",
                                 "Cargue una fotografía de protoboard desde el computador.");
        return;
    }

    pdi::AnalysisResult result = m_analyzer.analyzeBoard(boxId, -1);
    if (!result.success) {
        QMessageBox::warning(this, "Error de Análisis", result.summaryMessage);
        return;
    }

    if (!result.boardDetected) {
        m_livePreviewResult = result;
        m_lastBannerText = "SIN PROTOBOARD DETECTADA";
        onQueryFilterChanged();
        QMessageBox::information(this, "Protoboard No Detectada",
                                 "No se detectó ninguna protoboard válida en la imagen seleccionada.");
        return;
    }

    const int photoId = m_db.addBoardPhoto(boxId, m_currentImagePath);
    if (photoId < 0) {
        QMessageBox::warning(this, "Error BD", "No se pudo registrar la foto:\n" + m_db.lastError());
        return;
    }

    if (!m_db.saveAnalysisResult(boxId, photoId, result)) {
        QMessageBox::warning(this, "Error BD", "No se pudo guardar el resultado:\n" + m_db.lastError());
        return;
    }

    m_currentPhotoId = photoId;
    m_livePreviewResult = result;
    m_lastBannerText = QString("FOTO #%1 | COMPONENTES: %2 | CONEXIONES: %3")
                           .arg(photoId)
                           .arg(result.detectedComponents.size())
                           .arg(result.detectedConnections.size());

    refreshPhotosForCurrentBox();
    onQueryFilterChanged();

    if (m_calibrationDialog && m_calibrationDialog->isVisible()) {
        m_calibrationDialog->refreshCalibration();
    }

    statusBar()->showMessage(QString("Guardado en caja (Foto #%1): ").arg(photoId) + result.summaryMessage);
}

void MainWindow::onPhotoHistorySelected()
{
    auto items = ui->listPhotos->selectedItems();
    if (items.isEmpty()) {
        return;
    }

    const int photoId = items.first()->data(Qt::UserRole).toInt();
    const QString path = items.first()->data(Qt::UserRole + 1).toString();
    m_currentPhotoId = photoId;
    m_currentImagePath = path;

    const QVector<pdi::ComponentRecord> savedComps = m_db.getComponentsByPhoto(photoId);
    const QVector<pdi::ConnectionRecord> savedConns = m_db.getConnectionsByPhoto(photoId);

    m_lastBannerText = QString("FOTO #%1 | COMPONENTES: %2 | CONEXIONES: %3")
                           .arg(photoId)
                           .arg(savedComps.size())
                           .arg(savedConns.size());

    if (m_analyzer.loadImage(path)) {
        m_zoomFactor = 1.0;
        m_viewCenterNorm = QPointF(0.5, 0.5);
        if (m_btnZoomReset) {
            m_btnZoomReset->setText("100%");
        }
        updateActiveImageBanner(QFileInfo(path).fileName());
        if (m_calibrationDialog && m_calibrationDialog->isVisible()) {
            m_calibrationDialog->refreshCalibration();
        }
    }

    onQueryFilterChanged();
    statusBar()->showMessage(QString("Registro cargado: Foto #%1.").arg(photoId));
}

void MainWindow::onDeleteSelectedPhoto()
{
    auto items = ui->listPhotos->selectedItems();
    int targetPhotoId = !items.isEmpty() ? items.first()->data(Qt::UserRole).toInt() : m_currentPhotoId;
    if (targetPhotoId <= 0) {
        QMessageBox::information(this, "Eliminar Foto",
                                 "Seleccione primero una foto en la pestaña 'Fotos Guardadas'.");
        return;
    }

    if (!m_db.deleteBoardPhoto(targetPhotoId)) {
        QMessageBox::warning(this, "Error", "No se pudo eliminar la foto:\n" + m_db.lastError());
        return;
    }

    if (m_currentPhotoId == targetPhotoId) {
        m_currentPhotoId = -1;
        runLivePreviewIfEnabled();
    }

    refreshPhotosForCurrentBox();
    statusBar()->showMessage(QString("Foto #%1 eliminada.").arg(targetPhotoId));
}

void MainWindow::onQueryFilterChanged()
{
    const QString typeFilter = ui->comboTypeFilter->currentData().toString();
    const QString nodeQuery = ui->lineEditNodeQuery->text().trimmed();
    const bool hasActiveFilter = !typeFilter.isEmpty() || !nodeQuery.isEmpty() || !m_hiddenComponentTypes.isEmpty();

    QVector<pdi::ComponentRecord> allSourceComps;
    QVector<pdi::ComponentRecord> filteredComps;
    QVector<pdi::ConnectionRecord> filteredConns;

    if (m_currentPhotoId > 0) {
        allSourceComps = m_db.getComponentsByPhoto(m_currentPhotoId);
        pdi::ComponentQueryFilter filter;
        filter.boxId = currentBoxId();
        filter.photoId = m_currentPhotoId;
        filter.typeSubstring = typeFilter;
        filter.nodeOrPinFilter = nodeQuery;

        const QVector<pdi::ComponentRecord> dbFiltered = m_db.queryComponents(filter);
        for (const auto& c : dbFiltered) {
            if (!m_hiddenComponentTypes.contains(c.type)) {
                filteredComps.append(c);
            }
        }
        const QVector<pdi::ConnectionRecord> allConns = m_db.getConnectionsByPhoto(m_currentPhotoId);

        QSet<int> visibleIds;
        for (const auto& c : filteredComps) {
            visibleIds.insert(c.id);
        }
        for (const auto& conn : allConns) {
            if (!hasActiveFilter || (visibleIds.contains(conn.fromComponentId)
                && visibleIds.contains(conn.toComponentId))) {
                filteredConns.append(conn);
            }
        }
    } else if (m_livePreviewResult.success) {
        allSourceComps = m_livePreviewResult.detectedComponents;
        QSet<int> visiblePreviewIds;
        for (int i = 0; i < m_livePreviewResult.detectedComponents.size(); ++i) {
            const auto& c = m_livePreviewResult.detectedComponents[i];
            if (m_hiddenComponentTypes.contains(c.type)) {
                continue;
            }
            if (!typeFilter.isEmpty() && !c.type.contains(typeFilter, Qt::CaseInsensitive)) {
                continue;
            }
            if (!nodeQuery.isEmpty() && !componentMatchesNodeFilter(c, nodeQuery)) {
                continue;
            }
            filteredComps.append(c);
            visiblePreviewIds.insert((c.id > 0) ? c.id : (i + 1));
        }

        for (const auto& conn : m_livePreviewResult.detectedConnections) {
            if (!hasActiveFilter || (visiblePreviewIds.contains(conn.fromComponentId)
                && visiblePreviewIds.contains(conn.toComponentId))) {
                filteredConns.append(conn);
            }
        }
    } else {
        rebuildClassVisibilityMenu({});
        updateSelectedComponentCard(-1);
        return;
    }

    rebuildClassVisibilityMenu(allSourceComps);

    const QVector<pdi::NodeTopologyRecord> topologies =
        pdi::ProtoboardAnalyzer::buildNodeTopology(filteredComps);
    m_displayedComponents = filteredComps;
    m_displayedTopologies = topologies;

    populateAnalysisTables(filteredComps, filteredConns, topologies);
    updateSelectedComponentCard(-1);
    redrawCurrentCanvas(-1);
}

void MainWindow::onClearQueryFilter()
{
    ui->comboTypeFilter->blockSignals(true);
    ui->lineEditNodeQuery->blockSignals(true);
    ui->comboTypeFilter->setCurrentIndex(0);
    ui->lineEditNodeQuery->clear();
    ui->comboTypeFilter->blockSignals(false);
    ui->lineEditNodeQuery->blockSignals(false);
    m_hiddenComponentTypes.clear();

    onQueryFilterChanged();
}

void MainWindow::onComponentRowSelected()
{
    int row = ui->tableComponents->currentRow();
    if (row < 0 || row >= m_displayedComponents.size() || !m_analyzer.hasImage()) {
        updateSelectedComponentCard(-1);
        redrawCurrentCanvas(-1);
        return;
    }

    updateSelectedComponentCard(row);
    redrawCurrentCanvas(row);

    const auto& c = m_displayedComponents[row];
    const QString connSummary = formatComponentConnectionsSummary(c, m_displayedTopologies);
    statusBar()->showMessage(
        QString("Componente: %1 | Tipo: %2 | Valor: %3 | Conexiones: %4")
            .arg(c.label, c.type, c.value, connSummary)
    );
}

void MainWindow::onComponentTableItemChanged(QTableWidgetItem* item)
{
    if (!item || item->column() != 2) {
        return;
    }
    const int row = item->row();
    if (row < 0 || row >= m_displayedComponents.size()) {
        return;
    }

    const QString newVal = item->text().trimmed();

    m_displayedComponents[row].value = newVal;
    const int compId = m_displayedComponents[row].id;
    if (compId > 0) {
        m_db.updateComponentValue(compId, newVal);
    }

    for (auto& previewComp : m_livePreviewResult.detectedComponents) {
        if (previewComp.label == m_displayedComponents[row].label) {
            previewComp.value = newVal;
        }
    }

    updateSelectedComponentCard(row);
    redrawCurrentCanvas(row);
    statusBar()->showMessage(
        QString("Valor de %1 actualizado a '%2'.").arg(m_displayedComponents[row].label, newVal)
    );
}

void MainWindow::onTopologyItemDoubleClicked(QListWidgetItem* item)
{
    if (!item) {
        return;
    }
    const QString nodeKey = item->data(Qt::UserRole).toString();
    if (!nodeKey.isEmpty()) {
        ui->lineEditNodeQuery->setText(nodeKey);
        statusBar()->showMessage("Filtro por nodo: " + nodeKey);
    }
}

void MainWindow::onToggleShowOriginal(bool /*checked*/)
{
    int row = ui->tableComponents->currentRow();
    redrawCurrentCanvas(row);
}

void MainWindow::onOverlayOptionsChanged()
{
    int row = ui->tableComponents->currentRow();
    redrawCurrentCanvas(row);
}

void MainWindow::onZoomIn()
{
    setZoomFactor(m_zoomFactor * 1.25, nullptr);
}

void MainWindow::onZoomOut()
{
    setZoomFactor(m_zoomFactor / 1.25, nullptr);
}

void MainWindow::onZoomReset()
{
    m_zoomFactor = 1.0;
    m_viewCenterNorm = QPointF(0.5, 0.5);
    if (m_btnZoomReset) {
        m_btnZoomReset->setText("100%");
    }
    updateCanvasImage(m_currentDisplayedImage);
}

void MainWindow::onClearComponentSelection()
{
    ui->tableComponents->clearSelection();
    ui->tableComponents->setCurrentCell(-1, -1);
    updateSelectedComponentCard(-1);
    redrawCurrentCanvas(-1);
}

void MainWindow::onShowQuickHelp()
{
    const QString html = R"(
        <b>Uso del Analizador de Protoboard</b>
        <ul>
          <li><b>Caja:</b> Seleccione o cree una caja donde guardar los análisis.</li>
          <li><b>Cargar Foto:</b> Pulse <i>Cargar Foto...</i> (Ctrl+O) o arrastre un archivo de imagen a la ventana.</li>
          <li><b>Analizar y Exportar:</b> Pulse <i>Analizar</i> (F5) para guardar los resultados en la base de datos o <i>Exportar...</i> (Ctrl+E) para generar archivos JSON, CSV, SPICE o PNG.</li>
          <li><b>Edición de Valores:</b> Haga doble clic sobre la celda <i>Valor</i> de cualquier componente en la tabla para modificarlo.</li>
        </ul>
    )";
    QMessageBox::information(this, "Ayuda", html);
}

QString MainWindow::formatComponentConnectionsSummary(
    const pdi::ComponentRecord& comp,
    const QVector<pdi::NodeTopologyRecord>& topologies) const
{
    const QStringList pins = pdi::ProtoboardAnalyzer::expandPinSpec(comp.pinA)
                             + pdi::ProtoboardAnalyzer::expandPinSpec(comp.pinB);
    QSet<QString> compNodes;
    for (const QString& p : pins) {
        const QString nk = pdi::ProtoboardAnalyzer::electricalNodeKey(p);
        if (!nk.isEmpty()) {
            compNodes.insert(nk);
        }
    }

    QStringList neighbors;
    for (const auto& node : topologies) {
        if (!compNodes.contains(node.nodeKey)) {
            continue;
        }
        for (const QString& lbl : node.connectedLabels) {
            if (lbl != comp.label && !neighbors.contains(lbl)) {
                neighbors.append(lbl);
            }
        }
    }

    const QString pinPair = QString("%1 - %2").arg(comp.pinA, comp.pinB);
    if (neighbors.isEmpty()) {
        return QString("%1 (Sin conexión a otros componentes)").arg(pinPair);
    }
    return QString("%1 (Conecta con: %2)").arg(pinPair, neighbors.join(", "));
}

void MainWindow::updateSelectedComponentCard(int selectedRow)
{
    if (selectedRow < 0 || selectedRow >= m_displayedComponents.size()) {
        ui->labelSelectedComponentDetail->setText(
            "Selección: ninguno (haga clic sobre un componente en la tabla o en la imagen)"
        );
        return;
    }

    const auto& c = m_displayedComponents[selectedRow];
    const QString connSummary = formatComponentConnectionsSummary(c, m_displayedTopologies);
    const QString valDisplay = c.value.isEmpty() ? QString("—") : c.value;

    ui->labelSelectedComponentDetail->setText(
        QString("<b>Componente:</b> %1 &nbsp;|&nbsp; <b>Tipo:</b> %2 &nbsp;|&nbsp; <b>Valor:</b> %3 &nbsp;|&nbsp; <b>Conexiones:</b> %4")
            .arg(c.label, c.type, valDisplay, connSummary)
    );
}

void MainWindow::populateAnalysisTables(const QVector<pdi::ComponentRecord>& components,
                                        const QVector<pdi::ConnectionRecord>& connections,
                                        const QVector<pdi::NodeTopologyRecord>& topologies)
{
    ui->groupControlPanel->setTitle(
        QString("Componentes (%1) y Conexiones (%2)")
            .arg(components.size())
            .arg(connections.size())
    );

    ui->tableComponents->blockSignals(true);
    ui->tableComponents->setRowCount(components.size());
    for (int row = 0; row < components.size(); ++row) {
        const auto& c = components[row];
        const QString nodeA = pdi::ProtoboardAnalyzer::electricalNodeKey(c.pinA);
        const QString nodeB = pdi::ProtoboardAnalyzer::electricalNodeKey(c.pinB);
        const QString connSummary = formatComponentConnectionsSummary(c, topologies);

        auto* itemComp = new QTableWidgetItem(c.label);
        itemComp->setFlags(itemComp->flags() & ~Qt::ItemIsEditable);
        QFont f = itemComp->font();
        f.setBold(true);
        itemComp->setFont(f);

        auto* itemType = new QTableWidgetItem(c.type);
        itemType->setFlags(itemType->flags() & ~Qt::ItemIsEditable);

        auto* itemValue = new QTableWidgetItem(c.value);
        itemValue->setToolTip("Doble clic para editar el valor");

        auto* itemConns = new QTableWidgetItem(connSummary);
        itemConns->setFlags(itemConns->flags() & ~Qt::ItemIsEditable);
        itemConns->setToolTip(
            QString("Terminal A: %1 (%2)\nTerminal B: %3 (%4)")
                .arg(c.pinA, pdi::ProtoboardAnalyzer::describeElectricalNode(nodeA),
                     c.pinB, pdi::ProtoboardAnalyzer::describeElectricalNode(nodeB))
        );

        ui->tableComponents->setItem(row, 0, itemComp);
        ui->tableComponents->setItem(row, 1, itemType);
        ui->tableComponents->setItem(row, 2, itemValue);
        ui->tableComponents->setItem(row, 3, itemConns);
    }
    ui->tableComponents->blockSignals(false);

    ui->listConnections->clear();
    ui->tabBottomInspector->setTabText(
        0, QString("Conexiones y Nodos (%1)").arg(connections.size())
    );

    if (connections.isEmpty()) {
        ui->listConnections->addItem("Sin conexiones directas entre componentes.");
    } else {
        for (const auto& conn : connections) {
            ui->listConnections->addItem(conn.nodeName);
        }
    }

    if (!topologies.isEmpty()) {
        auto* sepItem = new QListWidgetItem("--- Nodos ocupados (doble clic para filtrar) ---");
        sepItem->setForeground(QColor("#555555"));
        ui->listConnections->addItem(sepItem);

        for (const auto& node : topologies) {
            QString statusTag = node.hasShortCircuitWarning
                                    ? "[Cortocircuito]"
                                    : (node.degree >= 2 ? "[Interconexión]" : "[Terminal libre]");
            QString text = QString("%1 %2 | Pines: %3 | %4")
                               .arg(statusTag,
                                    node.nodeKey,
                                    node.occupiedPins.join(", "),
                                    node.connectedLabels.join(" <-> "));
            auto* item = new QListWidgetItem(text);
            item->setData(Qt::UserRole, node.nodeKey);
            if (node.hasShortCircuitWarning) {
                item->setForeground(QColor("#a31515"));
            }
            ui->listConnections->addItem(item);
        }
    }
}

void MainWindow::redrawCurrentCanvas(int highlightRow)
{
    if (!m_analyzer.hasImage()) {
        return;
    }

    if (ui->chkShowOriginal->isChecked()) {
        updateCanvasImage(m_analyzer.getOriginalQImage());
    } else {
        pdi::OverlayRenderOptions opts;
        opts.showBoxes = !m_chkShowBoxes || m_chkShowBoxes->isChecked();
        opts.showLabels = !m_chkShowLabels || m_chkShowLabels->isChecked();
        opts.showValues = !m_chkShowValues || m_chkShowValues->isChecked();
        opts.showBoardOutline = true;
        updateCanvasImage(
            m_analyzer.renderComponentsOverlay(m_displayedComponents, m_lastBannerText, highlightRow, opts)
        );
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
        "Reporte JSON (*.json);;Tabla CSV para Excel (*.csv);;Netlist SPICE (*.cir *.net);;Imagen Anotada PNG (*.png)"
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

void MainWindow::onExportAnnotatedImage()
{
    performExportWithFilter("png", "Imagen Anotada PNG (*.png);;Imagen JPEG (*.jpg)");
}

void MainWindow::performExportWithFilter(const QString& defaultExt, const QString& fileFilter)
{
    int photoId = ensureActivePhotoAnalyzed();
    if (photoId <= 0) {
        QMessageBox::warning(this, "Exportación",
                             "Primero cargue y analice una fotografía de protoboard.");
        return;
    }

    QDir().mkpath("Resultados");
    QString defaultFileName = QString("Resultados/reporte_protoboard_foto_%1.%2").arg(photoId).arg(defaultExt);
    QString selectedFilter;
    QString filePath = QFileDialog::getSaveFileName(
        this,
        "Exportar Resultados de Protoboard",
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
        } else if (selectedFilter.contains("png", Qt::CaseInsensitive)) {
            ext = "png";
        } else if (selectedFilter.contains("jpg", Qt::CaseInsensitive)) {
            ext = "jpg";
        } else {
            ext = defaultExt;
        }
        filePath += "." + ext;
    }

    bool ok = false;
    QString errMsg;
    if (ext == "csv") {
        ok = m_db.exportPhotoReportToCsv(photoId, filePath);
        errMsg = m_db.lastError();
    } else if (ext == "cir" || ext == "net" || ext == "spice") {
        ok = m_db.exportPhotoNetlistToSpice(photoId, filePath);
        errMsg = m_db.lastError();
    } else if (ext == "png" || ext == "jpg" || ext == "jpeg") {
        ok = m_analyzer.saveAnnotatedImage(filePath);
        errMsg = "No se pudo guardar la imagen anotada en disco.";
    } else {
        ok = m_db.exportPhotoReportToJson(photoId, filePath);
        errMsg = m_db.lastError();
    }

    if (!ok) {
        QMessageBox::critical(this, "Error de Exportación",
                              "No se pudo exportar el archivo:\n" + errMsg);
        return;
    }

    statusBar()->showMessage("Archivo exportado en: " + filePath);
    QMessageBox::information(
        this,
        "Exportación Completada",
        QString("Archivo guardado en:\n%1").arg(filePath)
    );
}

void MainWindow::updateCanvasImage(const QImage& img)
{
    m_currentDisplayedImage = img;
    if (img.isNull()) {
        return;
    }

    const QSize lblSize = ui->labelImageCanvas->size();
    const QSize imgSize = img.size();
    if (lblSize.width() <= 2 || lblSize.height() <= 2 || imgSize.width() <= 0 || imgSize.height() <= 0) {
        return;
    }

    const double baseScale = std::min(static_cast<double>(lblSize.width()) / imgSize.width(),
                                      static_cast<double>(lblSize.height()) / imgSize.height());
    const double effScale = baseScale * m_zoomFactor;

    const double visW = std::min(static_cast<double>(imgSize.width()), lblSize.width() / effScale);
    const double visH = std::min(static_cast<double>(imgSize.height()), lblSize.height() / effScale);

    const double cx = m_viewCenterNorm.x() * imgSize.width();
    const double cy = m_viewCenterNorm.y() * imgSize.height();
    const double srcX = std::clamp(cx - visW * 0.5, 0.0, std::max(0.0, imgSize.width() - visW));
    const double srcY = std::clamp(cy - visH * 0.5, 0.0, std::max(0.0, imgSize.height() - visH));

    // Mantener centro normalizado acotado dentro de los márgenes válidos
    m_viewCenterNorm = QPointF((srcX + visW * 0.5) / imgSize.width(),
                               (srcY + visH * 0.5) / imgSize.height());

    const double drawnW = visW * effScale;
    const double drawnH = visH * effScale;
    const double dstX = (lblSize.width() - drawnW) * 0.5;
    const double dstY = (lblSize.height() - drawnH) * 0.5;

    QPixmap viewportPix(lblSize);
    viewportPix.fill(QColor(35, 35, 35));

    QPainter painter(&viewportPix);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(QRectF(dstX, dstY, drawnW, drawnH),
                      img,
                      QRectF(srcX, srcY, visW, visH));
    painter.end();

    ui->labelImageCanvas->setPixmap(viewportPix);
}
