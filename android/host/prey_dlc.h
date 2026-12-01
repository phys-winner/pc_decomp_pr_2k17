#pragma once
#include <stdint.h>
/* Pre-order bonus. EntitlementLibrary.xml names Steam app 550030 "Pre-Ordered".
 * The Cosmonaut Shotgun Pack is Steam app 601820 (ArkDlcMapping DlcId 1).
 * Both follow one port setting, default owned. A negative force clears it. */
int prey_dlc_preorder_owned(void);
int prey_dlc_preorder_forced(void);
void prey_dlc_force_preorder(int owned);
