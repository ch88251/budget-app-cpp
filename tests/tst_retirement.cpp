#include "core/Retirement.h"

#include <QtTest>

class TestRetirement : public QObject
{
    Q_OBJECT

    // $120,000 a year with 10% contributed.
    static IncomeSource job()
    {
        IncomeSource s;
        s.id = 1;
        s.name = "Job";
        s.salary = 12'000'000;
        s.items = {{"401(k)", PayItem::Kind::PreTaxIncomeOnly, PayItem::Unit::PercentOfPay, 0, 10}};
        return s;
    }
    // Two years to retirement, January 2027 to December 2028, with no growth or raises.
    static RetirementPlan plan()
    {
        RetirementPlan p;
        p.sourceId = 1;
        p.birth = Month(1989, 1);
        p.retirementAge = 40;
        p.balance = 1'000'000;
        p.balanceMonth = Month(2026, 12);
        p.yearlyReturn = 0;
        p.yearlyRaise = 0;
        return p;
    }

private slots:
    void contributionsWithoutMatch()
    {
        const auto r = projectRetirement(job(), plan());
        QCOMPARE(r.years.size(), 2);
        QCOMPARE(r.contributions, 2'400'000);
        QCOMPARE(r.match, 0);
        QCOMPARE(r.growth, 0);
        QCOMPARE(r.balance, 3'400'000);
        QCOMPARE(r.years[0].balance, 2'200'000);
        QCOMPARE(r.years[0].age, 38);
        QVERIFY(!r.firstLimitedYear);
        QCOMPARE(r.balanceInTodaysMoney, std::llround(3'400'000 / (1.025 * 1.025)));
    }

    void match()
    {
        auto p = plan();
        p.match = EmployerMatch{50, 6};
        QCOMPARE(projectRetirement(job(), p).match, 2 * 360'000); // 3% of pay
        auto j = job();
        j.items[0].percent = 4; // below what's matched
        QCOMPARE(projectRetirement(j, p).match, 2 * 240'000);
        j.items.clear();
        QCOMPARE(projectRetirement(j, p).match, 0);
    }

    void growthMatchesTheAnnuityFormula()
    {
        auto p = plan();
        p.birth = Month(1987, 1);
        p.retirementAge = 67; // January 2054, 324 months
        p.yearlyReturn = 7;
        auto j = job();
        const double i = std::pow(1.07, 1.0 / 12) - 1;
        const double expected = 1'000'000 * std::pow(1.07, 27) + 100'000 * (std::pow(1.07, 27) - 1) / i;
        const auto r = projectRetirement(j, p);
        QVERIFY(std::abs(double(r.balance) - expected) < 500); // cents, from rounding each month
        Cents contributions = 0, growth = 0;
        for (const auto &y : r.years) {
            contributions += y.contributions;
            growth += y.growth;
        }
        QCOMPARE(contributions, r.contributions);
        QCOMPARE(growth, r.growth);
        QCOMPARE(p.balance + r.contributions + r.growth, r.balance);
        QCOMPARE(r.years.back().balance, r.balance);
    }

    void raisesAndSalaryChanges()
    {
        auto p = plan();
        p.yearlyRaise = 10;
        // Raised after a full year: 11 months, then 12, then 1.
        QCOMPARE(projectRetirement(job(), p).contributions, 11 * 100'000 + 12 * 110'000 + 121'000);
        // A scheduled change is the new pay as entered, and raises start over from it.
        auto j = job();
        j.changes = {{Month(2027, 7), 18'000'000}};
        QCOMPARE(projectRetirement(j, p).contributions, 6 * 100'000 + 12 * 150'000 + 6 * 165'000);
    }

    void jobThatEnds()
    {
        auto j = job();
        j.end = Month(2027, 6);
        auto p = plan();
        p.yearlyReturn = 5;
        const auto r = projectRetirement(j, p);
        QCOMPARE(r.contributions, 600'000);
        QVERIFY(r.years[1].growth > 0); // what's there keeps growing
    }

    void limits()
    {
        QCOMPARE(contributionLimit(2026, 49), 2'450'000);
        QCOMPARE(contributionLimit(2027, 49), 2'550'000);
        QCOMPARE(contributionLimit(2027, 50), 3'400'000);
        QCOMPARE(contributionLimit(2027, 60), 3'725'000);
        QCOMPARE(contributionLimit(2027, 63), 3'725'000);
        QCOMPARE(contributionLimit(2027, 64), 3'400'000);
        QCOMPARE(contributionLimit(2028, 40), 2'600'000); // 26,137 rounded down to $500

        auto j = job();
        j.items[0].percent = 50;
        auto p = plan();
        p.match = EmployerMatch{100, 5};
        const auto r = projectRetirement(j, p);
        QCOMPARE(r.firstLimitedYear, std::optional<int>(2027));
        QCOMPARE(r.years[0].contributions, 2'550'000);
        QCOMPARE(r.years[0].match, 600'000);
    }

    void retiringMidYearAndAlreadyRetired()
    {
        auto p = plan();
        p.birth = Month(1987, 4);
        const auto r = projectRetirement(job(), p); // retires April 2027
        QCOMPARE(r.years.size(), 1);
        QCOMPARE(r.contributions, 300'000);
        QCOMPARE(r.years[0].age, 40);
        p.birth = Month(1950, 1);
        QVERIFY(projectRetirement(job(), p).years.empty());
        QCOMPARE(projectRetirement(job(), p).balance, p.balance);
    }
};

QTEST_GUILESS_MAIN(TestRetirement)
#include "tst_retirement.moc"
