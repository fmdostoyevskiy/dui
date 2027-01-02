/* See module.h. */
#include "income.h"

static const wg_module module_income = {
    .config = income_config, .rows = income_rows, .row_count = sizeof income_rows/sizeof income_rows[0], .on = &g_income_decimals,
    .install = install_income,
};
