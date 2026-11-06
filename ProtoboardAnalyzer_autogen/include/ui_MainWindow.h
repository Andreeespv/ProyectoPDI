/********************************************************************************
** Form generated from reading UI file 'MainWindow.ui'
**
** Created by: Qt User Interface Compiler version 6.4.2
**
** WARNING! All changes made in this file will be lost when recompiling UI file!
********************************************************************************/

#ifndef UI_MAINWINDOW_H
#define UI_MAINWINDOW_H

#include <QtCore/QVariant>
#include <QtGui/QAction>
#include <QtWidgets/QApplication>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMenuBar>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStatusBar>
#include <QtWidgets/QTabWidget>
#include <QtWidgets/QTableWidget>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QWidget>

QT_BEGIN_NAMESPACE

class Ui_MainWindow
{
public:
    QAction *actionExportReport;
    QAction *actionExportCsv;
    QAction *actionExportJson;
    QAction *actionExportSpice;
    QAction *actionExit;
    QWidget *centralwidget;
    QHBoxLayout *horizontalLayoutMain;
    QGroupBox *groupControlPanel;
    QVBoxLayout *verticalLayoutControl;
    QLabel *labelBoxSelect;
    QHBoxLayout *horizontalLayoutBox;
    QComboBox *comboBoxes;
    QPushButton *btnNewBox;
    QLabel *labelRoboflowSelect;
    QComboBox *comboRoboflowSamples;
    QHBoxLayout *horizontalLayoutButtons;
    QPushButton *btnLoadPhoto;
    QPushButton *btnDemoBoard;
    QPushButton *btnAnalyze;
    QPushButton *btnExport;
    QLabel *labelPhotosHistory;
    QListWidget *listPhotos;
    QLabel *labelComponentsTable;
    QHBoxLayout *horizontalLayoutQuery;
    QComboBox *comboTypeFilter;
    QLineEdit *lineEditNodeQuery;
    QPushButton *btnClearQuery;
    QTableWidget *tableComponents;
    QLabel *labelConnections;
    QListWidget *listConnections;
    QTabWidget *tabViewer;
    QWidget *tabMainCanvas;
    QVBoxLayout *verticalLayoutViewer;
    QLabel *labelImageCanvas;
    QMenuBar *menubar;
    QMenu *menuArchivo;
    QStatusBar *statusbar;

