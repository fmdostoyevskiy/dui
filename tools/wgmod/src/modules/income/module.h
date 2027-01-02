/* See module.h. */
#include "../../income.h"

static void income_disable(void) { g_income_decimals = 0; }

static const wg_module module_income = {
    .config = income_config, .rows = income_rows, .row_count = sizeof income_rows/sizeof income_rows[0],
    .install = install_income,
    .disable = income_disable,
};
