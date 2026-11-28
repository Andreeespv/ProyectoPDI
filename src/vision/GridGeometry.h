#pragma once

// =====================================================================
// GridGeometry (OE3 - B. Aros)
// ---------------------------------------------------------------------
// Geometría de la grilla lógica de la protoboard en píxeles de la imagen.
// Usa el mismo marco canónico 800x500 que ProtoboardAnalyzer
// (createBaseBreadboardCanvas / mapPointToGridPin), escalado al tamaño
// real de la imagen ortonormalizada:
//   - Columnas 1..35: x = 60 + 20*(col-1)
//   - Filas A..E:     y = 110, 135, 160, 185, 210
//   - Filas F..J:     y = 290, 315, 340, 365, 390
//   - Buses:          y = 55 (BUS+ Sup), 68 (BUS- Sup),
//                         432 (BUS+ Inf), 445 (BUS- Inf)
// Si a futuro la calibración (OE1) entrega la grilla detectada, basta con
// construir este objeto desde ella y el resto del módulo no cambia.
// =====================================================================

#include <opencv2/core.hpp>
#include <algorithm>
#include <string>

namespace pdi {

struct GridGeometry {
    static constexpr double kCanonW = 800.0;
    static constexpr double kCanonH = 500.0;
    static constexpr int kNumCols = 35;
    static constexpr double kFirstColX = 60.0;
    static constexpr double kPitchX = 20.0;
    static constexpr double kPitchY = 25.0;
    static constexpr double kTopRowY = 110.0;
    static constexpr double kBottomRowY = 290.0;

    double scaleX = 1.0; ///< píxeles de imagen por píxel canónico (eje X)
    double scaleY = 1.0; ///< píxeles de imagen por píxel canónico (eje Y)

    static GridGeometry forImage(int width, int height)
    {
        GridGeometry g;
        if (width > 0) g.scaleX = width / kCanonW;
        if (height > 0) g.scaleY = height / kCanonH;
        return g;
    }

    /// Paso entre agujeros (2,54 mm) en píxeles de la imagen.
    double pitchX() const { return kPitchX * scaleX; }
    double pitchY() const { return kPitchY * scaleY; }
    double minPitch() const { return std::min(pitchX(), pitchY()); }
    double holeCellArea() const { return pitchX() * pitchY(); }

    double colX(int col) const { return (kFirstColX + kPitchX * (col - 1)) * scaleX; }

    /// rowIdx 0..9 -> filas A..J
    double rowY(int rowIdx) const
    {
        const double base = (rowIdx < 5) ? kTopRowY : kBottomRowY;
        return (base + kPitchY * (rowIdx % 5)) * scaleY;
    }

    /// Fila del riel de alimentación: 0 = BUS+ Sup, 1 = BUS- Sup, 2 = BUS+ Inf, 3 = BUS- Inf
    double busRowY(int busIdx) const
    {
        static const double ys[4] = {55.0, 68.0, 432.0, 445.0};
        return ys[std::clamp(busIdx, 0, 3)] * scaleY;
    }

    static std::string busName(int busIdx)
    {
        static const char* names[4] = {"BUS+ (Sup)", "BUS- (Sup)", "BUS+ (Inf)", "BUS- (Inf)"};
        return names[std::clamp(busIdx, 0, 3)];
    }

    /// Columnas con agujero en los rieles (grupos de 5 con un hueco, igual que el canvas base).
    static bool busColumnHasHole(int col)
    {
        const int xCanon = static_cast<int>(kFirstColX + kPitchX * (col - 1));
        return ((xCanon - static_cast<int>(kFirstColX)) % 120) != 100;
    }
};

} // namespace pdi
