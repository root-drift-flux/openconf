#ifndef OPENCONF_INTERNAL_H
#define OPENCONF_INTERNAL_H

#include "openconf.h"

#ifdef OPENCONF_TESTING
/*
 * Test-only allocation failure and entry-limit controls. These symbols are
 * compiled into openconf.c only when OPENCONF_TESTING is defined and are not
 * present in the public header or normal library build.
 */
void openconf_test_fail_allocation_after(size_t successful_allocations);
void openconf_test_allow_all_allocations(void);
void openconf_test_set_max_entries(size_t max_entries);
void openconf_test_reset_max_entries(void);
#endif /* OPENCONF_TESTING */

#endif /* OPENCONF_INTERNAL_H */
