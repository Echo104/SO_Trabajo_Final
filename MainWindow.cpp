#include "mainwindow.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {
// Columnas de la tabla de stock
enum ColStock { ColProducto = 0, ColZonaA, ColZonaB, ColTotal, ColEsperado, ColEstado };
// Columnas de la tabla de comparación
enum ColComp { CcMecanismo = 0, CcTiempoInv, CcStock, CcDescuadre, CcTiempoUlt, CcVendidas,
               CcSobreventas, CcContencion };

QColor colorOk()    { return QColor(QStringLiteral("#c8f7c5")); }
QColor colorError() { return QColor(QStringLiteral("#f7c5c5")); }
QColor colorAviso() { return QColor(QStringLiteral("#fff3c4")); }
} // namespace

// ===========================================================================
// Construcción
// ===========================================================================
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), m_hilo(new HiloSimulacion(&m_bitacora, this))
{
    construirInterfaz();

    connect(m_hilo, &QThread::finished, this, &MainWindow::alTerminar);
    connect(m_hilo, &HiloSimulacion::progreso, this, [this](const QString &mensaje) {
        statusBar()->showMessage(mensaje);
    });
    connect(&m_temporizador, &QTimer::timeout, this, &MainWindow::refrescar);
    m_temporizador.start(100);

    cambiarMecanismo(0);
    setWindowTitle(tr("Sistema de inventario concurrente — Sincronización de procesos"));
    resize(1280, 820);
    statusBar()->showMessage(tr("Listo. Elige un mecanismo y pulsa un botón de simulación."));
}

MainWindow::~MainWindow()
{
    if (m_hilo->isRunning())
        m_hilo->wait();
}

void MainWindow::closeEvent(QCloseEvent *evento)
{
    if (m_hilo->isRunning()) {
        QMessageBox::information(this, tr("Simulación en curso"),
                                 tr("Espera a que termine la simulación antes de cerrar."));
        evento->ignore();
        return;
    }
    evento->accept();
}

void MainWindow::construirInterfaz()
{
    auto *central = new QWidget(this);
    auto *layout = new QHBoxLayout(central);
    layout->addWidget(crearPanelConfiguracion());
    layout->addWidget(crearPanelResultados(), 1);
    setCentralWidget(central);
}

QSpinBox *MainWindow::crearSpin(int minimo, int maximo, int valor, const QString &sufijo)
{
    auto *spin = new QSpinBox;
    spin->setRange(minimo, maximo);
    spin->setValue(valor);
    if (!sufijo.isEmpty())
        spin->setSuffix(sufijo);
    return spin;
}

