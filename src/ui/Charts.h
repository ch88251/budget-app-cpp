#pragma once

#include "core/Report.h"

#include <QWidget>

// Budgeted vs. spent bars: columns by month with a net income line, or
// horizontal bars by category. Hovering shows the exact figures.
class BudgetChart : public QWidget
{
    Q_OBJECT

public:
    enum class Kind { Months, Categories };
    explicit BudgetChart(Kind kind, QWidget *parent = nullptr);
    void setRows(std::vector<ReportRow> rows);

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;

private:
    struct Scale { double min, max, step; };
    Scale scale(int targetTicks) const;
    QRectF plotArea() const;
    int rowAt(QPointF position) const;
    void paintLegend(QPainter &p) const;
    void paintMonths(QPainter &p) const;
    void paintCategories(QPainter &p) const;

    Kind m_kind;
    std::vector<ReportRow> m_rows;
    int m_hovered = -1;
};
