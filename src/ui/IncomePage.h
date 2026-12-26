#pragma once

#include "ui/Page.h"

class QLabel;
class QPushButton;
class QTableWidget;

// The year's income and taxes, the average month, and the income sources.
class IncomePage : public Page
{
    Q_OBJECT

public:
    explicit IncomePage(Store &store, QWidget *parent = nullptr);
    bool usesYear() const override { return true; }
    void refresh() override;

private:
    void editSource(int row); // -1 adds one
    void deleteSource();
    void editTaxes();

    std::vector<IncomeSource> m_sources;
    QTableWidget *m_sourceTable, *m_figures, *m_byMonth;
    QPushButton *m_edit, *m_delete;
    QWidget *m_statusNotice;
    QLabel *m_settings, *m_rates, *m_ratesNote, *m_byMonthTitle;
};