QWidget *MainWindow::crearPanelConfiguracion()
{
    auto *panel = new QWidget;
    panel->setMaximumWidth(360);
    auto *v = new QVBoxLayout(panel);
    v->setContentsMargins(0, 0, 0, 0);

    // ---- Parámetros ----
    m_grupoConfig = new QGroupBox(tr("Configuración"));
    auto *form = new QFormLayout(m_grupoConfig);

    m_comboMecanismo = new QComboBox;
    for (int i = 0; i < NUM_MECANISMOS; ++i)
        m_comboMecanismo->addItem(Almacen::nombreMecanismo(static_cast<Mecanismo>(i)));
    m_comboMecanismo->setCurrentIndex(0);
    connect(m_comboMecanismo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::cambiarMecanismo);

    m_spinTrabajadores  = crearSpin(1, 64, 8);
    m_spinOperaciones   = crearSpin(10, 5000, 300);
    m_spinStockInicial  = crearSpin(0, 1000, 30);
    m_spinLatencia      = crearSpin(0, 2000, 50, tr(" µs"));
    m_spinCompradores   = crearSpin(2, 64, 12);
    m_spinRondas        = crearSpin(1, 1000, 100);
    m_spinEsperaMonitor = crearSpin(0, 1000, 5, tr(" ms"));
    m_checkRegistrar = new QCheckBox(tr("Registrar cada operación en la bitácora"));
    m_checkRegistrar->setChecked(true);

    m_spinLatencia->setToolTip(tr("Tiempo que tarda cada operación entre leer y escribir el stock.\n"
                                  "Cuanto mayor, más visibles son las condiciones de carrera."));
    m_spinEsperaMonitor->setToolTip(tr("Cuánto espera una salida en el monitor a que llegue stock."));

    form->addRow(tr("Mecanismo:"), m_comboMecanismo);
    form->addRow(new QLabel(tr("<b>Inventario</b>")));
    form->addRow(tr("Trabajadores (hilos):"), m_spinTrabajadores);
    form->addRow(tr("Operaciones por trabajador:"), m_spinOperaciones);
    form->addRow(tr("Stock inicial por zona:"), m_spinStockInicial);
    form->addRow(tr("Latencia simulada:"), m_spinLatencia);
    form->addRow(tr("Espera del monitor:"), m_spinEsperaMonitor);
    form->addRow(new QLabel(tr("<b>Último producto</b>")));
    form->addRow(tr("Clientes simultáneos:"), m_spinCompradores);
    form->addRow(tr("Rondas:"), m_spinRondas);
    form->addRow(m_checkRegistrar);
    v->addWidget(m_grupoConfig);

    // ---- Descripción del mecanismo ----
    auto *grupoDesc = new QGroupBox(tr("¿Cómo funciona?"));
    auto *vDesc = new QVBoxLayout(grupoDesc);
    m_labelDescripcion = new QLabel;
    m_labelDescripcion->setWordWrap(true);
    m_labelDescripcion->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_labelDescripcion->setMinimumHeight(110);
    vDesc->addWidget(m_labelDescripcion);
    v->addWidget(grupoDesc);

    // ---- Acciones ----
    m_btnInventario = new QPushButton(tr("▶  Simular inventario"));
    m_btnUltimo     = new QPushButton(tr("⚡  Venta del último producto"));
    m_btnComparar   = new QPushButton(tr("📊  Comparar todos los mecanismos"));
    m_btnLimpiar    = new QPushButton(tr("Limpiar bitácora"));
    for (QPushButton *b : {m_btnInventario, m_btnUltimo, m_btnComparar})
        b->setMinimumHeight(36);

    m_btnInventario->setToolTip(tr("Varios trabajadores registran entradas, salidas y transferencias a la vez."));
    m_btnUltimo->setToolTip(tr("Muchos clientes intentan comprar al mismo tiempo la única unidad disponible."));
    m_btnComparar->setToolTip(tr("Ejecuta ambas simulaciones con los 7 mecanismos y compara resultados."));

    connect(m_btnInventario, &QPushButton::clicked, this, &MainWindow::simularInventario);
    connect(m_btnUltimo, &QPushButton::clicked, this, &MainWindow::simularUltimoProducto);
    connect(m_btnComparar, &QPushButton::clicked, this, &MainWindow::compararTodos);
    connect(m_btnLimpiar, &QPushButton::clicked, this, &MainWindow::limpiarBitacora);

    v->addWidget(m_btnInventario);
    v->addWidget(m_btnUltimo);
    v->addWidget(m_btnComparar);

    m_barraProgreso = new QProgressBar;
    m_barraProgreso->setRange(0, 0);           // modo "ocupado" (animación continua)
    m_barraProgreso->setTextVisible(false);
    m_barraProgreso->setVisible(false);
    v->addWidget(m_barraProgreso);

    v->addStretch(1);
    v->addWidget(m_btnLimpiar);
    return panel;
}

void MainWindow::configurarTabla(QTableWidget *tabla, const QStringList &encabezados)
{
    tabla->setColumnCount(encabezados.size());
    tabla->setHorizontalHeaderLabels(encabezados);
    tabla->verticalHeader()->setVisible(false);
    tabla->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tabla->setSelectionMode(QAbstractItemView::NoSelection);
    tabla->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
}

