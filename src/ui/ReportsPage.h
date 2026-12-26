#pragma once

#include "ui/Page.h"

class BudgetChart;
class QLabel;
class QTableWidget;

class ReportsPage : public Page
{
    Q_OBJECT

public:
    explicit ReportsPage(Store &store, QWidget *parent = nullptr);
    bool usesYear() const override { return true; }
    void refresh() override;

private:
    QLabel *m_tracked, *m_net, *m_budgeted, *m_spent, *m_left;
    BudgetChart *m_monthChart, *m_categoryChart;
    QTableWidget *m_monthTable, *m_categoryTable;
};
