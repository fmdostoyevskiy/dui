/* Points and income to a tenth on the purchase buttons. */
#include "lib/base.h"
#include "config.h"
#include "income.h"

static const wg_module module_income = {
    .library = WG_LIBRARY, .config = income_config, WG_ROWS(income_rows), .on = &g_income_decimals,
    .guards = {WG_GUARDS(g_income_guards)}, .install = install_income,
};
