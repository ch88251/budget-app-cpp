#pragma once

#include "core/Store.h"

#include <QWidget>

// A section of the main window. Pages read everything from the store on refresh().
class Page : public QWidget
{
    Q_OBJECT

public:
    explicit Page(Store &store, QWidget *parent = nullptr) : QWidget(parent), m_store(store) {}

    virtual bool usesYear() const { return false; } // the header picks a year, not a month
    virtual bool usesPeriod() const { return true; } // false hides the header's month and year
    virtual void refresh() = 0;
    void show(Month month)
    {
        m_month = month;
        refresh();
    }

signals:
    void monthRequested(Month month);

protected:
    Store &m_store;
    Month m_month;
};
