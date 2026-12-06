#include "almacenes.h"

#include <QDeadlineTimer>
#include <QMutexLocker>
#include <algorithm>

// ===========================================================================
// 0) SIN SINCRONIZACIÓN
// ===========================================================================
AlmacenSinSync::AlmacenSinSync(int productos, int latenciaUs)
    : Almacen(productos, latenciaUs), m_stock(new std::atomic<int>[ZONAS * productos])
{
    for (int i = 0; i < celdas(); ++i)
        m_stock[i].store(0);
}

void AlmacenSinSync::fijarStock(int zona, int prod, int valor)
{
    m_stock[indice(zona, prod)].store(valor);
}

int AlmacenSinSync::stock(int zona, int prod) const
{
    return m_stock[indice(zona, prod)].load(std::memory_order_relaxed);
}

bool AlmacenSinSync::entrada(int zona, int prod, int cant)
{
    auto &celda = m_stock[indice(zona, prod)];
    const int actual = celda.load(std::memory_order_relaxed);   // 1. leer
    simularLatencia();                                          // 2. "procesar"
    celda.store(actual + cant, std::memory_order_relaxed);      // 3. escribir (¡puede pisar otra escritura!)
    return true;
}

bool AlmacenSinSync::salida(int zona, int prod, int cant)
{
    auto &celda = m_stock[indice(zona, prod)];
    const int actual = celda.load(std::memory_order_relaxed);
    if (actual < cant)
        return false;                       // otros hilos pueden haber leído el mismo "actual"
    simularLatencia();
    celda.store(actual - cant, std::memory_order_relaxed);
    return true;                            // → varios hilos venden la misma unidad
}

bool AlmacenSinSync::transferencia(int zo, int zd, int prod, int cant)
{
    if (!transferenciaValida(zo, zd, cant))
        return false;
    auto &origen = m_stock[indice(zo, prod)];
    auto &destino = m_stock[indice(zd, prod)];
    const int o = origen.load(std::memory_order_relaxed);
    if (o < cant)
        return false;
    const int d = destino.load(std::memory_order_relaxed);
    simularLatencia();
    origen.store(o - cant, std::memory_order_relaxed);
    destino.store(d + cant, std::memory_order_relaxed);
    return true;
}

// ===========================================================================
// 1) MUTEX
// ===========================================================================
AlmacenMutex::AlmacenMutex(int productos, int latenciaUs)
    : Almacen(productos, latenciaUs),
    m_mutex(new QMutex[ZONAS * productos]),
    m_stock(ZONAS * productos, 0)
{
}

void AlmacenMutex::bloquear(QMutex &m) const
{
    // tryLock() solo sirve para contar cuántas veces hubo que esperar;
    // la exclusión mutua la garantiza lock().
    if (!m.tryLock()) {
        m_esperas.fetch_add(1, std::memory_order_relaxed);
        m.lock();
    }
}

void AlmacenMutex::fijarStock(int zona, int prod, int valor)
{
    const int i = indice(zona, prod);
    bloquear(m_mutex[i]);
    m_stock[i] = valor;
    m_mutex[i].unlock();
}

int AlmacenMutex::stock(int zona, int prod) const
{
    const int i = indice(zona, prod);
    QMutexLocker candado(&m_mutex[i]);
    return m_stock[i];
}

bool AlmacenMutex::entrada(int zona, int prod, int cant)
{
    const int i = indice(zona, prod);
    bloquear(m_mutex[i]);               // ---- inicio sección crítica ----
    const int actual = m_stock[i];
    simularLatencia();
    m_stock[i] = actual + cant;
    m_mutex[i].unlock();                // ---- fin sección crítica ----
    return true;
}

bool AlmacenMutex::salida(int zona, int prod, int cant)
{
    const int i = indice(zona, prod);
    bloquear(m_mutex[i]);
    const int actual = m_stock[i];
    bool ok = false;
    if (actual >= cant) {
        simularLatencia();
        m_stock[i] = actual - cant;
        ok = true;
    }
    m_mutex[i].unlock();
    return ok;
}

bool AlmacenMutex::transferencia(int zo, int zd, int prod, int cant)
{
    if (!transferenciaValida(zo, zd, cant))
        return false;
    const int io = indice(zo, prod);
    const int id = indice(zd, prod);
    // Orden global de adquisición: siempre el índice menor primero → sin interbloqueo.
    QMutex &primero = m_mutex[std::min(io, id)];
    QMutex &segundo = m_mutex[std::max(io, id)];
    bloquear(primero);
    bloquear(segundo);

    bool ok = false;
    if (m_stock[io] >= cant) {
        const int o = m_stock[io], d = m_stock[id];
        simularLatencia();
        m_stock[io] = o - cant;
        m_stock[id] = d + cant;
        ok = true;
    }
    segundo.unlock();
    primero.unlock();
    return ok;
}

