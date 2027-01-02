/* Points and income to a tenth on the purchase buttons: its settings in dui.ini and on the options page. Requires module.h. */
#ifndef WGMOD_INCOME_CONFIG_H
#define WGMOD_INCOME_CONFIG_H

static int g_income_decimals = 1; /* [income] decimals: one decimal place on purchase-button counters */

static void income_config(const char *path)
{
    g_income_decimals = (int)GetPrivateProfileIntA("income", "decimals", 1, path);
}

static const st_row income_rows[] = {
    ST_SWITCH(ST_HUD,100,"DETAILS","income","decimals","Points and income to a tenth","Shared zone income shows your exact share.",ST_RESTART,g_income_decimals,0),
};

#endif