QWidget *MainWindow::crearPanelResultados()
{
    m_pestanas = new QTabWidget;

    // ---- Pestaña 1: stock ----
    auto *pagStock = new QWidget;
    auto *vStock = new QVBoxLayout(pagStock);
    m_labelResumen = new QLabel;
    m_labelResumen->setWordWrap(true);
    m_labelResumen->setTextFormat(Qt::RichText);
    mostrarResumen(m_labelResumen,
                   tr("El almacén tiene <b>2 zonas</b> (A y B) y <b>%1 productos</b>. "
                      "Pulsa <b>Simular inventario</b> para ver el stock cambiar en vivo.")
                       .arg(Simulador::numProductos()), 0);

    m_tablaStock = new QTableWidget(Simulador::numProductos(), 6);
    configurarTabla(m_tablaStock, {tr("Producto"), tr("Zona A"), tr("Zona B"), tr("Total real"),
                                   tr("Total esperado"), tr("Estado")});
    m_tablaStock->horizontalHeader()->setSectionResizeMode(ColProducto, QHeaderView::ResizeToContents);
    limpiarTablaStock(QStringLiteral("—"));

    vStock->addWidget(m_labelResumen);
    vStock->addWidget(m_tablaStock, 1);
    m_pestanas->addTab(pagStock, tr("Stock del almacén"));

    // ---- Pestaña 2: comparación ----
    auto *pagComp = new QWidget;
    auto *vComp = new QVBoxLayout(pagComp);
    m_labelComparacion = new QLabel;
    m_labelComparacion->setWordWrap(true);
    m_labelComparacion->setTextFormat(Qt::RichText);
    mostrarResumen(m_labelComparacion,
                   tr("Pulsa <b>Comparar todos los mecanismos</b> para ejecutar las dos simulaciones "
                      "con cada mecanismo usando la misma configuración."), 0);

    m_tablaComparacion = new QTableWidget(NUM_MECANISMOS, 8);
    configurarTabla(m_tablaComparacion,
                    {tr("Mecanismo"), tr("Inventario (ms)"), tr("Stock"), tr("Descuadre"),
                     tr("Últ. producto (ms)"), tr("Vendidas / disponibles"),
                     tr("Rondas con sobreventa"), tr("Contención")});
    m_tablaComparacion->horizontalHeader()->setSectionResizeMode(CcMecanismo, QHeaderView::ResizeToContents);
    m_tablaComparacion->horizontalHeader()->setSectionResizeMode(CcContencion, QHeaderView::ResizeToContents);
    for (int i = 0; i < NUM_MECANISMOS; ++i)
        ponerCelda(m_tablaComparacion, i, CcMecanismo, Almacen::nombreMecanismo(static_cast<Mecanismo>(i)));

    vComp->addWidget(m_labelComparacion);
    vComp->addWidget(m_tablaComparacion, 1);
    m_pestanas->addTab(pagComp, tr("Comparación de mecanismos"));

    // ---- Bitácora ----
    auto *grupoBitacora = new QGroupBox(tr("Bitácora de operaciones"));
    auto *vBit = new QVBoxLayout(grupoBitacora);
    m_textoBitacora = new QPlainTextEdit;
    m_textoBitacora->setReadOnly(true);
    m_textoBitacora->setMaximumBlockCount(5000);
    m_textoBitacora->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_textoBitacora->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    vBit->addWidget(m_textoBitacora);

    auto *divisor = new QSplitter(Qt::Vertical);
    divisor->addWidget(m_pestanas);
    divisor->addWidget(grupoBitacora);
    divisor->setStretchFactor(0, 3);
    divisor->setStretchFactor(1, 2);
    return divisor;
}

// ===========================================================================
// Utilidades
// ===========================================================================
void MainWindow::ponerCelda(QTableWidget *tabla, int fila, int col, const QString &texto,
                            const QColor &fondo)
{
    QTableWidgetItem *item = tabla->item(fila, col);
    if (!item) {
        item = new QTableWidgetItem;
        tabla->setItem(fila, col, item);
    }
    item->setText(texto);
    item->setTextAlignment(col == 0 ? int(Qt::AlignLeft | Qt::AlignVCenter) : int(Qt::AlignCenter));
    if (fondo.isValid()) {
        item->setBackground(fondo);
        item->setForeground(QColor(Qt::black));   // legible también con tema oscuro
    } else {
        item->setData(Qt::BackgroundRole, QVariant());
        item->setData(Qt::ForegroundRole, QVariant());
    }
}

void MainWindow::mostrarResumen(QLabel *label, const QString &html, int estado)
{
    QString fondo = QStringLiteral("#eef2f7"), borde = QStringLiteral("#b8c4d6");
    if (estado == 1) { fondo = QStringLiteral("#dff5dc"); borde = QStringLiteral("#6cbf63"); }
    if (estado == 2) { fondo = QStringLiteral("#fadcdc"); borde = QStringLiteral("#d9534f"); }
    label->setStyleSheet(QStringLiteral("QLabel { background:%1; color:#1a1a1a; border:1px solid %2;"
                                        " border-radius:6px; padding:10px; }").arg(fondo, borde));
    label->setText(html);
}

