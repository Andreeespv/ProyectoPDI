#include "ui/MainWindow.h"
#include <QApplication>
#include <QColor>
#include <QFont>
#include <QPalette>
#include <QStyleFactory>
#include <QStyleHints>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("ProtoboardAnalyzer");
    QApplication::setOrganizationName("PDI-Team");
    QApplication::setStyle(QStyleFactory::create("Fusion"));

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    // Evita que Qt 6 cambie los textos a blanco cuando Windows usa Modo Oscuro
    app.styleHints()->setColorScheme(Qt::ColorScheme::Light);
#endif

    // Paleta clara fija global para toda la interfaz (tablas, listas de BD, diálogos y menús)
    QPalette fixedLightPalette;
    fixedLightPalette.setColor(QPalette::Window, QColor("#ebebeb"));
    fixedLightPalette.setColor(QPalette::WindowText, QColor("#1f1f1f"));
    fixedLightPalette.setColor(QPalette::Base, QColor("#ffffff"));
    fixedLightPalette.setColor(QPalette::AlternateBase, QColor("#f7f7f7"));
    fixedLightPalette.setColor(QPalette::ToolTipBase, QColor("#ffffdc"));
    fixedLightPalette.setColor(QPalette::ToolTipText, QColor("#1f1f1f"));
    fixedLightPalette.setColor(QPalette::Text, QColor("#1f1f1f"));
    fixedLightPalette.setColor(QPalette::PlaceholderText, QColor("#6b6b6b"));
    fixedLightPalette.setColor(QPalette::Button, QColor("#f5f5f5"));
    fixedLightPalette.setColor(QPalette::ButtonText, QColor("#1f1f1f"));
    fixedLightPalette.setColor(QPalette::BrightText, QColor("#ffffff"));
    fixedLightPalette.setColor(QPalette::Highlight, QColor("#3a546b"));
    fixedLightPalette.setColor(QPalette::HighlightedText, QColor("#ffffff"));
    fixedLightPalette.setColor(QPalette::Link, QColor("#1565c0"));
    fixedLightPalette.setColor(QPalette::Disabled, QPalette::WindowText, QColor("#888888"));
    fixedLightPalette.setColor(QPalette::Disabled, QPalette::Text, QColor("#888888"));
    fixedLightPalette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#888888"));
    app.setPalette(fixedLightPalette);

    QFont defaultFont("Segoe UI", 9);
    app.setFont(defaultFont);

    MainWindow window;
    window.show();

    return app.exec();
}
