#include "ui/UiHelpers.h"

#include <QEvent>
#include <QFocusEvent>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <cmath>
#include <stdexcept>

Theme Theme::of(const QWidget *widget)
{
    if (widget->palette().color(QPalette::Base).lightness() < 128) {
        return {QColor(0xff7b7b), QColor(0x303030), QColor(0x474747), QColor(0x9c9c9c), QColor(0x338ced),
                QColor(0xe76624), QColor(0x00a888), QColor(0x338ced), QColor(0xdc3c3d), QColor(0x383838)};
    }
    return {QColor(0xc62828), QColor(0xe7e7e7), QColor(0xc2c2c2), QColor(0x666666), QColor(0x257de0),
            QColor(0xf47230), QColor(0x00b894), QColor(0x257de0), QColor(0xdc3c3d), QColor(0xe3e8ee)};
}

bool guarded(QWidget *parent, const std::function<void()> &work)
{
    try {
        work();
        return true;
    } catch (const std::exception &e) {
        QMessageBox::warning(parent, QObject::tr("Budget"), QString::fromUtf8(e.what()));
        return false;
    }
}

bool confirmDelete(QWidget *parent, const QString &question)
{
    QMessageBox box(QMessageBox::Question, QObject::tr("Delete"), question, QMessageBox::Cancel, parent);
    auto *button = box.addButton(QObject::tr("Delete"), QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    return box.clickedButton() == button;
}

QLabel *makeLabel(const QString &text, bool bold, double scale)
{
    auto *label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    QFont font = label->font();
    font.setBold(bold);
    font.setPointSizeF(font.pointSizeF() * scale);
    label->setFont(font);
    return label;
}

QLabel *makeMuted(const QString &text)
{
    auto *label = makeLabel(text);
    label->setWordWrap(true);
    QPalette p = label->palette();
    p.setColor(QPalette::WindowText, Theme::of(label).mutedText);
    label->setPalette(p);
    return label;
}

void setMoney(QLabel *label, Cents amount)
{
    label->setText(formatMoney(amount));
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    label->setPalette({});
    if (amount < 0) {
        QPalette p = label->palette();
        p.setColor(QPalette::WindowText, Theme::of(label).negative);
        label->setPalette(p);
    }
}

QTableWidget *makeTable(const QStringList &headers, int stretchColumn, int firstNumericColumn)
{
    auto *table = new QTableWidget(0, int(headers.size()));
    table->setHorizontalHeaderLabels(headers);
    for (int c = 0; c < headers.size(); ++c) {
        table->horizontalHeaderItem(c)->setTextAlignment(
            (c >= firstNumericColumn ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
        table->horizontalHeader()->setSectionResizeMode(
            c, c == stretchColumn ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
    }
    table->horizontalHeader()->setHighlightSections(false);
    table->horizontalHeader()->setMinimumSectionSize(90);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(30);
    table->setShowGrid(false);
    table->setAlternatingRowColors(true);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setTabKeyNavigation(false);
    return table;
}

QTableWidgetItem *textItem(const QString &text)
{
    return new QTableWidgetItem(text);
}

QTableWidgetItem *moneyItem(const QWidget *themed, Cents amount)
{
    auto *item = new QTableWidgetItem(formatMoney(amount));
    item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    if (amount < 0)
        item->setForeground(Theme::of(themed).negative);
    return item;
}

void makeRowBold(QTableWidget *table, int row)
{
    for (int c = 0; c < table->columnCount(); ++c) {
        if (auto *item = table->item(row, c)) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        }
    }
}

void fitTableHeight(QTableWidget *table)
{
    int height = table->horizontalHeader()->sizeHint().height() + 2 * table->frameWidth() + 2;
    for (int r = 0; r < table->rowCount(); ++r)
        height += table->rowHeight(r);
    table->setFixedHeight(height);
    table->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
}

NumberEdit::NumberEdit(QWidget *parent) : QDoubleSpinBox(parent)
{
    lineEdit()->installEventFilter(this);
}

void NumberEdit::focusInEvent(QFocusEvent *event)
{
    QDoubleSpinBox::focusInEvent(event);
    // A click places the cursor after this, so mouse entry is handled on release.
    m_enteredByMouse = event->reason() == Qt::MouseFocusReason;
    if (!m_enteredByMouse && event->reason() != Qt::ActiveWindowFocusReason
        && event->reason() != Qt::PopupFocusReason)
        selectAll();
}

bool NumberEdit::eventFilter(QObject *watched, QEvent *event)
{
    const bool handled = QDoubleSpinBox::eventFilter(watched, event);
    if (watched == lineEdit() && event->type() == QEvent::MouseButtonRelease) {
        // Leave a selection the user dragged. A later click can place the cursor, unless
        // the value is zero, where there is nothing worth editing.
        if ((m_enteredByMouse || value() == 0) && !lineEdit()->hasSelectedText())
            selectAll();
        m_enteredByMouse = false;
    }
    return handled;
}

MoneyEdit::MoneyEdit(QWidget *parent) : NumberEdit(parent)
{
    setPrefix(QStringLiteral("$"));
    setDecimals(2);
    setMaximum(99'999'999.99);
    setGroupSeparatorShown(true);
    setButtonSymbols(QAbstractSpinBox::NoButtons);
    setAlignment(Qt::AlignRight);
    setMinimumWidth(130);
}

Cents MoneyEdit::cents() const { return std::llround(value() * 100); }
void MoneyEdit::setCents(Cents amount) { setValue(double(amount) / 100); }

PercentEdit::PercentEdit(QWidget *parent) : NumberEdit(parent)
{
    setSuffix(QStringLiteral("%"));
    setDecimals(3);
    setMaximum(100);
    setButtonSymbols(QAbstractSpinBox::NoButtons);
    setAlignment(Qt::AlignRight);
}

MonthEdit::MonthEdit(Month month, QWidget *parent) : QDateEdit(month.firstDay(), parent)
{
    setDisplayFormat(QStringLiteral("MMMM yyyy"));
    setCurrentSection(QDateTimeEdit::MonthSection);
    setMinimumWidth(150);
}
