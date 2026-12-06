/*
 * mainwindow.h
 * ---------------------------------------------------------------------------
 * Ventana principal. La interfaz se construye por código (no usa .ui).
 *
 *  ┌─────────────────┬──────────────────────────────────────────────┐
 *  │ Configuración   │ [Stock del almacén] [Comparación]            │
 *  │  mecanismo      │   resumen + tabla de stock en vivo           │
 *  │  parámetros     ├──────────────────────────────────────────────┤
 *  │  descripción    │ Bitácora de operaciones                      │
 *  │  botones        │                                              │
 *  └─────────────────┴──────────────────────────────────────────────┘
 * ---------------------------------------------------------------------------
 */
#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "bitacora.h"
#include "hilosimulacion.h"

#include <QColor>
#include <QElapsedTimer>
#include <QMainWindow>
#include <QTimer>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QGroupBox;
class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTableWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *evento) override;

private slots:
    void simularInventario();
    void simularUltimoProducto();
    void compararTodos();
    void limpiarBitacora();
    void cambiarMecanismo(int indice);
    void refrescar();          // cada 100 ms: bitácora + stock en vivo
    void alTerminar();         // cuando el hilo de simulación termina

private:
    // Construcción de la interfaz
    void construirInterfaz();
    QWidget *crearPanelConfiguracion();
    QWidget *crearPanelResultados();
    static QSpinBox *crearSpin(int minimo, int maximo, int valor, const QString &sufijo = QString());
    static void configurarTabla(QTableWidget *tabla, const QStringList &encabezados);
    static void ponerCelda(QTableWidget *tabla, int fila, int col, const QString &texto,
                           const QColor &fondo = QColor());

    // Lógica de la ventana
    ConfigSimulacion leerConfig() const;
    void iniciar(HiloSimulacion::Tarea tarea);
    void bloquearControles(bool ocupado);
    void limpiarTablaStock(const QString &estado);
    void mostrarResumen(QLabel *label, const QString &html, int estado); // 0 neutro, 1 ok, 2 error
    void mostrarInventario(const ResultadoInventario &r);
    void mostrarUltimo(const ResultadoUltimo &r);
    void mostrarComparacion(const QVector<ResultadoComparacion> &v);

    // ¡El orden importa! m_bitacora debe construirse antes que m_hilo.
    Bitacora m_bitacora;
    HiloSimulacion *m_hilo;
    QTimer m_temporizador;
    QElapsedTimer m_reloj;
    ConfigSimulacion m_cfgActual;

    // Widgets
    QGroupBox *m_grupoConfig = nullptr;
    QComboBox *m_comboMecanismo = nullptr;
    QSpinBox *m_spinTrabajadores = nullptr;
    QSpinBox *m_spinOperaciones = nullptr;
    QSpinBox *m_spinStockInicial = nullptr;
    QSpinBox *m_spinLatencia = nullptr;
    QSpinBox *m_spinCompradores = nullptr;
    QSpinBox *m_spinRondas = nullptr;
    QSpinBox *m_spinEsperaMonitor = nullptr;
    QCheckBox *m_checkRegistrar = nullptr;
    QLabel *m_labelDescripcion = nullptr;
    QPushButton *m_btnInventario = nullptr;
    QPushButton *m_btnUltimo = nullptr;
    QPushButton *m_btnComparar = nullptr;
    QPushButton *m_btnLimpiar = nullptr;
    QProgressBar *m_barraProgreso = nullptr;

    QTabWidget *m_pestanas = nullptr;
    QLabel *m_labelResumen = nullptr;
    QTableWidget *m_tablaStock = nullptr;
    QLabel *m_labelComparacion = nullptr;
    QTableWidget *m_tablaComparacion = nullptr;
    QPlainTextEdit *m_textoBitacora = nullptr;
};

#endif // MAINWINDOW_H