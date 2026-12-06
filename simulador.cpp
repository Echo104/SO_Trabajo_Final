#include "simulador.h"
#include "bitacora.h"
#include "trabajador.h"

#include <QElapsedTimer>
#include <QSemaphore>

#include <atomic>
#include <cstdlib>
#include <memory>
#include <random>
#include <vector>

QStringList Simulador::nombresProductos()
{
    return QStringList{QStringLiteral("Laptop"), QStringLiteral("Monitor"),
                       QStringLiteral("Teclado"), QStringLiteral("Impresora"),
                       QStringLiteral("Consola (edición limitada)")};
}

QString Simulador::nombreZona(int zona)
{
    return zona == 0 ? QStringLiteral("Zona A") : QStringLiteral("Zona B");
}

// ===========================================================================
// Simulación 1: operaciones concurrentes de inventario
// ===========================================================================
ResultadoInventario Simulador::ejecutarInventario(const ConfigSimulacion &cfg, Almacen &almacen,
                                                  Bitacora *bitacora)
{
    const int P = almacen.productos();
    ResultadoInventario r;
    r.mecanismo = cfg.mecanismo;

    for (int z = 0; z < Almacen::ZONAS; ++z)
        for (int p = 0; p < P; ++p)
            almacen.fijarStock(z, p, cfg.stockInicial);

    bitacora->registrar(QStringLiteral("══ INVENTARIO · %1 · %2 trabajadores × %3 operaciones ══")
                            .arg(almacen.nombre()).arg(cfg.trabajadores).arg(cfg.operaciones));

    QSemaphore puerta(0);
    std::random_device rd;
    std::vector<std::unique_ptr<Trabajador>> trabajadores;
    for (int i = 0; i < cfg.trabajadores; ++i)
        trabajadores.emplace_back(new Trabajador(i + 1, &almacen, &puerta, cfg.operaciones,
                                                 bitacora, cfg.registrarOperaciones, rd()));
    for (auto &t : trabajadores)
        t->start();

    QElapsedTimer reloj;
    reloj.start();
    puerta.release(cfg.trabajadores);           // ¡todos a la vez!
    for (auto &t : trabajadores)
        t->wait();
    r.ms = reloj.elapsed();

    // ---- Verificación de consistencia ----
    QVector<int> neto(P, 0);
    for (auto &t : trabajadores) {
        r.exitosas += t->exitosas();
        r.rechazadas += t->rechazadas();
        for (int p = 0; p < P; ++p)
            neto[p] += t->neto()[p];
    }

    r.zonaA = QVector<int>(P, 0);
    r.zonaB = QVector<int>(P, 0);
    r.real = QVector<int>(P, 0);
    r.esperado = QVector<int>(P, 0);
    for (int p = 0; p < P; ++p) {
        r.zonaA[p] = almacen.stock(0, p);
        r.zonaB[p] = almacen.stock(1, p);
        r.real[p] = r.zonaA[p] + r.zonaB[p];
        r.esperado[p] = Almacen::ZONAS * cfg.stockInicial + neto[p];
        if (r.zonaA[p] < 0) ++r.negativos;
        if (r.zonaB[p] < 0) ++r.negativos;
        r.descuadre += std::abs(r.real[p] - r.esperado[p]);
    }
    r.consistente = (r.descuadre == 0 && r.negativos == 0);
    r.contencion = almacen.contencion();
    r.etiquetaContencion = almacen.etiquetaContencion();
    r.valido = true;

    if (bitacora->omitidas() > 0)
        bitacora->registrar(QStringLiteral("   … (%1 operaciones más no se muestran)")
                                .arg(bitacora->omitidas()));
    bitacora->registrar(
        QStringLiteral("══ Fin: %1 ms · %2 ok · %3 rechazadas · %4: %5 · %6 ══")
            .arg(r.ms).arg(r.exitosas).arg(r.rechazadas).arg(r.etiquetaContencion).arg(r.contencion)
            .arg(r.consistente ? QStringLiteral("STOCK CONSISTENTE ✔")
                               : QStringLiteral("¡DESCUADRE DE %1 UNIDADES! ✘").arg(r.descuadre)));
    return r;
}

// ===========================================================================
// Simulación 2 (innovación): venta simultánea del último producto disponible
// ===========================================================================
ResultadoUltimo Simulador::ejecutarUltimoProducto(const ConfigSimulacion &cfg, Almacen &almacen,
                                                  Bitacora *bitacora)
{
    const int prod = almacen.productos() - 1;   // "Consola (edición limitada)"
    ResultadoUltimo r;
    r.mecanismo = cfg.mecanismo;
    r.rondas = cfg.rondas;
    r.compradores = cfg.compradores;

    bitacora->registrar(QStringLiteral("══ ÚLTIMO PRODUCTO · %1 · %2 clientes compiten por 1 unidad · %3 rondas ══")
                            .arg(almacen.nombre()).arg(cfg.compradores).arg(cfg.rondas));

    for (int z = 0; z < Almacen::ZONAS; ++z)
        for (int p = 0; p < almacen.productos(); ++p)
            almacen.fijarStock(z, p, 0);

    QElapsedTimer reloj;
    reloj.start();
    for (int ronda = 1; ronda <= cfg.rondas; ++ronda) {
        almacen.fijarStock(0, prod, 1);         // queda UNA sola unidad

        std::atomic<int> vendidos{0};
        QSemaphore puerta(0);
        std::vector<std::unique_ptr<Comprador>> clientes;
        for (int c = 0; c < cfg.compradores; ++c)
            clientes.emplace_back(new Comprador(c + 1, ronda, &almacen, prod, &puerta,
                                                &vendidos, bitacora));
        for (auto &c : clientes)
            c->start();
        puerta.release(cfg.compradores);
        for (auto &c : clientes)
            c->wait();

        const int v = vendidos.load();
        r.unidadesVendidas += v;
        if (v > r.maxVendidasEnUnaRonda)
            r.maxVendidasEnUnaRonda = v;
        if (v > 1) {
            ++r.rondasConSobreventa;
            bitacora->registrar(QStringLiteral("   ✘ Ronda %1: SOBREVENTA — %2 clientes pagaron por 1 sola unidad (stock final: %3)")
                                    .arg(ronda).arg(v).arg(almacen.stock(0, prod)));
        }
    }
    r.ms = reloj.elapsed();
    r.contencion = almacen.contencion();
    r.etiquetaContencion = almacen.etiquetaContencion();
    r.valido = true;

    if (bitacora->omitidas() > 0)
        bitacora->registrar(QStringLiteral("   … (%1 líneas más no se muestran)").arg(bitacora->omitidas()));
    bitacora->registrar(
        QStringLiteral("══ Fin: %1 ms · vendidas %2 de %3 disponibles · rondas con sobreventa: %4 · %5 ══")
            .arg(r.ms).arg(r.unidadesVendidas).arg(r.rondas).arg(r.rondasConSobreventa)
            .arg(r.rondasConSobreventa == 0 ? QStringLiteral("SIN SOBREVENTA ✔")
                                            : QStringLiteral("SOBREVENTA DETECTADA ✘")));
    return r;
}
