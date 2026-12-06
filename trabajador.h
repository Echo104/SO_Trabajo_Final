/*
 * trabajador.h
 * ---------------------------------------------------------------------------
 * Hilos que operan sobre el almacén:
 *  - Trabajador: registra entradas, salidas y transferencias aleatorias.
 *  - Comprador:  intenta comprar UNA unidad (simulación del último producto).
 * Todos esperan en una "puerta" (QSemaphore en 0) para arrancar exactamente
 * a la vez y maximizar la concurrencia.
 * ---------------------------------------------------------------------------
 */
#ifndef TRABAJADOR_H
#define TRABAJADOR_H

#include <QSemaphore>
#include <QStringList>
#include <QThread>
#include <QVector>

#include <atomic>

class Almacen;
class Bitacora;

class Trabajador : public QThread
{
public:
    Trabajador(int id, Almacen *almacen, QSemaphore *puerta, int operaciones,
               Bitacora *bitacora, bool registrarCadaOperacion, unsigned semilla);

    const QVector<int> &neto() const { return m_neto; }   // cambio neto por producto
    int exitosas() const { return m_exitosas; }
    int rechazadas() const { return m_rechazadas; }

protected:
    void run() override;

private:
    const int m_id;
    Almacen *m_almacen;
    QSemaphore *m_puerta;
    const int m_operaciones;
    Bitacora *m_bitacora;
    const bool m_registrar;
    const unsigned m_semilla;

    QVector<int> m_neto;
    int m_exitosas = 0;
    int m_rechazadas = 0;
};

class Comprador : public QThread
{
public:
    Comprador(int id, int ronda, Almacen *almacen, int producto, QSemaphore *puerta,
              std::atomic<int> *vendidos, Bitacora *bitacora);

protected:
    void run() override;

private:
    const int m_id;
    const int m_ronda;
    Almacen *m_almacen;
    const int m_producto;
    QSemaphore *m_puerta;
    std::atomic<int> *m_vendidos;
    Bitacora *m_bitacora;
};

#endif // TRABAJADOR_H
