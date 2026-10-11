#!/bin/bash
# Псевдокод функции из re/libGame_s.c: tools/re/fn.sh 'Class::Method'
# Подготовка re/: см. tools/re/decompile.sh
cd "$(dirname "$0")/../.."
awk -v pat="^//==== $1 @" '/^\/\/==== /{p = ($0 ~ pat)} p' re/libGame_s.c |
  grep -v -E 'node_alloc|operator_delete|std::string::~string|^\s*$|_M_allocate_block|__stack_chk|WARNING: Subroutine'
