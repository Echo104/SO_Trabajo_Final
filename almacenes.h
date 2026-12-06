/*
 * almacenes.h
 * ---------------------------------------------------------------------------
 * Implementaciones concretas del almacén, una por mecanismo de sincronización.
 * (El paso de mensajes está en almacen_mensajes.h.)
 * ---------------------------------------------------------------------------
 */
#ifndef ALMACENES_H
#define ALMACENES_H

#include "almacen.h"
#include "spinlock.h"

#include <QMutex>
#include <QSemaphore>
#include <QWaitCondition>

#include <atomic>
#include <memory>
#include <vector>

// ===========================================================================
// 0) SIN SINCRONIZACIÓN — muestra el problema
// ===========================================================================
class AlmacenSinSync : public Almacen
{
public:
    AlmacenSinSync(int productos, int latenciaUs);
    Mecanismo tipo() const override { return Mecanismo::SinSincronizacion; }

    void fijarStock(int zona, int prod, int valor) override;
    int stock(int zona, int prod) const override;
    bool entrada(int zona, int prod, int cant) override;
    bool salida(int zona, int prod, int cant) override;
    bool transferencia(int zo, int zd, int prod, int cant) override;

private:
    // Se usan std::atomic solo para que cada lectura/escritura individual esté
    // bien definida en C++; la secuencia leer → esperar → escribir NO es atómica,
    // así que el error de "actualización perdida" ocurre igual que con un int.
    std::unique_ptr<std::atomic<int>[]> m_stock;
};

// ===========================================================================
// 1) MUTEX — exclusión mutua por celda
// ===========================================================================
class AlmacenMutex : public Almacen
{
public:
    AlmacenMutex(int productos, int latenciaUs);
    Mecanismo tipo() const override { return Mecanismo::Mutex; }

    void fijarStock(int zona, int prod, int valor) override;
    int stock(int zona, int prod) const override;
    bool entrada(int zona, int prod, int cant) override;
    bool salida(int zona, int prod, int cant) override;
    bool transferencia(int zo, int zd, int prod, int cant) override;

    long long contencion() const override { return m_esperas.load(); }
    QString etiquetaContencion() const override { return QStringLiteral("Bloqueos con espera"); }

private:
    void bloquear(QMutex &m) const;

    std::unique_ptr<QMutex[]> m_mutex;
    std::vector<int> m_stock;
    mutable std::atomic<long long> m_esperas{0};
};

// ===========================================================================
// 2) SEMÁFOROS — binarios por celda + contador para los muelles de carga
// ===========================================================================
class AlmacenSemaforo : public Almacen
{
public:
    static constexpr int MUELLES = 3;

    AlmacenSemaforo(int productos, int latenciaUs);
    Mecanismo tipo() const override { return Mecanismo::Semaforo; }

    void fijarStock(int zona, int prod, int valor) override;
    int stock(int zona, int prod) const override;
    bool entrada(int zona, int prod, int cant) override;
    bool salida(int zona, int prod, int cant) override;
    bool transferencia(int zo, int zd, int prod, int cant) override;

    long long contencion() const override { return m_esperas.load(); }
    QString etiquetaContencion() const override { return QStringLiteral("Esperas en semáforo (P)"); }

private:
    void P(QSemaphore &s) const;               // wait / down
    static void V(QSemaphore &s) { s.release(); } // signal / up

    std::unique_ptr<QSemaphore[]> m_celda;      // binarios, valor inicial 1
    mutable QSemaphore m_muelles;               // contador, valor inicial MUELLES
    std::vector<int> m_stock;
    mutable std::atomic<long long> m_esperas{0};
};

// ===========================================================================
// 3) MONITOR — un candado + variable de condición para todo el almacén
// ===========================================================================
class AlmacenMonitor : public Almacen
{
public:
    AlmacenMonitor(int productos, int latenciaUs, int esperaMs);
    Mecanismo tipo() const override { return Mecanismo::Monitor; }

    void fijarStock(int zona, int prod, int valor) override;
    int stock(int zona, int prod) const override;
    bool entrada(int zona, int prod, int cant) override;
    bool salida(int zona, int prod, int cant) override;
    bool transferencia(int zo, int zd, int prod, int cant) override;

    long long contencion() const override { return m_esperas.load(); }
    QString etiquetaContencion() const override { return QStringLiteral("Esperas en condición"); }

private:
    // Debe llamarse con m_monitor bloqueado. Espera hasta que haya stock o venza el plazo.
    bool esperarStock(int i, int cant);

    mutable QMutex m_monitor;
    QWaitCondition m_hayStock;
    std::vector<int> m_stock;
    const int m_esperaMs;
    std::atomic<long long> m_esperas{0};
};

// ===========================================================================
// 4) SPINLOCK — bloqueo activo por celda
// ===========================================================================
class AlmacenSpinlock : public Almacen
{
public:
    AlmacenSpinlock(int productos, int latenciaUs);
    Mecanismo tipo() const override { return Mecanismo::Spinlock; }

    void fijarStock(int zona, int prod, int valor) override;
    int stock(int zona, int prod) const override;
    bool entrada(int zona, int prod, int cant) override;
    bool salida(int zona, int prod, int cant) override;
    bool transferencia(int zo, int zd, int prod, int cant) override;

    long long contencion() const override { return m_vueltas.load(); }
    QString etiquetaContencion() const override { return QStringLiteral("Vueltas de espera activa"); }

private:
    void bloquear(SpinLock &s) const { m_vueltas.fetch_add(s.lock(), std::memory_order_relaxed); }

    std::unique_ptr<SpinLock[]> m_locks;
    std::vector<int> m_stock;
    mutable std::atomic<long long> m_vueltas{0};
};

// ===========================================================================
// 5) OPERACIONES ATÓMICAS — sin candados (lock-free)
// ===========================================================================
class AlmacenAtomico : public Almacen
{
public:
    AlmacenAtomico(int productos, int latenciaUs);
    Mecanismo tipo() const override { return Mecanismo::Atomico; }

    void fijarStock(int zona, int prod, int valor) override;
    int stock(int zona, int prod) const override;
    bool entrada(int zona, int prod, int cant) override;
    bool salida(int zona, int prod, int cant) override;
    bool transferencia(int zo, int zd, int prod, int cant) override;

    long long contencion() const override { return m_reintentos.load(); }
    QString etiquetaContencion() const override { return QStringLiteral("Reintentos CAS"); }

private:
    bool retirarCAS(int i, int cant);

    std::unique_ptr<std::atomic<int>[]> m_stock;
    std::atomic<long long> m_reintentos{0};
};

#endif // ALMACENES_H
