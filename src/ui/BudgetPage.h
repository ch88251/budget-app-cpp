#pragma once

#include "core/Report.h"
#include "ui/Page.h"

class QLabel;
class QPushButton;
class QTableWidget;

// One month: each category's budget, what was spent and what's left, and the summary.
class BudgetPage : public Page
{
    Q_OBJECT

public:
    explicit BudgetPage(Store &store, QWidget *parent = nullptr);
    void refresh() override;

private:
    void addCategory();
    void editCategory();
    void deleteCategory();
    int selectedIndex() const;

    std::vector<CategoryLine> m_lines; // the table's rows, before the total
    QTableWidget *m_table;
    QPushButton *m_edit, *m_delete;
    QLabel *m_empty;
    QLabel *m_gross, *m_deductions, *m_federal, *m_fica, *m_state, *m_otherTaxes, *m_afterTax, *m_net;
    QLabel *m_summaryNet, *m_afterSpent, *m_afterBudget, *m_total;
};
