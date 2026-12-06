#include "hilosimulacion.h"
#include "bitacora.h"

#include <QMutexLocker>
#include <memory>

HiloSimulacion::HiloSimulacion(Bitacora *bitacora, QObject *parent)
    : QThread(parent), m_bitacora(bitacora)
{
}

void HiloSimulacion::configurar(Tarea tarea, const ConfigSimulacion &cfg)
{
    m_tarea = tarea;
    m_cfg = cfg;
}

void HiloSimulacion::publicar(Almacen *a)
{
    QMutexLocker candado(&m_mutexActual);
    m_actual = a;
}

QVector<int> HiloSimulacion::instantanea()
{
    QMutexLocker candado(&m_mutexActual);
    QVector<int> v;
    if (!m_actual)
        return v;
    for (int z = 0; z < Almacen::ZONAS; ++z)
        for (int p = 0; p < m_actual->productos(); ++p)
            v.append(m_actual->stock(z, p));
    return v;
}

void HiloSimulacion::run()
{
    const int P = Simulador::numProductos();
    m_bitacora->nuevaSimulacion(m_cfg.registrarOperaciones ? 1500 : 300);

    auto crear = [&](Mecanismo m) {
        return std::unique_ptr<Almacen>(
            Almacen::crear(m, P, m_cfg.latenciaUs, m_cfg.esperaMonitorMs));
    };

    switch (m_tarea) {
    case Tarea::Inventario: {
        auto almacen = crear(m_cfg.mecanismo);
        publicar(almacen.get());
        m_resInventario = Simulador::ejecutarInventario(m_cfg, *almacen, m_bitacora);
        publicar(nullptr);
        break;
    }
    case Tarea::UltimoProducto: {
        auto almacen = crear(m_cfg.mecanismo);
        publicar(almacen.get());
        m_resUltimo = Simulador::ejecutarUltimoProducto(m_cfg, *almacen, m_bitacora);
        publicar(nullptr);
        break;
    }
    case Tarea::CompararTodos: {
        m_resComparacion.clear();
        ConfigSimulacion cfg = m_cfg;
        cfg.registrarOperaciones = false;       // para medir tiempos sin el coste del registro
        for (int i = 0; i < NUM_MECANISMOS; ++i) {
            cfg.mecanismo = static_cast<Mecanismo>(i);
            emit progreso(QStringLiteral("Comparando %1/%2: %3 …")
                              .arg(i + 1).arg(NUM_MECANISMOS).arg(Almacen::nombreMecanismo(cfg.mecanismo)));
            m_bitacora->nuevaSimulacion(300);

            ResultadoComparacion rc;
            {
                auto almacen = crear(cfg.mecanismo);
                publicar(almacen.get());
                rc.inventario = Simulador::ejecutarInventario(cfg, *almacen, m_bitacora);
                publicar(nullptr);
            }
            {
                auto almacen = crear(cfg.mecanismo);
                rc.ultimo = Simulador::ejecutarUltimoProducto(cfg, *almacen, m_bitacora);
            }
            m_resComparacion.append(rc);
        }
        emit progreso(QStringLiteral("Comparación terminada."));
        break;
    }
    }
}
