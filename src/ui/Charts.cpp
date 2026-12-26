#include "ui/Charts.h"

#include "ui/UiHelpers.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <cmath>

namespace {

constexpr int kLegendHeight = 32;
constexpr int kAxisHeight = 26;
constexpr int kCategoryBand = 44;

QString axisLabel(double cents, bool compact)
{
    const double dollars = std::abs(cents) / 100;
    const QString text = compact && dollars > 0
        ? QStringLiteral("$%1K").arg(dollars / 1000)
        : QStringLiteral("$%1").arg(QLocale(QLocale::English).toString(dollars, 'f', dollars < 5 && dollars > 0 ? 2 : 0));
    return cents < 0 ? QStringLiteral("(%1)").arg(text) : text;
}

// Square at the baseline, rounded at the data end.
void fillBar(QPainter &p, const QRectF &bar, const QColor &color, bool vertical)
{
    if (bar.width() < 0.5 || bar.height() < 0.5)
        return;
    const double r = std::min({4.0, bar.width() / 2, bar.height() / 2});
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    path.addRoundedRect(bar, r, r);
    path.addRect(vertical ? bar.adjusted(0, r, 0, 0) : bar.adjusted(0, 0, -r, 0));
    p.fillPath(path, color);
}

} // namespace

BudgetChart::BudgetChart(Kind kind, QWidget *parent) : QWidget(parent), m_kind(kind)
{
    setMouseTracking(true);
    setMinimumSize(420, 280);
}

void BudgetChart::setRows(std::vector<ReportRow> rows)
{
    m_rows = std::move(rows);
    m_hovered = -1;
    if (m_kind == Kind::Categories)
        setFixedHeight(kLegendHeight + kAxisHeight + kCategoryBand * std::max(1, int(m_rows.size())));
    update();
}

BudgetChart::Scale BudgetChart::scale(int targetTicks) const
{
    double low = 0, high = 0;
    for (const auto &row : m_rows) {
        high = std::max({high, double(row.budgeted), double(row.spent)});
        if (m_kind == Kind::Months) {
            high = std::max(high, double(row.net));
            low = std::min(low, double(row.net));
        }
    }
    if (high - low < 1)
        high = 10000;
    const double rough = (high - low) / targetTicks;
    const double magnitude = std::pow(10, std::floor(std::log10(rough)));
    double step = 10 * magnitude;
    for (const double nice : {1.0, 2.0, 5.0}) {
        if (rough <= nice * magnitude) {
            step = nice * magnitude;
            break;
        }
    }
    return {std::floor(low / step) * step, std::ceil(high / step) * step, step};
}

QRectF BudgetChart::plotArea() const
{
    const QFontMetrics metrics(font());
    int left = 0;
    if (m_kind == Kind::Months) {
        left = metrics.horizontalAdvance(QStringLiteral("($0,000.00)")) + 8;
    } else {
        for (const auto &row : m_rows)
            left = std::max(left, metrics.horizontalAdvance(row.label));
        left = std::min(left, width() / 4) + 12;
    }
    // Categories keep room on the right for the value at the end of a bar.
    const int right = m_kind == Kind::Months ? 12 : metrics.horizontalAdvance(QStringLiteral("$0,000,000.00")) + 8;
    return QRectF(rect()).adjusted(left, kLegendHeight, -right, -kAxisHeight);
}

int BudgetChart::rowAt(QPointF pos) const
{
    const QRectF plot = plotArea();
    const int n = int(m_rows.size());
    if (n == 0 || pos.y() < plot.top() || pos.y() > height())
        return -1;
    if (m_kind == Kind::Categories && pos.y() >= plot.bottom())
        return -1;
    if (m_kind == Kind::Months && (pos.x() < plot.left() || pos.x() >= plot.right()))
        return -1;
    const double fraction = m_kind == Kind::Months ? (pos.x() - plot.left()) / plot.width()
                                                   : (pos.y() - plot.top()) / plot.height();
    return std::clamp(int(fraction * n), 0, n - 1);
}

void BudgetChart::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().color(QPalette::Base));
    if (m_rows.empty()) {
        p.setPen(Theme::of(this).mutedText);
        p.drawText(rect(), Qt::AlignCenter, tr("Nothing tracked this year"));
        return;
    }
    paintLegend(p);
    if (m_kind == Kind::Months)
        paintMonths(p);
    else
        paintCategories(p);
}

void BudgetChart::paintLegend(QPainter &p) const
{
    const Theme theme = Theme::of(this);
    double x = plotArea().left();
    const double y = kLegendHeight / 2.0 - 2;
    const auto entry = [&](const QString &name, const QColor &color, bool line) {
        if (line)
            p.fillRect(QRectF(x, y - 1, 16, 2), color);
        else
            p.fillRect(QRectF(x, y - 5, 10, 10), color);
        x += line ? 22 : 16;
        p.setPen(theme.mutedText);
        p.drawText(QPointF(x, y + p.fontMetrics().ascent() / 2.0 - 1), name);
        x += p.fontMetrics().horizontalAdvance(name) + 20;
    };
    entry(tr("Budgeted"), theme.budget, false);
    entry(tr("Spent"), theme.actual, false);
    if (m_kind == Kind::Months)
        entry(tr("Net income"), theme.net, true);
}

