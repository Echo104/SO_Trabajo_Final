/*
 * spinlock.h
 * ---------------------------------------------------------------------------
 * Spinlock (bloqueo activo) implementado con std::atomic_flag.
 * test_and_set() es una instrucción atómica de hardware: pone la bandera a
 * "true" y devuelve el valor anterior. Si ya estaba en true, otro hilo tiene
 * el candado y seguimos dando vueltas (espera activa, consume CPU).
 * ---------------------------------------------------------------------------
 */
#ifndef SPINLOCK_H
#define SPINLOCK_H

#include <atomic>
#include <thread>

class SpinLock
{
public:
    // Devuelve cuántas vueltas dio esperando (para medir el coste de la espera activa).
    long long lock() noexcept
    {
        long long vueltas = 0;
        while (m_bandera.test_and_set(std::memory_order_acquire)) {
            ++vueltas;
            // Cada 64 vueltas cedemos la CPU para no bloquear máquinas con pocos núcleos.
            if ((vueltas & 0x3F) == 0)
                std::this_thread::yield();
        }
        return vueltas;
    }

    void unlock() noexcept { m_bandera.clear(std::memory_order_release); }

private:
    std::atomic_flag m_bandera = ATOMIC_FLAG_INIT;
};

#endif // SPINLOCK_H