void MainWindow::limpiarTablaStock(const QString &estado)
{
    const QStringList nombres = Simulador::nombresProductos();
    for (int p = 0; p < nombres.size(); ++p) {
        ponerCelda(m_tablaStock, p, ColProducto, nombres.at(p));
        for (int c = ColZonaA; c <= ColEsperado; ++c)
            ponerCelda(m_tablaStock, p, c, QStringLiteral("—"));
        ponerCelda(m_tablaStock, p, ColEstado, estado);
    }
}

ConfigSimulacion MainWindow::leerConfig() const
{
    ConfigSimulacion cfg;
    cfg.mecanismo = static_cast<Mecanismo>(m_comboMecanismo->currentIndex());
    cfg.trabajadores = m_spinTrabajadores->value();
    cfg.operaciones = m_spinOperaciones->value();
    cfg.stockInicial = m_spinStockInicial->value();
    cfg.latenciaUs = m_spinLatencia->value();
    cfg.compradores = m_spinCompradores->value();
    cfg.rondas = m_spinRondas->value();
    cfg.esperaMonitorMs = m_spinEsperaMonitor->value();
    cfg.registrarOperaciones = m_checkRegistrar->isChecked();
    return cfg;
}

void MainWindow::bloquearControles(bool ocupado)
{
    m_grupoConfig->setEnabled(!ocupado);
    m_btnInventario->setEnabled(!ocupado);
    m_btnUltimo->setEnabled(!ocupado);
    m_btnComparar->setEnabled(!ocupado);
    m_barraProgreso->setVisible(ocupado);
}

// ===========================================================================
// Acciones
// ===========================================================================
void MainWindow::cambiarMecanismo(int indice)
{
    m_labelDescripcion->setText(Almacen::descripcionMecanismo(static_cast<Mecanismo>(indice)));
}

void MainWindow::simularInventario()     { iniciar(HiloSimulacion::Tarea::Inventario); }
void MainWindow::simularUltimoProducto() { iniciar(HiloSimulacion::Tarea::UltimoProducto); }
void MainWindow::compararTodos()         { iniciar(HiloSimulacion::Tarea::CompararTodos); }

void MainWindow::limpiarBitacora()
{
    m_textoBitacora->clear();
}

void MainWindow::iniciar(HiloSimulacion::Tarea tarea)
{
    if (m_hilo->isRunning())
        return;

    m_cfgActual = leerConfig();
    m_hilo->configurar(tarea, m_cfgActual);
    const QString nombre = Almacen::nombreMecanismo(m_cfgActual.mecanismo);

    switch (tarea) {
    case HiloSimulacion::Tarea::Inventario:
        m_pestanas->setCurrentIndex(0);
        limpiarTablaStock(tr("en curso…"));
        mostrarResumen(m_labelResumen,
                       tr("<b>%1</b> — %2 trabajadores realizan %3 operaciones cada uno…")
                           .arg(nombre).arg(m_cfgActual.trabajadores).arg(m_cfgActual.operaciones), 0);
        break;
    case HiloSimulacion::Tarea::UltimoProducto:
        m_pestanas->setCurrentIndex(0);
        limpiarTablaStock(QStringLiteral("—"));
        mostrarResumen(m_labelResumen,
                       tr("<b>%1</b> — %2 clientes intentan comprar la última unidad (%3 rondas)…")
                           .arg(nombre).arg(m_cfgActual.compradores).arg(m_cfgActual.rondas), 0);
        break;
    case HiloSimulacion::Tarea::CompararTodos:
        m_pestanas->setCurrentIndex(1);
        for (int i = 0; i < NUM_MECANISMOS; ++i)
            for (int c = CcTiempoInv; c <= CcContencion; ++c)
                ponerCelda(m_tablaComparacion, i, c, QStringLiteral("…"));
        mostrarResumen(m_labelComparacion,
                       tr("Ejecutando las dos simulaciones con los %1 mecanismos… "
                          "(en la comparación no se registra cada operación, para medir tiempos limpios)")
                           .arg(NUM_MECANISMOS), 0);
        break;
    }

    bloquearControles(true);
    m_reloj.start();
    m_hilo->start();
}

