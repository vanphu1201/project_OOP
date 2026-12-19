#include "domain/import/ImportService.h"
#include <type_traits>

namespace logistics {
void testImportService() {
    // Không sao chép lượt nhập đang chờ và các tham chiếu cộng tác.
    static_assert(!std::is_copy_constructible_v<ImportService>);
    static_assert(!std::is_copy_assignable_v<ImportService>);
    static_assert(!std::is_move_constructible_v<ImportService>);
    static_assert(!std::is_move_assignable_v<ImportService>);
}
}
