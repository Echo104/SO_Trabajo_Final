/*
 * hilosimulacion.h
 * ---------------------------------------------------------------------------
 * Ejecuta las simulaciones en un hilo aparte para que la interfaz no se
 * congele. La ventana lo configura, llama start() y, cuando se emite
 * finished(), lee los resultados con los métodos de consulta.
 * ---------------------------------------------------------------------------
 */
#ifndef HILOSIMULACION_H
#define HILOSIMULACION_H

#include "simulador.h"

#include <QMutex>
#include <QThread>
#include <QVector>

class Bitacora;

struct ResultadoComparacion
{
    ResultadoInventario inventario;
    ResultadoUltimo ultimo;
};

class HiloSimulacion : public QThread
{
    Q_OBJECT
public:
    enum class Tarea { Inventario, UltimoProducto, CompararTodos };

    explicit HiloSimulacion(Bitacora *bitacora, QObject *parent = nullptr);

    void configurar(Tarea tarea, const ConfigSimulacion &cfg);
    Tarea tarea() const { return m_tarea; }

    // Foto del stock mientras la simulación corre: [zonaA p0..pN, zonaB p0..pN].
    // Devuelve un vector vacío si no hay simulación en curso.
    QVector<int> instantanea();

    ResultadoInventario resultadoInventario() const { return m_resInventario; }
    ResultadoUltimo resultadoUltimo() const { return m_resUltimo; }
    QVector<ResultadoComparacion> resultadoComparacion() const { return m_resComparacion; }

signals:
    void progreso(const QString &mensaje);

protected:
    void run() override;

private:
    void publicar(Almacen *a);

    Bitacora *m_bitacora;
    Tarea m_tarea = Tarea::Inventario;
    ConfigSimulacion m_cfg;

    QMutex m_mutexActual;
    Almacen *m_actual = nullptr;

    ResultadoInventario m_resInventario;
    ResultadoUltimo m_resUltimo;
    QVector<ResultadoComparacion> m_resComparacion;
};

#endif // HILOSIMULACION_H