void MainWindow::refrescar()
{
    // 1) Pasar la bitácora (escrita por los hilos) a la pantalla.
    const QStringList lineas = m_bitacora.extraer();
    if (!lineas.isEmpty())
        m_textoBitacora->appendPlainText(lineas.join(QStringLiteral("\n")));

    if (!m_hilo->isRunning())
        return;

    // 2) Mostrar el stock en vivo mientras los trabajadores operan.
    const QVector<int> v = m_hilo->instantanea();
    const int P = Simulador::numProductos();
    if (v.size() == Almacen::ZONAS * P) {
        for (int p = 0; p < P; ++p) {
            const int a = v.at(p);
            const int b = v.at(P + p);
            ponerCelda(m_tablaStock, p, ColZonaA, QString::number(a), a < 0 ? colorError() : QColor());
            ponerCelda(m_tablaStock, p, ColZonaB, QString::number(b), b < 0 ? colorError() : QColor());
            ponerCelda(m_tablaStock, p, ColTotal, QString::number(a + b));
        }
    }
    if (m_hilo->tarea() != HiloSimulacion::Tarea::CompararTodos)
        statusBar()->showMessage(tr("Simulación en curso… %1 s")
                                     .arg(m_reloj.elapsed() / 1000.0, 0, 'f', 1));
}

void MainWindow::alTerminar()
{
    m_hilo->wait();                    // asegura que el hilo terminó del todo
    refrescar();                       // vaciar lo que quede en la bitácora
    bloquearControles(false);

    switch (m_hilo->tarea()) {
    case HiloSimulacion::Tarea::Inventario:
        mostrarInventario(m_hilo->resultadoInventario());
        break;
    case HiloSimulacion::Tarea::UltimoProducto:
        mostrarUltimo(m_hilo->resultadoUltimo());
        break;
    case HiloSimulacion::Tarea::CompararTodos:
        mostrarComparacion(m_hilo->resultadoComparacion());
        break;
    }
    statusBar()->showMessage(tr("Simulación terminada en %1 s.")
                                 .arg(m_reloj.elapsed() / 1000.0, 0, 'f', 2));
}

// ===========================================================================
// Presentación de resultados
// ===========================================================================
void MainWindow::mostrarInventario(const ResultadoInventario &r)
{
    if (!r.valido)
        return;

    for (int p = 0; p < r.real.size(); ++p) {
        const int dif = r.real.at(p) - r.esperado.at(p);
        const bool ok = (dif == 0 && r.zonaA.at(p) >= 0 && r.zonaB.at(p) >= 0);
        ponerCelda(m_tablaStock, p, ColZonaA, QString::number(r.zonaA.at(p)),
                   r.zonaA.at(p) < 0 ? colorError() : QColor());
        ponerCelda(m_tablaStock, p, ColZonaB, QString::number(r.zonaB.at(p)),
                   r.zonaB.at(p) < 0 ? colorError() : QColor());
        ponerCelda(m_tablaStock, p, ColTotal, QString::number(r.real.at(p)), ok ? colorOk() : colorError());
        ponerCelda(m_tablaStock, p, ColEsperado, QString::number(r.esperado.at(p)));
        ponerCelda(m_tablaStock, p, ColEstado,
                   ok ? tr("✔ Cuadra")
                      : tr("✘ Descuadre (%1%2)").arg(dif > 0 ? QStringLiteral("+") : QString()).arg(dif),
                   ok ? colorOk() : colorError());
    }

    const QString veredicto = r.consistente
                                  ? tr("✔ STOCK CONSISTENTE: el inventario real coincide con lo registrado.")
                                  : tr("✘ INCONSISTENCIA: se perdieron o inventaron %1 unidades por operaciones simultáneas.")
                                        .arg(r.descuadre);

    mostrarResumen(m_labelResumen,
                   tr("<b>%1</b> — %2 trabajadores × %3 operaciones en <b>%4 ms</b><br>"
                      "Operaciones exitosas: %5 · rechazadas por falta de stock: %6 · %7: %8<br>"
                      "<b>%9</b>")
                       .arg(Almacen::nombreMecanismo(r.mecanismo))
                       .arg(m_cfgActual.trabajadores).arg(m_cfgActual.operaciones).arg(r.ms)
                       .arg(r.exitosas).arg(r.rechazadas)
                       .arg(r.etiquetaContencion).arg(r.contencion)
                       .arg(veredicto),
                   r.consistente ? 1 : 2);
}

