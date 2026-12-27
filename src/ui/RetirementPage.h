#pragma once

#include "ui/Page.h"

class QLabel;
class QPushButton;
class QTableWidget;

// Each job's 401(k), projected to retirement, and the selected one year by year.
class RetirementPage : public Page
{
    Q_OBJECT

public:
    explicit RetirementPage(Store &store, QWidget *parent = nullptr);
    bool usesPeriod() const override { return false; }
    void refresh() override;

private:
    struct Row { IncomeSource job; RetirementPlan plan; };
    void editPlan(int row); // -1 adds one
    void deletePlan();
    void showSelected();

    std::vector<Row> m_rows;
    std::vector<IncomeSource> m_jobsWithoutPlan;
    Id m_selected = 0; // income source
    QLabel *m_empty;
    QTableWidget *m_plans, *m_figures, *m_years;
    QPushButton *m_add, *m_edit, *m_delete;
    QWidget *m_details;
    QLabel *m_title, *m_limitNote, *m_assumptions;
};
