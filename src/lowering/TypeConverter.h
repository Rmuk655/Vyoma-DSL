#pragma once

#include "mlir/Transforms/DialectConversion.h"

namespace vyoma::lowering {

class VyomaTypeConverter : public mlir::TypeConverter {
public:
    VyomaTypeConverter();
};

} // namespace vyoma::lowering