void MainWindow::mostrarUltimo(const ResultadoUltimo &r)
{
    if (!r.valido)
        return;

    const bool ok = (r.rondasConSobreventa == 0);
    const QString producto = Simulador::nombresProductos().last();
    const QString veredicto = ok
                                  ? tr("✔ Nunca se vendió más de lo que había: en cada ronda solo un cliente obtuvo la unidad.")
                                  : tr("✘ SOBREVENTA: se cobró a %1 clientes por unidades que no existían.")
                                        .arg(r.unidadesVendidas - r.rondas);

    mostrarResumen(m_labelResumen,
                   tr("<b>%1</b> — Venta simultánea del último producto<br>"
                      "%2 clientes intentaron comprar a la vez la única unidad de «%3» en %4 rondas (%5 ms).<br>"
                      "Unidades vendidas: <b>%6</b> de %7 disponibles · rondas con sobreventa: <b>%8</b> · "
                      "peor ronda: %9 ventas de 1 unidad<br><b>%10</b>")
                       .arg(Almacen::nombreMecanismo(r.mecanismo))
                       .arg(r.compradores).arg(producto).arg(r.rondas).arg(r.ms)
                       .arg(r.unidadesVendidas).arg(r.rondas).arg(r.rondasConSobreventa)
                       .arg(r.maxVendidasEnUnaRonda)
                       .arg(veredicto),
                   ok ? 1 : 2);
}

void MainWindow::mostrarComparacion(const QVector<ResultadoComparacion> &v)
{
    QString masRapido;
    qint64 mejorMs = -1;

    for (int i = 0; i < v.size() && i < m_tablaComparacion->rowCount(); ++i) {
        const ResultadoInventario &inv = v.at(i).inventario;
        const ResultadoUltimo &ult = v.at(i).ultimo;
        const bool stockOk = inv.consistente;
        const bool ventaOk = (ult.rondasConSobreventa == 0);
        const bool todoOk = stockOk && ventaOk;

        ponerCelda(m_tablaComparacion, i, CcMecanismo, Almacen::nombreMecanismo(inv.mecanismo),
                   todoOk ? QColor() : colorError());
        ponerCelda(m_tablaComparacion, i, CcTiempoInv, QString::number(inv.ms));
        ponerCelda(m_tablaComparacion, i, CcStock, stockOk ? tr("✔ Consistente") : tr("✘ Descuadre"),
                   stockOk ? colorOk() : colorError());
        ponerCelda(m_tablaComparacion, i, CcDescuadre, QString::number(inv.descuadre),
                   inv.descuadre == 0 ? QColor() : colorError());
        ponerCelda(m_tablaComparacion, i, CcTiempoUlt, QString::number(ult.ms));
        ponerCelda(m_tablaComparacion, i, CcVendidas,
                   QStringLiteral("%1 / %2").arg(ult.unidadesVendidas).arg(ult.rondas),
                   ventaOk ? colorOk() : colorError());
        ponerCelda(m_tablaComparacion, i, CcSobreventas, QString::number(ult.rondasConSobreventa),
                   ventaOk ? colorOk() : colorError());
        ponerCelda(m_tablaComparacion, i, CcContencion,
                   QStringLiteral("%1: %2").arg(inv.etiquetaContencion).arg(inv.contencion));

        if (todoOk && (mejorMs < 0 || inv.ms < mejorMs)) {
            mejorMs = inv.ms;
            masRapido = Almacen::nombreMecanismo(inv.mecanismo);
        }
    }

    // Resaltar en amarillo el tiempo del mecanismo correcto más rápido
    for (int i = 0; i < v.size() && i < m_tablaComparacion->rowCount(); ++i)
        if (Almacen::nombreMecanismo(v.at(i).inventario.mecanismo) == masRapido)
            ponerCelda(m_tablaComparacion, i, CcTiempoInv, QString::number(v.at(i).inventario.ms),
                       colorAviso());

    QString texto = tr("Configuración: %1 trabajadores × %2 operaciones · %3 clientes × %4 rondas · "
                       "latencia %5 µs.<br>")
                        .arg(m_cfgActual.trabajadores).arg(m_cfgActual.operaciones)
                        .arg(m_cfgActual.compradores).arg(m_cfgActual.rondas).arg(m_cfgActual.latenciaUs);
    texto += tr("Sin sincronización el stock se descuadra y el último producto se vende varias veces. "
                "Todos los demás mecanismos mantienen la consistencia, con distinto coste.");
    if (!masRapido.isEmpty())
        texto += tr("<br>Mecanismo correcto más rápido en esta ejecución: <b>%1</b> (%2 ms).")
                     .arg(masRapido).arg(mejorMs);
    mostrarResumen(m_labelComparacion, texto, 0);
}