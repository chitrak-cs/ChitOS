set pagination off
set confirm off
set debuginfod enabled off
set architecture i386:x86-64
hbreak *kmain
continue
info line *$pc
list *$pc
