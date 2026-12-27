#include "ui/MainWindow.h"

#include "ui/BudgetPage.h"
#include "ui/ExpensesPage.h"
#include "ui/IncomePage.h"
#include "ui/ReportsPage.h"
#include "ui/RetirementPage.h"
#include "ui/UiHelpers.h"

#include <QComboBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

MainWindow::MainWindow(Store &store, QWidget *parent)
    : QMainWindow(parent), m_store(store), m_month(store.currentMonth())
{
    setWindowTitle(tr("Budget"));
    resize(1080, 780);

    auto *central = new QWidget;
    setCentralWidget(central);
    auto *layout = new QHBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_nav = new QListWidget;
    m_nav->setFixedWidth(150);
    m_nav->setFrameShape(QFrame::NoFrame);
    m_nav->setStyleSheet(QStringLiteral(
        "QListWidget::item { border: none; padding-left: 12px; }"
        "QListWidget::item:selected { background: palette(highlight); color: palette(highlighted-text); }"));
    m_nav->setAccessibleName(tr("Pages"));
    layout->addWidget(m_nav);

    auto *right = new QVBoxLayout;
    right->setContentsMargins(20, 16, 20, 16);
    right->setSpacing(12);
    layout->addLayout(right, 1);

    auto *header = new QHBoxLayout;
    m_title = makeLabel({}, true, 1.6);
    header->addWidget(m_title);
    header->addStretch();
    auto *previous = new QToolButton;
    previous->setArrowType(Qt::LeftArrow);
    previous->setAccessibleName(tr("Previous"));
    m_monthBox = new QComboBox;
    m_monthBox->setAccessibleName(tr("Month"));
    for (int m = 1; m <= 12; ++m)
        m_monthBox->addItem(QLocale(QLocale::English).standaloneMonthName(m));
    m_yearBox = new QSpinBox;
    m_yearBox->setRange(2000, 2100);
    m_yearBox->setKeyboardTracking(false); // not while a year is half typed
    m_yearBox->setAccessibleName(tr("Year"));
    auto *next = new QToolButton;
    next->setArrowType(Qt::RightArrow);
    next->setAccessibleName(tr("Next"));
    m_now = new QPushButton;
    m_period = new QWidget;
    auto *period = new QHBoxLayout(m_period);
    period->setContentsMargins(0, 0, 0, 0);
    for (QWidget *w : std::initializer_list<QWidget *>{previous, m_monthBox, m_yearBox, next, m_now})
        period->addWidget(w);
    QSizePolicy keepHeight = m_period->sizePolicy(); // so pages without it don't shift up
    keepHeight.setRetainSizeWhenHidden(true);
    m_period->setSizePolicy(keepHeight);
    header->addWidget(m_period);
    right->addLayout(header);

    m_pages = new QStackedWidget;
    right->addWidget(m_pages, 1);
    addPage(tr("Budget"), new BudgetPage(store));
    addPage(tr("Expenses"), new ExpensesPage(store));
    addPage(tr("Income"), new IncomePage(store));
    addPage(tr("Reports"), new ReportsPage(store));
    addPage(tr("Retirement"), new RetirementPage(store));

    connect(previous, &QToolButton::clicked, this, [this] { step(-1); });
    connect(next, &QToolButton::clicked, this, [this] { step(1); });
    connect(m_now, &QPushButton::clicked, this, [this] { setMonth(m_store.currentMonth()); });
    connect(m_monthBox, &QComboBox::currentIndexChanged, this,
            [this](int index) { setMonth({m_month.year(), index + 1}); });
    connect(m_yearBox, &QSpinBox::valueChanged, this, [this](int year) { setMonth({year, m_month.month()}); });
    connect(m_nav, &QListWidget::currentRowChanged, this, [this](int row) {
        m_pages->setCurrentIndex(row);
        refresh();
    });
    m_nav->setCurrentRow(0);
}

void MainWindow::addPage(const QString &name, Page *page)
{
    auto *item = new QListWidgetItem(name, m_nav);
    item->setSizeHint({0, 40});
    m_pages->addWidget(page);
    connect(page, &Page::monthRequested, this, &MainWindow::setMonth);
}

Page *MainWindow::currentPage() const { return static_cast<Page *>(m_pages->currentWidget()); }

void MainWindow::showPage(int index) { m_nav->setCurrentRow(index); }

void MainWindow::step(int direction) { setMonth(m_month + (currentPage()->usesYear() ? 12 : 1) * direction); }

void MainWindow::setMonth(Month month)
{
    m_month = std::clamp(month, Month(m_yearBox->minimum(), 1), Month(m_yearBox->maximum(), 12));
    refresh();
}

void MainWindow::refresh()
{
    Page *page = currentPage();
    const QSignalBlocker blockMonth(m_monthBox), blockYear(m_yearBox);
    m_monthBox->setCurrentIndex(m_month.month() - 1);
    m_yearBox->setValue(m_month.year());
    m_period->setVisible(page->usesPeriod());
    m_monthBox->setVisible(!page->usesYear());
    m_now->setText(page->usesYear() ? tr("This year") : tr("This month"));
    m_title->setText(m_nav->currentItem()->text());
    guarded(this, [&] { page->show(m_month); });
}
