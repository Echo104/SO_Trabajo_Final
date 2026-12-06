#include "trabajador.h"
#include "almacen.h"
#include "bitacora.h"
#include "simulador.h"

#include <random>

// ------------------------------- Trabajador --------------------------------
Trabajador::Trabajador(int id, Almacen *almacen, QSemaphore *puerta, int operaciones,
                       Bitacora *bitacora, bool registrarCadaOperacion, unsigned semilla)
    : m_id(id), m_almacen(almacen), m_puerta(puerta), m_operaciones(operaciones),
    m_bitacora(bitacora), m_registrar(registrarCadaOperacion), m_semilla(semilla),
    m_neto(almacen->productos(), 0)
{
}

void Trabajador::run()
{
    m_puerta->acquire();                        // esperar la señal de salida común

    std::mt19937 rng(m_semilla);
    std::uniform_int_distribution<int> dTipo(0, 99);
    std::uniform_int_distribution<int> dProd(0, m_almacen->productos() - 1);
    std::uniform_int_distribution<int> dZona(0, Almacen::ZONAS - 1);
    std::uniform_int_distribution<int> dCant(1, 5);

    const QStringList productos = Simulador::nombresProductos();

    for (int n = 0; n < m_operaciones; ++n) {
        const int tipo = dTipo(rng);
        const int p = dProd(rng);
        const int z = dZona(rng);
        const int c = dCant(rng);
        bool ok = false;
        QString detalle;

        if (tipo < 40) {                        // 40 % entradas
            ok = m_almacen->entrada(z, p, c);
            if (ok) m_neto[p] += c;
            if (m_registrar)
                detalle = QStringLiteral("ENTRADA       %1 x%2 en %3")
                              .arg(productos.value(p)).arg(c).arg(Simulador::nombreZona(z));
        } else if (tipo < 80) {                 // 40 % salidas
            ok = m_almacen->salida(z, p, c);
            if (ok) m_neto[p] -= c;
            if (m_registrar)
                detalle = QStringLiteral("SALIDA        %1 x%2 de %3")
                              .arg(productos.value(p)).arg(c).arg(Simulador::nombreZona(z));
        } else {                                // 20 % transferencias (no cambian el total)
            const int destino = (z + 1) % Almacen::ZONAS;
            ok = m_almacen->transferencia(z, destino, p, c);
            if (m_registrar)
                detalle = QStringLiteral("TRANSFERENCIA %1 x%2 %3 → %4")
                              .arg(productos.value(p)).arg(c)
                              .arg(Simulador::nombreZona(z), Simulador::nombreZona(destino));
        }

        ok ? ++m_exitosas : ++m_rechazadas;
        if (m_registrar)
            m_bitacora->registrar(QStringLiteral("[Trabajador %1] %2  →  %3")
                                      .arg(m_id).arg(detalle)
                                      .arg(ok ? QStringLiteral("OK") : QStringLiteral("rechazada (sin stock)")));
    }
}

// -------------------------------- Comprador --------------------------------
Comprador::Comprador(int id, int ronda, Almacen *almacen, int producto, QSemaphore *puerta,
                     std::atomic<int> *vendidos, Bitacora *bitacora)
    : m_id(id), m_ronda(ronda), m_almacen(almacen), m_producto(producto),
    m_puerta(puerta), m_vendidos(vendidos), m_bitacora(bitacora)
{
}

void Comprador::run()
{
    m_puerta->acquire();                        // todos los clientes pulsan "Comprar" a la vez
    if (m_almacen->salida(0, m_producto, 1)) {
        const int n = m_vendidos->fetch_add(1) + 1;
        m_bitacora->registrar(QStringLiteral("   Ronda %1 · Cliente %2: compra CONFIRMADA%3")
                                  .arg(m_ronda).arg(m_id)
                                  .arg(n > 1 ? QStringLiteral("  ⚠ (unidad ya vendida a otro cliente)")
                                             : QString()));
    }
}
