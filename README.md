# Budget Application

## Build and run

Needs CMake 3.21+, a C++20 compiler, and Qt 6.4+ (on Ubuntu: `qt6-base-dev libqt6sql6-sqlite`).

```
cmake -B build -G Ninja
cmake --build build
./build/budget
ctest --test-dir build -j3 --output-on-failure
```

Data is stored in `~/.local/share/budget/budget.db`. Use `--db path` for another file.

## Subcategories

To split up a category such as Utilities, add another one, such as Electric, and choose Utilities under
"Subcategory of". Editing an existing category can move it too. A category's budget and spending include its
subcategories'. Any budget or expenses of its own are listed under it as "Not in a subcategory". Every name can be
used only once, and subcategories can't have their own subcategories.

## Budgets that change over time

On the Budget page, go to the month the new budget starts, then edit the category. "Applies to" chooses whether
the budget covers that month only or later months too. Other months keep theirs.

## 401(k) projection

On the Retirement page, add a plan for a job on the Income page: your contribution as a percent of pay, the company
match if there is one, your current balance, and the age you'll retire. The contribution is the job's "Pre-tax 401(k)"
deduction, so changing it in either place also changes net income. Update the balance now and then to keep the
projection on track. Contributions are held to the yearly IRS limit for your age.

## Yearly tax update

Each fall, add a row to `kTaxYears` in `src/core/Tax.cpp` from the new IRS revenue procedure and
Social Security wage base. It has 2023 to 2027. Earlier years use 2023. Later years are projected from the
latest row, using `kProjectedInflation` and `kProjectedWageGrowth` in `src/core/Tax.h`, and the Income page says
they're estimates. Adding a published row replaces the projection for that year.

Do the same for the 401(k) limits, published each November, in `kLimitYears` in `src/core/Retirement.cpp`.

