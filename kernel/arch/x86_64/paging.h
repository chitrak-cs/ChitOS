#pragma once
#include "vm.h"

void paging_create(void);
phys_addr paging_root(void);
phys_addr active_root(void);
void paging_enable(void);
bool paging_controls_ok(void);
