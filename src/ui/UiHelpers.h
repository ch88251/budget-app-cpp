#pragma once

#include "core/Money.h"
#include "core/Month.h"

#include <QColor>
#include <QDateEdit>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <functional>

class QLabel;
class QTableWidget;
class QTableWidgetItem;

// Colors for the light or dark theme the widget is using.
struct Theme
{
    QColor negative, grid, axis, mutedText, budget, actual, net, good, over, track;
    static Theme of(const QWidget *widget);
};

// Runs work and shows any database error in a message box. Returns false on error.
bool guarded(QWidget *parent, const std::function<void()> &work);

bool confirmDelete(QWidget *parent, const QString &question);

QLabel *makeLabel(const QString &text = {}, bool bold = false, double scale = 1.0);
QLabel *makeMuted(const QString &text = {});
void setMoney(QLabel *label, Cents amount); // red when negative

// Read-only table; the column at stretchColumn takes the spare width.
QTableWidget *makeTable(const QStringList &headers, int stretchColumn, int firstNumericColumn);
QTableWidgetItem *textItem(const QString &text);
QTableWidgetItem *moneyItem(const QWidget *themed, Cents amount);
void makeRowBold(QTableWidget *table, int row);
void fitTableHeight(QTableWidget *table);

// Selects its whole value when entered, so typing replaces it. Otherwise digits typed
// into the middle of "$0.00" are rejected or land in front of the zero.
class NumberEdit : public QDoubleSpinBox
{
protected:
    explicit NumberEdit(QWidget *parent);
    bool eventFilter(QObject *watched, QEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;

private:
    bool m_enteredByMouse = false;
};

class MoneyEdit : public NumberEdit
{
public:
    explicit MoneyEdit(QWidget *parent = nullptr);
    Cents cents() const;
    void setCents(Cents amount);
};

class PercentEdit : public NumberEdit
{
public:
    explicit PercentEdit(QWidget *parent = nullptr);
};

class MonthEdit : public QDateEdit
{
public:
    explicit MonthEdit(Month month, QWidget *parent = nullptr);
    Month monthValue() const { return Month::of(date()); }
};