// ===========================================================================
// 2) SEMÁFOROS
// ===========================================================================
AlmacenSemaforo::AlmacenSemaforo(int productos, int latenciaUs)
    : Almacen(productos, latenciaUs),
    m_celda(new QSemaphore[ZONAS * productos]),
    m_muelles(MUELLES),
    m_stock(ZONAS * productos, 0)
{
    for (int i = 0; i < celdas(); ++i)
        m_celda[i].release(1);          // semáforo binario: valor inicial 1
}

void AlmacenSemaforo::P(QSemaphore &s) const
{
    if (!s.tryAcquire()) {
        m_esperas.fetch_add(1, std::memory_order_relaxed);
        s.acquire();
    }
}

void AlmacenSemaforo::fijarStock(int zona, int prod, int valor)
{
    const int i = indice(zona, prod);
    P(m_celda[i]);
    m_stock[i] = valor;
    V(m_celda[i]);
}

int AlmacenSemaforo::stock(int zona, int prod) const
{
    const int i = indice(zona, prod);
    P(m_celda[i]);
    const int v = m_stock[i];
    V(m_celda[i]);
    return v;
}

bool AlmacenSemaforo::entrada(int zona, int prod, int cant)
{
    const int i = indice(zona, prod);
    P(m_muelles);                       // ocupar un muelle de carga (máx. 3)
    P(m_celda[i]);
    const int actual = m_stock[i];
    simularLatencia();
    m_stock[i] = actual + cant;
    V(m_celda[i]);
    V(m_muelles);
    return true;
}

bool AlmacenSemaforo::salida(int zona, int prod, int cant)
{
    const int i = indice(zona, prod);
    P(m_muelles);
    P(m_celda[i]);
    bool ok = false;
    const int actual = m_stock[i];
    if (actual >= cant) {
        simularLatencia();
        m_stock[i] = actual - cant;
        ok = true;
    }
    V(m_celda[i]);
    V(m_muelles);
    return ok;
}

bool AlmacenSemaforo::transferencia(int zo, int zd, int prod, int cant)
{
    if (!transferenciaValida(zo, zd, cant))
        return false;
    const int io = indice(zo, prod);
    const int id = indice(zd, prod);
    QSemaphore &primero = m_celda[std::min(io, id)];
    QSemaphore &segundo = m_celda[std::max(io, id)];

    P(m_muelles);
    P(primero);
    P(segundo);
    bool ok = false;
    if (m_stock[io] >= cant) {
        const int o = m_stock[io], d = m_stock[id];
        simularLatencia();
        m_stock[io] = o - cant;
        m_stock[id] = d + cant;
        ok = true;
    }
    V(segundo);
    V(primero);
    V(m_muelles);
    return ok;
}

// ===========================================================================
// 3) MONITOR
// ===========================================================================
AlmacenMonitor::AlmacenMonitor(int productos, int latenciaUs, int esperaMs)
    : Almacen(productos, latenciaUs), m_stock(ZONAS * productos, 0), m_esperaMs(esperaMs)
{
}

bool AlmacenMonitor::esperarStock(int i, int cant)
{
    // Patrón clásico de monitor: while (condición no se cumple) wait();
    // wait() libera el candado mientras duerme y lo recupera al despertar.
    QDeadlineTimer plazo(m_esperaMs);
    while (m_stock[i] < cant) {
        m_esperas.fetch_add(1, std::memory_order_relaxed);
        if (!m_hayStock.wait(&m_monitor, plazo))
            return m_stock[i] >= cant;  // venció el plazo
    }
    return true;
}

void AlmacenMonitor::fijarStock(int zona, int prod, int valor)
{
    QMutexLocker candado(&m_monitor);
    m_stock[indice(zona, prod)] = valor;
    m_hayStock.wakeAll();
}

int AlmacenMonitor::stock(int zona, int prod) const
{
    QMutexLocker candado(&m_monitor);
    return m_stock[indice(zona, prod)];
}

bool AlmacenMonitor::entrada(int zona, int prod, int cant)
{
    QMutexLocker candado(&m_monitor);   // entrar al monitor
    const int i = indice(zona, prod);
    const int actual = m_stock[i];
    simularLatencia();
    m_stock[i] = actual + cant;
    m_hayStock.wakeAll();               // avisar a quien espera stock
    return true;
}                                       // salir del monitor

bool AlmacenMonitor::salida(int zona, int prod, int cant)
{
    QMutexLocker candado(&m_monitor);
    const int i = indice(zona, prod);
    if (!esperarStock(i, cant))
        return false;
    const int actual = m_stock[i];
    simularLatencia();
    m_stock[i] = actual - cant;
    return true;
}