void BudgetChart::paintMonths(QPainter &p) const
{
    const Theme theme = Theme::of(this);
    const QRectF plot = plotArea();
    const Scale s = scale(5);
    const auto yOf = [&](double v) { return plot.bottom() - (v - s.min) / (s.max - s.min) * plot.height(); };
    const double band = plot.width() / double(m_rows.size());

    if (m_hovered >= 0) {
        QColor wash = palette().color(QPalette::Text);
        wash.setAlphaF(0.06f);
        p.fillRect(QRectF(plot.left() + band * m_hovered, plot.top(), band, plot.height()), wash);
    }

    const bool compact = s.max >= 1'000'000 && std::fmod(s.step, 10'000) == 0; // $10K and up
    const int ticks = int(std::lround((s.max - s.min) / s.step));
    for (int i = 0; i <= ticks; ++i) {
        const double v = s.min + i * s.step;
        const double y = std::round(yOf(v)) + 0.5;
        p.setPen(QPen(std::abs(v) < 0.5 ? theme.axis : theme.grid, 1));
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        p.setPen(theme.mutedText);
        p.drawText(QRectF(0, y - 10, plot.left() - 8, 20), Qt::AlignRight | Qt::AlignVCenter, axisLabel(v, compact));
    }

    const double barWidth = std::min(24.0, band * 0.32);
    QPolygonF line;
    for (std::size_t i = 0; i < m_rows.size(); ++i) {
        const auto &row = m_rows[i];
        const double center = plot.left() + band * (double(i) + 0.5);
        const double zero = yOf(0);
        fillBar(p, QRectF(QPointF(center - 1 - barWidth, yOf(double(row.budgeted))), QPointF(center - 1, zero)),
                theme.budget, true);
        fillBar(p, QRectF(QPointF(center + 1, yOf(double(row.spent))), QPointF(center + 1 + barWidth, zero)),
                theme.actual, true);
        p.setPen(theme.mutedText);
        p.drawText(QRectF(center - band / 2, plot.bottom() + 4, band, kAxisHeight - 4), Qt::AlignCenter, row.shortLabel);
        line << QPointF(center, yOf(double(row.net)));
    }

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(theme.net, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(line);
    p.setPen(QPen(palette().color(QPalette::Base), 2));
    p.setBrush(theme.net);
    for (const auto &point : line)
        p.drawEllipse(point, 5, 5);
}

void BudgetChart::paintCategories(QPainter &p) const
{
    const Theme theme = Theme::of(this);
    const QRectF plot = plotArea();
    const Scale s = scale(5);
    const auto xOf = [&](double v) { return plot.left() + v / s.max * plot.width(); };

    if (m_hovered >= 0) {
        QColor wash = palette().color(QPalette::Text);
        wash.setAlphaF(0.06f);
        p.fillRect(QRectF(0, plot.top() + kCategoryBand * m_hovered, width(), kCategoryBand), wash);
    }

    const bool compact = s.max >= 1'000'000 && std::fmod(s.step, 10'000) == 0;
    const int ticks = int(std::lround(s.max / s.step));
    for (int i = 0; i <= ticks; ++i) {
        const double x = std::round(xOf(i * s.step)) + 0.5;
        p.setPen(QPen(i == 0 ? theme.axis : theme.grid, 1));
        p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        p.setPen(theme.mutedText);
        p.drawText(QRectF(x - 50, plot.bottom() + 4, 100, kAxisHeight - 4), Qt::AlignCenter,
                   axisLabel(i * s.step, compact));
    }

    constexpr double thickness = 13;
    for (std::size_t i = 0; i < m_rows.size(); ++i) {
        const auto &row = m_rows[i];
        const double middle = plot.top() + kCategoryBand * (double(i) + 0.5);
        fillBar(p, QRectF(plot.left(), middle - 1 - thickness, xOf(double(row.budgeted)) - plot.left(), thickness),
                theme.budget, false);
        const double spentEnd = xOf(double(row.spent));
        fillBar(p, QRectF(plot.left(), middle + 1, spentEnd - plot.left(), thickness), theme.actual, false);

        p.setPen(palette().color(QPalette::Text));
        const double labelWidth = plot.left() - 12;
        p.drawText(QRectF(0, middle - 12, labelWidth, 24), Qt::AlignRight | Qt::AlignVCenter,
                   p.fontMetrics().elidedText(row.label, Qt::ElideRight, int(labelWidth)));
        // Direct label on what was spent; the budget is in the tooltip and table.
        p.drawText(QRectF(spentEnd + 6, middle + 1 - 4, 200, thickness + 8), Qt::AlignLeft | Qt::AlignVCenter,
                   formatMoney(row.spent));
    }
}

void BudgetChart::mouseMoveEvent(QMouseEvent *event)
{
    const int row = rowAt(event->position());
    if (row != m_hovered) {
        m_hovered = row;
        update();
    }
    if (row < 0) {
        QToolTip::hideText();
        return;
    }
    const auto &r = m_rows[std::size_t(row)];
    QStringList lines{r.label};
    if (m_kind == Kind::Months)
        lines << tr("Net income: %1").arg(formatMoney(r.net));
    lines << tr("Budgeted: %1").arg(formatMoney(r.budgeted)) << tr("Spent: %1").arg(formatMoney(r.spent));
    // Escaped rich text, so a category name can't be taken for markup.
    QToolTip::showText(event->globalPosition().toPoint(),
                       QStringLiteral("<div>%1</div>").arg(lines.join(QLatin1Char('\n')).toHtmlEscaped()
                                                               .replace(QLatin1Char('\n'), QStringLiteral("<br>"))),
                       this);
}

void BudgetChart::leaveEvent(QEvent *)
{
    m_hovered = -1;
    update();
}
