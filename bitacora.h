/*
 * bitacora.h
 * ---------------------------------------------------------------------------
 * Registro de eventos compartido por todos los hilos (productores) y leído por
 * la interfaz gráfica (consumidor) cada 100 ms. Protegido con QMutex.
 * Tiene un límite de líneas por simulación para no saturar la interfaz.
 * ---------------------------------------------------------------------------
 */
#ifndef BITACORA_H
#define BITACORA_H

#include <QMutex>
#include <QMutexLocker>
#include <QString>
#include <QStringList>

class Bitacora
{
public:
    void registrar(const QString &linea)
    {
        QMutexLocker candado(&m_mutex);
        if (m_registradas < m_limite)
            m_lineas.append(linea);
        else
            ++m_omitidas;
        ++m_registradas;
    }

    // Saca todas las líneas pendientes (las consume la interfaz).
    QStringList extraer()
    {
        QMutexLocker candado(&m_mutex);
        QStringList salida;
        salida.swap(m_lineas);
        return salida;
    }

    // Reinicia el contador de límite al comenzar una nueva simulación.
    void nuevaSimulacion(int limite = 1500)
    {
        QMutexLocker candado(&m_mutex);
        m_limite = limite;
        m_registradas = 0;
        m_omitidas = 0;
    }

    int omitidas() const
    {
        QMutexLocker candado(&m_mutex);
        return m_omitidas;
    }

private:
    mutable QMutex m_mutex;
    QStringList m_lineas;
    int m_limite = 1500;
    int m_registradas = 0;
    int m_omitidas = 0;
};

#endif // BITACORA_H