bool AlmacenMonitor::transferencia(int zo, int zd, int prod, int cant)
{
    if (!transferenciaValida(zo, zd, cant))
        return false;
    QMutexLocker candado(&m_monitor);
    const int io = indice(zo, prod);
    const int id = indice(zd, prod);
    if (!esperarStock(io, cant))
        return false;
    const int o = m_stock[io], d = m_stock[id];
    simularLatencia();
    m_stock[io] = o - cant;
    m_stock[id] = d + cant;
    m_hayStock.wakeAll();
    return true;
}

// ===========================================================================
// 4) SPINLOCK
// ===========================================================================
AlmacenSpinlock::AlmacenSpinlock(int productos, int latenciaUs)
    : Almacen(productos, latenciaUs),
    m_locks(new SpinLock[ZONAS * productos]),
    m_stock(ZONAS * productos, 0)
{
}

void AlmacenSpinlock::fijarStock(int zona, int prod, int valor)
{
    const int i = indice(zona, prod);
    bloquear(m_locks[i]);
    m_stock[i] = valor;
    m_locks[i].unlock();
}

int AlmacenSpinlock::stock(int zona, int prod) const
{
    const int i = indice(zona, prod);
    bloquear(m_locks[i]);
    const int v = m_stock[i];
    m_locks[i].unlock();
    return v;
}

bool AlmacenSpinlock::entrada(int zona, int prod, int cant)
{
    const int i = indice(zona, prod);
    bloquear(m_locks[i]);
    const int actual = m_stock[i];
    simularLatencia();
    m_stock[i] = actual + cant;
    m_locks[i].unlock();
    return true;
}

bool AlmacenSpinlock::salida(int zona, int prod, int cant)
{
    const int i = indice(zona, prod);
    bloquear(m_locks[i]);
    bool ok = false;
    const int actual = m_stock[i];
    if (actual >= cant) {
        simularLatencia();
        m_stock[i] = actual - cant;
        ok = true;
    }
    m_locks[i].unlock();
    return ok;
}

bool AlmacenSpinlock::transferencia(int zo, int zd, int prod, int cant)
{
    if (!transferenciaValida(zo, zd, cant))
        return false;
    const int io = indice(zo, prod);
    const int id = indice(zd, prod);
    SpinLock &primero = m_locks[std::min(io, id)];
    SpinLock &segundo = m_locks[std::max(io, id)];
    bloquear(primero);
    bloquear(segundo);
    bool ok = false;
    if (m_stock[io] >= cant) {
        const int o = m_stock[io], d = m_stock[id];
        simularLatencia();
        m_stock[io] = o - cant;
        m_stock[id] = d + cant;
        ok = true;
    }
    segundo.unlock();
    primero.unlock();
    return ok;
}

// ===========================================================================
// 5) OPERACIONES ATÓMICAS
// ===========================================================================
AlmacenAtomico::AlmacenAtomico(int productos, int latenciaUs)
    : Almacen(productos, latenciaUs), m_stock(new std::atomic<int>[ZONAS * productos])
{
    for (int i = 0; i < celdas(); ++i)
        m_stock[i].store(0);
}

void AlmacenAtomico::fijarStock(int zona, int prod, int valor)
{
    m_stock[indice(zona, prod)].store(valor);
}

int AlmacenAtomico::stock(int zona, int prod) const
{
    return m_stock[indice(zona, prod)].load(std::memory_order_acquire);
}

bool AlmacenAtomico::entrada(int zona, int prod, int cant)
{
    simularLatencia();
    m_stock[indice(zona, prod)].fetch_add(cant, std::memory_order_acq_rel);  // una sola instrucción atómica
    return true;
}

bool AlmacenAtomico::retirarCAS(int i, int cant)
{
    auto &celda = m_stock[i];
    int actual = celda.load(std::memory_order_acquire);
    for (;;) {
        if (actual < cant)
            return false;
        simularLatencia();
        // Si nadie cambió la celda desde que la leímos, escribimos actual-cant.
        // Si alguien la cambió, compare_exchange carga el valor nuevo en "actual" y reintentamos.
        if (celda.compare_exchange_weak(actual, actual - cant,
                                        std::memory_order_acq_rel, std::memory_order_acquire))
            return true;
        m_reintentos.fetch_add(1, std::memory_order_relaxed);
    }
}

bool AlmacenAtomico::salida(int zona, int prod, int cant)
{
    return retirarCAS(indice(zona, prod), cant);
}

bool AlmacenAtomico::transferencia(int zo, int zd, int prod, int cant)
{
    if (!transferenciaValida(zo, zd, cant))
        return false;
    if (!retirarCAS(indice(zo, prod), cant))
        return false;
    m_stock[indice(zd, prod)].fetch_add(cant, std::memory_order_acq_rel);
    return true;
}