#pragma once
#include "domain/import/ImportService.h"
#include <iosfwd>
#include <string>

namespace logistics {
// Chỉ nhận input và hiển thị kết quả; service sống lâu hơn menu.
class ImportMenu {
public:
    explicit ImportMenu(ImportService& service);
    void run(const std::string& roleCode, std::istream& input, std::ostream& output);
private:
    ImportService& service_;
};
}