    void setupUi(QMainWindow *MainWindow)
    {
        if (MainWindow->objectName().isEmpty())
            MainWindow->setObjectName("MainWindow");
        MainWindow->resize(1220, 740);
        actionExportReport = new QAction(MainWindow);
        actionExportReport->setObjectName("actionExportReport");
        actionExportCsv = new QAction(MainWindow);
        actionExportCsv->setObjectName("actionExportCsv");
        actionExportJson = new QAction(MainWindow);
        actionExportJson->setObjectName("actionExportJson");
        actionExportSpice = new QAction(MainWindow);
        actionExportSpice->setObjectName("actionExportSpice");
        actionExit = new QAction(MainWindow);
        actionExit->setObjectName("actionExit");
        centralwidget = new QWidget(MainWindow);
        centralwidget->setObjectName("centralwidget");
        horizontalLayoutMain = new QHBoxLayout(centralwidget);
        horizontalLayoutMain->setObjectName("horizontalLayoutMain");
        groupControlPanel = new QGroupBox(centralwidget);
        groupControlPanel->setObjectName("groupControlPanel");
        verticalLayoutControl = new QVBoxLayout(groupControlPanel);
        verticalLayoutControl->setObjectName("verticalLayoutControl");
        labelBoxSelect = new QLabel(groupControlPanel);
        labelBoxSelect->setObjectName("labelBoxSelect");

        verticalLayoutControl->addWidget(labelBoxSelect);

        horizontalLayoutBox = new QHBoxLayout();
        horizontalLayoutBox->setObjectName("horizontalLayoutBox");
        comboBoxes = new QComboBox(groupControlPanel);
        comboBoxes->setObjectName("comboBoxes");

        horizontalLayoutBox->addWidget(comboBoxes);

        btnNewBox = new QPushButton(groupControlPanel);
        btnNewBox->setObjectName("btnNewBox");

        horizontalLayoutBox->addWidget(btnNewBox);


        verticalLayoutControl->addLayout(horizontalLayoutBox);

        labelRoboflowSelect = new QLabel(groupControlPanel);
        labelRoboflowSelect->setObjectName("labelRoboflowSelect");

        verticalLayoutControl->addWidget(labelRoboflowSelect);

        comboRoboflowSamples = new QComboBox(groupControlPanel);
        comboRoboflowSamples->setObjectName("comboRoboflowSamples");

        verticalLayoutControl->addWidget(comboRoboflowSamples);

        horizontalLayoutButtons = new QHBoxLayout();
        horizontalLayoutButtons->setObjectName("horizontalLayoutButtons");
        btnLoadPhoto = new QPushButton(groupControlPanel);
        btnLoadPhoto->setObjectName("btnLoadPhoto");

        horizontalLayoutButtons->addWidget(btnLoadPhoto);

        btnDemoBoard = new QPushButton(groupControlPanel);
        btnDemoBoard->setObjectName("btnDemoBoard");

        horizontalLayoutButtons->addWidget(btnDemoBoard);

        btnAnalyze = new QPushButton(groupControlPanel);
        btnAnalyze->setObjectName("btnAnalyze");

        horizontalLayoutButtons->addWidget(btnAnalyze);

        btnExport = new QPushButton(groupControlPanel);
        btnExport->setObjectName("btnExport");

        horizontalLayoutButtons->addWidget(btnExport);


        verticalLayoutControl->addLayout(horizontalLayoutButtons);

        labelPhotosHistory = new QLabel(groupControlPanel);
        labelPhotosHistory->setObjectName("labelPhotosHistory");

        verticalLayoutControl->addWidget(labelPhotosHistory);

        listPhotos = new QListWidget(groupControlPanel);
        listPhotos->setObjectName("listPhotos");
        listPhotos->setMaximumSize(QSize(16777215, 90));

        verticalLayoutControl->addWidget(listPhotos);

        labelComponentsTable = new QLabel(groupControlPanel);
        labelComponentsTable->setObjectName("labelComponentsTable");

        verticalLayoutControl->addWidget(labelComponentsTable);

        horizontalLayoutQuery = new QHBoxLayout();
        horizontalLayoutQuery->setObjectName("horizontalLayoutQuery");
        comboTypeFilter = new QComboBox(groupControlPanel);
        comboTypeFilter->setObjectName("comboTypeFilter");

        horizontalLayoutQuery->addWidget(comboTypeFilter);

        lineEditNodeQuery = new QLineEdit(groupControlPanel);
        lineEditNodeQuery->setObjectName("lineEditNodeQuery");

        horizontalLayoutQuery->addWidget(lineEditNodeQuery);

        btnClearQuery = new QPushButton(groupControlPanel);
        btnClearQuery->setObjectName("btnClearQuery");

        horizontalLayoutQuery->addWidget(btnClearQuery);


        verticalLayoutControl->addLayout(horizontalLayoutQuery);

        tableComponents = new QTableWidget(groupControlPanel);
        if (tableComponents->columnCount() < 5)
            tableComponents->setColumnCount(5);
        QTableWidgetItem *__qtablewidgetitem = new QTableWidgetItem();
        tableComponents->setHorizontalHeaderItem(0, __qtablewidgetitem);
        QTableWidgetItem *__qtablewidgetitem1 = new QTableWidgetItem();
        tableComponents->setHorizontalHeaderItem(1, __qtablewidgetitem1);
        QTableWidgetItem *__qtablewidgetitem2 = new QTableWidgetItem();
        tableComponents->setHorizontalHeaderItem(2, __qtablewidgetitem2);
        QTableWidgetItem *__qtablewidgetitem3 = new QTableWidgetItem();
        tableComponents->setHorizontalHeaderItem(3, __qtablewidgetitem3);
        QTableWidgetItem *__qtablewidgetitem4 = new QTableWidgetItem();
        tableComponents->setHorizontalHeaderItem(4, __qtablewidgetitem4);
        tableComponents->setObjectName("tableComponents");
        tableComponents->setAlternatingRowColors(true);
        tableComponents->setSelectionBehavior(QAbstractItemView::SelectRows);

        verticalLayoutControl->addWidget(tableComponents);

        labelConnections = new QLabel(groupControlPanel);
        labelConnections->setObjectName("labelConnections");

        verticalLayoutControl->addWidget(labelConnections);

        listConnections = new QListWidget(groupControlPanel);
        listConnections->setObjectName("listConnections");
        listConnections->setMaximumSize(QSize(16777215, 125));

        verticalLayoutControl->addWidget(listConnections);


        horizontalLayoutMain->addWidget(groupControlPanel);

        tabViewer = new QTabWidget(centralwidget);
        tabViewer->setObjectName("tabViewer");
        tabMainCanvas = new QWidget();
        tabMainCanvas->setObjectName("tabMainCanvas");
        verticalLayoutViewer = new QVBoxLayout(tabMainCanvas);
        verticalLayoutViewer->setObjectName("verticalLayoutViewer");
        labelImageCanvas = new QLabel(tabMainCanvas);
        labelImageCanvas->setObjectName("labelImageCanvas");
        labelImageCanvas->setMinimumSize(QSize(600, 480));
        labelImageCanvas->setStyleSheet(QString::fromUtf8("background-color: #1e1e1e; color: #cccccc; border: 1px solid #444444; border-radius: 4px;"));
        labelImageCanvas->setAlignment(Qt::AlignCenter);

        verticalLayoutViewer->addWidget(labelImageCanvas);

        tabViewer->addTab(tabMainCanvas, QString());

        horizontalLayoutMain->addWidget(tabViewer);

        horizontalLayoutMain->setStretch(0, 2);
        horizontalLayoutMain->setStretch(1, 3);
        MainWindow->setCentralWidget(centralwidget);
        menubar = new QMenuBar(MainWindow);
        menubar->setObjectName("menubar");
        menubar->setGeometry(QRect(0, 0, 1220, 22));
        menuArchivo = new QMenu(menubar);
        menuArchivo->setObjectName("menuArchivo");
        MainWindow->setMenuBar(menubar);
        statusbar = new QStatusBar(MainWindow);
        statusbar->setObjectName("statusbar");
        MainWindow->setStatusBar(statusbar);

        menubar->addAction(menuArchivo->menuAction());
        menuArchivo->addAction(actionExportReport);
        menuArchivo->addSeparator();
        menuArchivo->addAction(actionExportCsv);
        menuArchivo->addAction(actionExportJson);
        menuArchivo->addAction(actionExportSpice);
        menuArchivo->addSeparator();
        menuArchivo->addAction(actionExit);

        retranslateUi(MainWindow);

        tabViewer->setCurrentIndex(0);


        QMetaObject::connectSlotsByName(MainWindow);
    } // setupUi

