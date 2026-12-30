/* XPP enrollment uses the menu engine's list identities and inert record storage. */
#ifndef X70_QFN_NATIVE_H
#define X70_QFN_NATIVE_H
#include "x70_menu.h"
typedef struct xpp_menu_list x70_qfn_node;
typedef struct x70_menu_record x70_qfn_record;
#include "x70_qfn_binding.h"
#include "x70_qfn_enrollment.h"

_Static_assert(sizeof(struct x70_menu_record) == 32, "XPP Q/Fn caller record storage");
int x70_qfn_native_bind(void);
extern unsigned int x70_qfn_native_status, x70_qfn_native_rows, x70_qfn_native_actions;
#endif
