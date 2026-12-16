#include "diag.h"

#ifdef CHITOS_UBSAN
// Clang minimal UBSan ABI. Non-recoverable handlers have no arguments.
#define HANDLER(kind)                                                                              \
    _Noreturn void __ubsan_handle_##kind##_minimal_abort(void);                                    \
    __attribute__((                                                                                \
        no_sanitize("undefined"))) _Noreturn void __ubsan_handle_##kind##_minimal_abort(void)      \
    {                                                                                              \
        panic("UBSan: " #kind);                                                                    \
    }
HANDLER(add_overflow)
HANDLER(sub_overflow)
HANDLER(mul_overflow)
HANDLER(negate_overflow)
HANDLER(divrem_overflow)
HANDLER(shift_out_of_bounds)
HANDLER(out_of_bounds)
HANDLER(type_mismatch)
HANDLER(pointer_overflow)
HANDLER(load_invalid_value)
HANDLER(vla_bound_not_positive)
HANDLER(nonnull_arg)
HANDLER(builtin_unreachable)
HANDLER(invalid_builtin)
HANDLER(alignment_assumption)
HANDLER(function_type_mismatch)
#endif
#ifdef CHITOS_UBSAN
// Clang's always-fatal unreachable hook has no _abort suffix.
_Noreturn void __ubsan_handle_builtin_unreachable_minimal(void);
__attribute__((no_sanitize("undefined"))) _Noreturn void
__ubsan_handle_builtin_unreachable_minimal(void)
{
    panic("UBSan: builtin_unreachable");
}
#endif