    void retranslateUi(QMainWindow *MainWindow)
    {
        MainWindow->setWindowTitle(QCoreApplication::translate("MainWindow", "PDI - Analizador de Protoboard y Cajas de Componentes (Roboflow + OpenCV)", nullptr));
        actionExportReport->setText(QCoreApplication::translate("MainWindow", "Exportar Topolog\303\255a y Reporte...", nullptr));
#if QT_CONFIG(shortcut)
        actionExportReport->setShortcut(QCoreApplication::translate("MainWindow", "Ctrl+E", nullptr));
#endif // QT_CONFIG(shortcut)
        actionExportCsv->setText(QCoreApplication::translate("MainWindow", "Exportar a CSV (Excel)...", nullptr));
        actionExportJson->setText(QCoreApplication::translate("MainWindow", "Exportar a JSON...", nullptr));
        actionExportSpice->setText(QCoreApplication::translate("MainWindow", "Exportar Netlist SPICE (.cir)...", nullptr));
        actionExit->setText(QCoreApplication::translate("MainWindow", "Salir", nullptr));
#if QT_CONFIG(shortcut)
        actionExit->setShortcut(QCoreApplication::translate("MainWindow", "Ctrl+Q", nullptr));
#endif // QT_CONFIG(shortcut)
        groupControlPanel->setTitle(QCoreApplication::translate("MainWindow", "Gesti\303\263n de Cajas, Consultas y Topolog\303\255a (Roboflow YOLOv8)", nullptr));
        labelBoxSelect->setText(QCoreApplication::translate("MainWindow", "1. Caja de Componentes Activa (origen de la tabla):", nullptr));
        btnNewBox->setText(QCoreApplication::translate("MainWindow", "+ Nueva Caja", nullptr));
        labelRoboflowSelect->setText(QCoreApplication::translate("MainWindow", "2. Dataset Roboflow Local (dataset/roboflow_breadboard):", nullptr));
        btnLoadPhoto->setText(QCoreApplication::translate("MainWindow", "Cargar Foto...", nullptr));
        btnDemoBoard->setText(QCoreApplication::translate("MainWindow", "Generar Demo", nullptr));
        btnAnalyze->setText(QCoreApplication::translate("MainWindow", "Analizar y Guardar", nullptr));
#if QT_CONFIG(tooltip)
        btnExport->setToolTip(QCoreApplication::translate("MainWindow", "Exportar reporte de componentes, conexiones y topolog\303\255a de nodos (CSV / JSON / SPICE)", nullptr));
#endif // QT_CONFIG(tooltip)
        btnExport->setText(QCoreApplication::translate("MainWindow", "Exportar...", nullptr));
        labelPhotosHistory->setText(QCoreApplication::translate("MainWindow", "Fotos registradas en esta Caja:", nullptr));
        labelComponentsTable->setText(QCoreApplication::translate("MainWindow", "Consulta de Componentes Reconocidos y Nodos:", nullptr));
#if QT_CONFIG(tooltip)
        comboTypeFilter->setToolTip(QCoreApplication::translate("MainWindow", "Filtrar por tipo de componente", nullptr));
#endif // QT_CONFIG(tooltip)
        lineEditNodeQuery->setPlaceholderText(QCoreApplication::translate("MainWindow", "Consultar pin o nodo (ej. C11, TOP_COL_11, BUS+)...", nullptr));
        btnClearQuery->setText(QCoreApplication::translate("MainWindow", "Limpiar", nullptr));
        QTableWidgetItem *___qtablewidgetitem = tableComponents->horizontalHeaderItem(0);
        ___qtablewidgetitem->setText(QCoreApplication::translate("MainWindow", "Etiqueta", nullptr));
        QTableWidgetItem *___qtablewidgetitem1 = tableComponents->horizontalHeaderItem(1);
        ___qtablewidgetitem1->setText(QCoreApplication::translate("MainWindow", "Tipo", nullptr));
        QTableWidgetItem *___qtablewidgetitem2 = tableComponents->horizontalHeaderItem(2);
        ___qtablewidgetitem2->setText(QCoreApplication::translate("MainWindow", "Pin A", nullptr));
        QTableWidgetItem *___qtablewidgetitem3 = tableComponents->horizontalHeaderItem(3);
        ___qtablewidgetitem3->setText(QCoreApplication::translate("MainWindow", "Pin B", nullptr));
        QTableWidgetItem *___qtablewidgetitem4 = tableComponents->horizontalHeaderItem(4);
        ___qtablewidgetitem4->setText(QCoreApplication::translate("MainWindow", "Confianza", nullptr));
        labelConnections->setText(QCoreApplication::translate("MainWindow", "Topolog\303\255a de Nodos El\303\251ctricos y Conexiones (doble clic para filtrar nodo):", nullptr));
        labelImageCanvas->setText(QCoreApplication::translate("MainWindow", "Selecciona una muestra del Dataset Roboflow o carga una foto de protoboard", nullptr));
        tabViewer->setTabText(tabViewer->indexOf(tabMainCanvas), QCoreApplication::translate("MainWindow", "Visor de Protoboard", nullptr));
        menuArchivo->setTitle(QCoreApplication::translate("MainWindow", "&Archivo / Exportaci\303\263n", nullptr));
    } // retranslateUi

};

namespace Ui {
    class MainWindow: public Ui_MainWindow {};
} // namespace Ui

QT_END_NAMESPACE

#endif // UI_MAINWINDOW_H
